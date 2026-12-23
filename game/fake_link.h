/**
 * @file
 * @brief A simulated radio channel shared by several nodes, each exposing the link contract.
 *
 * Models what matters to the game: advertising with a drifting signal strength, devices that are
 * not connectable while they connect to someone else, connection delay, latency, jitter (which
 * reorders packets) and loss. Deterministic for a given seed.
 */
#ifndef FAKE_LINK_H
#define FAKE_LINK_H

#include "link.h"

#define AIR_MAX_NODES (6)
#define AIR_PACKETS   (32)
#define AIR_EVENTS    (24)

struct air;

typedef struct
{
    struct air *air;
    link_peer_t self;
    int8_t signal;    /**< Mean strength at which others hear this node, dBm. */
    bool unreachable; /**< Advertises, but connection attempts to it never succeed. */
    bool discovering;
    int8_t dialing; /**< Node index being connected to, or -1. */
    uint32_t dial_ready;
    uint32_t dial_deadline;
    int8_t peer; /**< Connected node index, or -1. */
    uint32_t next_adv;
    link_event_t events[AIR_EVENTS];
    uint8_t head;
    uint8_t count;
} air_node_t;

typedef struct
{
    bool used;
    int8_t from;
    int8_t to;
    uint32_t due;
    uint8_t len;
    uint8_t data[PROTO_MAX_LEN];
} air_packet_t;

typedef struct air
{
    uint32_t now;
    uint32_t rng;
    uint16_t latency_ms;
    uint16_t jitter_ms;
    uint8_t loss_percent;
    bool blackout; /**< Test hook: nothing gets through, nobody is told. */
    uint8_t node_count;
    air_node_t nodes[AIR_MAX_NODES];
    air_packet_t packets[AIR_PACKETS];
    uint32_t sent;
    uint32_t lost;
} air_t;

void air_init(air_t *air, uint32_t seed, uint32_t now);
/** @brief Add a device; its address is derived from @p id. @return its link. */
link_t air_add(air_t *air, uint8_t id, const char *name, int8_t signal);
/** @brief Deliver what is due. Call once per frame, before the apps' ticks. */
void air_tick(air_t *air, uint32_t now);

#endif
