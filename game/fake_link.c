/** @file @brief Simulated radio channel. */
#include "fake_link.h"

#include <stdio.h>
#include <string.h>

#define ADV_PERIOD_MS   (100u)
#define DIAL_TIME_MS    (150u)
#define PEER_EVENT_ROOM (AIR_EVENTS / 2) /* advertisements never crowd out packets */

static bool reached(uint32_t now, uint32_t when)
{
    return (int32_t)(now - when) >= 0;
}

static uint32_t air_random(air_t *air, uint32_t below)
{
    return (below == 0u) ? 0u : (rng_next(&air->rng) % below);
}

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

static int8_t index_of(const air_node_t *node)
{
    return (int8_t)(node - node->air->nodes);
}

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

static link_status_t fake_status(void *ctx)
{
    (void)ctx;
    return LINK_READY;
}

static void fake_self(void *ctx, link_peer_t *out)
{
    *out = ((air_node_t *)ctx)->self;
}

static void fake_discover(void *ctx, bool on)
{
    ((air_node_t *)ctx)->discovering = on;
}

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
    if ((node->dialing < 0) || (node->dialing == index_of(node)) || (node->peer >= 0))
    {
        const link_event_t ev = {.type = LINK_EV_CONNECT_FAILED};
        node->dialing = -1;
        push(node, &ev);
    }
}

static void fake_disconnect(void *ctx)
{
    air_node_t *node = ctx;
    node->dialing = -1;
    hang_up(node->air, index_of(node), false);
}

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
            pkt->from = index_of(node);
            pkt->to = node->peer;
            pkt->due = air->now + air->latency_ms + air_random(air, air->jitter_ms + 1u);
            pkt->len = (uint8_t)len;
            memcpy(pkt->data, data, len);
            return true;
        }
    }
    return false; /* congested */
}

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

static const link_ops_t fake_ops = {
    .label = "SIMULATED",
    .status = fake_status,
    .self = fake_self,
    .discover = fake_discover,
    .connect = fake_connect,
    .disconnect = fake_disconnect,
    .send = fake_send,
    .poll = fake_poll,
};

/* ---- The channel ------------------------------------------------------------------------ */

void air_init(air_t *air, uint32_t seed, uint32_t now)
{
    memset(air, 0, sizeof(*air));
    air->rng = (seed != 0u) ? seed : 1u;
    air->now = now;
    air->latency_ms = 15u;
    air->jitter_ms = 10u;
}

link_t air_add(air_t *air, uint8_t id, const char *name, int8_t signal)
{
    air_node_t *node = &air->nodes[air->node_count++];
    memset(node, 0, sizeof(*node));
    node->air = air;
    node->self.addr[0] = 0xFAu;
    node->self.addr[5] = id;
    node->self.version = PROTO_VERSION;
    (void)snprintf(node->self.name, sizeof(node->self.name), "%s", name);
    node->signal = signal;
    node->dialing = -1;
    node->peer = -1;
    node->next_adv = air->now;
    return (link_t){.ops = &fake_ops, .ctx = node};
}

static void advertise(air_t *air, uint8_t from)
{
    air_node_t *node = &air->nodes[from];
    if (!node->discovering || (node->dialing >= 0) || !reached(air->now, node->next_adv))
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
    if (answers && reached(air->now, node->dial_ready))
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
    else if (reached(air->now, node->dial_deadline))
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
            if (pkt->used && reached(now, pkt->due) &&
                ((next == NULL) || !reached(pkt->due, next->due)))
            {
                next = pkt;
            }
        }
        if (next == NULL)
        {
            break;
        }
        link_event_t ev = {.type = LINK_EV_PACKET, .len = next->len};
        memcpy(ev.data, next->data, next->len);
        push(&air->nodes[next->to], &ev);
        next->used = false;
    }
}
