/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

#include "ai.h"
#include "pong.h"
#include "unity.h"

static pong_t p;

void setUp(void)
{
    pong_init(&p, 42u);
}
void tearDown(void)
{
}

static void play(int32_t x, int32_t y, int32_t vx, int32_t vy)
{
    p.phase = PHASE_PLAY;
    p.ball_x = x;
    p.ball_y = y;
    p.vx = vx;
    p.vy = vy;
}

static void test_serve_waits_then_launches_towards_receiver(void)
{
    p.serve_to = 0u;
    for (int i = 0; i < OPENING_TICKS; i++)
    {
        pong_step(&p, true);
    }
    TEST_ASSERT_EQUAL(PHASE_SERVE, p.phase);
    pong_step(&p, true);
    TEST_ASSERT_EQUAL(PHASE_PLAY, p.phase);
    TEST_ASSERT_GREATER_THAN(0, p.vy);
}

static void test_walls_reflect(void)
{
    play(Q8(6), Q8(120), -Q8(4), Q8(1));
    pong_step(&p, true);
    TEST_ASSERT_EQUAL(Q8(4), p.vx);
    TEST_ASSERT_GREATER_OR_EQUAL(Q8(BALL_SIZE / 2), p.ball_x);
    play(Q8(314), Q8(120), Q8(4), Q8(1));
    pong_step(&p, true);
    TEST_ASSERT_EQUAL(-Q8(4), p.vx);
}

static void test_paddles_return_ball_and_speed_up(void)
{
    play(p.paddle[0] + Q8(10), Q8(220), 0, Q8(4));
    for (int i = 0; i < 3; i++)
    {
        pong_step(&p, true);
    }
    TEST_ASSERT_LESS_THAN(0, p.vy);
    TEST_ASSERT_GREATER_THAN(0, p.vx); /* right of centre goes right */
    TEST_ASSERT_GREATER_THAN((int64_t)Q8(4) * Q8(4),
                             ((int64_t)p.vx * p.vx) + ((int64_t)p.vy * p.vy));

    play(p.paddle[1] - Q8(10), Q8(20), 0, -Q8(4));
    for (int i = 0; i < 3; i++)
    {
        pong_step(&p, true);
    }
    TEST_ASSERT_GREATER_THAN(0, p.vy);
    TEST_ASSERT_LESS_THAN(0, p.vx);
}

static void test_fast_ball_does_not_tunnel(void)
{
    for (int start = 200; start < 222; start++)
    {
        play(p.paddle[0], Q8(start), 0, SPEED_MAX);
        for (int i = 0; i < 6; i++)
        {
            pong_step(&p, true);
        }
        TEST_ASSERT_LESS_THAN(0, p.vy);
    }
}

static void test_speed_is_capped(void)
{
    for (int i = 0; i < 100; i++)
    {
        play(p.paddle[0] + Q8(25), Q8(221), p.vx, SPEED_MAX);
        pong_step(&p, true);
        const int64_t v2 = ((int64_t)p.vx * p.vx) + ((int64_t)p.vy * p.vy);
        TEST_ASSERT_LESS_OR_EQUAL((int64_t)SPEED_MAX * SPEED_MAX, v2);
    }
}

static void test_miss_scores_and_serves_to_loser(void)
{
    play(Q8(20), Q8(225), 0, Q8(5));
    for (int i = 0; (i < 10) && (p.phase == PHASE_PLAY); i++)
    {
        pong_step(&p, true);
    }
    TEST_ASSERT_EQUAL(1, p.score[1]);
    TEST_ASSERT_EQUAL(0, p.score[0]);
    TEST_ASSERT_EQUAL(PHASE_SERVE, p.phase);
    TEST_ASSERT_EQUAL(0, p.serve_to);
}

static void test_win_ends_match(void)
{
    TEST_ASSERT_EQUAL(-1, pong_winner(&p));
    p.score[0] = WIN_SCORE - 1;
    play(Q8(20), Q8(15), 0, -Q8(5));
    for (int i = 0; i < 10; i++)
    {
        pong_step(&p, true);
    }
    TEST_ASSERT_EQUAL(PHASE_OVER, p.phase);
    TEST_ASSERT_EQUAL(0, pong_winner(&p));
    const pong_t frozen = p;
    pong_step(&p, true);
    TEST_ASSERT_EQUAL(frozen.score[0], p.score[0]);
}

