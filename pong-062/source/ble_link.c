/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief The link contract over Bluetooth LE (CYW4343W, AIROC BTSTACK).
 *
 * Discovery: legacy connectable advertising plus passive scanning at the same time. The
 * advertisement carries manufacturer data FFFF "uPNG" (protocol version) and the device name.
 *
 * Connection: one GATT service with one characteristic. The device that dials is the GATT client;
 * its packets are writes without response, the other direction uses notifications. A connection
 * counts as established when notifications are enabled, because only then both directions work.
 *
 * Threads: stack callbacks run in the stack's tasks. They update `ble` inside critical sections
 * and queue events; they never print and never touch the game. Radio on/off decisions are made
 * only in ble_poll(), which the game task calls every frame.
 */
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include "cybsp_bt_config.h"
#include "cybt_platform_config.h"
#include "wiced_bt_ble.h"
#include "wiced_bt_dev.h"
#include "wiced_bt_gatt.h"
#include "wiced_bt_l2c.h"
#include "wiced_bt_stack.h"

#include "board.h"
#include "timing.h"

#define EVENT_QUEUE_LEN  (32u)                  /**< Events the game task may fall behind. */
#define PEER_EVENT_ROOM  (EVENT_QUEUE_LEN / 2u) /**< Advertisements never crowd out packets. */
#define TX_BUFFERS       (4u)                   /**< Packets in flight. */
#define RX_PDU           (65u)                  /**< Largest packet the stack receives. */
#define START_TIMEOUT_MS (20000u)               /**< The controller must run by then. */
#define SETUP_TIMEOUT_MS (4000u)                /**< From link up to notifications enabled. */
#define NO_CONN          (0u)                   /**< ble_t.conn_id without a link. */

/* 8f1d0001-6d69-6372-6f50-6f6e67000001 (service) and ...0002 (characteristic), little endian. */
/**
 * @brief The part both UUIDs share.
 */
#define UUID_TAIL \
    0x00u, 0x67u, 0x6Eu, 0x6Fu, 0x50u, 0x6Fu, 0x72u, 0x63u, 0x69u, 0x6Du, 0x01u, 0x00u, 0x1Du, 0x8Fu
#define UUID_SERVICE 0x01u, 0x00u, UUID_TAIL /**< The game's GATT service. */
#define UUID_PACKET  0x02u, 0x00u, UUID_TAIL /**< Its characteristic: packets. */

/**
 * @brief Attribute handles of our GATT server.
 */
enum
{
    HDL_GAP = 0x0001,        /**< GAP service. */
    HDL_NAME = 0x0002,       /**< Device name declaration. */
    HDL_NAME_VAL = 0x0003,   /**< Device name. */
    HDL_GATT = 0x0004,       /**< GATT service. */
    HDL_PONG = 0x0010,       /**< The game's service. */
    HDL_PACKET = 0x0011,     /**< Packet characteristic declaration. */
    HDL_PACKET_VAL = 0x0012, /**< Packets. */
    HDL_PACKET_CCCD = 0x0013 /**< Notification switch. */
};

/**
 * @brief Everything about the radio.
 */
typedef struct
{
    volatile link_status_t status; /**< State of the radio. */
    link_peer_t self;              /**< Our name and address. */
    QueueHandle_t events;          /**< To the game task. */

    /* Written by the game task only. */
    bool want_discover;     /**< The game wants discovery. */
    bool radio_on;          /**< Advertising and scanning. */
    uint32_t dial_deadline; /**< When dialing fails. */

    /* Shared: change only inside a critical section. */
    volatile bool dialing;        /**< From connect() until the link is usable or given up. */
    volatile bool late_ok;        /**< The attempt timed out; its link may still come up. */
    volatile uint16_t conn_id;    /**< NO_CONN when there is no physical link. */
    volatile bool central;        /**< We dialed. */
    volatile bool open;           /**< CONNECTED was reported and disconnect() not yet called. */
    volatile bool hanging_up;     /**< The physical link is being closed. */
    volatile uint32_t link_since; /**< When the link came up. */
    volatile bool congested;      /**< The stack asked us to wait. */

    uint8_t remote[6];     /**< Address of the other side. */
    uint8_t dial_type;     /**< Its address type. */
    uint8_t cccd[2];       /**< What the client wrote: bit 0 enables notifications. */
    uint16_t service_end;  /**< Last handle of the peer's service. */
    uint16_t value_handle; /**< Peer's packet characteristic when we are the client. */
    uint16_t cccd_handle;  /**< Its notification switch. */

    struct
    {
        volatile bool used;
        uint8_t data[PROTO_MAX_LEN];
    } tx[TX_BUFFERS]; /**< The stack reads these until it reports them sent. */

    /* Address types of recently seen peers (a phone or PC may use a random address). */
    struct
    {
        uint8_t addr[6];
        uint8_t type;
    } seen[APP_MAX_PEERS]; /**< Recently seen devices. */
    uint8_t seen_next;     /**< Entry to overwrite next. */

    /* Diagnostics for STATUS. */
    uint32_t n_adv;         /**< Advertisements of compatible devices. */
    uint32_t n_rx;          /**< Packets received. */
    uint32_t n_tx;          /**< Packets sent. */
    uint32_t n_tx_refused;  /**< Packets not accepted for sending. */
    uint32_t n_events_lost; /**< Events that did not fit in the queue. */
    uint16_t last_reason;   /**< HCI reason of the last disconnect. */
    uint16_t last_error;    /**< Last error: step * 0x100 + stack status. */
    uint8_t adv_state;      /**< As the stack reports it. */
    uint8_t scan_state;     /**< As the stack reports it. */
} ble_t;

