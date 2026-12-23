/** @file @brief Draws an app into an 8-bit indexed frame. */
#ifndef RENDER_H
#define RENDER_H

#include "app.h"

#define SCREEN_W (320)
#define SCREEN_H (240)

typedef enum
{
    COL_BG,
    COL_DIM,
    COL_GRAY,
    COL_WHITE,
    COL_ACCENT,
    COL_SELECT,
    COL_GOOD,
    COL_BAD,
    COL_WARN,
    COL_THEM,
    COL_COUNT
} color_t;

/** @brief R, G, B for each color_t. */
extern const uint8_t render_palette[COL_COUNT][3];

/** @param frame SCREEN_W * SCREEN_H bytes of color_t. */
void render_app(const app_t *a, uint8_t *frame);

#endif
