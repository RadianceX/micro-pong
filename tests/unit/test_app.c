/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/* Screens and the co-op session: two complete apps on a simulated radio. */
#include <string.h>

#include "app.h"
#include "fake_link.h"
#include "render.h"
#include "sim_peer.h"
#include "unity.h"

#define FRAME_MS (16u)

static air_t air;
static app_t app[3];
static input_t in[3];
static ai_t pilot[3];
static bool autopilot;
static int apps;
static uint32_t now;

void setUp(void)
{
    static const char *const names[3] = {"ANN", "BEN", "CAT"};
    /* Close to the 32-bit wrap, so every test also crosses it. */
    now = 0xFFFFFFFFu - 5000u;
    air_init(&air, 77u, now);
    apps = 3;
    autopilot = false;
    memset(in, 0, sizeof(in));
    for (int i = 0; i < 3; i++)
    {
        app_init(&app[i], air_add(&air, (uint8_t)(i + 1), names[i], (int8_t)(-50 - (i * 15))),
                 (uint32_t)i + 1u, now);
        ai_init(&pilot[i], (uint32_t)i + 9u, Q8(4), Q8(36));
    }
}
void tearDown(void)
{
}

static void frames(int n)
{
    for (; n > 0; n--)
    {
        now += FRAME_MS;
        air_tick(&air, now);
        for (int i = 0; i < apps; i++)
        {
            if (autopilot && (app[i].screen == SCR_GAME))
            {
                bot_play(&app[i], &pilot[i], &in[i]);
            }
            app_tick(&app[i], &in[i], now);
        }
    }
}
static void ms(uint32_t t)
{
    frames((int)(t / FRAME_MS) + 1);
}

static void press0(int i)
{
    in[i].btn0 = true;
    frames(2);
    in[i].btn0 = false;
    frames(2);
}
static void press1(int i)
{
    in[i].btn1 = true;
    frames(2);
    in[i].btn1 = false;
    frames(2);
}
static void slide(int i, uint16_t pos)
{
    in[i].slider_active = true;
    in[i].slider = pos;
    frames(3);
    in[i].slider_active = false;
    frames(3);
}
static void start_single(int i)
{
    press0(i); /* SINGLE PLAYER */
    TEST_ASSERT_EQUAL(SCR_DIFFICULTY, app[i].screen);
    press0(i); /* the level under the cursor */
    TEST_ASSERT_EQUAL(SCR_GAME, app[i].screen);
}
static void to_pairing(int i)
{
    slide(i, 300u);
    press0(i);
    TEST_ASSERT_EQUAL(SCR_PAIRING, app[i].screen);
}
static void select_peer(int i, const char *name)
{
    for (int tries = 0; tries < 20; tries++)
    {
        TEST_ASSERT_GREATER_THAN(0, app[i].peer_count);
        if (strcmp(app[i].peers[app[i].peer_sel].info.name, name) == 0)
        {
            return;
        }
        int row = 0;
        while ((row < app[i].peer_count) && (strcmp(app[i].peers[row].info.name, name) != 0))
        {
            row++;
        }
        slide(i, (row > app[i].peer_sel) ? 300u : 0u);
    }
    TEST_FAIL_MESSAGE("peer not selectable");
}
static void pair_ann_and_ben(void)
{
    to_pairing(0);
    to_pairing(1);
    ms(1000);
    select_peer(0, "BEN");
    press0(0);
    ms(1000);
    TEST_ASSERT_EQUAL(SCR_CONFIRM, app[0].screen);
    TEST_ASSERT_EQUAL(SCR_CONFIRM, app[1].screen);
}
static void start_coop(void)
{
    pair_ann_and_ben();
    press0(0);
    press0(1);
    ms(500);
    TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
    TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
}

/* ---- Menu and single player ---- */

static void test_menu_navigation_like_micro_doom(void)
{
    TEST_ASSERT_EQUAL(0, app[0].menu_sel);
    slide(0, 0u);
    TEST_ASSERT_EQUAL(0, app[0].menu_sel); /* no wrap */
    slide(0, 150u);
    TEST_ASSERT_EQUAL(0, app[0].menu_sel); /* the middle does nothing */
    slide(0, 300u);
    TEST_ASSERT_EQUAL(1, app[0].menu_sel);
    slide(0, 0u);
    TEST_ASSERT_EQUAL(0, app[0].menu_sel);
}