static ble_t ble; /**< The one radio. */
/**
 * @brief Marks buffers from the heap in the stack's "application context".
 */
static uint8_t heap_buffer;

/**
 * @brief Hand an event to the game task.
 */
static void queue_event(const link_event_t *ev)
{
    if (xQueueSend(ble.events, ev, 0) != pdTRUE)
    {
        ble.n_events_lost++;
    }
}

/**
 * @brief Current time; one tick is 1 ms.
 */
static uint32_t now_ms(void)
{
    return xTaskGetTickCount();
}

/**
 * @brief Whether a moment has come.
 */
static bool reached(uint32_t when)
{
    return time_reached(now_ms(), when);
}

/* ---- Discovery -------------------------------------------------------------------------- */

/**
 * @brief Note the address type of a device, needed to dial it.
 */
static void remember_type(const uint8_t *addr, uint8_t type)
{
    for (size_t i = 0u; i < APP_MAX_PEERS; i++)
    {
        if (memcmp(ble.seen[i].addr, addr, 6u) == 0)
        {
            ble.seen[i].type = type;
            return;
        }
    }
    (void)memcpy(ble.seen[ble.seen_next].addr, addr, 6u);
    ble.seen[ble.seen_next].type = type;
    ble.seen_next = (uint8_t)((ble.seen_next + 1u) % APP_MAX_PEERS);
}

/**
 * @brief An advertisement was received.
 */
static void on_scan_result(wiced_bt_ble_scan_results_t *result, uint8_t *adv)
{
    static const uint8_t magic[] = {0xFFu, 0xFFu, 'u', 'P', 'N', 'G'};
    if ((result == NULL) || (adv == NULL))
    {
        return;
    }
    uint8_t len = 0u;
    const uint8_t *data =
        wiced_bt_ble_check_advertising_data(adv, BTM_BLE_ADVERT_TYPE_MANUFACTURER, &len);
    if ((data == NULL) || (len < (sizeof(magic) + 1u)) || (memcmp(data, magic, sizeof(magic)) != 0))
    {
        return;
    }
    ble.n_adv++;

    link_event_t ev = {.type = LINK_EV_PEER};
    (void)memcpy(ev.peer.addr, result->remote_bd_addr, sizeof(ev.peer.addr));
    ev.peer.rssi = result->rssi;
    ev.peer.version = data[sizeof(magic)];
    const uint8_t *name =
        wiced_bt_ble_check_advertising_data(adv, BTM_BLE_ADVERT_TYPE_NAME_COMPLETE, &len);
    if ((name != NULL) && (len > 0u))
    {
        size_t n = len;
        if (n >= PROTO_NAME_LEN)
        {
            n = PROTO_NAME_LEN - 1u;
        }
        for (size_t i = 0u; i < n; i++)
        {
            ev.peer.name[i] = ((name[i] >= 0x20u) && (name[i] < 0x7Fu)) ? (char)name[i] : '?';
        }
    }
    else
    {
        (void)snprintf(ev.peer.name, sizeof(ev.peer.name), "PONG-%02X%02X", ev.peer.addr[4],
                       ev.peer.addr[5]);
    }
    remember_type(result->remote_bd_addr, result->ble_addr_type);
    if (uxQueueSpacesAvailable(ble.events) > PEER_EVENT_ROOM)
    {
        queue_event(&ev);
    }
}

/**
 * @brief Turn advertising and scanning on or off.
 */
static void radio(bool on)
{
    if (on == ble.radio_on)
    {
        return;
    }
    if (on)
    {
        const wiced_result_t adv =
            wiced_bt_start_advertisements(BTM_BLE_ADVERT_UNDIRECTED_HIGH, BLE_ADDR_PUBLIC, NULL);
        const wiced_result_t scan =
            wiced_bt_ble_scan(BTM_BLE_SCAN_TYPE_HIGH_DUTY, WICED_FALSE, on_scan_result);
        const bool ok =
            (adv == WICED_BT_SUCCESS) && ((scan == WICED_BT_PENDING) || (scan == WICED_BT_SUCCESS));
        if (!ok)
        {
            ble.last_error = (uint16_t)((adv != WICED_BT_SUCCESS) ? adv : scan);
            return; /* retried next frame */
        }
    }
    else
    {
        (void)wiced_bt_ble_scan(BTM_BLE_SCAN_TYPE_NONE, WICED_FALSE, NULL);
        (void)wiced_bt_start_advertisements(BTM_BLE_ADVERT_OFF, BLE_ADDR_PUBLIC, NULL);
    }
    ble.radio_on = on;
}

