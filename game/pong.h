/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Pong rules and physics. Fixed point, deterministic, one call per 1/60 s.
 *
 * World coordinates are the host's view: x grows right, y grows down, side 0 (host or the human
 * in single player) defends the bottom edge, side 1 the top edge.
 */
#ifndef PONG_H
#define PONG_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Pixels to 24.8 fixed point.
 */
#define Q8(px) ((px) * INT32_C(256))

#define FIELD_W       (320) /**< Field width, pixels. */
#define FIELD_H       (240) /**< Field height. */
#define PADDLE_W      (52)  /**< Paddle width. */
#define PADDLE_H      (6)   /**< Paddle thickness. */
#define PADDLE_INSET  (8)   /**< Distance from the field edge to the paddle's outer face. */
#define BALL_SIZE     (8)   /**< The ball is a square. */
#define WIN_SCORE     (7u)  /**< Points to win. */
#define TICKS_PER_SEC (60)  /**< Rate of pong_step(). */
#define SERVE_TICKS   (TICKS_PER_SEC)            /**< Pause before each serve. */
#define OPENING_TICKS (150)                      /**< Longer pause before the first serve. */
#define SPEED_START   Q8(3)                      /**< Ball speed after a serve, per tick. */
#define SPEED_MAX     Q8(7)                      /**< Ball speed limit. */
#define PADDLE_SPEED  Q8(10)                     /**< Paddle travel limit per tick. */
#define PADDLE_MIN_X  (PADDLE_W / 2)             /**< Leftmost paddle centre. */
#define PADDLE_MAX_X  (FIELD_W - (PADDLE_W / 2)) /**< Rightmost paddle centre. */

/**
 * @brief Stage of a match.
 */
typedef enum
{
    PHASE_SERVE, /**< The ball waits in the middle. */
    PHASE_PLAY,  /**< The ball flies. */
    PHASE_OVER   /**< Somebody has WIN_SCORE points. */
} pong_phase_t;

/**
 * @brief A match.
 */
typedef struct
{
    int32_t ball_x;     /**< Ball centre, Q8 pixels. */
    int32_t ball_y;     /**< Ball centre, Q8 pixels. */
    int32_t vx;         /**< Speed to the right, Q8 pixels per tick. */
    int32_t vy;         /**< Speed downwards. */
    int32_t paddle[2];  /**< Paddle centre x, Q8 pixels. */
    int32_t target[2];  /**< Where each paddle wants to be. */
    uint8_t score[2];   /**< Points of each side. */
    pong_phase_t phase; /**< Stage of the match. */
    uint8_t timer;      /**< Ticks until the serve (PHASE_SERVE). */
    uint8_t serve_to;   /**< Side the next serve travels to. */
    uint32_t rng;       /**< State of rng_next(). */
} pong_t;

/**
 * @brief Start a match; the first serve goes to a random side.
 * @param p The match.
 * @param seed Any number; the same seed gives the same match.
 */
void pong_init(pong_t *p, uint32_t seed);
/**
 * @brief Set where a paddle should go; clamped to the field.
 * @param p The match.
 * @param side 0 or 1.
 * @param x Paddle centre, Q8.
 */
void pong_set_target(pong_t *p, int side, int32_t x);
/**
 * @brief Advance one tick.
 * @param p The match.
 * @param authoritative false on the co-op guest: it predicts motion but never scores or serves.
 */
void pong_step(pong_t *p, bool authoritative);
/**
 * @brief Who won.
 * @param p The match.
 * @return Winning side, or -1 while the match is running.
 */
int pong_winner(const pong_t *p);
/**
 * @brief Random number generator (xorshift32).
 * @param state Generator state; must not be 0.
 * @return The next number, never 0.
 */
uint32_t rng_next(uint32_t *state);

#endif