static void test_single_player_runs_to_the_end_and_again(void)
{
    start_single(0);
    TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
    TEST_ASSERT_FALSE(app[0].coop);
    autopilot = true;
    for (int i = 0; (i < 60 * 60 * 20) && (app[0].pong.phase != PHASE_OVER); i++)
    {
        frames(1);
    }
    autopilot = false;
    in[0].slider_active = false;
    TEST_ASSERT_EQUAL(PHASE_OVER, app[0].pong.phase);
    ms(500);
    press0(0); /* again */
    TEST_ASSERT_EQUAL(PHASE_SERVE, app[0].pong.phase);
    TEST_ASSERT_EQUAL(0, app[0].pong.score[0] + app[0].pong.score[1]);
}

static void test_difficulty_is_chosen_and_remembered(void)
{
    press0(0);
    TEST_ASSERT_EQUAL(SCR_DIFFICULTY, app[0].screen);
    TEST_ASSERT_EQUAL(AI_NORMAL, app[0].difficulty);
    slide(0, 300u);
    TEST_ASSERT_EQUAL(AI_HARD, app[0].difficulty);
    slide(0, 300u);
    TEST_ASSERT_EQUAL(AI_HARD, app[0].difficulty); /* no wrap */
    press1(0);
    TEST_ASSERT_EQUAL(SCR_MENU, app[0].screen);
    start_single(0); /* still HARD */
    ai_t hard;
    ai_init_level(&hard, 1u, AI_HARD);
    TEST_ASSERT_EQUAL(hard.speed, app[0].ai.speed);
    TEST_ASSERT_EQUAL(hard.max_error, app[0].ai.max_error);

    app[0].pong.phase = PHASE_OVER;
    ms(500);
    press0(0); /* again */
    TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
    TEST_ASSERT_EQUAL(PHASE_SERVE, app[0].pong.phase);
    TEST_ASSERT_EQUAL(hard.max_error, app[0].ai.max_error);
}

static void test_finger_left_on_the_slider_does_not_change_the_difficulty(void)
{
    in[0].slider_active = true;
    in[0].slider = 0u;
    frames(3);
    press0(0);
    ms(2000);
    TEST_ASSERT_EQUAL(SCR_DIFFICULTY, app[0].screen);
    TEST_ASSERT_EQUAL(AI_NORMAL, app[0].difficulty);
    in[0].slider_active = false;
    frames(3);
    slide(0, 0u);
    TEST_ASSERT_EQUAL(AI_EASY, app[0].difficulty);
}

static void test_slider_drives_paddle_wall_to_wall_and_release_holds(void)
{
    start_single(0);
    in[0].slider_active = true;
    in[0].slider = 20u;
    ms(1000);
    TEST_ASSERT_EQUAL(Q8(PADDLE_MIN_X), app[0].pong.paddle[0]);
    in[0].slider = 280u;
    ms(1000);
    TEST_ASSERT_EQUAL(Q8(PADDLE_MAX_X), app[0].pong.paddle[0]);
    in[0].slider_active = false;
    in[0].slider = 0u;
    ms(200);
    TEST_ASSERT_EQUAL(Q8(PADDLE_MAX_X), app[0].pong.paddle[0]);
}

static void test_game_speed_is_60_ticks_per_second(void)
{
    start_single(0);
    const uint8_t t = app[0].pong.timer;
    ms(1000);
    TEST_ASSERT_INT_WITHIN(3, 60, t - app[0].pong.timer);
}

