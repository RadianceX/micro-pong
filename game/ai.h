/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Computer player: aims where the ball will land, with a limited speed and error.
 */
#ifndef AI_H
#define AI_H

#include "pong.h"

/**
 * @brief How strong the opponent of a single player is.
 */
typedef enum
{
    AI_EASY,   /**< Misses about one ball in six. */
    AI_NORMAL, /**< Misses about one in ten. */
    AI_HARD    /**< Misses about one in twenty. */
} ai_level_t;

#define AI_LEVELS (3) /**< Values of ai_level_t. */

/**
 * @brief State of a computer player.
 */
typedef struct
{
    uint32_t rng;      /**< State of rng_next(). */
    int32_t aim;       /**< Current aim point, Q8. Moves at most speed per tick. */
    int32_t error;     /**< Aiming error for the current approach, Q8. */
    int32_t speed;     /**< Q8 pixels per tick. */
    int32_t max_error; /**< Largest aiming error, Q8. */
    bool approaching;  /**< The ball flies towards us. */
} ai_t;

/**
 * @brief Set up a computer player.
 * @param ai The player.
 * @param seed For its errors.
 * @param speed How fast it moves its aim, Q8 pixels per tick.
 * @param max_error Largest aiming error, Q8 pixels; above ~30 px it misses now and then.
 */
void ai_init(ai_t *ai, uint32_t seed, int32_t speed, int32_t max_error);
/**
 * @brief Set up a computer player of a certain strength.
 * @param ai The player.
 * @param seed For its errors.
 * @param level How strong it is.
 */
void ai_init_level(ai_t *ai, uint32_t seed, ai_level_t level);
/**
 * @brief Think for one tick.
 * @param ai The player.
 * @param p The match.
 * @param side Whose paddle it moves.
 * @return Where the paddle should go, Q8.
 */
int32_t ai_step(ai_t *ai, const pong_t *p, int side);

#endif