/* ---- Connection ------------------------------------------------------------------------- */

/**
 * @brief Close the physical link, once.
 */
static void end_link(void)
{
    uint16_t conn = NO_CONN;
    taskENTER_CRITICAL();
    if ((ble.conn_id != NO_CONN) && !ble.hanging_up)
    {
        ble.hanging_up = true;
        conn = ble.conn_id;
    }
    taskEXIT_CRITICAL();
    if (conn != NO_CONN)
    {
        (void)wiced_bt_gatt_disconnect(conn);
    }
}

/**
 * @brief Both directions work now: tell the game.
 */
static void link_usable(void)
{
    link_event_t ev = {.type = LINK_EV_CONNECTED, .initiator = ble.central};
    bool report = false;
    taskENTER_CRITICAL();
    if (!ble.open && !ble.hanging_up && (ble.conn_id != NO_CONN))
    {
        ble.open = true;
        ble.dialing = false;
        report = true;
    }
    taskEXIT_CRITICAL();
    if (report)
    {
        (void)memcpy(ev.peer.addr, ble.remote, sizeof(ev.peer.addr));
        queue_event(&ev);
    }
}

/**
 * @brief The physical link stands. The dialing side looks for the service.
 */
static void on_link_up(const wiced_bt_gatt_connection_status_t *s)
{
    const bool central = (s->link_role == HCI_ROLE_CENTRAL);
    bool wanted;
    taskENTER_CRITICAL();
    ble.conn_id = s->conn_id;
    ble.central = central;
    ble.open = false;
    ble.hanging_up = false;
    ble.congested = false;
    ble.link_since = now_ms();
    ble.cccd[0] = 0u;
    (void)memcpy(ble.remote, s->bd_addr, sizeof(ble.remote));
    /* A link that comes up just after the timeout is still the one the player asked for. */
    wanted = !central || ble.dialing || ble.late_ok;
    ble.late_ok = false;
    taskEXIT_CRITICAL();

    if (!wanted)
    {
        end_link(); /* connected in the same moment the player gave up */
    }
    else if (central)
    {
        wiced_bt_gatt_discovery_param_t param = {.s_handle = 1u, .e_handle = 0xFFFFu};
        const uint8_t uuid[] = {UUID_SERVICE};
        param.uuid.len = LEN_UUID_128;
        (void)memcpy(param.uuid.uu.uuid128, uuid, sizeof(uuid));
        ble.service_end = 0u;
        ble.value_handle = 0u;
        ble.cccd_handle = 0u;
        if (wiced_bt_gatt_client_send_discover(s->conn_id, GATT_DISCOVER_SERVICES_BY_UUID,
                                               &param) != WICED_BT_GATT_SUCCESS)
        {
            end_link();
        }
    }
    else
    {
        /* Ask for the same fast interval when the other side did not choose it. */
        wiced_bt_ble_pref_conn_params_t p = {.conn_interval_min = 8u,
                                             .conn_interval_max = 12u,
                                             .conn_latency = 0u,
                                             .conn_supervision_timeout = 300u};
        (void)wiced_bt_l2cap_update_ble_conn_params(ble.remote, &p);
    }
}

/**
 * @brief The physical link is gone.
 */
static void on_link_down(const wiced_bt_gatt_connection_status_t *s)
{
    link_event_t ev = {.type = LINK_EV_DISCONNECTED};
    bool was_open;
    bool was_dialing;
    taskENTER_CRITICAL();
    was_open = ble.open;
    was_dialing = ble.dialing;
    ble.open = false;
    ble.dialing = false;
    ble.conn_id = NO_CONN;
    ble.hanging_up = false;
    ble.last_reason = (uint16_t)s->reason;
    for (size_t i = 0u; i < TX_BUFFERS; i++)
    {
        ble.tx[i].used = false;
    }
    taskEXIT_CRITICAL();
    if (was_open)
    {
        queue_event(&ev);
    }
    else if (was_dialing)
    {
        ev.type = LINK_EV_CONNECT_FAILED;
        queue_event(&ev);
    }
    else
    {
        /* We hung up ourselves; the game does not expect an event. */
    }
}

/* ---- GATT client (we dialed) ------------------------------------------------------------ */

/**
 * @brief The other side's service, characteristic or descriptor.
 */
static void on_discovery_result(wiced_bt_gatt_discovery_result_t *r)
{
    const uint8_t packet_uuid[] = {UUID_PACKET};
    if (r->discovery_type == GATT_DISCOVER_SERVICES_BY_UUID)
    {
        ble.value_handle = r->discovery_data.group_value.s_handle; /* start of the next search */
        ble.service_end = r->discovery_data.group_value.e_handle;
    }
    else if (r->discovery_type == GATT_DISCOVER_CHARACTERISTICS)
    {
        const wiced_bt_gatt_char_declaration_t *c = &r->discovery_data.characteristic_declaration;
        if ((c->char_uuid.len == (uint16_t)LEN_UUID_128) &&
            (memcmp(c->char_uuid.uu.uuid128, packet_uuid, sizeof(packet_uuid)) == 0))
        {
            ble.value_handle = c->val_handle;
        }
    }
    else if (r->discovery_type == GATT_DISCOVER_CHARACTERISTIC_DESCRIPTORS)
    {
        const wiced_bt_gatt_char_descr_info_t *d = &r->discovery_data.char_descr_info;
        if ((d->type.len == (uint16_t)LEN_UUID_16) &&
            (d->type.uu.uuid16 == (uint16_t)UUID_DESCRIPTOR_CLIENT_CHARACTERISTIC_CONFIGURATION))
        {
            ble.cccd_handle = d->handle;
        }
    }
    else
    {
        /* Not requested. */
    }
}