static void test_pause_freezes_the_match_until_resumed(void)
{
    start_single(0);
    ms(3000);
    TEST_ASSERT_EQUAL(PHASE_PLAY, app[0].pong.phase);
    press0(0); /* does nothing while playing */
    TEST_ASSERT_FALSE(app_paused(&app[0]));
    press1(0);
    TEST_ASSERT_TRUE(app_paused(&app[0]));
    const pong_t frozen = app[0].pong;
    ms(5000);
    TEST_ASSERT_EQUAL_MEMORY(&frozen, &app[0].pong, sizeof(frozen));
    press0(0); /* RESUME is preselected */
    TEST_ASSERT_FALSE(app_paused(&app[0]));
    ms(RESUME_HOLD_MS / 2u);
    TEST_ASSERT_EQUAL(frozen.ball_y, app[0].pong.ball_y); /* time to reach the slider */
    ms(RESUME_HOLD_MS);
    TEST_ASSERT_TRUE(frozen.ball_y != app[0].pong.ball_y);
    press1(0);
    ms(500);
    press1(0); /* BTN1 is "back" and also resumes */
    TEST_ASSERT_FALSE(app_paused(&app[0]));
    TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
}

static void test_exit_from_pause(void)
{
    start_single(0);
    press1(0);
    ms(500);
    slide(0, 300u);
    TEST_ASSERT_EQUAL(1, app[0].pause_sel);
    press0(0);
    TEST_ASSERT_EQUAL(SCR_MENU, app[0].screen);
    start_single(0); /* a new match does not start paused */
    TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
    TEST_ASSERT_FALSE(app_paused(&app[0]));
}

static void test_finger_left_on_the_slider_does_not_select_exit(void)
{
    start_single(0);
    in[0].slider_active = true;
    in[0].slider = 300u;
    ms(1000);
    press1(0);
    ms(2000);
    TEST_ASSERT_EQUAL(0, app[0].pause_sel);
    in[0].slider_active = false;
    ms(100);
    slide(0, 300u);
    TEST_ASSERT_EQUAL(1, app[0].pause_sel);
}

/* ---- Pairing ---- */

static void test_peers_are_sorted_by_signal_strength(void)
{
    to_pairing(0);
    to_pairing(1);
    to_pairing(2);
    ms(2000);
    TEST_ASSERT_EQUAL(2, app[0].peer_count);
    TEST_ASSERT_EQUAL_STRING("BEN", app[0].peers[0].info.name);
    TEST_ASSERT_EQUAL_STRING("CAT", app[0].peers[1].info.name);
    select_peer(0, "CAT");

    /* CAT walks closer: the order flips but the cursor stays on CAT. */
    air.nodes[2].signal = -40;
    ms(3000);
    TEST_ASSERT_EQUAL_STRING("CAT", app[0].peers[0].info.name);
    TEST_ASSERT_EQUAL(0, app[0].peer_sel);
    TEST_ASSERT_GREATER_OR_EQUAL(app[0].peers[1].info.rssi, app[0].peers[0].info.rssi);
}

static void test_only_pairing_devices_are_listed_and_they_expire(void)
{
    to_pairing(0);
    ms(1000);
    TEST_ASSERT_EQUAL(0, app[0].peer_count);
    to_pairing(1);
    ms(1000);
    TEST_ASSERT_EQUAL(1, app[0].peer_count);
    press1(1);
    TEST_ASSERT_EQUAL(SCR_MENU, app[1].screen);
    ms(PEER_EXPIRE_MS + 1000u);
    TEST_ASSERT_EQUAL(0, app[0].peer_count);
}

static void test_other_protocol_versions_are_hidden(void)
{
    air.nodes[1].self.version = PROTO_VERSION + 1u;
    to_pairing(0);
    to_pairing(1);
    ms(2000);
    TEST_ASSERT_EQUAL(0, app[0].peer_count);
}

static void test_game_starts_only_after_both_said_yes(void)
{
    pair_ann_and_ben();
    TEST_ASSERT_EQUAL_STRING("ANN", app[1].opponent.name);
    press0(0);
    ms(2000);
    TEST_ASSERT_EQUAL(SCR_CONFIRM, app[0].screen);
    TEST_ASSERT_EQUAL(SCR_CONFIRM, app[1].screen);
    TEST_ASSERT_EQUAL(ANSWER_YES, app[1].their_answer);
    press0(1);
    ms(300);
    TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
    TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
    TEST_ASSERT_EQUAL(0, app[0].side);
    TEST_ASSERT_EQUAL(1, app[1].side);
}

