/** @file @brief Co-op packets. */
#include "proto.h"

#include <string.h>

#define LEN_HEADER    (3u)
#define LEN_LOBBY_MIN (4u)
#define LEN_STATE     (18u)
#define LEN_INPUT     (6u)

static void put16(uint8_t *out, int32_t v)
{
    const uint16_t u = (uint16_t)v;
    out[0] = (uint8_t)u;
    out[1] = (uint8_t)(u >> 8);
}

static int32_t get16(const uint8_t *in)
{
    return (int16_t)(uint16_t)(in[0] | ((uint16_t)in[1] << 8));
}

/* Positions travel as Q6 (+-512 px), velocities as Q8 (+-128 px/tick). */
#define POS_TO_WIRE(q8)   ((q8) / 4)
#define POS_FROM_WIRE(q6) ((q6) * 4)

size_t proto_encode(const packet_t *pkt, uint8_t *out)
{
    size_t len = LEN_HEADER;
    out[0] = pkt->type;
    put16(&out[1], pkt->seq);
    switch (pkt->type)
    {
    case PKT_LOBBY:
        out[3] = pkt->answer;
        len = LEN_LOBBY_MIN;
        for (size_t i = 0u; (i < (PROTO_NAME_LEN - 1u)) && (pkt->name[i] != '\0'); i++)
        {
            out[len++] = (uint8_t)pkt->name[i];
        }
        break;
    case PKT_STATE:
        out[3] = pkt->state.phase;
        out[4] = pkt->state.timer;
        put16(&out[5], POS_TO_WIRE(pkt->state.ball_x));
        put16(&out[7], POS_TO_WIRE(pkt->state.ball_y));
        put16(&out[9], pkt->state.vx);
        put16(&out[11], pkt->state.vy);
        put16(&out[13], POS_TO_WIRE(pkt->state.paddle[0]));
        out[15] = pkt->state.score[0];
        out[16] = pkt->state.score[1];
        out[17] = pkt->pause;
        len = LEN_STATE;
        break;
    case PKT_INPUT:
        put16(&out[3], POS_TO_WIRE(pkt->paddle));
        out[5] = pkt->pause;
        len = LEN_INPUT;
        break;
    default:
        break;
    }
    return len;
}

static bool in_range(int32_t v, int32_t lo, int32_t hi)
{
    return (v >= lo) && (v <= hi);
}

static bool decode_state(const uint8_t *in, pong_t *s)
{
    s->phase = in[3];
    s->timer = in[4];
    s->ball_x = POS_FROM_WIRE(get16(&in[5]));
    s->ball_y = POS_FROM_WIRE(get16(&in[7]));
    s->vx = get16(&in[9]);
    s->vy = get16(&in[11]);
    s->paddle[0] = POS_FROM_WIRE(get16(&in[13]));
    s->score[0] = in[15];
    s->score[1] = in[16];
    return (s->phase <= (uint8_t)PHASE_OVER) && in_range(s->ball_x, 0, Q8(FIELD_W)) &&
           in_range(s->ball_y, -Q8(BALL_SIZE), Q8(FIELD_H + BALL_SIZE)) &&
           in_range(s->vx, -SPEED_MAX, SPEED_MAX) && in_range(s->vy, -SPEED_MAX, SPEED_MAX) &&
           in_range(s->paddle[0], Q8(PADDLE_MIN_X), Q8(PADDLE_MAX_X)) &&
           (s->score[0] <= WIN_SCORE) && (s->score[1] <= WIN_SCORE);
}

bool proto_decode(const uint8_t *data, size_t len, packet_t *pkt)
{
    if ((len < LEN_HEADER) || (len > PROTO_MAX_LEN))
    {
        return false;
    }
    memset(pkt, 0, sizeof(*pkt));
    pkt->type = data[0];
    pkt->seq = (uint16_t)get16(&data[1]);
    switch (pkt->type)
    {
    case PKT_LOBBY:
        if ((len < LEN_LOBBY_MIN) || ((len - LEN_LOBBY_MIN) >= PROTO_NAME_LEN) ||
            (data[3] > (uint8_t)ANSWER_NO))
        {
            return false;
        }
        pkt->answer = data[3];
        for (size_t i = LEN_LOBBY_MIN; i < len; i++)
        {
            const uint8_t c = data[i];
            pkt->name[i - LEN_LOBBY_MIN] = ((c >= 0x20u) && (c < 0x7Fu)) ? (char)c : '?';
        }
        return true;
    case PKT_STATE:
        if (len != LEN_STATE)
        {
            return false;
        }
        pkt->pause = data[17];
        return decode_state(data, &pkt->state);
    case PKT_INPUT:
        if (len != LEN_INPUT)
        {
            return false;
        }
        pkt->paddle = POS_FROM_WIRE(get16(&data[3]));
        pkt->pause = data[5];
        return in_range(pkt->paddle, Q8(PADDLE_MIN_X), Q8(PADDLE_MAX_X));
    case PKT_BYE:
        return len == LEN_HEADER;
    default:
        return false;
    }
}

void proto_apply_state(const pong_t *from, pong_t *to)
{
    to->phase = from->phase;
    to->timer = from->timer;
    to->ball_x = from->ball_x;
    to->ball_y = from->ball_y;
    to->vx = from->vx;
    to->vy = from->vy;
    to->paddle[0] = from->paddle[0];
    to->target[0] = from->paddle[0];
    to->score[0] = from->score[0];
    to->score[1] = from->score[1];
}
