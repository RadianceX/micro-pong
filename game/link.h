/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief The transport contract between the game and a radio (real or simulated).
 *
 * Everything is polled from the game loop; implementations must not call back into the game.
 *
 * Rules an implementation keeps:
 * - While discovery is on, the device is visible, connectable and reports LINK_EV_PEER.
 * - connect() suspends visibility until it succeeds or reports LINK_EV_CONNECT_FAILED.
 * - A connection (either direction) ends discovery; the app starts it again when it wants to.
 * - disconnect() is silent locally: no event for the side that called it.
 */
#ifndef LINK_H
#define LINK_H

#include "proto.h"

/**
 * @brief A device as seen by others.
 */
typedef struct
{
    uint8_t addr[6];           /**< Bluetooth address, most significant byte first. */
    char name[PROTO_NAME_LEN]; /**< Shown to players. */
    int8_t rssi;               /**< Signal strength, dBm. */
    uint8_t version;           /**< Its PROTO_VERSION. */
} link_peer_t;

/**
 * @brief State of a radio.
 */
typedef enum
{
    LINK_STARTING, /**< Not usable yet. */
    LINK_READY,    /**< Usable. */
    LINK_FAILED    /**< Will never be usable. */
} link_status_t;

/**
 * @brief What poll() reports.
 */
typedef enum
{
    LINK_EV_PEER,           /**< An advertisement of a compatible device was received. */
    LINK_EV_CONNECTED,      /**< @c initiator tells which side called connect(). */
    LINK_EV_CONNECT_FAILED, /**< connect() timed out. */
    LINK_EV_DISCONNECTED,   /**< The other side or the radio ended the connection. */
    LINK_EV_PACKET          /**< Data from the opponent. */
} link_event_type_t;

/**
 * @brief One event. The comments tell which events carry a field.
 */
typedef struct
{
    link_event_type_t type; /**< What happened. */
    bool initiator;         /**< LINK_EV_CONNECTED */
    uint8_t len;            /**< LINK_EV_PACKET */
    link_peer_t peer;       /**< LINK_EV_PEER; for LINK_EV_CONNECTED only the address is valid. */
    uint8_t data[PROTO_MAX_LEN]; /**< LINK_EV_PACKET */
} link_event_t;

/**
 * @brief Functions of a radio. Each gets link_t.ctx as its first argument.
 */
typedef struct
{
    const char *label; /**< Shown to the user, e.g. "BLUETOOTH". */
    /**
     * Whether the radio works.
     */
    link_status_t (*status)(void *ctx);
    /**
     * Our own name and address.
     */
    void (*self)(void *ctx, link_peer_t *out);
    /**
     * Be visible and look for others, or stop both.
     */
    void (*discover)(void *ctx, bool on);
    /**
     * Dial a device. The result arrives as an event.
     */
    void (*connect)(void *ctx, const uint8_t addr[6], uint32_t timeout_ms);
    /**
     * Hang up. Also cancels a pending connect().
     */
    void (*disconnect)(void *ctx);
    /**
     * Send a packet; false if it was refused. Packets may be lost, repeated or reordered.
     */
    bool (*send)(void *ctx, const uint8_t *data, size_t len);
    /**
     * Fetch the next event; false if there is none.
     */
    bool (*poll)(void *ctx, link_event_t *ev);
} link_ops_t;

/**
 * @brief A radio.
 */
typedef struct
{
    const link_ops_t *ops; /**< Its functions. */
    void *ctx;             /**< Its state. */
} link_t;

#endif