static void test_no_returns_both_to_pairing(void)
{
    pair_ann_and_ben();
    press0(0);
    slide(1, 300u);
    press0(1); /* NO */
    ms(500);
    TEST_ASSERT_EQUAL(SCR_PAIRING, app[0].screen);
    TEST_ASSERT_EQUAL(SCR_PAIRING, app[1].screen);
    TEST_ASSERT_EQUAL_STRING("BEN SAID NO", app[0].notice);
    ms(1000);
    TEST_ASSERT_EQUAL(1, app[0].peer_count); /* visible again */
    select_peer(0, "BEN");
    press0(0);
    ms(1000);
    TEST_ASSERT_EQUAL(SCR_CONFIRM, app[1].screen); /* and can be asked again */
}

static void test_unreachable_peer_gives_up_with_a_notice(void)
{
    air.nodes[1].unreachable = true;
    to_pairing(0);
    to_pairing(1);
    ms(1000);
    press0(0);
    ms(PICK_TIMEOUT_MS + 500u);
    TEST_ASSERT_EQUAL(SCR_PAIRING, app[0].screen);
    TEST_ASSERT_EQUAL_STRING("NO REPLY: BEN", app[0].notice);
}

static void test_both_picking_each_other_still_meet(void)
{
    for (int skew = 0; skew < 12; skew++)
    {
        setUp();
        to_pairing(0);
        to_pairing(1);
        ms(1000);
        in[0].btn0 = true;
        frames(skew);
        in[1].btn0 = true;
        frames(2);
        in[0].btn0 = in[1].btn0 = false;
        ms(8000);
        TEST_ASSERT_EQUAL(CONN_OPEN, app[0].conn);
        TEST_ASSERT_EQUAL(CONN_OPEN, app[1].conn);
        TEST_ASSERT_TRUE(app[0].initiator != app[1].initiator);
        press0(0);
        press0(1);
        ms(500);
        TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
        TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
    }
}

static void test_third_player_cannot_break_into_a_session(void)
{
    pair_ann_and_ben();
    to_pairing(2);
    ms(1000);
    TEST_ASSERT_EQUAL(0, app[2].peer_count);
    TEST_ASSERT_EQUAL(CONN_OPEN, app[0].conn);
}

/* ---- Co-op match ---- */

static void check_in_sync(void)
{
    if ((app[0].pong.phase == PHASE_PLAY) && (app[1].pong.phase == PHASE_PLAY) &&
        ((app[0].pong.vy > 0) == (app[1].pong.vy > 0)))
    {
        /* Latency is up to ~60 ms, and the ball flies at most 7 px/tick. */
        TEST_ASSERT_INT_WITHIN(Q8(60), app[0].pong.ball_y, app[1].pong.ball_y);
    }
}

static void run_full_match(uint8_t loss, uint16_t latency, uint16_t jitter)
{
    air.loss_percent = loss;
    air.latency_ms = latency;
    air.jitter_ms = jitter;
    start_coop();
    autopilot = true;
    int f = 0;
    for (; (f < 60 * 60 * 20) && (app[0].pong.phase != PHASE_OVER); f++)
    {
        frames(1);
        check_in_sync();
        TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
        TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
    }
    ms(500);
    TEST_ASSERT_EQUAL(PHASE_OVER, app[0].pong.phase);
    TEST_ASSERT_EQUAL(PHASE_OVER, app[1].pong.phase);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(app[0].pong.score, app[1].pong.score, 2);
    /* Both played for real: a guest whose paddle did not work would lose 7:0 quickly. */
    TEST_ASSERT_GREATER_THAN(30 * 60, f);
}

static void test_match_on_a_good_radio(void)
{
    run_full_match(0u, 10u, 0u);
}
static void test_match_with_loss_and_reordering(void)
{
    run_full_match(20u, 15u, 60u);
    TEST_ASSERT_GREATER_THAN(100, air.lost);
}

