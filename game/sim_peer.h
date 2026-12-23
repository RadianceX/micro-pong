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

#define SIM_BOTS (4)

typedef enum
{
    BOT_FRIENDLY,    /**< Says yes and plays. The radio drops out once per match. */
    BOT_INVITING,    /**< Friendly, picks the player after a while and pauses each match once. */
    BOT_BUSY,        /**< Always says no. */
    BOT_OUT_OF_RANGE /**< Visible, but connections to it fail. */
} bot_kind_t;

typedef struct
{
    app_t app;
    ai_t ai;
    input_t input;
    bot_kind_t kind;
    uint32_t next_press;
    uint32_t next_invite;
    uint8_t event_step; /**< Of the pause or dropout: 0 to come, 1 going on, 2 over. */
    uint32_t event_at;
} bot_t;

typedef struct
{
    air_t air;
    link_t player; /**< Give this to the real player's app. */
    bot_t bots[SIM_BOTS];
} sim_world_t;

void sim_init(sim_world_t *w, uint32_t seed, uint32_t now);
/** @brief Advance the radio and all simulated players. Call before the player's app_tick(). */
void sim_tick(sim_world_t *w, uint32_t now);
/** @brief Operate an app like a player would: used by the bots and by the board's autopilot. */
void bot_play(const app_t *app, ai_t *ai, input_t *in);

#endif
