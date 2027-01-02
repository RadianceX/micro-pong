/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Screens and co-op session.
 */
#include "app.h"

#include <stdio.h>
#include <string.h>

#include "timing.h"

#define TX_PERIOD_LOBBY  (100u)  /**< Between packets while answering. */
#define TX_PERIOD_PLAY   (30u)   /**< Every second frame of the board's 16 ms loop. */
#define SORT_PERIOD      (500u)  /**< Between two sortings of the list. */
#define NOTICE_MS        (3000u) /**< How long a notice stays. */
#define NAV_FIRST_REPEAT (500u)  /**< Hold a slider end this long to repeat. */
#define NAV_REPEAT       (250u)  /**< Between repeats. */
#define POPUP_GUARD_MS   (400u)  /**< A screen that opens by itself ignores buttons this long. */
#define CLOSING_REPEATS  (3u)    /**< Times the final packet is sent. */
#define MAX_CATCH_UP     (6u)    /**< Match ticks per frame at most. */
#define SLIDER_MARGIN    (30)    /**< Both walls are reachable before the slider's ends. */

/* Simultaneous picks: if both sides kept initiating, neither would be connectable. The device
 * with the higher address keeps trying; the lower one stays connectable in between. */
#define ATTEMPT_HIGH_MS (4000u) /**< Dialing time, higher address. */
#define ATTEMPT_LOW_MS  (2500u) /**< Dialing time, lower address. */
#define PAUSE_HIGH_MS   (200u)  /**< Pause between attempts, higher address. */
#define PAUSE_LOW_MS    (1500u) /**< Pause between attempts, lower address. */

/**
 * @brief Open a screen.
 */
static void go(app_t *a, screen_t screen)
{
    a->screen = screen;
    a->screen_since = a->now;
}

/**
 * @brief Show a message for a while: who and what are joined.
 */
static void notice(app_t *a, const char *who, const char *what)
{
    (void)snprintf(a->notice, sizeof(a->notice), "%s%s", who, what);
    a->notice_until = a->now + NOTICE_MS;
}

/* ---- Sending ---------------------------------------------------------------------------- */

/**
 * @brief Send a packet of this type with everything it may carry.
 */
static void send_packet(app_t *a, pkt_type_t type)
{
    a->tx_seq++;
    packet_t pkt = {.type = type, .seq = a->tx_seq};
    uint8_t buf[PROTO_MAX_LEN];
    pkt.answer = a->my_answer;
    pkt.paddle = a->pong.paddle[1];
    pkt.pause = a->pause_count;
    pkt.state = a->pong;
    (void)memcpy(pkt.name, a->self.name, sizeof(pkt.name));
    const size_t len = proto_encode(&pkt, buf);
    /* A refused packet is simply superseded by the next one. */
    (void)a->link.ops->send(a->link.ctx, buf, len);
}

/**
 * @brief End the session; the last word is repeated a few times because packets can be lost.
 */
static void close_session(app_t *a, pkt_type_t last_packet)
{
    if (a->conn == CONN_OPEN)
    {
        a->conn = CONN_CLOSING;
        a->closing_type = last_packet;
        a->closing_sends = CLOSING_REPEATS;
        a->next_tx = a->now;
    }
    else if ((a->conn == CONN_PICKING) || (a->conn == CONN_REJOINING))
    {
        a->link.ops->disconnect(a->link.ctx);
        a->conn = CONN_NONE;
    }
    else
    {
        /* Nothing open. */
    }
}

/**
 * @brief Hang up at once.
 */
static void drop_session(app_t *a)
{
    if (a->conn != CONN_NONE)
    {
        a->link.ops->disconnect(a->link.ctx);
        a->conn = CONN_NONE;
    }
}

/**
 * @brief Move a cursor within a list of count rows.
 */
static uint8_t move_sel(uint8_t sel, int step, uint8_t count)
{
    const int next = (int)sel + step;
    return ((next < 0) || (next >= (int)count)) ? sel : (uint8_t)next;
}

/* ---- Match ------------------------------------------------------------------------------ */

/**
 * @brief Begin a match. The side that picked the other one hosts it.
 */