static void test_guest_controls_own_side_and_sees_itself_at_the_bottom(void)
{
    static uint8_t frame[SCREEN_W * SCREEN_H];
    start_coop();
    in[1].slider_active = true;
    in[1].slider = 0u; /* guest's left = world right */
    ms(1000);
    TEST_ASSERT_EQUAL(Q8(PADDLE_MAX_X), app[1].pong.paddle[1]);
    TEST_ASSERT_EQUAL(Q8(PADDLE_MAX_X), app[0].pong.paddle[1]); /* the host knows */
    render_app(&app[1], frame);
    TEST_ASSERT_EQUAL(COL_ACCENT, frame[((SCREEN_H - PADDLE_INSET - 2) * SCREEN_W) + 5]);
}

static void test_leaving_ends_the_match_for_both(void)
{
    start_coop();
    press1(1);
    ms(500);
    slide(1, 300u);
    press0(1);
    ms(500);
    TEST_ASSERT_EQUAL(SCR_MENU, app[1].screen);
    TEST_ASSERT_EQUAL(SCR_PAIRING, app[0].screen);
    TEST_ASSERT_EQUAL_STRING("BEN LEFT", app[0].notice);
    TEST_ASSERT_EQUAL(CONN_NONE, app[1].conn);
}

static void both_paused(bool paused)
{
    TEST_ASSERT_EQUAL(paused, app_paused(&app[0]));
    TEST_ASSERT_EQUAL(paused, app_paused(&app[1]));
}

static void test_either_player_pauses_and_either_resumes(void)
{
    for (int who = 0; who < 4; who++)
    {
        const int pauser = who & 1;
        const int resumer = who >> 1;
        setUp();
        start_coop();
        ms(3000);
        press1(pauser);
        ms(500);
        both_paused(true);
        TEST_ASSERT_TRUE(app[pauser].pause_mine);
        TEST_ASSERT_FALSE(app[1 - pauser].pause_mine);
        const int32_t y = app[0].pong.ball_y;
        ms(3u * PLAY_TIMEOUT_MS); /* a long pause is not a lost connection */
        both_paused(true);
        TEST_ASSERT_EQUAL(y, app[0].pong.ball_y);
        TEST_ASSERT_INT_WITHIN(4, y, app[1].pong.ball_y);
        press0(resumer);
        ms(500);
        both_paused(false);
        ms(RESUME_HOLD_MS);
        TEST_ASSERT_TRUE(y != app[0].pong.ball_y);
    }
}

static void test_pause_agrees_despite_loss_and_simultaneous_presses(void)
{
    for (uint32_t seed = 1u; seed <= 40u; seed++)
    {
        setUp();
        start_coop();
        air.rng = seed;
        air.loss_percent = 50u;
        air.jitter_ms = 60u;
        for (int round = 0; round < 6; round++)
        {
            /* Both press BTN1 up to ~100 ms apart. */
            in[0].btn1 = true;
            frames((int)((seed + (uint32_t)round) % 7u));
            in[1].btn1 = true;
            frames(2);
            in[0].btn1 = in[1].btn1 = false;
            ms(1500);
            TEST_ASSERT_EQUAL(app_paused(&app[0]), app_paused(&app[1]));
            TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
            TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
        }
    }
}

static void test_match_ends_when_the_peer_vanishes_during_pause(void)
{
    /* Silence (out of range, switched off). */
    start_coop();
    press1(0);
    ms(500);
    both_paused(true);
    air.blackout = true;
    ms(PLAY_TIMEOUT_MS + 300u);
    for (int i = 0; i < 2; i++)
    {
        TEST_ASSERT_EQUAL(SCR_PAIRING, app[i].screen);
        TEST_ASSERT_EQUAL_STRING("CONNECTION LOST", app[i].notice);
        TEST_ASSERT_FALSE(app_paused(&app[i]));
    }

    /* The radio reports the loss itself. */
    setUp();
    start_coop();
    press1(1);
    ms(500);
    both_paused(true);
    app[1].link.ops->disconnect(app[1].link.ctx);
    ms(200);
    TEST_ASSERT_EQUAL(SCR_PAIRING, app[0].screen);
    TEST_ASSERT_EQUAL_STRING("CONNECTION LOST", app[0].notice);
}

