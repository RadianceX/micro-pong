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

#define FIELD_W       (320)
#define FIELD_H       (240)
#define PADDLE_W      (52)
#define PADDLE_H      (6)
#define PADDLE_INSET  (8) /**< Distance from the field edge to the paddle's outer face. */
#define BALL_SIZE     (8)
#define WIN_SCORE     (7)
#define TICKS_PER_SEC (60)
#define SERVE_TICKS   (60)  /**< Pause before each serve. */
#define OPENING_TICKS (150) /**< Longer pause before the first serve. */
#define SPEED_START   Q8(3)
#define SPEED_MAX     Q8(7)
#define PADDLE_SPEED  Q8(10) /**< Paddle travel limit per tick. */
#define PADDLE_MIN_X  (PADDLE_W / 2)
#define PADDLE_MAX_X  (FIELD_W - (PADDLE_W / 2))

/** @brief Pixels to 24.8 fixed point. */
#define Q8(px) ((int32_t)(px) * 256)

typedef enum
{
    PHASE_SERVE,
    PHASE_PLAY,
    PHASE_OVER
} pong_phase_t;

typedef struct
{
    int32_t ball_x; /**< Ball centre, Q8 pixels. */
    int32_t ball_y;
    int32_t vx; /**< Q8 pixels per tick. */
    int32_t vy;
    int32_t paddle[2]; /**< Paddle centre x, Q8 pixels. */
    int32_t target[2]; /**< Where each paddle wants to be. */
    uint8_t score[2];
    uint8_t phase;    /**< @ref pong_phase_t */
    uint8_t timer;    /**< Ticks until the serve (PHASE_SERVE). */
    uint8_t serve_to; /**< Side the next serve travels to. */
    uint32_t rng;
} pong_t;

/** @brief Start a match; the first serve goes to a random side. */
void pong_init(pong_t *p, uint32_t seed);
/** @brief Set where a paddle should go (Q8 centre x); clamped to the field. */
void pong_set_target(pong_t *p, int side, int32_t x);
/**
 * @brief Advance one tick.
 * @param authoritative false on the co-op guest: it predicts motion but never scores or serves.
 */
void pong_step(pong_t *p, bool authoritative);
/** @brief Winning side, or -1 while the match is running. */
int pong_winner(const pong_t *p);
/** @brief xorshift32 step; @p state must not be 0. */
uint32_t rng_next(uint32_t *state);

#endif