static void start_match(app_t *a, bool coop)
{
    a->seed = (a->seed * 1664525u) + 1013904223u + a->now;
    a->coop = coop;
    a->side = (coop && !a->initiator) ? 1u : 0u;
    a->tick_acc = 0u;
    a->pause_count = 0u;
    a->stalled = false;
    a->resume_at = a->now;
    a->next_tx = a->now;
    pong_init(&a->pong, a->seed);
    ai_init_level(&a->ai, a->seed ^ 0x5A5A5A5Au, (ai_level_t)a->difficulty);
    go(a, SCR_GAME);
}

/**
 * @brief World x for a slider position, Q8.
 */
static int32_t slider_to_x(const app_t *a, uint16_t slider)
{
    const int32_t span = SLIDER_MAX - (2 * SLIDER_MARGIN);
    const int32_t x = Q8(PADDLE_MIN_X) +
                      (((int32_t)slider - SLIDER_MARGIN) * Q8(PADDLE_MAX_X - PADDLE_MIN_X)) / span;
    /* The guest sees the field rotated by 180 degrees. */
    return (a->side == 0u) ? x : (Q8(FIELD_W) - x);
}

uint16_t app_slider_for(const app_t *a, int32_t x)
{
    const int32_t span = SLIDER_MAX - (2 * SLIDER_MARGIN);
    const int32_t own = (a->side == 0u) ? x : (Q8(FIELD_W) - x);
    const int32_t s =
        SLIDER_MARGIN + ((own - Q8(PADDLE_MIN_X)) * span) / Q8(PADDLE_MAX_X - PADDLE_MIN_X);
    return (uint16_t)((s < 0) ? 0 : ((s > SLIDER_MAX) ? SLIDER_MAX : s));
}

/**
 * @brief Leave for another screen and tell the opponent.
 */
static void leave_match(app_t *a, screen_t next)
{
    if (a->coop)
    {
        close_session(a, PKT_BYE);
    }
    go(a, next);
}

bool app_paused(const app_t *a)
{
    return (a->screen == SCR_GAME) && (a->pong.phase != PHASE_OVER) &&
           ((a->pause_count & 1u) != 0u);
}

bool app_reconnecting(const app_t *a)
{
    return (a->screen == SCR_GAME) && a->coop && (a->pong.phase != PHASE_OVER) && a->stalled;
}

/**
 * @brief Freeze the match and start the countdown.
 */
static void stall(app_t *a)
{
    if (!a->stalled)
    {
        a->stalled = true;
        a->rejoin_deadline = a->now + REJOIN_MS;
    }
}

/**
 * @brief The opponent did not come back.
 */
static void lose_match(app_t *a)
{
    drop_session(a);
    notice(a, "CONNECTION LOST", "");
    go(a, SCR_PAIRING);
}

/**
 * @brief The link is gone. A running match waits for it; a paused one ends.
 */
static void on_link_lost(app_t *a)
{
    if (a->pong.phase == PHASE_OVER)
    {
        drop_session(a); /* the final score stays on screen */
    }
    else if (app_paused(a))
    {
        lose_match(a);
    }
    else
    {
        stall(a);
        drop_session(a);
        a->conn = CONN_REJOINING;
        a->attempting = false;
        a->discovering = false;
        a->next_attempt = a->now;
    }
}

/**
 * @brief Take over a new pause count, from our buttons or from the opponent.
 */
static void set_pause_count(app_t *a, uint8_t count, bool mine)
{
    const bool was_paused = app_paused(a);
    a->pause_count = count;
    if (app_paused(a) && !was_paused)
    {
        a->pause_mine = mine;
        a->pause_sel = 0u;
        a->pause_since = a->now;
        a->nav_locked = true; /* the finger is still where it steered the paddle */
    }
    else if (!app_paused(a) && was_paused)
    {
        a->resume_at = a->now + RESUME_HOLD_MS;
    }
    else
    {
        /* Same state as before. */
    }
}

/**
 * @return false when the player left the match.
 */
static bool tick_pause(app_t *a, int nav, bool press0, bool press1)
{
    if (!app_paused(a))
    {
        if (press1 && (a->pong.phase != PHASE_OVER))
        {
            set_pause_count(a, (uint8_t)(a->pause_count + 1u), true);
        }
        return true;
    }
    a->pause_sel = move_sel(a->pause_sel, nav, 2u);
    if (!time_reached(a->now, a->pause_since + POPUP_GUARD_MS))
    {
        return true;
    }
    if (press0 && (a->pause_sel == 1u))
    {
        leave_match(a, SCR_MENU);
        return false;
    }
    if (press0 || press1)
    {
        set_pause_count(a, (uint8_t)(a->pause_count + 1u), true);
    }
    return true;
}