static void test_silent_radio_times_out_on_both_sides(void)
{
    start_coop();
    ms(3000);
    air.blackout = true;
    ms(STALL_MS + REJOIN_MS - 500u);
    for (int i = 0; i < 2; i++)
    {
        TEST_ASSERT_TRUE(app_reconnecting(&app[i]));
    }
    ms(1000);
    for (int i = 0; i < 2; i++)
    {
        TEST_ASSERT_EQUAL(SCR_PAIRING, app[i].screen);
        TEST_ASSERT_EQUAL_STRING("CONNECTION LOST", app[i].notice);
    }
    /* Nothing is left behind: the same two can start again. */
    air.blackout = false;
    ms(2000);
    select_peer(0, "BEN");
    press0(0);
    ms(1000);
    TEST_ASSERT_EQUAL(SCR_CONFIRM, app[1].screen);
}

static void both_reconnecting(bool expected)
{
    TEST_ASSERT_EQUAL(expected, app_reconnecting(&app[0]));
    TEST_ASSERT_EQUAL(expected, app_reconnecting(&app[1]));
}

static void test_match_continues_after_a_dropout(void)
{
    /* 1 s: the link survives. Longer: it is replaced. */
    static const uint32_t lengths[] = {1000u, 2900u, 3100u, 5000u, 8000u, 9500u};
    for (size_t n = 0; n < (sizeof(lengths) / sizeof(lengths[0])); n++)
    {
        setUp();
        start_coop();
        ms(3000);
        app[0].pong.score[0] = 3u;
        ms(100);
        air.blackout = true;
        ms(STALL_MS + 100u);
        both_reconnecting(true);
        const pong_t frozen = app[0].pong;
        ms(lengths[n] - STALL_MS - 100u);
        TEST_ASSERT_EQUAL(frozen.ball_y, app[0].pong.ball_y);
        air.blackout = false;
        ms(900);
        both_reconnecting(false);
        TEST_ASSERT_EQUAL(frozen.ball_y, app[0].pong.ball_y); /* GET READY */
        for (int i = 0; i < 2; i++)
        {
            TEST_ASSERT_EQUAL(SCR_GAME, app[i].screen);
            TEST_ASSERT_EQUAL(i, app[i].side);
            TEST_ASSERT_EQUAL(CONN_OPEN, app[i].conn);
            TEST_ASSERT_GREATER_OR_EQUAL(3, app[i].pong.score[0]);
        }
        autopilot = true;
        ms(5000);
        check_in_sync();
        TEST_ASSERT_TRUE(frozen.ball_y != app[0].pong.ball_y);
        both_reconnecting(false);
    }
}

static void test_reported_link_loss_is_redialed_at_once(void)
{
    for (int who = 0; who < 2; who++)
    {
        setUp();
        start_coop();
        ms(3000);
        air.nodes[0].peer = -1; /* cut, both radios report it */
        air.nodes[1].peer = -1;
        for (int i = 0; i < 2; i++)
        {
            air.nodes[i].events[(air.nodes[i].head + air.nodes[i].count++) % AIR_EVENTS] =
                (link_event_t){.type = LINK_EV_DISCONNECTED};
        }
        frames(1);
        both_reconnecting(true);
        if (who == 1)
        {
            air.nodes[1].unreachable = true;
            ms(5000);
            both_reconnecting(true);
        }
        air.nodes[1].unreachable = false;
        ms(1000);
        both_reconnecting(false);
        TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
        TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
    }
}

static void test_exit_while_reconnecting(void)
{
    for (int leaver = 0; leaver < 2; leaver++)
    {
        setUp();
        start_coop();
        ms(3000);
        air.blackout = true;
        ms(4000);
        press1(leaver);
        TEST_ASSERT_EQUAL(SCR_MENU, app[leaver].screen);
        TEST_ASSERT_EQUAL(CONN_NONE, app[leaver].conn);
        air.blackout = false;
        ms(REJOIN_MS);
        TEST_ASSERT_EQUAL(SCR_PAIRING, app[1 - leaver].screen);
        TEST_ASSERT_EQUAL(SCR_MENU, app[leaver].screen);
        TEST_ASSERT_EQUAL(CONN_NONE, app[leaver].conn);
    }
}

