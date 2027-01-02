/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief 5x7 font, ASCII 0x20..0x5F (lower case is drawn as upper case).
 */
#ifndef FONT_H
#define FONT_H

#include <stdint.h>

#define FONT_FIRST   (0x20u) /**< Code of the first glyph. */
#define FONT_GLYPHS  (64u)   /**< Number of glyphs. */
#define FONT_COLUMNS (5)     /**< Glyph width, pixels. */
#define FONT_ROWS    (7)     /**< Glyph height. */

/**
 * @brief Five columns per glyph, bit 0 is the top row.
 */
extern const uint8_t font_5x7[FONT_GLYPHS][FONT_COLUMNS];

#endif