/**
 * @brief Start the next step: service, characteristic, descriptor, enable notifications.
 */
static void on_discovery_complete(const wiced_bt_gatt_discovery_complete_t *c)
{
    static uint8_t enable_notifications[2] = {1u, 0u};
    wiced_bt_gatt_status_t status = WICED_BT_GATT_ERROR;
    wiced_bt_gatt_discovery_param_t param = {.e_handle = ble.service_end};
    if ((c->discovery_type == GATT_DISCOVER_SERVICES_BY_UUID) && (ble.service_end != 0u))
    {
        param.s_handle = ble.value_handle;
        status =
            wiced_bt_gatt_client_send_discover(c->conn_id, GATT_DISCOVER_CHARACTERISTICS, &param);
    }
    else if ((c->discovery_type == GATT_DISCOVER_CHARACTERISTICS) &&
             (ble.value_handle < ble.service_end))
    {
        param.s_handle = (uint16_t)(ble.value_handle + 1u);
        status = wiced_bt_gatt_client_send_discover(
            c->conn_id, GATT_DISCOVER_CHARACTERISTIC_DESCRIPTORS, &param);
    }
    else if ((c->discovery_type == GATT_DISCOVER_CHARACTERISTIC_DESCRIPTORS) &&
             (ble.cccd_handle != 0u))
    {
        wiced_bt_gatt_write_hdr_t hdr = {
            .handle = ble.cccd_handle, .len = 2u, .auth_req = GATT_AUTH_REQ_NONE};
        status = wiced_bt_gatt_client_send_write(c->conn_id, GATT_REQ_WRITE, &hdr,
                                                 enable_notifications, NULL);
    }
    else
    {
        /* Not our service after all. */
    }
    if (status != WICED_BT_GATT_SUCCESS)
    {
        ble.last_error = (uint16_t)(0x100u + status);
        end_link();
    }
}

/**
 * @brief A packet from either direction.
 */
static void receive(const uint8_t *data, size_t len)
{
    if ((len > 0u) && (len <= PROTO_MAX_LEN))
    {
        link_event_t ev = {.type = LINK_EV_PACKET, .len = (uint8_t)len};
        (void)memcpy(ev.data, data, len);
        ble.n_rx++;
        queue_event(&ev);
    }
}

/**
 * @brief A notification arrived or our write was confirmed.
 */
static void on_operation_complete(const wiced_bt_gatt_operation_complete_t *op)
{
    if (op->op == GATTC_OPTYPE_NOTIFICATION)
    {
        if (op->response_data.att_value.handle == ble.value_handle)
        {
            receive(op->response_data.att_value.p_data, op->response_data.att_value.len);
        }
    }
    else if (op->op == GATTC_OPTYPE_WRITE_WITH_RSP)
    {
        if (op->status == WICED_BT_GATT_SUCCESS)
        {
            link_usable();
        }
        else
        {
            ble.last_error = (uint16_t)(0x200u + op->status);
            end_link();
        }
    }
    else
    {
        /* Writes without response complete silently. */
    }
}

/* ---- GATT server (they dialed) ---------------------------------------------------------- */

/**
 * @brief Value of a readable attribute, or NULL.
 */
static uint8_t *readable(uint16_t handle, uint16_t *len)
{
    if (handle == HDL_NAME_VAL)
    {
        *len = (uint16_t)strlen(ble.self.name);
        return (uint8_t *)ble.self.name;
    }
    if (handle == HDL_PACKET_CCCD)
    {
        *len = sizeof(ble.cccd);
        return ble.cccd;
    }
    return NULL;
}

/**
 * @brief The other side wrote an attribute.
 */
static wiced_bt_gatt_status_t on_write(const wiced_bt_gatt_write_req_t *w)
{
    if (w->handle == HDL_PACKET_VAL)
    {
        receive(w->p_val, w->val_len);
        return WICED_BT_GATT_SUCCESS;
    }
    if (w->handle == HDL_PACKET_CCCD)
    {
        if (w->val_len != sizeof(ble.cccd))
        {
            return WICED_BT_GATT_INVALID_ATTR_LEN;
        }
        (void)memcpy(ble.cccd, w->p_val, sizeof(ble.cccd));
        return WICED_BT_GATT_SUCCESS;
    }
    return WICED_BT_GATT_INVALID_HANDLE;
}

/**
 * @brief Answer a search for attributes by type.
 */
