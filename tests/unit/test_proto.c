/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

#include <string.h>

#include "proto.h"
#include "unity.h"

void setUp(void)
{
}
void tearDown(void)
{
}

static void test_state_round_trip_within_quarter_step(void)
{
    packet_t in = {.type = PKT_STATE, .seq = 0xFFFEu, .pause = 0xA5u}, out;
    uint8_t buf[PROTO_MAX_LEN];
    pong_init(&in.state, 5u);
    in.state.phase = PHASE_PLAY;
    in.state.ball_x = Q8(319) + 77;
    in.state.ball_y = -Q8(3);
    in.state.vx = -SPEED_MAX;
    in.state.vy = 1234;
    in.state.score[0] = 6u;
    in.state.score[1] = 3u;
    const size_t len = proto_encode(&in, buf);
    TEST_ASSERT_LESS_OR_EQUAL(PROTO_MAX_LEN, len);
    TEST_ASSERT_TRUE(proto_decode(buf, len, &out));
    TEST_ASSERT_EQUAL(0xFFFE, out.seq);
    TEST_ASSERT_EQUAL(0xA5, out.pause);
    TEST_ASSERT_INT_WITHIN(4, in.state.ball_x, out.state.ball_x);
    TEST_ASSERT_INT_WITHIN(4, in.state.ball_y, out.state.ball_y);
    TEST_ASSERT_EQUAL(in.state.vx, out.state.vx);
    TEST_ASSERT_EQUAL(in.state.vy, out.state.vy);
    TEST_ASSERT_EQUAL(6, out.state.score[0]);
    TEST_ASSERT_EQUAL(3, out.state.score[1]);
}

static void test_lobby_round_trip_with_longest_name(void)
{
    packet_t in = {.type = PKT_LOBBY, .seq = 9u, .answer = ANSWER_YES, .name = "ABCDEFGHIJKL"}, out;
    uint8_t buf[PROTO_MAX_LEN];
    const size_t len = proto_encode(&in, buf);
    TEST_ASSERT_LESS_OR_EQUAL(PROTO_MAX_LEN, len);
    TEST_ASSERT_TRUE(proto_decode(buf, len, &out));
    TEST_ASSERT_EQUAL_STRING("ABCDEFGHIJKL", out.name);
    TEST_ASSERT_EQUAL(ANSWER_YES, out.answer);
}

static void test_input_round_trip(void)
{
    packet_t in = {.type = PKT_INPUT, .paddle = Q8(PADDLE_MAX_X), .pause = 7u}, out;
    uint8_t buf[PROTO_MAX_LEN];
    TEST_ASSERT_TRUE(proto_decode(buf, proto_encode(&in, buf), &out));
    TEST_ASSERT_EQUAL(Q8(PADDLE_MAX_X), out.paddle);
    TEST_ASSERT_EQUAL(7, out.pause);
}

static void test_garbage_is_rejected_or_in_range(void)
{
    uint32_t rng = 99u;
    uint8_t buf[32];
    packet_t out;
    for (int n = 0; n < 200000; n++)
    {
        const size_t len = rng_next(&rng) % sizeof(buf);
        for (size_t i = 0; i < len; i++)
        {
            buf[i] = (uint8_t)(rng_next(&rng) >> 11);
        }
        buf[0] = (uint8_t)(rng_next(&rng) % 6u);
        if (!proto_decode(buf, len, &out))
        {
            continue;
        }
        TEST_ASSERT_NOT_NULL(memchr(out.name, '\0', PROTO_NAME_LEN));
        if (out.type == PKT_STATE)
        {
            TEST_ASSERT_TRUE((out.state.ball_x >= 0) && (out.state.ball_x <= Q8(FIELD_W)));
            TEST_ASSERT_LESS_OR_EQUAL(WIN_SCORE, out.state.score[0]);
        }
    }
}

static void test_truncated_packets_are_rejected(void)
{
    const uint8_t types[] = {PKT_LOBBY, PKT_STATE, PKT_INPUT};
    for (size_t t = 0; t < sizeof(types); t++)
    {
        packet_t in = {.type = types[t], .paddle = Q8(100)}, out;
        uint8_t buf[PROTO_MAX_LEN];
        pong_init(&in.state, 1u);
        const size_t len = proto_encode(&in, buf);
        TEST_ASSERT_TRUE(proto_decode(buf, len, &out));
        TEST_ASSERT_FALSE(proto_decode(buf, len - 1u, &out));
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_state_round_trip_within_quarter_step);
    RUN_TEST(test_lobby_round_trip_with_longest_name);
    RUN_TEST(test_input_round_trip);
    RUN_TEST(test_garbage_is_rejected_or_in_range);
    RUN_TEST(test_truncated_packets_are_rejected);
    return UNITY_END();
}