static void test_pause_that_the_peer_never_heard_of(void)
{
    /* The pause ends the match on one side while the other one tries to reconnect. */
    for (int pauser = 0; pauser < 2; pauser++)
    {
        setUp();
        start_coop();
        ms(3000);
        air.blackout = true;
        press1(pauser);
        TEST_ASSERT_TRUE(app_paused(&app[pauser]));
        ms(PLAY_TIMEOUT_MS + 300u);
        TEST_ASSERT_EQUAL(SCR_PAIRING, app[pauser].screen);
        TEST_ASSERT_TRUE(app_reconnecting(&app[1 - pauser]));
        air.blackout = false;
        ms(1500);
        if (pauser == 1)
        {
            /* The host dials and is told that it is over. */
            TEST_ASSERT_EQUAL(SCR_PAIRING, app[0].screen);
            TEST_ASSERT_EQUAL_STRING("BEN LEFT", app[0].notice);
        }
        else
        {
            /* The host may pick the waiting guest again: a new invitation. */
            select_peer(0, "BEN");
            press0(0);
            ms(800);
            TEST_ASSERT_EQUAL(SCR_CONFIRM, app[1].screen);
            press0(0);
            press0(1);
            ms(500);
            TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
            TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
        }
    }
}

static void test_stranger_cannot_take_over_a_waiting_guest(void)
{
    to_pairing(2);
    start_coop();
    ms(3000);
    air.blackout = true;
    ms(4000);
    air.nodes[1].unreachable = true; /* for ANN's dialing; CAT gets in first */
    air.blackout = false;
    ms(700);
    air.nodes[1].unreachable = false;
    select_peer(2, "BEN");
    press0(2);
    ms(4000);
    TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
    TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
    both_reconnecting(false);
    TEST_ASSERT_EQUAL_STRING("ANN", app[1].opponent.name);
}

static void test_start_survives_loss_of_any_packets_around_yes(void)
{
    for (uint32_t seed = 1u; seed <= 40u; seed++)
    {
        setUp();
        air.rng = seed;
        air.loss_percent = 50u;
        pair_ann_and_ben();
        press0(0);
        press0(1);
        ms(2500);
        TEST_ASSERT_EQUAL(SCR_GAME, app[0].screen);
        TEST_ASSERT_EQUAL(SCR_GAME, app[1].screen);
    }
}

/* ---- The simulated world used on the board ---- */

static sim_world_t world;
static app_t me;
static input_t mine;

static void world_ms(uint32_t t)
{
    for (uint32_t end = now + t; (int32_t)(end - now) > 0;)
    {
        now += FRAME_MS;
        sim_tick(&world, now);
        app_tick(&me, &mine, now);
    }
}
static void world_press0(void)
{
    mine.btn0 = true;
    world_ms(40);
    mine.btn0 = false;
    world_ms(40);
}
static void world_start(void)
{
    memset(&mine, 0, sizeof(mine));
    sim_init(&world, 5u, now);
    app_init(&me, world.player, 6u, now);
    me.menu_sel = 1u;
    world_press0();
    world_ms(4000);
}
static void world_pick(int row)
{
    while (me.peer_sel != row)
    {
        mine.slider_active = true;
        mine.slider = (row > me.peer_sel) ? 300u : 0u;
        world_ms(50);
        mine.slider_active = false;
        world_ms(50);
    }
    world_press0();
}

