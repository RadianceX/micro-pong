/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Computer player.
 */
#include "ai.h"

void ai_init(ai_t *ai, uint32_t seed, int32_t speed, int32_t max_error)
{
    ai->rng = (seed != 0u) ? seed : 1u;
    ai->aim = Q8(FIELD_W / 2);
    ai->error = 0;
    ai->speed = speed;
    ai->max_error = max_error;
    ai->approaching = false;
}

void ai_init_level(ai_t *ai, uint32_t seed, ai_level_t level)
{
    /* The error decides how often it misses: a paddle returns every ball that is at most
     * (PADDLE_W + BALL_SIZE) / 2 = 30 px off, so an error up to 30 px could never be beaten. */
    switch (level)
    {
    case AI_EASY:
        ai_init(ai, seed, Q8(4), Q8(38));
        break;
    case AI_HARD:
        ai_init(ai, seed, Q8(8), Q8(32));
        break;
    case AI_NORMAL:
    default:
        ai_init(ai, seed, Q8(6), Q8(34));
        break;
    }
}

/**
 * @brief Ball x when it reaches the paddle of @p side, folding in wall bounces.
 */
static int32_t landing_x(const pong_t *p, int side)
{
    const int32_t plane = (side == 0) ? Q8(FIELD_H - PADDLE_INSET - PADDLE_H - (BALL_SIZE / 2))
                                      : Q8(PADDLE_INSET + PADDLE_H + (BALL_SIZE / 2));
    const int32_t lo = Q8(BALL_SIZE / 2);
    const int32_t span = Q8(FIELD_W - BALL_SIZE);
    const int32_t way = plane - p->ball_y;
    int32_t x = p->ball_x + (int32_t)(((int64_t)p->vx * way) / p->vy) - lo;
    x %= 2 * span;
    if (x < 0)
    {
        x += 2 * span;
    }
    if (x > span)
    {
        x = (2 * span) - x;
    }
    return x + lo;
}

int32_t ai_step(ai_t *ai, const pong_t *p, int side)
{
    int32_t goal = Q8(FIELD_W / 2);
    const bool approaching = (p->phase == PHASE_PLAY) && ((side == 0) ? (p->vy > 0) : (p->vy < 0));
    if (approaching)
    {
        if (!ai->approaching && (ai->max_error > 0))
        {
            const int32_t range = (2 * ai->max_error) + 1;
            const uint32_t pick = rng_next(&ai->rng) % (uint32_t)range;
            ai->error = (int32_t)pick - ai->max_error;
        }
        goal = landing_x(p, side) + ai->error;
    }
    ai->approaching = approaching;

    const int32_t delta = goal - ai->aim;
    ai->aim += (delta > ai->speed) ? ai->speed : ((delta < -ai->speed) ? -ai->speed : delta);
    return ai->aim;
}