/**
 * @brief One frame of a match: menus on top of it, time, and packets.
 */
static void tick_match(app_t *a, const input_t *in, uint32_t dt, int nav, bool press0, bool press1)
{
    if (a->pong.phase == PHASE_OVER)
    {
        if (time_reached(a->now, a->screen_since + POPUP_GUARD_MS))
        {
            if (press0 && a->coop)
            {
                leave_match(a, SCR_PAIRING);
                return;
            }
            if (press0)
            {
                start_match(a, false);
                return;
            }
            if (press1)
            {
                leave_match(a, SCR_MENU);
                return;
            }
        }
    }
    else if (app_reconnecting(a))
    {
        if (press1)
        {
            leave_match(a, SCR_MENU);
            return;
        }
    }
    else if (!tick_pause(a, nav, press0, press1))
    {
        return;
    }
    else
    {
        /* Play on. */
    }

    /* Without a finger the paddle stays where it was sent. */
    if (in->slider_active && !app_paused(a))
    {
        pong_set_target(&a->pong, a->side, slider_to_x(a, in->slider));
    }

    /* One tick is 50/3 ms. */
    const bool frozen = app_paused(a) || app_reconnecting(a) || !time_reached(a->now, a->resume_at);
    a->tick_acc = frozen ? 0u : (a->tick_acc + (dt * 3u));
    uint32_t steps = a->tick_acc / 50u;
    a->tick_acc %= 50u;
    steps = (steps > MAX_CATCH_UP) ? MAX_CATCH_UP : steps;
    for (; steps > 0u; steps--)
    {
        const pong_phase_t before = a->pong.phase;
        if (!a->coop)
        {
            pong_set_target(&a->pong, 1, ai_step(&a->ai, &a->pong, 1));
        }
        pong_step(&a->pong, a->side == 0u);
        if ((a->pong.phase == PHASE_OVER) && (before != PHASE_OVER))
        {
            a->screen_since = a->now;
        }
    }

    if (app_reconnecting(a) && time_reached(a->now, a->rejoin_deadline))
    {
        lose_match(a);
    }
    else if (a->coop && (a->conn == CONN_OPEN))
    {
        if (time_reached(a->now, a->last_rx + PLAY_TIMEOUT_MS))
        {
            on_link_lost(a);
            return;
        }
        if (time_reached(a->now, a->last_rx + STALL_MS) && !app_paused(a))
        {
            stall(a);
        }
        if (time_reached(a->now, a->next_tx))
        {
            a->next_tx = a->now + TX_PERIOD_PLAY;
            send_packet(a, (a->side == 0u) ? PKT_STATE : PKT_INPUT);
        }
    }
    else
    {
        /* Single player, or no link at the moment. */
    }
}

/* ---- Peer list -------------------------------------------------------------------------- */

/**
 * @brief Add or update a device that advertised.
 */
static void see_peer(app_t *a, const link_peer_t *peer)
{
    if (peer->version != PROTO_VERSION)
    {
        return;
    }
    app_peer_t *slot = NULL;
    for (uint8_t i = 0u; i < a->peer_count; i++)
    {
        if (memcmp(a->peers[i].info.addr, peer->addr, sizeof(peer->addr)) == 0)
        {
            slot = &a->peers[i];
            break;
        }
    }
    if (slot != NULL)
    {
        slot->rssi_q4 =
            (int16_t)(slot->rssi_q4 + ((((int16_t)peer->rssi * 16) - slot->rssi_q4) / 4));
        (void)memcpy(slot->info.name, peer->name, sizeof(slot->info.name));
    }
    else
    {
        if (a->peer_count < APP_MAX_PEERS)
        {
            slot = &a->peers[a->peer_count];
            a->peer_count++;
        }
        else if (peer->rssi > a->peers[APP_MAX_PEERS - 1u].info.rssi)
        {
            slot = &a->peers[APP_MAX_PEERS - 1u]; /* sorted, so this is the weakest */
        }
        else
        {
            return;
        }
        slot->info = *peer;
        slot->rssi_q4 = (int16_t)((int16_t)peer->rssi * 16);
        a->next_sort = a->now;
    }
    slot->last_seen = a->now;
}

/**
 * @brief Drop silent peers and sort by signal. The cursor follows the peer, not the row.
 */
