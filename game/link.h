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

typedef struct
{
    uint8_t addr[6];
    char name[PROTO_NAME_LEN];
    int8_t rssi; /**< dBm */
    uint8_t version;
} link_peer_t;

typedef enum
{
    LINK_STARTING,
    LINK_READY,
    LINK_FAILED
} link_status_t;

typedef enum
{
    LINK_EV_PEER,           /**< An advertisement of a compatible device was received. */
    LINK_EV_CONNECTED,      /**< @c initiator tells which side called connect(). */
    LINK_EV_CONNECT_FAILED, /**< connect() timed out. */
    LINK_EV_DISCONNECTED,
    LINK_EV_PACKET
} link_event_type_t;

typedef struct
{
    uint8_t type;     /**< @ref link_event_type_t */
    bool initiator;   /**< LINK_EV_CONNECTED */
    uint8_t len;      /**< LINK_EV_PACKET */
    link_peer_t peer; /**< LINK_EV_PEER; for LINK_EV_CONNECTED only the address is valid. */
    uint8_t data[PROTO_MAX_LEN];
} link_event_t;

typedef struct
{
    const char *label; /**< Shown to the user, e.g. "BLUETOOTH". */
    link_status_t (*status)(void *ctx);
    void (*self)(void *ctx, link_peer_t *out);
    void (*discover)(void *ctx, bool on);
    void (*connect)(void *ctx, const uint8_t addr[6], uint32_t timeout_ms);
    void (*disconnect)(void *ctx); /**< Also cancels a pending connect(). */
    bool (*send)(void *ctx, const uint8_t *data, size_t len);
    bool (*poll)(void *ctx, link_event_t *ev);
} link_ops_t;

typedef struct
{
    const link_ops_t *ops;
    void *ctx;
} link_t;

#endif
