/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Draws an app into an 8-bit indexed frame.
 */
#ifndef RENDER_H
#define RENDER_H

#include "app.h"

#define SCREEN_W   (320)                                 /**< Frame width, pixels. */
#define SCREEN_H   (240)                                 /**< Frame height. */
#define FRAME_SIZE ((size_t)SCREEN_W * (size_t)SCREEN_H) /**< Bytes. */

/**
 * @brief Palette index: what a frame consists of.
 */
typedef enum
{
    COL_BG,     /**< Background. */
    COL_DIM,    /**< Net, scores, empty bars. */
    COL_GRAY,   /**< Hints and unselected items. */
    COL_WHITE,  /**< Text and ball. */
    COL_ACCENT, /**< Us. */
    COL_SELECT, /**< Behind the selected item. */
    COL_GOOD,   /**< Good news. */
    COL_BAD,    /**< Bad news. */
    COL_WARN,   /**< Waiting and notices. */
    COL_THEM,   /**< The opponent. */
    COL_COUNT   /**< Number of colors. */
} color_t;

/**
 * @brief R, G, B for each color_t.
 */
extern const uint8_t render_palette[COL_COUNT][3];

/**
 * @brief Draw the current screen.
 * @param a The app.
 * @param frame FRAME_SIZE bytes of color_t.
 */
void render_app(const app_t *a, uint8_t *frame);

#endif
