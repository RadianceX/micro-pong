/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Simulated opponents for one player: complete apps on the far side of a simulated radio.
 *
 * Every simulated player runs the same app.c as the real one and is operated through its buttons
 * and slider, so both ends of the co-op protocol are exercised.
 */
#ifndef SIM_PEER_H
#define SIM_PEER_H

#include "app.h"
#include "fake_link.h"

#define SIM_BOTS (4) /**< Simulated players. */

/**
 * @brief Characters of the simulated players.
 */
typedef enum
{
    BOT_FRIENDLY,    /**< Says yes and plays. The radio drops out once per match. */
    BOT_INVITING,    /**< Friendly, picks the player after a while and pauses each match once. */
    BOT_BUSY,        /**< Always says no. */
    BOT_OUT_OF_RANGE /**< Visible, but connections to it fail. */
} bot_kind_t;

/**
 * @brief A simulated player.
 */
typedef struct
{
    app_t app;            /**< Its game, the same as ours. */
    ai_t ai;              /**< Moves its paddle. */
    input_t input;        /**< Its buttons and slider. */
    bot_kind_t kind;      /**< Its character. */
    uint32_t next_press;  /**< When it may press again. */
    uint32_t next_invite; /**< When it picks the player. */
    uint8_t event_step;   /**< Of the pause or dropout: 0 to come, 1 going on, 2 over. */
    uint32_t event_at;    /**< When the next step is due. */
} bot_t;

/**
 * @brief The radio channel and everybody on it.
 */
typedef struct
{
    air_t air;            /**< The channel. */
    link_t player;        /**< Give this to the real player's app. */
    bot_t bots[SIM_BOTS]; /**< The simulated players. */
} sim_world_t;

/**
 * @brief Set up the simulated players and a radio for the real one.
 * @param w The world.
 * @param seed For everything random.
 * @param now Current time, ms.
 */
void sim_init(sim_world_t *w, uint32_t seed, uint32_t now);
/**
 * @brief Advance the radio and all simulated players. Call before the player's app_tick().
 * @param w The world.
 * @param now Current time, ms.
 */
void sim_tick(sim_world_t *w, uint32_t now);
/**
 * @brief Operate an app like a player would: used by the bots and by the board's autopilot.
 * @param app The app, in a match.
 * @param ai Decides where to go.
 * @param in Result: the slider. Buttons are left alone.
 */
void bot_play(const app_t *app, ai_t *ai, input_t *in);

#endif