static void refresh_peers(app_t *a)
{
    if (!time_reached(a->now, a->next_sort))
    {
        return;
    }
    a->next_sort = a->now + SORT_PERIOD;

    uint8_t selected[6] = {0};
    const bool had_selection = a->peer_sel < a->peer_count;
    if (had_selection)
    {
        (void)memcpy(selected, a->peers[a->peer_sel].info.addr, sizeof(selected));
    }

    uint8_t kept = 0u;
    for (uint8_t i = 0u; i < a->peer_count; i++)
    {
        if (!time_reached(a->now, a->peers[i].last_seen + PEER_EXPIRE_MS))
        {
            app_peer_t entry = a->peers[i];
            entry.info.rssi = (int8_t)(entry.rssi_q4 / 16);
            uint8_t at = kept;
            kept++;
            while ((at > 0u) && (a->peers[at - 1u].info.rssi < entry.info.rssi))
            {
                a->peers[at] = a->peers[at - 1u];
                at--;
            }
            a->peers[at] = entry;
        }
    }
    a->peer_count = kept;

    for (uint8_t i = 0u; had_selection && (i < kept); i++)
    {
        if (memcmp(a->peers[i].info.addr, selected, sizeof(selected)) == 0)
        {
            a->peer_sel = i;
            return;
        }
    }
    if (a->peer_sel >= kept)
    {
        a->peer_sel = (kept > 0u) ? (uint8_t)(kept - 1u) : 0u;
    }
}

/* ---- Session ---------------------------------------------------------------------------- */

/**
 * @brief Ask the player: play together?
 */
static void open_confirm(app_t *a)
{
    a->my_answer = ANSWER_NONE;
    a->their_answer = ANSWER_NONE;
    a->confirm_sel = 0u;
    go(a, SCR_CONFIRM);
}

/**
 * @brief Invite a device.
 */
static void pick_peer(app_t *a, const link_peer_t *peer)
{
    a->opponent = *peer;
    a->conn = CONN_PICKING;
    a->attempting = false;
    a->next_attempt = a->now;
    a->pick_deadline = a->now + PICK_TIMEOUT_MS;
    open_confirm(a);
}

/**
 * @brief Dial the picked device until it answers or time is up.
 */
static void tick_picking(app_t *a)
{
    if (time_reached(a->now, a->pick_deadline))
    {
        drop_session(a);
        notice(a, "NO REPLY: ", a->opponent.name);
        go(a, SCR_PAIRING);
    }
    else if (!a->attempting && time_reached(a->now, a->next_attempt))
    {
        const bool high = memcmp(a->self.addr, a->opponent.addr, sizeof(a->self.addr)) > 0;
        a->attempting = true;
        a->link.ops->connect(a->link.ctx, a->opponent.addr,
                             high ? ATTEMPT_HIGH_MS : ATTEMPT_LOW_MS);
    }
    else
    {
        /* Waiting. */
    }
}

/**
 * @brief A connection was made, by us or by somebody else.
 */
static void on_connected(app_t *a, const link_event_t *ev)
{
    const bool picked_them = ((a->conn == CONN_PICKING) || (a->conn == CONN_REJOINING)) &&
                             (memcmp(ev->peer.addr, a->opponent.addr, sizeof(ev->peer.addr)) == 0);
    if (!picked_them)
    {
        const bool free_to_answer = (a->screen == SCR_PAIRING) && (a->conn == CONN_NONE);
        if (!free_to_answer)
        {
            /* Not someone we want now. If we were dialing, the retry schedule goes on. */
            a->link.ops->disconnect(a->link.ctx);
            a->discovering = false;
            a->attempting = false;
            a->next_attempt = a->now + PAUSE_HIGH_MS;
            return;
        }
        a->opponent = ev->peer;
        a->opponent.name[0] = '\0';
        a->my_answer = ANSWER_NONE;
        a->their_answer = ANSWER_NONE;
    }
    a->conn = CONN_OPEN;
    a->initiator = ev->initiator;
    a->discovering = false;
    a->last_rx = a->now;
    a->next_tx = a->now;
    a->tx_seq = 0u;
    a->rx_any = false;
}

/**
 * @brief The other side or the radio ended the connection.
 */