static wiced_bt_gatt_status_t read_by_type(const wiced_bt_gatt_attribute_request_t *req,
                                           uint16_t *error_handle)
{
    const wiced_bt_gatt_read_by_type_t *r = &req->data.read_by_type;
    uint16_t len = 0u;
    *error_handle = r->s_handle;
    wiced_bt_uuid_t uuid = r->uuid;
    const uint16_t handle = wiced_bt_gatt_find_handle_by_type(r->s_handle, r->e_handle, &uuid);
    const uint8_t *value = (handle != 0u) ? readable(handle, &len) : NULL;
    if (value == NULL)
    {
        return WICED_BT_GATT_ATTRIBUTE_NOT_FOUND;
    }
    uint8_t *rsp = pvPortMalloc(req->len_requested);
    if (rsp == NULL)
    {
        return WICED_BT_GATT_INSUF_RESOURCE;
    }
    uint8_t pair_len = 0u;
    const int used = wiced_bt_gatt_put_read_by_type_rsp_in_stream(rsp, req->len_requested,
                                                                  &pair_len, handle, len, value);
    /* The buffer comes back in GATT_APP_BUFFER_TRANSMITTED_EVT with this context. */
    const wiced_bt_gatt_status_t status = wiced_bt_gatt_server_send_read_by_type_rsp(
        req->conn_id, req->opcode, pair_len, (uint16_t)used, rsp, &heap_buffer);
    if (status != WICED_BT_GATT_SUCCESS)
    {
        vPortFree(rsp);
    }
    return status;
}

/**
 * @brief A GATT request to our server.
 */
static wiced_bt_gatt_status_t on_request(wiced_bt_gatt_attribute_request_t *req)
{
    wiced_bt_gatt_status_t status = WICED_BT_GATT_SUCCESS;
    uint16_t handle = 0u;
    switch (req->opcode)
    {
    case GATT_REQ_READ:
    case GATT_REQ_READ_BLOB:
    {
        uint16_t len = 0u;
        const uint16_t offset = req->data.read_req.offset;
        handle = req->data.read_req.handle;
        uint8_t *value = readable(handle, &len);
        if (value == NULL)
        {
            status = WICED_BT_GATT_INVALID_HANDLE;
        }
        else if (offset > len)
        {
            status = WICED_BT_GATT_INVALID_OFFSET;
        }
        else
        {
            const uint16_t rest = (uint16_t)(len - offset);
            return wiced_bt_gatt_server_send_read_handle_rsp(
                req->conn_id, req->opcode, (rest < req->len_requested) ? rest : req->len_requested,
                &value[offset], NULL);
        }
        break;
    }
    case GATT_REQ_READ_BY_TYPE:
        status = read_by_type(req, &handle);
        break;
    case GATT_REQ_WRITE:
    case GATT_CMD_WRITE:
    {
        handle = req->data.write_req.handle;
        status = on_write(&req->data.write_req);
        if (req->opcode == GATT_CMD_WRITE)
        {
            return status; /* commands get no reply, not even an error */
        }
        if (status == WICED_BT_GATT_SUCCESS)
        {
            status = wiced_bt_gatt_server_send_write_rsp(req->conn_id, req->opcode, handle);
            if ((handle == HDL_PACKET_CCCD) && ((ble.cccd[0] & 1u) != 0u))
            {
                link_usable();
            }
            return status;
        }
        break;
    }
    case GATT_REQ_MTU:
        return wiced_bt_gatt_server_send_mtu_rsp(req->conn_id, req->data.remote_mtu, RX_PDU);
    case GATT_HANDLE_VALUE_NOTIF:
    case GATT_HANDLE_VALUE_CONF:
        return WICED_BT_GATT_SUCCESS;
    default:
        status = WICED_BT_GATT_REQ_NOT_SUPPORTED;
        break;
    }
    if (status != WICED_BT_GATT_SUCCESS)
    {
        (void)wiced_bt_gatt_server_send_error_rsp(req->conn_id, req->opcode, handle, status);
    }
    return status;
}

/* ---- Stack callbacks -------------------------------------------------------------------- */

/**
 * @brief The stack no longer needs a buffer.
 */
static void on_buffer_sent(const wiced_bt_gatt_buffer_transmitted_t *b)
{
    if (b->p_app_ctxt == &heap_buffer)
    {
        vPortFree(b->p_app_data);
        return;
    }
    for (size_t i = 0u; i < TX_BUFFERS; i++)
    {
        if (b->p_app_data == ble.tx[i].data)
        {
            ble.tx[i].used = false;
        }
    }
}

/**
 * @brief All GATT events.
 */
