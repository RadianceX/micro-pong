/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Simulated radio channel.
 */
#include "fake_link.h"

#include <stdio.h>
#include <string.h>

#include "timing.h"

#define ADV_PERIOD_MS   (100u)            /**< Between advertisements. */
#define DIAL_TIME_MS    (150u)            /**< Until a connection is made. */
#define PEER_EVENT_ROOM (AIR_EVENTS / 2u) /**< Advertisements never crowd out packets. */

/**
 * @brief Random number below a limit; 0 if the limit is 0.
 */
static uint32_t air_random(air_t *air, uint32_t below)
{
    return (below == 0u) ? 0u : (rng_next(&air->rng) % below);
}

/**
 * @brief Queue an event for a device.
 */
static void push(air_node_t *node, const link_event_t *ev)
{
    if (node->count == AIR_EVENTS)
    {
        node->head = (uint8_t)((node->head + 1u) % AIR_EVENTS); /* drop the oldest */
        node->count--;
    }
    node->events[(node->head + node->count) % AIR_EVENTS] = *ev;
    node->count++;
}

/**
 * @brief End a connection. The other side always learns of it, this one if wanted.
 */
static void hang_up(air_t *air, int8_t index, bool tell_self)
{
    air_node_t *node = &air->nodes[index];
    if (node->peer >= 0)
    {
        const link_event_t ev = {.type = LINK_EV_DISCONNECTED};
        air_node_t *other = &air->nodes[node->peer];
        node->peer = -1;
        other->peer = -1;
        push(other, &ev);
        if (tell_self)
        {
            push(node, &ev);
        }
        for (int i = 0; i < AIR_PACKETS; i++)
        {
            if ((air->packets[i].from == index) || (air->packets[i].to == index))
            {
                air->packets[i].used = false;
            }
        }
    }
}

/* ---- Link contract ---------------------------------------------------------------------- */

/**
 * @brief link_ops_t.status
 */
static link_status_t fake_status(void *ctx)
{
    (void)ctx;
    return LINK_READY;
}

/**
 * @brief link_ops_t.self
 */
static void fake_self(void *ctx, link_peer_t *out)
{
    *out = ((air_node_t *)ctx)->self;
}

/**
 * @brief link_ops_t.discover
 */
static void fake_discover(void *ctx, bool on)
{
    ((air_node_t *)ctx)->discovering = on;
}

/**
 * @brief link_ops_t.connect
 */
static void fake_connect(void *ctx, const uint8_t addr[6], uint32_t timeout_ms)
{
    air_node_t *node = ctx;
    air_t *air = node->air;
    node->dialing = -1;
    for (uint8_t i = 0u; i < air->node_count; i++)
    {
        if (memcmp(air->nodes[i].self.addr, addr, sizeof(air->nodes[i].self.addr)) == 0)
        {
            node->dialing = (int8_t)i;
        }
    }
    node->dial_ready = air->now + DIAL_TIME_MS;
    node->dial_deadline = air->now + timeout_ms;
    if ((node->dialing < 0) || (node->dialing == node->index) || (node->peer >= 0))
    {
        const link_event_t ev = {.type = LINK_EV_CONNECT_FAILED};
        node->dialing = -1;
        push(node, &ev);
    }
}

/**
 * @brief link_ops_t.disconnect
 */
static void fake_disconnect(void *ctx)
{
    air_node_t *node = ctx;
    node->dialing = -1;
    hang_up(node->air, node->index, false);
}

/**
 * @brief link_ops_t.send
 */
static bool fake_send(void *ctx, const uint8_t *data, size_t len)
{
    air_node_t *node = ctx;
    air_t *air = node->air;
    if ((node->peer < 0) || (len > PROTO_MAX_LEN))
    {
        return false;
    }
    air->sent++;
    if (air->blackout || (air_random(air, 100u) < air->loss_percent))
    {
        air->lost++;
        return true; /* the sender cannot tell */
    }
    for (int i = 0; i < AIR_PACKETS; i++)
    {
        air_packet_t *pkt = &air->packets[i];
        if (!pkt->used)
        {
            pkt->used = true;
            pkt->from = node->index;
            pkt->to = node->peer;
            pkt->due = air->now + air->latency_ms + air_random(air, air->jitter_ms + 1u);
            pkt->len = (uint8_t)len;
            (void)memcpy(pkt->data, data, len);
            return true;
        }
    }
    return false; /* congested */
}

/**
 * @brief link_ops_t.poll
 */