static void on_disconnected(app_t *a)
{
    const conn_t was = a->conn;
    if (was == CONN_REJOINING)
    {
        return; /* the old link, which we gave up already */
    }
    if ((was == CONN_OPEN) && (a->screen == SCR_GAME))
    {
        on_link_lost(a);
        return;
    }
    a->conn = CONN_NONE;
    a->discovering = false;
    if (was != CONN_OPEN)
    {
        return;
    }
    if (a->screen == SCR_CONFIRM)
    {
        notice(a, "CONNECTION LOST", "");
        go(a, SCR_PAIRING);
    }
}

/**
 * @brief The opponent's answer so far.
 */
static void on_lobby(app_t *a, const packet_t *pkt)
{
    (void)memcpy(a->opponent.name, pkt->name, sizeof(a->opponent.name));
    const bool new_invitation = app_reconnecting(a) && (pkt->answer == ANSWER_NONE);
    if ((a->screen == SCR_PAIRING) || new_invitation)
    {
        /* Somebody picked us. In a stalled match: they gave it up and want to start again. */
        open_confirm(a);
    }
    if (a->screen != SCR_CONFIRM)
    {
        return;
    }
    if (pkt->answer == ANSWER_NO)
    {
        drop_session(a);
        notice(a, a->opponent.name, " SAID NO");
        go(a, SCR_PAIRING);
    }
    else if (pkt->answer == ANSWER_YES)
    {
        a->their_answer = ANSWER_YES;
    }
    else
    {
        /* Still thinking. */
    }
}

/**
 * @brief The opponent left.
 */
static void on_bye(app_t *a)
{
    drop_session(a);
    if (a->screen == SCR_CONFIRM)
    {
        notice(a, a->opponent.name, " LEFT");
        go(a, SCR_PAIRING);
    }
    else if ((a->screen == SCR_GAME) && (a->pong.phase != PHASE_OVER))
    {
        notice(a, a->opponent.name, " LEFT");
        go(a, SCR_PAIRING);
    }
    else
    {
        /* After the final score a goodbye changes nothing on screen. */
    }
}

/**
 * @brief Check a packet and act on it.
 */
static void on_packet(app_t *a, const link_event_t *ev)
{
    packet_t pkt;
    if ((a->conn != CONN_OPEN) || !proto_decode(ev->data, ev->len, &pkt))
    {
        return;
    }
    if (a->rx_any && ((int16_t)(uint16_t)(pkt.seq - a->rx_seq) <= 0))
    {
        return; /* Duplicate or overtaken. */
    }
    a->rx_any = true;
    a->rx_seq = pkt.seq;
    a->last_rx = a->now;

    const bool match_packet = (pkt.type == PKT_STATE) || (pkt.type == PKT_INPUT);
    if (match_packet && (a->screen == SCR_CONFIRM) && (a->my_answer == ANSWER_YES))
    {
        /* They already saw both answers; their last LOBBY was lost. */
        start_match(a, true);
    }
    if (match_packet && (a->screen == SCR_PAIRING))
    {
        /* They try to continue a match that already ended here. */
        close_session(a, PKT_BYE);
        return;
    }
    if (match_packet && app_reconnecting(a))
    {
        a->stalled = false;
        a->resume_at = a->now + RESUME_HOLD_MS;
    }

    if (pkt.type == PKT_LOBBY)
    {
        on_lobby(a, &pkt);
    }
    else if (pkt.type == PKT_BYE)
    {
        on_bye(a);
    }
    else if ((a->screen == SCR_GAME) && a->coop)
    {
        if ((int8_t)(uint8_t)(pkt.pause - a->pause_count) > 0)
        {
            set_pause_count(a, pkt.pause, false);
        }
        if ((pkt.type == PKT_STATE) && (a->side == 1u))
        {
            const pong_phase_t before = a->pong.phase;
            proto_apply_state(&pkt.state, &a->pong);
            if ((a->pong.phase == PHASE_OVER) && (before != PHASE_OVER))
            {
                a->screen_since = a->now;
            }
        }
        else if ((pkt.type == PKT_INPUT) && (a->side == 0u))
        {
            pong_set_target(&a->pong, 1, pkt.paddle);
        }
        else
        {
            /* A packet for the other role. */
        }
    }
    else
    {
        /* Not playing. */
    }
}

/**
 * @brief Handle all waiting radio events.
 */