static wiced_bt_gatt_status_t on_gatt(wiced_bt_gatt_evt_t event, wiced_bt_gatt_event_data_t *data)
{
    wiced_bt_gatt_status_t status = WICED_BT_GATT_SUCCESS;
    switch (event)
    {
    case GATT_CONNECTION_STATUS_EVT:
        if (data->connection_status.connected)
        {
            on_link_up(&data->connection_status);
        }
        else
        {
            on_link_down(&data->connection_status);
        }
        break;
    case GATT_DISCOVERY_RESULT_EVT:
        on_discovery_result(&data->discovery_result);
        break;
    case GATT_DISCOVERY_CPLT_EVT:
        on_discovery_complete(&data->discovery_complete);
        break;
    case GATT_OPERATION_CPLT_EVT:
        on_operation_complete(&data->operation_complete);
        break;
    case GATT_ATTRIBUTE_REQUEST_EVT:
        status = on_request(&data->attribute_request);
        break;
    case GATT_CONGESTION_EVT:
        ble.congested = data->congestion.congested;
        break;
    case GATT_GET_RESPONSE_BUFFER_EVT:
    {
        uint8_t *buffer = pvPortMalloc(data->buffer_request.len_requested);
        data->buffer_request.buffer.p_app_rsp_buffer = buffer;
        data->buffer_request.buffer.p_app_ctxt = &heap_buffer;
        status = (buffer != NULL) ? WICED_BT_GATT_SUCCESS : WICED_BT_GATT_INSUF_RESOURCE;
        break;
    }
    case GATT_APP_BUFFER_TRANSMITTED_EVT:
        on_buffer_sent(&data->buffer_xmitted);
        break;
    default:
        break;
    }
    return status;
}

/**
 * @brief The stack runs: set address, advertisement and GATT database.
 */
static void on_enabled(void)
{
    static const uint8_t gatt_db[] = {
        PRIMARY_SERVICE_UUID16(HDL_GAP, UUID_SERVICE_GAP),
        CHARACTERISTIC_UUID16(HDL_NAME, HDL_NAME_VAL, UUID_CHARACTERISTIC_DEVICE_NAME,
                              GATTDB_CHAR_PROP_READ, GATTDB_PERM_READABLE),
        PRIMARY_SERVICE_UUID16(HDL_GATT, UUID_SERVICE_GATT),
        PRIMARY_SERVICE_UUID128(HDL_PONG, UUID_SERVICE),
        CHARACTERISTIC_UUID128_WRITABLE(
            HDL_PACKET, HDL_PACKET_VAL, UUID_PACKET,
            GATTDB_CHAR_PROP_WRITE_NO_RESPONSE | GATTDB_CHAR_PROP_WRITE | GATTDB_CHAR_PROP_NOTIFY,
            GATTDB_PERM_WRITE_CMD | GATTDB_PERM_WRITE_REQ | GATTDB_PERM_VARIABLE_LENGTH),
        CHAR_DESCRIPTOR_UUID16_WRITABLE(
            HDL_PACKET_CCCD, UUID_DESCRIPTOR_CLIENT_CHARACTERISTIC_CONFIGURATION,
            GATTDB_PERM_READABLE | GATTDB_PERM_WRITE_REQ | GATTDB_PERM_WRITE_CMD),
    };
    static uint8_t flags = BTM_BLE_GENERAL_DISCOVERABLE_FLAG | BTM_BLE_BREDR_NOT_SUPPORTED;
    static uint8_t manufacturer[] = {0xFFu, 0xFFu, 'u', 'P', 'N', 'G', PROTO_VERSION};
    static wiced_bt_ble_advert_elem_t adv[3];

    /* The controller's factory address is the same on every kit, so each board makes its own
     * from the PSoC's unique ID (Cypress OUI). */
    (void)wiced_bt_set_local_bdaddr(ble.self.addr, BLE_ADDR_PUBLIC);
    (void)wiced_bt_set_pairable_mode(WICED_FALSE, WICED_FALSE);

    adv[0] = (wiced_bt_ble_advert_elem_t){
        .p_data = &flags, .len = 1u, .advert_type = BTM_BLE_ADVERT_TYPE_FLAG};
    adv[1] = (wiced_bt_ble_advert_elem_t){.p_data = manufacturer,
                                          .len = sizeof(manufacturer),
                                          .advert_type = BTM_BLE_ADVERT_TYPE_MANUFACTURER};
    adv[2] = (wiced_bt_ble_advert_elem_t){.p_data = (uint8_t *)ble.self.name,
                                          .len = (uint16_t)strlen(ble.self.name),
                                          .advert_type = BTM_BLE_ADVERT_TYPE_NAME_COMPLETE};
    const bool ok =
        (wiced_bt_gatt_register(on_gatt) == WICED_BT_GATT_SUCCESS) &&
        (wiced_bt_gatt_db_init(gatt_db, sizeof(gatt_db), NULL) == WICED_BT_GATT_SUCCESS) &&
        (wiced_bt_ble_set_raw_advertisement_data(3u, adv) == WICED_BT_SUCCESS);
    ble.status = ok ? LINK_READY : LINK_FAILED;
}

/**
 * @brief Stack events.
 */
static wiced_result_t on_management(wiced_bt_management_evt_t event,
                                    wiced_bt_management_evt_data_t *data)
{
    if (event == BTM_ENABLED_EVT)
    {
        if (data->enabled.status == WICED_BT_SUCCESS)
        {
            on_enabled();
        }
        else
        {
            ble.status = LINK_FAILED;
        }
    }
    else if (event == BTM_BLE_ADVERT_STATE_CHANGED_EVT)
    {
        ble.adv_state = (uint8_t)data->ble_advert_state_changed;
    }
    else if (event == BTM_BLE_SCAN_STATE_CHANGED_EVT)
    {
        ble.scan_state = (uint8_t)data->ble_scan_state_changed;
    }
    else
    {
        /* Pairing is not used. */
    }
    return WICED_BT_SUCCESS;
}

