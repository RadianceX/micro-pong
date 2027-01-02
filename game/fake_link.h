/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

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

#define AIR_MAX_NODES (6)   /**< Devices on a channel. */
#define AIR_PACKETS   (32)  /**< Packets under way. */
#define AIR_EVENTS    (24u) /**< Waiting events per device. */

/* Declared here because a node points back at its channel. */
struct air;

/**
 * @brief One device on the channel.
 */
typedef struct
{
    struct air *air;        /**< The channel. */
    int8_t index;           /**< Of this node in air_t.nodes. */
    link_peer_t self;       /**< Its name and address. */
    int8_t signal;          /**< Mean strength at which others hear this node, dBm. */
    bool unreachable;       /**< Advertises, but connection attempts to it never succeed. */
    bool discovering;       /**< Visible and looking for others. */
    int8_t dialing;         /**< Node index being connected to, or -1. */
    uint32_t dial_ready;    /**< Earliest moment the connection is made. */
    uint32_t dial_deadline; /**< When dialing fails. */
    int8_t peer;            /**< Connected node index, or -1. */
    uint32_t next_adv;      /**< When it advertises again. */
    link_event_t events[AIR_EVENTS]; /**< Ring buffer for poll(). */
    uint8_t head;                    /**< Oldest event. */
    uint8_t count;                   /**< Waiting events. */
} air_node_t;

/**
 * @brief A packet under way.
 */
typedef struct
{
    bool used;                   /**< This slot is taken. */
    int8_t from;                 /**< Sender's node index. */
    int8_t to;                   /**< Receiver's node index. */
    uint32_t due;                /**< When it arrives. */
    uint8_t len;                 /**< Bytes in data. */
    uint8_t data[PROTO_MAX_LEN]; /**< The packet. */
} air_packet_t;

/**
 * @brief The channel.
 */
typedef struct air
{
    uint32_t now;                      /**< Current time, ms. */
    uint32_t rng;                      /**< State of rng_next(). */
    uint16_t latency_ms;               /**< Shortest way of a packet. */
    uint16_t jitter_ms;                /**< Random addition to it. */
    uint8_t loss_percent;              /**< Packets that never arrive. */
    bool blackout;                     /**< Nothing gets through, nobody is told. */
    uint8_t node_count;                /**< Devices added. */
    air_node_t nodes[AIR_MAX_NODES];   /**< The devices. */
    air_packet_t packets[AIR_PACKETS]; /**< Packets under way. */
    uint32_t sent;                     /**< Statistics: packets sent, */
    uint32_t lost;                     /**< and those of them lost. */
} air_t;

/**
 * @brief Set up an empty channel.
 * @param air The channel.
 * @param seed For losses and delays.
 * @param now Current time, ms.
 */
void air_init(air_t *air, uint32_t seed, uint32_t now);
/**
 * @brief Add a device; at most AIR_MAX_NODES.
 * @param air The channel.
 * @param id Last byte of its address.
 * @param name Its name.
 * @param signal Mean strength at which others hear it, dBm.
 * @return Its radio.
 */
link_t air_add(air_t *air, uint8_t id, const char *name, int8_t signal);
/**
 * @brief Deliver what is due. Call once per frame, before the apps' ticks.
 * @param air The channel.
 * @param now Current time, ms.
 */
void air_tick(air_t *air, uint32_t now);

#endif
