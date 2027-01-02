/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Simulated opponents.
 */
#include "sim_peer.h"

#include <string.h>

#include "timing.h"

#define PRESS_PERIOD_MS (250u)   /**< Between button presses. */
#define THINK_MS        (1500u)  /**< Before answering. */
#define EVENT_AFTER_MS  (10000u) /**< Into the match: pause or dropout. */
#define PAUSE_FOR_MS    (4000u)  /**< How long the pause lasts. */
#define DROPOUT_MS      (4000u)  /**< How long the radio is interrupted. */
#define INVITE_AFTER_MS (15000u) /**< Until the player is invited. */
#define INVITE_AGAIN_MS (60000u) /**< Until the next invitation. */

void sim_init(sim_world_t *w, uint32_t seed, uint32_t now)
{
    static const struct
    {
        const char *name;
        int8_t signal;
        bot_kind_t kind;
    } cast[SIM_BOTS] = {
        {"SIM-ALICE", -48, BOT_FRIENDLY},
        {"SIM-BOB", -61, BOT_INVITING},
        {"SIM-CAROL", -72, BOT_BUSY},
        {"SIM-DAVE", -88, BOT_OUT_OF_RANGE},
    };

    (void)memset(w, 0, sizeof(*w));
    air_init(&w->air, seed, now);
    w->air.loss_percent = 5u;
    w->player = air_add(&w->air, 0x80u, "YOU", -50);
    for (uint8_t i = 0u; i < (uint8_t)SIM_BOTS; i++)
    {
        bot_t *bot = &w->bots[i];
        const link_t link = air_add(&w->air, (uint8_t)(0x10u + i), cast[i].name, cast[i].signal);
        w->air.nodes[i + 1u].unreachable = (cast[i].kind == BOT_OUT_OF_RANGE);
        bot->kind = cast[i].kind;
        bot->next_press = now;
        bot->next_invite = now + INVITE_AFTER_MS;
        app_init(&bot->app, link, seed + i + 1u, now);
        ai_init(&bot->ai, seed + 100u + i, Q8(4), Q8(36));
    }
}

void bot_play(const app_t *app, ai_t *ai, input_t *in)
{
    if (app_paused(app))
    {
        in->slider_active = false; /* it would move the pause menu's cursor */
        return;
    }
    in->slider_active = true;
    in->slider = app_slider_for(app, ai_step(ai, &app->pong, app->side));
}

/**
 * @brief Row of the player in the bot's list, or -1.
 */
static int player_row(const bot_t *bot, const uint8_t player[6])
{
    for (int i = 0; i < (int)bot->app.peer_count; i++)
    {
        if (memcmp(bot->app.peers[i].info.addr, player, 6) == 0)
        {
            return i;
        }
    }
    return -1;
}

/**
 * @brief Pause once per match and resume, unless the player resumed first.
 */
static void operate_pause(bot_t *bot, uint32_t now)
{
    if (!time_reached(now, bot->event_at))
    {
        return;
    }
    if (bot->event_step == 0u)
    {
        bot->input.btn1 = true;
        bot->event_step = 1u;
        bot->event_at = now + PAUSE_FOR_MS;
    }
    else if (bot->event_step == 1u)
    {
        bot->input.btn0 = app_paused(&bot->app);
        bot->event_step = 2u;
    }
    else
    {
        /* Once is enough. */
    }
}

/**
 * @brief Interrupt the radio once per match with the friendly player, to show reconnecting.
 */
static void operate_dropout(sim_world_t *w, uint32_t now)
{
    bot_t *bot = &w->bots[0];
    if (bot->app.screen != SCR_GAME)
    {
        bot->event_step = 0u;
        bot->event_at = now + EVENT_AFTER_MS;
        w->air.blackout = false;
    }
    else if (time_reached(now, bot->event_at) && (bot->event_step < 2u))
    {
        w->air.blackout = (bot->event_step == 0u);
        bot->event_step++;
        bot->event_at = now + DROPOUT_MS;
    }
    else
    {
        /* Nothing to do now. */
    }
}

/**
 * @brief Press this player's buttons and move its slider.
 */
static void operate(bot_t *bot, const uint8_t player[6], uint32_t now)
{
    const app_t *app = &bot->app;
    (void)memset(&bot->input, 0, sizeof(bot->input));

    if ((app->screen == SCR_GAME) && (app->pong.phase != PHASE_OVER))
    {
        bot_play(app, &bot->ai, &bot->input);
        if ((bot->kind == BOT_INVITING) && !app_reconnecting(app))
        {
            operate_pause(bot, now);
        }
        return;
    }
    if (bot->kind == BOT_INVITING)
    {
        bot->event_step = 0u;
        bot->event_at = now + EVENT_AFTER_MS;
    }
    /* Everything else is short button presses; releasing in between makes them edges. */
    if (!time_reached(now, bot->next_press))
    {
        return;
    }
    bot->next_press = now + PRESS_PERIOD_MS;
    const uint32_t shown = now - app->screen_since;

    switch (app->screen)
    {
    case SCR_MENU:
        bot->input.slider_active = (app->menu_sel == 0u);
        bot->input.slider = SLIDER_MAX;
        bot->input.btn0 = (app->menu_sel == 1u);
        break;
    case SCR_PAIRING:
    {
        const int row = player_row(bot, player);
        if (row < 0)
        {
            bot->next_invite = now + INVITE_AFTER_MS;
        }
        else if ((bot->kind == BOT_INVITING) && time_reached(now, bot->next_invite))
        {
            if (row == (int)app->peer_sel)
            {
                bot->input.btn0 = true;
                bot->next_invite = now + INVITE_AGAIN_MS;
            }
            else
            {
                bot->input.slider_active = true;
                bot->input.slider = (row > (int)app->peer_sel) ? (uint16_t)SLIDER_MAX : 0u;
            }
        }
        else
        {
            /* Waiting to be picked. */
        }
        break;
    }
    case SCR_CONFIRM:
        if ((shown > THINK_MS) && (app->my_answer == ANSWER_NONE))
        {
            bot->input.btn1 = (bot->kind == BOT_BUSY);
            bot->input.btn0 = !bot->input.btn1;
        }
        break;
    case SCR_GAME:
    default:
        bot->input.btn0 = (shown > (2u * THINK_MS)); /* final score seen, back to pairing */
        break;
    }
}

void sim_tick(sim_world_t *w, uint32_t now)
{
    air_tick(&w->air, now);
    operate_dropout(w, now);
    for (int i = 0; i < SIM_BOTS; i++)
    {
        operate(&w->bots[i], w->air.nodes[0].self.addr, now);
        app_tick(&w->bots[i].app, &w->bots[i].input, now);
    }
}
