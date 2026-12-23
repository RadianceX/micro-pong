/** @file @brief Computer player: aims where the ball will land, with a limited speed and error. */
#ifndef AI_H
#define AI_H

#include "pong.h"

typedef struct
{
    uint32_t rng;
    int32_t aim;   /**< Current aim point, Q8. Moves at most @ref speed per tick. */
    int32_t error; /**< Aiming error for the current approach, Q8. */
    int32_t speed; /**< Q8 pixels per tick. */
    int32_t max_error;
    bool approaching;
} ai_t;

/** @param speed Q8 px/tick. @param max_error Q8 px; above ~30 px the AI misses now and then. */
void ai_init(ai_t *ai, uint32_t seed, int32_t speed, int32_t max_error);
/** @brief One tick: returns the paddle target (Q8 x) for @p side. */
int32_t ai_step(ai_t *ai, const pong_t *p, int side);

#endif