static bool fake_poll(void *ctx, link_event_t *ev)
{
    air_node_t *node = ctx;
    if (node->count == 0u)
    {
        return false;
    }
    *ev = node->events[node->head];
    node->head = (uint8_t)((node->head + 1u) % AIR_EVENTS);
    node->count--;
    return true;
}

/* ---- The channel ------------------------------------------------------------------------ */

void air_init(air_t *air, uint32_t seed, uint32_t now)
{
    (void)memset(air, 0, sizeof(*air));
    air->rng = (seed != 0u) ? seed : 1u;
    air->now = now;
    air->latency_ms = 15u;
    air->jitter_ms = 10u;
}

link_t air_add(air_t *air, uint8_t id, const char *name, int8_t signal)
{
    static const link_ops_t ops = {
        .label = "SIMULATED",
        .status = fake_status,
        .self = fake_self,
        .discover = fake_discover,
        .connect = fake_connect,
        .disconnect = fake_disconnect,
        .send = fake_send,
        .poll = fake_poll,
    };
    const uint8_t index = air->node_count;
    air_node_t *node = &air->nodes[index];
    air->node_count++;
    (void)memset(node, 0, sizeof(*node));
    node->air = air;
    node->index = (int8_t)index;
    node->self.addr[0] = 0xFAu;
    node->self.addr[5] = id;
    node->self.version = PROTO_VERSION;
    (void)snprintf(node->self.name, sizeof(node->self.name), "%s", name);
    node->signal = signal;
    node->dialing = -1;
    node->peer = -1;
    node->next_adv = air->now;
    return (link_t){.ops = &ops, .ctx = node};
}

/**
 * @brief Let everybody who listens hear this device.
 */
static void advertise(air_t *air, uint8_t from)
{
    air_node_t *node = &air->nodes[from];
    if (!node->discovering || (node->dialing >= 0) || !time_reached(air->now, node->next_adv))
    {
        return;
    }
    node->next_adv = air->now + ADV_PERIOD_MS + air_random(air, 10u);
    for (uint8_t i = 0u; i < air->node_count; i++)
    {
        air_node_t *to = &air->nodes[i];
        if ((i != from) && to->discovering && (to->dialing < 0) && (to->count < PEER_EVENT_ROOM))
        {
            link_event_t ev = {.type = LINK_EV_PEER, .peer = node->self};
            ev.peer.rssi = (int8_t)(node->signal - 5 + (int)air_random(air, 11u));
            push(to, &ev);
        }
    }
}

/**
 * @brief Make a requested connection, or let it fail.
 */
static void dial(air_t *air, uint8_t from)
{
    air_node_t *node = &air->nodes[from];
    if (node->dialing < 0)
    {
        return;
    }
    air_node_t *to = &air->nodes[node->dialing];
    const bool answers = to->discovering && (to->dialing < 0) && (to->peer < 0) &&
                         !to->unreachable && !air->blackout;
    if (answers && time_reached(air->now, node->dial_ready))
    {
        link_event_t ev = {.type = LINK_EV_CONNECTED, .initiator = true, .peer = to->self};
        node->peer = node->dialing;
        to->peer = (int8_t)from;
        node->dialing = -1;
        node->discovering = false;
        to->discovering = false;
        push(node, &ev);
        ev.initiator = false;
        ev.peer = node->self;
        ev.peer.name[0] = '\0'; /* a real radio only knows the address here */
        push(to, &ev);
    }
    else if (time_reached(air->now, node->dial_deadline))
    {
        const link_event_t ev = {.type = LINK_EV_CONNECT_FAILED};
        node->dialing = -1;
        push(node, &ev);
    }
    else
    {
        /* Still trying. */
    }
}

void air_tick(air_t *air, uint32_t now)
{
    air->now = now;
    for (uint8_t i = 0u; i < air->node_count; i++)
    {
        advertise(air, i);
        dial(air, i);
    }
    /* Deliver in order of arrival time, not of sending: jitter may reorder packets. */
    for (;;)
    {
        air_packet_t *next = NULL;
        for (int i = 0; i < AIR_PACKETS; i++)
        {
            air_packet_t *pkt = &air->packets[i];
            if (pkt->used && time_reached(now, pkt->due) &&
                ((next == NULL) || !time_reached(pkt->due, next->due)))
            {
                next = pkt;
            }
        }
        if (next == NULL)
        {
            break;
        }
        link_event_t ev = {.type = LINK_EV_PACKET, .len = next->len};
        (void)memcpy(ev.data, next->data, next->len);
        push(&air->nodes[next->to], &ev);
        next->used = false;
    }
}