/* ---- Link contract (game task) ---------------------------------------------------------- */

/**
 * @brief link_ops_t.status
 */
static link_status_t ble_status(void *ctx)
{
    (void)ctx;
    if ((ble.status == LINK_STARTING) && reached(START_TIMEOUT_MS))
    {
        ble.status = LINK_FAILED;
    }
    return ble.status;
}

/**
 * @brief link_ops_t.self
 */
static void ble_self(void *ctx, link_peer_t *out)
{
    (void)ctx;
    *out = ble.self;
}

/**
 * @brief link_ops_t.discover
 */
static void ble_discover(void *ctx, bool on)
{
    (void)ctx;
    ble.want_discover = on; /* carried out by ble_poll() */
}

/**
 * @brief link_ops_t.connect
 */
static void ble_connect(void *ctx, const uint8_t addr[6], uint32_t timeout_ms)
{
    (void)ctx;
    wiced_bt_device_address_t target;
    (void)memcpy(target, addr, sizeof(target));
    ble.dial_type = BLE_ADDR_PUBLIC;
    for (size_t i = 0u; i < APP_MAX_PEERS; i++)
    {
        if (memcmp(ble.seen[i].addr, addr, 6u) == 0)
        {
            ble.dial_type = ble.seen[i].type;
        }
    }
    radio(false);
    ble.dial_deadline = now_ms() + timeout_ms;

    bool busy;
    taskENTER_CRITICAL();
    busy = (ble.conn_id != NO_CONN);
    if (!busy)
    {
        ble.dialing = true;
        ble.late_ok = false;
        (void)memcpy(ble.remote, target, sizeof(ble.remote));
    }
    taskEXIT_CRITICAL();
    if (busy ||
        !wiced_bt_gatt_le_connect(target, ble.dial_type, BLE_CONN_MODE_HIGH_DUTY, WICED_TRUE))
    {
        ble.dialing = false;
        const link_event_t ev = {.type = LINK_EV_CONNECT_FAILED};
        queue_event(&ev);
    }
}

/**
 * @brief Stop dialing.
 */
static void cancel_dial(void)
{
    wiced_bt_device_address_t target;
    bool pending;
    taskENTER_CRITICAL();
    pending = ble.dialing && (ble.conn_id == NO_CONN);
    ble.dialing = false;
    (void)memcpy(target, ble.remote, sizeof(target));
    taskEXIT_CRITICAL();
    if (pending)
    {
        (void)wiced_bt_gatt_cancel_connect(target, WICED_TRUE);
    }
}

/**
 * @brief link_ops_t.disconnect
 */
static void ble_disconnect(void *ctx)
{
    (void)ctx;
    ble.late_ok = false;
    cancel_dial();
    taskENTER_CRITICAL();
    ble.open = false; /* silences the coming DISCONNECTED */
    taskEXIT_CRITICAL();
    end_link();
}

/**
 * @brief link_ops_t.send
 */
static bool ble_send(void *ctx, const uint8_t *data, size_t len)
{
    (void)ctx;
    if (!ble.open || ble.congested || (len > PROTO_MAX_LEN))
    {
        ble.n_tx_refused++;
        return false;
    }
    for (size_t i = 0u; i < TX_BUFFERS; i++)
    {
        if (!ble.tx[i].used)
        {
            /* The stack reads the buffer until it reports GATT_APP_BUFFER_TRANSMITTED_EVT. */
            wiced_bt_gatt_status_t status;
            ble.tx[i].used = true;
            (void)memcpy(ble.tx[i].data, data, len);
            if (ble.central)
            {
                wiced_bt_gatt_write_hdr_t hdr = {.handle = ble.value_handle,
                                                 .len = (uint16_t)len,
                                                 .auth_req = GATT_AUTH_REQ_NONE};
                status = wiced_bt_gatt_client_send_write(ble.conn_id, GATT_CMD_WRITE, &hdr,
                                                         ble.tx[i].data, NULL);
            }
            else
            {
                status = wiced_bt_gatt_server_send_notification(
                    ble.conn_id, HDL_PACKET_VAL, (uint16_t)len, ble.tx[i].data, NULL);
            }
            /* "Congested" means this one was accepted, but wait before the next. */
            const bool ok =
                (status == WICED_BT_GATT_SUCCESS) || (status == WICED_BT_GATT_CONGESTED);
            if (ok)
            {
                ble.n_tx++;
            }
            else
            {
                ble.tx[i].used = false;
                ble.n_tx_refused++;
                ble.last_error = (uint16_t)(0x300u + status);
            }
            return ok;
        }
    }
    ble.n_tx_refused++;
    return false; /* all in flight: the caller's next packet supersedes this one */
}

/**
 * @brief link_ops_t.poll
 */
