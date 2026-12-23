/** @file @brief Pong rules and physics. */
#include "pong.h"

#include <string.h>

#define BALL_HALF    Q8(BALL_SIZE / 2)
#define BOTTOM_PLANE (Q8(FIELD_H - PADDLE_INSET - PADDLE_H) - BALL_HALF)
#define TOP_PLANE    (Q8(PADDLE_INSET + PADDLE_H) + BALL_HALF)
#define REACH        (Q8(PADDLE_W / 2) + BALL_HALF) /* paddle centre to ball centre at a graze */

uint32_t rng_next(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static int32_t clamp32(int32_t v, int32_t lo, int32_t hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static int32_t abs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

static int32_t isqrt32(int32_t v)
{
    int32_t r = 0;
    for (int32_t bit = 1 << 15; bit != 0; bit >>= 1)
    {
        const int32_t t = r + bit;
        if ((int64_t)t * t <= v)
        {
            r = t;
        }
    }
    return r;
}

static void place_ball(pong_t *p, uint8_t ticks)
{
    p->ball_x = Q8(FIELD_W / 2);
    p->ball_y = Q8(FIELD_H / 2);
    p->vx = 0;
    p->vy = 0;
    p->timer = ticks;
    p->phase = PHASE_SERVE;
}

void pong_init(pong_t *p, uint32_t seed)
{
    memset(p, 0, sizeof(*p));
    p->rng = (seed != 0u) ? seed : 1u;
    for (int side = 0; side < 2; side++)
    {
        p->paddle[side] = Q8(FIELD_W / 2);
        p->target[side] = p->paddle[side];
    }
    p->serve_to = (uint8_t)(rng_next(&p->rng) >> 31);
    place_ball(p, OPENING_TICKS);
}

void pong_set_target(pong_t *p, int side, int32_t x)
{
    p->target[side] = clamp32(x, Q8(PADDLE_MIN_X), Q8(PADDLE_MAX_X));
}

int pong_winner(const pong_t *p)
{
    if (p->phase != PHASE_OVER)
    {
        return -1;
    }
    return (p->score[0] > p->score[1]) ? 0 : 1;
}

static void serve(pong_t *p)
{
    /* Sideways speed in +-1.5 px/tick, so a serve is never straight at a resting paddle twice. */
    p->vx = (int32_t)(rng_next(&p->rng) % 769u) - 384;
    p->vy = isqrt32((SPEED_START * SPEED_START) - (p->vx * p->vx));
    if (p->serve_to == 1u)
    {
        p->vy = -p->vy;
    }
    p->phase = PHASE_PLAY;
}

static void bounce_walls(pong_t *p)
{
    const int32_t lo = BALL_HALF;
    const int32_t hi = Q8(FIELD_W) - BALL_HALF;
    if (p->ball_x < lo)
    {
        p->ball_x = (2 * lo) - p->ball_x;
        p->vx = abs32(p->vx);
    }
    else if (p->ball_x > hi)
    {
        p->ball_x = (2 * hi) - p->ball_x;
        p->vx = -abs32(p->vx);
    }
}

/** @brief If the ball crossed this side's paddle plane during the tick, bounce it off the paddle.
 */
static void hit_paddle(pong_t *p, int side, int32_t old_x, int32_t old_y)
{
    const int32_t plane = (side == 0) ? BOTTOM_PLANE : TOP_PLANE;
    const bool crossed = (side == 0) ? ((p->vy > 0) && (old_y <= plane) && (p->ball_y > plane))
                                     : ((p->vy < 0) && (old_y >= plane) && (p->ball_y < plane));
    if (!crossed)
    {
        return;
    }

    const int32_t cross_x = old_x + (int32_t)(((int64_t)p->vx * (plane - old_y)) / p->vy);
    const int32_t offset = cross_x - p->paddle[side];
    if (abs32(offset) > REACH)
    {
        return;
    }

    int32_t speed = isqrt32((p->vx * p->vx) + (p->vy * p->vy));
    speed = clamp32(speed + (speed / 20), SPEED_START, SPEED_MAX);
    /* The further from the centre, the flatter the return: up to 80% of the speed sideways. */
    p->vx = (int32_t)(((int64_t)offset * speed * 4) / (REACH * 5));
    p->vy = isqrt32((speed * speed) - (p->vx * p->vx));
    if (side == 0)
    {
        p->vy = -p->vy;
    }
    p->ball_y = plane;
    p->ball_x = cross_x;
}

static void score_goal(pong_t *p, int scorer)
{
    p->score[scorer]++;
    p->serve_to = (uint8_t)(1 - scorer);
    place_ball(p, SERVE_TICKS);
    if (p->score[scorer] >= WIN_SCORE)
    {
        p->phase = PHASE_OVER;
    }
}

void pong_step(pong_t *p, bool authoritative)
{
    for (int side = 0; side < 2; side++)
    {
        const int32_t delta = p->target[side] - p->paddle[side];
        p->paddle[side] += clamp32(delta, -PADDLE_SPEED, PADDLE_SPEED);
    }

    if (p->phase == PHASE_SERVE)
    {
        if (p->timer > 0u)
        {
            p->timer--;
        }
        else if (authoritative)
        {
            serve(p);
        }
        return;
    }
    if (p->phase != PHASE_PLAY)
    {
        return;
    }

    const int32_t old_x = p->ball_x;
    const int32_t old_y = p->ball_y;
    p->ball_x += p->vx;
    p->ball_y += p->vy;
    hit_paddle(p, 0, old_x, old_y);
    hit_paddle(p, 1, old_x, old_y);
    bounce_walls(p);

    if (p->ball_y > (Q8(FIELD_H) + BALL_HALF))
    {
        p->ball_y = Q8(FIELD_H) + BALL_HALF;
        if (authoritative)
        {
            score_goal(p, 1);
        }
    }
    else if (p->ball_y < -BALL_HALF)
    {
        p->ball_y = -BALL_HALF;
        if (authoritative)
        {
            score_goal(p, 0);
        }
    }
}