static void test_simulated_players_accept_decline_and_ignore(void)
{
    world_start();
    TEST_ASSERT_EQUAL(4, me.peer_count);
    TEST_ASSERT_EQUAL_STRING("SIM-ALICE", me.peers[0].info.name);
    TEST_ASSERT_EQUAL_STRING("SIM-DAVE", me.peers[3].info.name);

    world_pick(2); /* CAROL */
    world_ms(3500);
    TEST_ASSERT_EQUAL(SCR_PAIRING, me.screen);
    TEST_ASSERT_EQUAL_STRING("SIM-CAROL SAID NO", me.notice);

    world_ms(500);
    world_pick(0); /* ALICE */
    world_ms(600);
    world_press0();
    world_ms(3000);
    TEST_ASSERT_EQUAL(SCR_GAME, me.screen);
    world_ms(9500);
    TEST_ASSERT_TRUE(app_reconnecting(&me)); /* ALICE's radio drops out once... */
    world_ms(5000);
    TEST_ASSERT_FALSE(app_reconnecting(&me)); /* ...and comes back */
    TEST_ASSERT_EQUAL(SCR_GAME, me.screen);
    ai_t ai;
    ai_init(&ai, 3u, Q8(4), Q8(36));
    for (int i = 0; (i < 60 * 60 * 20) && (me.pong.phase != PHASE_OVER); i++)
    {
        bot_play(&me, &ai, &mine);
        world_ms(FRAME_MS);
    }
    TEST_ASSERT_EQUAL(PHASE_OVER, me.pong.phase);
    TEST_ASSERT_GREATER_THAN(0, me.pong.score[0]);
}

static void test_simulated_player_invites_us(void)
{
    world_start();
    world_ms(16000);
    TEST_ASSERT_EQUAL(SCR_CONFIRM, me.screen);
    TEST_ASSERT_EQUAL_STRING("SIM-BOB", me.opponent.name);
    TEST_ASSERT_FALSE(me.initiator);
    world_press0();
    world_ms(3000);
    TEST_ASSERT_EQUAL(SCR_GAME, me.screen);
    TEST_ASSERT_EQUAL(1, me.side);
    world_ms(9000);
    TEST_ASSERT_TRUE(app_paused(&me)); /* BOB pauses once... */
    TEST_ASSERT_FALSE(me.pause_mine);
    world_ms(4500);
    TEST_ASSERT_FALSE(app_paused(&me)); /* ...and resumes */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_menu_navigation_like_micro_doom);
    RUN_TEST(test_single_player_runs_to_the_end_and_again);
    RUN_TEST(test_difficulty_is_chosen_and_remembered);
    RUN_TEST(test_finger_left_on_the_slider_does_not_change_the_difficulty);
    RUN_TEST(test_slider_drives_paddle_wall_to_wall_and_release_holds);
    RUN_TEST(test_game_speed_is_60_ticks_per_second);
    RUN_TEST(test_pause_freezes_the_match_until_resumed);
    RUN_TEST(test_exit_from_pause);
    RUN_TEST(test_finger_left_on_the_slider_does_not_select_exit);
    RUN_TEST(test_peers_are_sorted_by_signal_strength);
    RUN_TEST(test_only_pairing_devices_are_listed_and_they_expire);
    RUN_TEST(test_other_protocol_versions_are_hidden);
    RUN_TEST(test_game_starts_only_after_both_said_yes);
    RUN_TEST(test_no_returns_both_to_pairing);
    RUN_TEST(test_unreachable_peer_gives_up_with_a_notice);
    RUN_TEST(test_both_picking_each_other_still_meet);
    RUN_TEST(test_third_player_cannot_break_into_a_session);
    RUN_TEST(test_match_on_a_good_radio);
    RUN_TEST(test_match_with_loss_and_reordering);
    RUN_TEST(test_guest_controls_own_side_and_sees_itself_at_the_bottom);
    RUN_TEST(test_leaving_ends_the_match_for_both);
    RUN_TEST(test_either_player_pauses_and_either_resumes);
    RUN_TEST(test_pause_agrees_despite_loss_and_simultaneous_presses);
    RUN_TEST(test_match_ends_when_the_peer_vanishes_during_pause);
    RUN_TEST(test_silent_radio_times_out_on_both_sides);
    RUN_TEST(test_match_continues_after_a_dropout);
    RUN_TEST(test_reported_link_loss_is_redialed_at_once);
    RUN_TEST(test_exit_while_reconnecting);
    RUN_TEST(test_pause_that_the_peer_never_heard_of);
    RUN_TEST(test_stranger_cannot_take_over_a_waiting_guest);
    RUN_TEST(test_start_survives_loss_of_any_packets_around_yes);
    RUN_TEST(test_simulated_players_accept_decline_and_ignore);
    RUN_TEST(test_simulated_player_invites_us);
    return UNITY_END();
}