static void poll_link(app_t *a)
{
    link_event_t ev;
    while (a->link.ops->poll(a->link.ctx, &ev))
    {
        switch (ev.type)
        {
        case LINK_EV_PEER:
            if (a->screen == SCR_PAIRING)
            {
                see_peer(a, &ev.peer);
            }
            break;
        case LINK_EV_CONNECTED:
            on_connected(a, &ev);
            break;
        case LINK_EV_CONNECT_FAILED:
            if (a->conn == CONN_PICKING)
            {
                const bool high = memcmp(a->self.addr, a->opponent.addr, sizeof(a->self.addr)) > 0;
                a->attempting = false;
                a->next_attempt = a->now + (high ? PAUSE_HIGH_MS : PAUSE_LOW_MS);
            }
            else if (a->conn == CONN_REJOINING)
            {
                a->attempting = false;
                a->next_attempt = a->now + PAUSE_HIGH_MS;
            }
            else
            {
                /* Given up meanwhile. */
            }
            break;
        case LINK_EV_DISCONNECTED:
            on_disconnected(a);
            break;
        case LINK_EV_PACKET:
            on_packet(a, &ev);
            break;
        default:
            break;
        }
    }
}

/**
 * @brief Session work that does not depend on the screen.
 */
static void tick_session(app_t *a)
{
    if (a->conn == CONN_PICKING)
    {
        tick_picking(a);
    }
    else if (a->conn == CONN_REJOINING)
    {
        /* Roles are kept: the host dials, the guest waits to be dialed. */
        if ((a->side == 0u) && !a->attempting && time_reached(a->now, a->next_attempt))
        {
            a->attempting = true;
            a->link.ops->connect(a->link.ctx, a->opponent.addr, ATTEMPT_HIGH_MS);
        }
    }
    else if ((a->conn == CONN_CLOSING) && time_reached(a->now, a->next_tx))
    {
        if (a->closing_sends == 0u)
        {
            drop_session(a);
        }
        else
        {
            a->closing_sends--;
            a->next_tx = a->now + TX_PERIOD_LOBBY;
            send_packet(a, a->closing_type);
        }
    }
    else if ((a->conn == CONN_OPEN) && (a->screen != SCR_GAME))
    {
        if (time_reached(a->now, a->last_rx + LOBBY_TIMEOUT_MS))
        {
            drop_session(a);
            if (a->screen == SCR_CONFIRM)
            {
                notice(a, "CONNECTION LOST", "");
                go(a, SCR_PAIRING);
            }
        }
        else if (time_reached(a->now, a->next_tx))
        {
            a->next_tx = a->now + TX_PERIOD_LOBBY;
            send_packet(a, PKT_LOBBY);
        }
        else
        {
            /* Not due yet. */
        }
    }
    else
    {
        /* The match does its own traffic. */
    }

    /* Visible while pairing, and between attempts while picking (see ATTEMPT_LOW_MS). */
    const bool want = ((a->screen == SCR_PAIRING) && (a->conn == CONN_NONE)) ||
                      ((a->conn == CONN_PICKING) && !a->attempting) ||
                      ((a->conn == CONN_REJOINING) && (a->side == 1u));
    if ((want != a->discovering) && !a->attempting &&
        (a->link.ops->status(a->link.ctx) == LINK_READY))
    {
        a->link.ops->self(a->link.ctx, &a->self); /* a radio may learn its address late */
        a->link.ops->discover(a->link.ctx, want);
        a->discovering = want;
    }
    if (a->conn == CONN_NONE)
    {
        a->attempting = false;
    }
}

/* ---- Screens ---------------------------------------------------------------------------- */

/**
 * @brief Slider as up/down keys, as in micro-doom: left end up, right end down, with repeat.
 */
static int nav_step(app_t *a, const input_t *in)
{
    int8_t dir = 0;
    if (!in->slider_active)
    {
        a->nav_locked = false;
    }
    else if (!a->nav_locked)
    {
        dir = (in->slider < 100u) ? -1 : ((in->slider > 200u) ? 1 : 0);
    }
    else
    {
        /* Waiting until the finger is lifted. */
    }
    if (dir != a->nav_dir)
    {
        a->nav_dir = dir;
        a->nav_next = a->now + NAV_FIRST_REPEAT;
        return dir;
    }
    if ((dir != 0) && time_reached(a->now, a->nav_next))
    {
        a->nav_next = a->now + NAV_REPEAT;
        return dir;
    }
    return 0;
}

/**
 * @brief Main menu.
 */
