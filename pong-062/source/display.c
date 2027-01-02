/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief ST7789V TFT over the shield's 8-bit parallel bus. Derived from micro-doom's display.c.
 */
#include <string.h>

#include "cybsp.h"
#include "cyhal.h"
#include "mtb_st7789v.h"

#include "board.h"
#include "render.h"

_Static_assert((CYHAL_GET_PORT(CYBSP_J2_2) == 9u) && (CYHAL_GET_PIN(CYBSP_J2_2) == 0u) &&
                   (CYHAL_GET_PORT(CYBSP_J2_4) == 9u) && (CYHAL_GET_PIN(CYBSP_J2_4) == 1u) &&
                   (CYHAL_GET_PORT(CYBSP_J2_6) == 9u) && (CYHAL_GET_PIN(CYBSP_J2_6) == 2u) &&
                   (CYHAL_GET_PORT(CYBSP_J2_10) == 9u) && (CYHAL_GET_PIN(CYBSP_J2_10) == 4u) &&
                   (CYHAL_GET_PORT(CYBSP_J2_12) == 9u) && (CYHAL_GET_PIN(CYBSP_J2_12) == 5u),
               "Fast TFT data path requires P9 display pins");
_Static_assert((CYHAL_GET_PORT(CYBSP_D7) == 0u) && (CYHAL_GET_PIN(CYBSP_D7) == 2u) &&
                   (CYHAL_GET_PORT(CYBSP_D8) == 13u) && (CYHAL_GET_PIN(CYBSP_D8) == 0u) &&
                   (CYHAL_GET_PORT(CYBSP_D9) == 13u) && (CYHAL_GET_PIN(CYBSP_D9) == 1u) &&
                   (CYHAL_GET_PORT(CYBSP_D11) == 12u) && (CYHAL_GET_PIN(CYBSP_D11) == 0u) &&
                   (CYHAL_GET_PORT(CYBSP_D12) == 12u) && (CYHAL_GET_PIN(CYBSP_D12) == 1u),
               "Fast TFT data path requires P0, P12, and P13 display pins");

/**
 * @brief Port bits for each color: P9, P0 and P13 data bits of the RGB565 high byte, then of the
 *        low byte.
 */
static uint8_t palette_bus_bits[COL_COUNT][6];

/**
 * @brief Reset and configure the ST7789V.
 */
static void panel_init(void)
{
    static uint8_t porch_settings[] = {0x0Cu, 0x0Cu, 0x00u, 0x33u, 0x33u};
    static uint8_t voltage_settings[] = {0x01u, 0xFFu};
    static uint8_t power_settings[] = {0xA4u, 0xA1u};

    mtb_st7789v_write_reset_pin(false);
    (void)cyhal_system_delay_ms(10u);
    mtb_st7789v_write_reset_pin(true);
    (void)cyhal_system_delay_ms(120u);

    mtb_st7789v_write_command(0x11u);
    (void)cyhal_system_delay_ms(120u);

    mtb_st7789v_write_command(0x36u);
    mtb_st7789v_write_data(0xA0u);

    mtb_st7789v_write_command(0x3Au);
    mtb_st7789v_write_data(0x65u);

    mtb_st7789v_write_command(0xB2u);
    mtb_st7789v_write_data_stream(porch_settings, sizeof(porch_settings));
    mtb_st7789v_write_command(0xB7u);
    mtb_st7789v_write_data(0x35u);
    mtb_st7789v_write_command(0xBBu);
    mtb_st7789v_write_data(0x2Bu);
    mtb_st7789v_write_command(0xC0u);
    mtb_st7789v_write_data(0x2Cu);
    mtb_st7789v_write_command(0xC2u);
    mtb_st7789v_write_data_stream(voltage_settings, sizeof(voltage_settings));
    mtb_st7789v_write_command(0xC3u);
    mtb_st7789v_write_data(0x11u);
    mtb_st7789v_write_command(0xC4u);
    mtb_st7789v_write_data(0x20u);
    mtb_st7789v_write_command(0xC6u);
    mtb_st7789v_write_data(0x0Fu);
    mtb_st7789v_write_command(0xD0u);
    mtb_st7789v_write_data_stream(power_settings, sizeof(power_settings));

    mtb_st7789v_write_command(0x20u);
    mtb_st7789v_write_command(0x29u);
    (void)cyhal_system_delay_ms(20u);
}

/**
 * @brief Choose the rows the next pixels go to.
 */
static void set_window(uint16_t first_row, uint16_t last_row)
{
    uint8_t columns[] = {0x00u, 0x00u, 0x01u, 0x3Fu};
    uint8_t rows[] = {(uint8_t)(first_row >> 8u), (uint8_t)first_row, (uint8_t)(last_row >> 8u),
                      (uint8_t)last_row};
    mtb_st7789v_write_command(0x2Au);
    mtb_st7789v_write_data_stream(columns, sizeof(columns));
    mtb_st7789v_write_command(0x2Bu);
    mtb_st7789v_write_data_stream(rows, sizeof(rows));
}