static void test_guest_prediction_never_scores(void)
{
    play(Q8(20), Q8(235), 0, Q8(5));
    for (int i = 0; i < 60; i++)
    {
        pong_step(&p, false);
    }
    TEST_ASSERT_EQUAL(0, p.score[1]);
    TEST_ASSERT_EQUAL(PHASE_PLAY, p.phase);
}

static void test_paddle_target_is_clamped_and_speed_limited(void)
{
    pong_set_target(&p, 0, Q8(10000));
    TEST_ASSERT_EQUAL(Q8(PADDLE_MAX_X), p.target[0]);
    const int32_t before = p.paddle[0];
    pong_step(&p, true);
    TEST_ASSERT_EQUAL(before + PADDLE_SPEED, p.paddle[0]);
    pong_set_target(&p, 0, -Q8(10000));
    TEST_ASSERT_EQUAL(Q8(PADDLE_MIN_X), p.target[0]);
}

static void test_perfect_ai_beats_weak_ai_and_match_ends(void)
{
    int strong_wins = 0;
    for (uint32_t seed = 1u; seed <= 20u; seed++)
    {
        ai_t strong, weak;
        pong_init(&p, seed);
        ai_init(&strong, seed, Q8(8), 0);
        ai_init(&weak, seed + 7u, Q8(4), Q8(38));
        int ticks = 0;
        while ((p.phase != PHASE_OVER) && (ticks < 60 * 60 * 20))
        {
            pong_set_target(&p, 0, ai_step(&strong, &p, 0));
            pong_set_target(&p, 1, ai_step(&weak, &p, 1));
            pong_step(&p, true);
            TEST_ASSERT_TRUE((p.ball_x >= 0) && (p.ball_x <= Q8(FIELD_W)));
            ticks++;
        }
        TEST_ASSERT_EQUAL(PHASE_OVER, p.phase);
        strong_wins += (pong_winner(&p) == 0) ? 1 : 0;
        /* The computer opponent must be beatable, but not a pushover. */
        TEST_ASSERT_GREATER_THAN(30 * TICKS_PER_SEC, ticks);
    }
    TEST_ASSERT_GREATER_OR_EQUAL(18, strong_wins);
}

/* Matches out of 100 that a player with this aiming error wins against a level. */
static int wins_against(ai_level_t level, int32_t player_error)
{
    int wins = 0;
    for (uint32_t seed = 1u; seed <= 100u; seed++)
    {
        ai_t player, computer;
        pong_init(&p, seed);
        ai_init(&player, seed * 7919u, Q8(6), player_error);
        ai_init_level(&computer, (seed * 104729u) + 7u, level);
        for (int ticks = 0; (p.phase != PHASE_OVER) && (ticks < 60 * 60 * 20); ticks++)
        {
            pong_set_target(&p, 0, ai_step(&player, &p, 0));
            pong_set_target(&p, 1, ai_step(&computer, &p, 1));
            pong_step(&p, true);
        }
        TEST_ASSERT_EQUAL(PHASE_OVER, p.phase);
        wins += (pong_winner(&p) == 0) ? 1 : 0;
    }
    return wins;
}

static void test_levels_differ_and_all_can_be_beaten(void)
{
    /* A player as good as NORMAL. */
    const int easy = wins_against(AI_EASY, Q8(34));
    const int normal = wins_against(AI_NORMAL, Q8(34));
    const int hard = wins_against(AI_HARD, Q8(34));
    TEST_ASSERT_GREATER_THAN(75, easy);
    TEST_ASSERT_INT_WITHIN(15, 50, normal);
    TEST_ASSERT_LESS_THAN(25, hard);
    TEST_ASSERT_GREATER_THAN(0, hard);
    /* A player who never misses. */
    TEST_ASSERT_EQUAL(100, wins_against(AI_HARD, 0));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_serve_waits_then_launches_towards_receiver);
    RUN_TEST(test_walls_reflect);
    RUN_TEST(test_paddles_return_ball_and_speed_up);
    RUN_TEST(test_fast_ball_does_not_tunnel);
    RUN_TEST(test_speed_is_capped);
    RUN_TEST(test_miss_scores_and_serves_to_loser);
    RUN_TEST(test_win_ends_match);
    RUN_TEST(test_guest_prediction_never_scores);
    RUN_TEST(test_paddle_target_is_clamped_and_speed_limited);
    RUN_TEST(test_perfect_ai_beats_weak_ai_and_match_ends);
    RUN_TEST(test_levels_differ_and_all_can_be_beaten);
    return UNITY_END();
}
