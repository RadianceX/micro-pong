/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief The complete game as a shared library, so that a PC can be the second player over real
 *        Bluetooth. Python (pc_peer.py) is the radio; the player is a small script plus the AI.
 */
#include <string.h>

#include "app.h"
#include "sim_peer.h"

#define QUEUE_LEN (64u)

static app_t app;
static ai_t ai;
static link_peer_t self_info;
static link_event_t events[QUEUE_LEN];
static unsigned ev_head, ev_tail;
static uint8_t out[QUEUE_LEN][PROTO_MAX_LEN];
static uint8_t out_len[QUEUE_LEN];
static unsigned out_head, out_tail;
static int discovering, dial, hangup;
static uint32_t dial_deadline, clock_now, next_press;
static bool inviting, accepting;
static uint32_t pause_after; /* ms into the match, 0: never */

static link_status_t op_status(void *c)
{
    (void)c;
    return LINK_READY;
}
static void op_self(void *c, link_peer_t *o)
{
    (void)c;
    *o = self_info;
}
static void op_discover(void *c, bool on)
{
    (void)c;
    discovering = on;
}
static void op_connect(void *c, const uint8_t addr[6], uint32_t timeout)
{
    (void)c;
    (void)addr; /* there is only one board */
    dial = 1;
    dial_deadline = clock_now + timeout;
}
static void op_disconnect(void *c)
{
    (void)c;
    dial = 0;
    hangup = 1;
}
static bool op_send(void *c, const uint8_t *data, size_t len)
{
    (void)c;
    if ((out_head - out_tail) >= QUEUE_LEN)
    {
        return false;
    }
    memcpy(out[out_head % QUEUE_LEN], data, len);
    out_len[out_head++ % QUEUE_LEN] = (uint8_t)len;
    return true;
}
static bool op_poll(void *c, link_event_t *ev)
{
    (void)c;
    if (ev_head == ev_tail)
    {
        return false;
    }
    *ev = events[ev_tail++ % QUEUE_LEN];
    return true;
}
static void push(const link_event_t *ev)
{
    if ((ev_head - ev_tail) < QUEUE_LEN)
    {
        events[ev_head++ % QUEUE_LEN] = *ev;
    }
}

void peer_init(const uint8_t addr[6], const char *name, int invite, int accept, uint32_t pause_ms,
               uint32_t now)
{
    static const link_ops_t ops = {"PC",       op_status,     op_self, op_discover,
                                   op_connect, op_disconnect, op_send, op_poll};
    memcpy(self_info.addr, addr, 6);
    strncpy(self_info.name, name, PROTO_NAME_LEN - 1);
    self_info.version = PROTO_VERSION;
    inviting = invite != 0;
    accepting = accept != 0;
    pause_after = pause_ms;
    clock_now = now;
    ai_init(&ai, now, Q8(4), Q8(30));
    app_init(&app, (link_t){&ops, NULL}, now, now);
}

/**
 * @brief type: link_event_type_t. addr is used by PEER and CONNECTED, data by PACKET.
 */
void peer_event(int type, const uint8_t addr[6], const char *name, int rssi, int initiator,
                const uint8_t *data, int len)
{
    link_event_t ev = {.type = (uint8_t)type, .initiator = initiator != 0};
    if (addr != NULL)
    {
        memcpy(ev.peer.addr, addr, 6);
    }
    if (name != NULL)
    {
        strncpy(ev.peer.name, name, PROTO_NAME_LEN - 1);
    }
    ev.peer.rssi = (int8_t)rssi;
    ev.peer.version = PROTO_VERSION;
    if ((type == LINK_EV_PACKET) && (len >= 0) && ((size_t)len <= PROTO_MAX_LEN))
    {
        memcpy(ev.data, data, (size_t)len);
        ev.len = (uint8_t)len;
    }
    if (type == LINK_EV_CONNECTED)
    {
        dial = 0;
    }
    push(&ev);
}

void peer_tick(uint32_t now)
{
    input_t in = {0};
    clock_now = now;
    if (dial && ((int32_t)(now - dial_deadline) >= 0))
    {
        const link_event_t ev = {.type = LINK_EV_CONNECT_FAILED};
        dial = 0;
        push(&ev);
    }
    if ((app.screen == SCR_GAME) && (app.pong.phase != PHASE_OVER))
    {
        bot_play(&app, &ai, &in);
        if ((pause_after != 0u) && ((now - app.screen_since) > pause_after))
        {
            in.btn1 = true;
            pause_after = 0u;
        }
    }
    else if ((int32_t)(now - next_press) >= 0)
    {
        next_press = now + 300u;
        const uint32_t shown = now - app.screen_since;
        if (app.screen == SCR_MENU)
        {
            in.slider_active = (app.menu_sel == 0u);
            in.slider = SLIDER_MAX;
            in.btn0 = (app.menu_sel == 1u);
        }
        else if (app.screen == SCR_PAIRING)
        {
            in.btn0 = inviting && (app.peer_count > 0u) && (app.conn == CONN_NONE);
        }
        else if ((app.screen == SCR_CONFIRM) && (shown > 1500u) && (app.my_answer == ANSWER_NONE))
        {
            in.btn0 = accepting;
            in.btn1 = !accepting;
            inviting = false; /* once is enough */
        }
        else
        {
            in.btn0 = (app.screen == SCR_GAME) && (shown > 3000u);
        }
    }
    else
    {
        /* Between presses. */
    }
    app_tick(&app, &in, now);
}

int peer_take_packet(uint8_t *data)
{
    if (out_head == out_tail)
    {
        return 0;
    }
    const unsigned i = out_tail++ % QUEUE_LEN;
    memcpy(data, out[i], out_len[i]);
    return out_len[i];
}
/* connect() suspends discovery until it succeeds or fails (see link.h). */
int peer_discovering(void)
{
    return discovering && !dial;
}
int peer_dialing(void)
{
    return dial;
}
int peer_take_hangup(void)
{
    const int h = hangup;
    hangup = 0;
    return h;
}
int peer_screen(void)
{
    return (int)app.screen;
}
int peer_reconnecting(void)
{
    return app_reconnecting(&app);
}
int peer_paused(void)
{
    return app_paused(&app);
}
int peer_side(void)
{
    return app.side;
}
int peer_phase(void)
{
    return (int)app.pong.phase;
}
int peer_score(int side)
{
    return app.pong.score[side];
}
int peer_paddle(int side)
{
    return app.pong.paddle[side] / 256;
}
const char *peer_opponent(void)
{
    return app.opponent.name;
}
const char *peer_notice(void)
{
    return app.notice;
}
