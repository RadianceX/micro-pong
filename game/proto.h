/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Co-op packets. Little endian, at most 20 bytes so they fit the default BLE ATT MTU.
 *
 * byte 0 type, bytes 1-2 sequence number, then the payload.
 */
#ifndef PROTO_H
#define PROTO_H

#include <stddef.h>

#include "pong.h"

#define PROTO_VERSION  (2u)  /**< Devices with another version are not listed. */
#define PROTO_MAX_LEN  (20u) /**< Longest packet, bytes. */
#define PROTO_NAME_LEN (13u) /**< Including the terminating NUL. */

/**
 * @brief First byte of a packet.
 */
typedef enum
{
    PKT_LOBBY = 1, /**< Answer to "play together?" and the sender's name. */
    PKT_STATE = 2, /**< Host to guest: the match. */
    PKT_INPUT = 3, /**< Guest to host: the guest's paddle. */
    PKT_BYE = 4    /**< The sender left the match. */
} pkt_type_t;

/**
 * @brief Answer to "play together?"
 */
typedef enum
{
    ANSWER_NONE, /**< Still thinking. */
    ANSWER_YES,  /**< Agreed. */
    ANSWER_NO    /**< Refused. */
} answer_t;

/**
 * @brief A decoded packet. The comments tell which packets carry a field.
 */
typedef struct
{
    pkt_type_t type;           /**< Kind of packet. */
    uint16_t seq;              /**< Sequence number, to drop overtaken packets. */
    answer_t answer;           /**< PKT_LOBBY */
    char name[PROTO_NAME_LEN]; /**< PKT_LOBBY */
    int32_t paddle;            /**< PKT_INPUT, Q8 */
    uint8_t pause;             /**< PKT_STATE and PKT_INPUT: see app_t.pause_count */
    pong_t state;              /**< PKT_STATE; rng, targets and paddle[1] are not transmitted */
} packet_t;

/**
 * @brief Encode a packet.
 * @param pkt The packet.
 * @param out Room for PROTO_MAX_LEN bytes.
 * @return Encoded length.
 */
size_t proto_encode(const packet_t *pkt, uint8_t *out);
/**
 * @brief Decode and validate a packet.
 * @param data Received bytes.
 * @param len How many.
 * @param pkt Result; undefined when false is returned.
 * @return false for anything malformed or out of range.
 */
bool proto_decode(const uint8_t *data, size_t len, packet_t *pkt);
/**
 * @brief Copy the transmitted fields of a match.
 * @param from Received match.
 * @param to Our match.
 */
void proto_apply_state(const pong_t *from, pong_t *to);

#endif
