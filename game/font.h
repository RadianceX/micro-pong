/** @file @brief 5x7 font, ASCII 0x20..0x5F (lower case is drawn as upper case). */
#ifndef FONT_H
#define FONT_H

#include <stdint.h>

/** @brief Five columns per glyph, bit 0 is the top row. */
extern const uint8_t font_5x7[64][5];

#endif
