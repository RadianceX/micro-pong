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

#define PROTO_VERSION  (2u)
#define PROTO_MAX_LEN  (20u)
#define PROTO_NAME_LEN (13u) /**< Including the terminating NUL. */

typedef enum
{
    PKT_LOBBY = 1, /**< Answer to "play together?" and the sender's name. */
    PKT_STATE = 2, /**< Host to guest: the match. */
    PKT_INPUT = 3, /**< Guest to host: the guest's paddle. */
    PKT_BYE = 4    /**< The sender left the match. */
} pkt_type_t;

typedef enum
{
    ANSWER_NONE,
    ANSWER_YES,
    ANSWER_NO
} answer_t;

typedef struct
{
    uint8_t type;
    uint16_t seq;
    uint8_t answer;            /**< PKT_LOBBY */
    char name[PROTO_NAME_LEN]; /**< PKT_LOBBY */
    int32_t paddle;            /**< PKT_INPUT, Q8 */
    uint8_t pause;             /**< PKT_STATE and PKT_INPUT: see app_t.pause_count */
    pong_t state;              /**< PKT_STATE; rng, targets and paddle[1] are not transmitted */
} packet_t;

/** @brief Encode @p pkt into @p out (PROTO_MAX_LEN bytes). @return length. */
size_t proto_encode(const packet_t *pkt, uint8_t *out);
/** @brief Decode and validate. @return false for anything malformed or out of range. */
bool proto_decode(const uint8_t *data, size_t len, packet_t *pkt);
/** @brief Copy the transmitted fields of @p from into @p to. */
void proto_apply_state(const pong_t *from, pong_t *to);

#endif
