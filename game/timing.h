/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Comparing millisecond clocks that wrap around.
 */
#ifndef TIMING_H
#define TIMING_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Whether a moment has come.
 * @param now Current time.
 * @param when The moment; less than 2^31 ms away from @p now in either direction.
 * @return true at that moment and after it.
 */
static inline bool time_reached(uint32_t now, uint32_t when)
{
    return (now - when) < 0x80000000u;
}

#endif