static bool ble_poll(void *ctx, link_event_t *ev)
{
    (void)ctx;
    if (ble.status == LINK_READY)
    {
        if (ble.dialing && (ble.conn_id == NO_CONN) && reached(ble.dial_deadline))
        {
            const link_event_t failed = {.type = LINK_EV_CONNECT_FAILED};
            ble.late_ok = true;
            cancel_dial();
            queue_event(&failed);
        }
        if ((ble.conn_id != NO_CONN) && !ble.open && !ble.hanging_up &&
            reached(ble.link_since + SETUP_TIMEOUT_MS))
        {
            end_link(); /* somebody who does not speak our protocol */
        }
        radio(ble.want_discover && !ble.dialing && (ble.conn_id == NO_CONN));
    }
    if (xQueueReceive(ble.events, ev, 0) != pdTRUE)
    {
        return false;
    }
    if (ev->type == LINK_EV_CONNECTED)
    {
        ble.want_discover = false; /* contract: a connection ends discovery */
    }
    return true;
}

/**
 * @brief What the stack is started with.
 */
static const wiced_bt_cfg_settings_t *stack_settings(void)
{
    /* Intervals: 0.625 ms slots for the radio, 1.25 ms units for the connection. Scanning takes
     * half of the air time so that advertising keeps going. */
    static const wiced_bt_cfg_ble_scan_settings_t scan_cfg = {
        .scan_mode = BTM_BLE_SCAN_MODE_PASSIVE,
        .high_duty_scan_interval = 96u,
        .high_duty_scan_window = 48u,
        .low_duty_scan_interval = 96u,
        .low_duty_scan_window = 48u,
        .high_duty_conn_scan_interval = 96u,
        .high_duty_conn_scan_window = 96u,
        .high_duty_conn_duration = 30u,
        .low_duty_conn_scan_interval = 96u,
        .low_duty_conn_scan_window = 48u,
        .conn_min_interval = 8u,
        .conn_max_interval = 12u,
        .conn_latency = 0u,
        .conn_supervision_timeout = 300u,
    };
    static const wiced_bt_cfg_ble_advert_settings_t advert_cfg = {
        .channel_map = BTM_BLE_ADVERT_CHNL_37 | BTM_BLE_ADVERT_CHNL_38 | BTM_BLE_ADVERT_CHNL_39,
        .high_duty_min_interval = 160u,
        .high_duty_max_interval = 200u,
        .low_duty_min_interval = 160u,
        .low_duty_max_interval = 200u,
    };
    static const wiced_bt_cfg_ble_t ble_cfg = {
        .ble_max_simultaneous_links = 1u,
        .ble_max_rx_pdu_size = RX_PDU,
        .p_ble_scan_cfg = &scan_cfg,
        .p_ble_advert_cfg = &advert_cfg,
    };
    static const wiced_bt_cfg_gatt_t gatt_cfg = {.max_db_service_modules = 0u};
    static uint8_t device_name[] = "PONG";
    static const wiced_bt_cfg_settings_t bt_cfg = {
        .device_name = device_name,
        .security_required = BTM_SEC_BEST_EFFORT,
        .p_ble_cfg = &ble_cfg,
        .p_gatt_cfg = &gatt_cfg,
    };
    return &bt_cfg;
}

link_t ble_link_init(void)
{
    static const link_ops_t ops = {
        .label = "BLUETOOTH",
        .status = ble_status,
        .self = ble_self,
        .discover = ble_discover,
        .connect = ble_connect,
        .disconnect = ble_disconnect,
        .send = ble_send,
        .poll = ble_poll,
    };

    const uint32_t id = board_id();
    const uint8_t addr[6] = {0x00u,      0xA0u, 0x50u, (uint8_t)(id >> 16), (uint8_t)(id >> 8),
                             (uint8_t)id};
    (void)memcpy(ble.self.addr, addr, sizeof(addr));
    ble.self.version = PROTO_VERSION;
    (void)snprintf(ble.self.name, sizeof(ble.self.name), "PONG-%02X%02X", addr[4], addr[5]);

    ble.status = LINK_STARTING;
    ble.events = xQueueCreate(EVENT_QUEUE_LEN, sizeof(link_event_t));
    cybt_platform_config_init(&cybsp_bt_platform_cfg);
    if ((ble.events == NULL) ||
        (wiced_bt_stack_init(on_management, stack_settings()) != WICED_BT_SUCCESS))
    {
        ble.status = LINK_FAILED;
    }
    return (link_t){.ops = &ops, .ctx = NULL};
}

void ble_link_print_status(void)
{
    static const char *const names[] = {"STARTING", "READY", "FAILED"};
    (void)printf(
        "BLE %s name=%s radio=%d advertising=%u scanning=%u dialing=%d conn=%u open=%d adv=%lu "
        "rx=%lu tx=%lu refused=%lu "
        "lost=%lu reason=%u error=0x%x\r\n",
        names[ble.status], ble.self.name, ble.radio_on, ble.adv_state, ble.scan_state, ble.dialing,
        ble.conn_id, ble.open, (unsigned long)ble.n_adv, (unsigned long)ble.n_rx,
        (unsigned long)ble.n_tx, (unsigned long)ble.n_tx_refused, (unsigned long)ble.n_events_lost,
        ble.last_reason, ble.last_error);
}