/**
 * @brief Split one bus byte into the data bits of its three ports.
 */
static void set_bus_bits(uint8_t bits[3], uint8_t byte)
{
    bits[0] = (uint8_t)((byte & 0x07u) | ((byte & 0x18u) << 1u));
    bits[1] = (uint8_t)((byte & 0x20u) >> 3u);
    bits[2] = (uint8_t)((byte & 0xC0u) >> 6u);
}

/**
 * @brief Send indexed pixels: three data writes and a WR strobe per byte.
 */
static void write_pixels(const uint8_t *pixels, size_t count)
{
    const uint32_t port9_base = GPIO_PRT9->OUT & ~0x37u;
    const uint32_t port0_base = GPIO_PRT0->OUT & ~0x04u;
    const uint32_t port13_base = GPIO_PRT13->OUT & ~0x03u;
    for (size_t i = 0u; i < count; ++i)
    {
        const uint8_t *bits = palette_bus_bits[pixels[i]];
        GPIO_PRT9->OUT = port9_base | bits[0];
        GPIO_PRT0->OUT = port0_base | bits[1];
        GPIO_PRT13->OUT = port13_base | bits[2];
        GPIO_PRT12->OUT_CLR = 0x01u;
        GPIO_PRT12->OUT_SET = 0x01u;
        GPIO_PRT9->OUT = port9_base | bits[3];
        GPIO_PRT0->OUT = port0_base | bits[4];
        GPIO_PRT13->OUT = port13_base | bits[5];
        GPIO_PRT12->OUT_CLR = 0x01u;
        GPIO_PRT12->OUT_SET = 0x01u;
    }
}

/**
 * @brief FNV-1a over the row's words; tells which rows need sending.
 */
static uint32_t hash_row(const uint8_t *row)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0u; i < (size_t)SCREEN_W; i += 4u)
    {
        /* The compiler makes one word load of this. */
        const uint32_t w = (uint32_t)row[i] | ((uint32_t)row[i + 1u] << 8u) |
                           ((uint32_t)row[i + 2u] << 16u) | ((uint32_t)row[i + 3u] << 24u);
        h = (h ^ w) * 16777619u;
        h ^= h >> 15u;
    }
    return h;
}

void display_present(const uint8_t *frame)
{
    static uint32_t row_hash[SCREEN_H];
    static bool first = true;
    int start = -1;
    for (int row = 0; row <= SCREEN_H; row++)
    {
        bool changed = false;
        if (row < SCREEN_H)
        {
            const uint32_t h = hash_row(&frame[row * SCREEN_W]);
            changed = first || (h != row_hash[row]);
            row_hash[row] = h;
        }
        if (changed && (start < 0))
        {
            start = row;
        }
        else if (!changed && (start >= 0))
        {
            const int last = row - 1;
            const int rows = row - start;
            set_window((uint16_t)start, (uint16_t)last);
            mtb_st7789v_write_command(0x2Cu);
            Cy_GPIO_Write(GPIO_PRT12, 1u, 1u); /* data, not command */
            write_pixels(&frame[start * SCREEN_W], (size_t)rows * (size_t)SCREEN_W);
            start = -1;
        }
        else
        {
            /* The run goes on, or nothing to send. */
        }
    }
    first = false;
}

void display_read_row(uint16_t row, uint8_t *rgb)
{
    /* The first byte the ST7789V returns after RAMRD is a dummy byte. */
    static uint8_t data[1 + (SCREEN_W * 3)];
    set_window(row, row);
    mtb_st7789v_write_command(0x2Eu);
    mtb_st7789v_read_data_stream(data, (int)sizeof(data));
    (void)memcpy(rgb, &data[1], sizeof(data) - 1u);
}

bool display_init(void)
{
    static const mtb_st7789v_pins_t display_pins = {
        .db08 = CYBSP_J2_2,
        .db09 = CYBSP_J2_4,
        .db10 = CYBSP_J2_6,
        .db11 = CYBSP_J2_10,
        .db12 = CYBSP_J2_12,
        .db13 = CYBSP_D7,
        .db14 = CYBSP_D8,
        .db15 = CYBSP_D9,
        .nrd = CYBSP_D10,
        .nwr = CYBSP_D11,
        .dc = CYBSP_D12,
        .rst = CYBSP_D13,
    };

    if (CY_RSLT_SUCCESS != mtb_st7789v_init8(&display_pins))
    {
        return false;
    }
    for (size_t i = 0u; i < (size_t)COL_COUNT; i++)
    {
        const uint8_t *rgb = render_palette[i];
        const uint16_t color = (uint16_t)(((uint16_t)(rgb[0] >> 3u) << 11u) |
                                          ((uint16_t)(rgb[1] >> 2u) << 5u) | (rgb[2] >> 3u));
        set_bus_bits(palette_bus_bits[i], (uint8_t)(color >> 8u));
        set_bus_bits(&palette_bus_bits[i][3], (uint8_t)color);
    }
    panel_init();
    return true;
}