static void tick_menu(app_t *a, int nav, bool press0)
{
    a->menu_sel = move_sel(a->menu_sel, nav, MENU_ITEMS);
    if (press0 && (a->menu_sel == 0u))
    {
        a->nav_locked = true; /* the finger may still be where it moved the menu's cursor */
        go(a, SCR_DIFFICULTY);
    }
    else if (press0)
    {
        a->peer_count = 0u;
        a->peer_sel = 0u;
        a->next_sort = a->now;
        go(a, SCR_PAIRING);
    }
    else
    {
        /* Nothing chosen. */
    }
}

/**
 * @brief Strength of the computer player.
 */
static void tick_difficulty(app_t *a, int nav, bool press0, bool press1)
{
    a->difficulty = move_sel(a->difficulty, nav, AI_LEVELS);
    if (press1)
    {
        go(a, SCR_MENU);
    }
    else if (press0)
    {
        start_match(a, false);
    }
    else
    {
        /* Nothing chosen. */
    }
}

/**
 * @brief List of opponents.
 */
static void tick_pairing(app_t *a, int nav, bool press0, bool press1)
{
    refresh_peers(a);
    a->peer_sel = move_sel(a->peer_sel, nav, a->peer_count);
    if (press1)
    {
        close_session(a, PKT_BYE);
        go(a, SCR_MENU);
    }
    else if (press0 && (a->peer_sel < a->peer_count) && (a->conn == CONN_NONE))
    {
        const link_peer_t peer = a->peers[a->peer_sel].info;
        pick_peer(a, &peer);
    }
    else
    {
        /* Browsing. */
    }
}

/**
 * @brief "Play together?" The match starts when both said yes.
 */
static void tick_confirm(app_t *a, int nav, bool press0, bool press1)
{
    if (time_reached(a->now, a->screen_since + POPUP_GUARD_MS))
    {
        if (a->my_answer == ANSWER_NONE)
        {
            a->confirm_sel = move_sel(a->confirm_sel, nav, 2u);
            if (press0 && (a->confirm_sel == 0u))
            {
                a->my_answer = ANSWER_YES;
                a->next_tx = a->now;
            }
        }
        if (press1 || (press0 && (a->confirm_sel == 1u)))
        {
            a->my_answer = ANSWER_NO;
            close_session(a, PKT_LOBBY);
            go(a, SCR_PAIRING);
            return;
        }
    }
    if ((a->conn == CONN_OPEN) && (a->my_answer == ANSWER_YES) && (a->their_answer == ANSWER_YES))
    {
        /* Tell them once more; our match packets repeat the message if this one is lost. */
        send_packet(a, PKT_LOBBY);
        start_match(a, true);
    }
}

/* ---- Entry points ----------------------------------------------------------------------- */

void app_init(app_t *a, link_t link, uint32_t seed, uint32_t now)
{
    (void)memset(a, 0, sizeof(*a));
    a->link = link;
    a->seed = seed;
    a->now = now;
    a->notice_until = now;
    a->difficulty = (uint8_t)AI_NORMAL;
    a->link.ops->self(a->link.ctx, &a->self);
}

bool app_set_link(app_t *a, link_t link)
{
    if ((a->screen != SCR_MENU) || (a->conn != CONN_NONE) || a->discovering)
    {
        return false;
    }
    a->link = link;
    a->link.ops->self(a->link.ctx, &a->self);
    return true;
}

void app_tick(app_t *a, const input_t *in, uint32_t now)
{
    const uint32_t dt = now - a->now;
    a->now = now;
    if (time_reached(now, a->notice_until))
    {
        a->notice[0] = '\0';
    }

    poll_link(a);

    const bool press0 = in->btn0 && !a->prev.btn0;
    const bool press1 = in->btn1 && !a->prev.btn1;
    const int nav = nav_step(a, in);
    a->prev = *in;

    switch (a->screen)
    {
    case SCR_MENU:
        tick_menu(a, nav, press0);
        break;
    case SCR_DIFFICULTY:
        tick_difficulty(a, nav, press0, press1);
        break;
    case SCR_PAIRING:
        tick_pairing(a, nav, press0, press1);
        break;
    case SCR_CONFIRM:
        tick_confirm(a, nav, press0, press1);
        break;
    case SCR_GAME:
    default:
        tick_match(a, in, dt, nav, press0, press1);
        break;
    }
    tick_session(a);
}
