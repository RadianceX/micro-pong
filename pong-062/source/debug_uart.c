/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief KitProg UART debug channel (460800 baud). Commands are lines:
 * @verbatim
 *   BTN0, BTN1            press a button for one frame
 *   SLIDER <0..300>|OFF   put a finger on the slider / lift it
 *   AUTO 0|1              autopilot: the computer moves our paddle
 *   RADIO BT|SIM          choose the radio (main menu only)
 *   STATUS                print one STATUS line
 *   FRAME, PANEL          binary dump of the frame buffer / of the panel's own memory
 * @endverbatim
 */
#include <stdio.h>
#include <string.h>

#include "cyhal.h"
#include "cy_retarget_io.h"

#include "board.h"
#include "render.h"

/**
 * @brief Requests since the last uart_poll(), and the levels.
 */
static uart_request_t state = {.radio = -1};

/**
 * @brief Carry out one command line; false if it is unknown.
 */
static bool execute(const char *cmd)
{
    if (strcmp(cmd, "BTN0") == 0)
    {
        state.btn0 = true;
    }
    else if (strcmp(cmd, "BTN1") == 0)
    {
        state.btn1 = true;
    }
    else if (strcmp(cmd, "SLIDER OFF") == 0)
    {
        state.slider_on = false;
    }
    else if ((strncmp(cmd, "SLIDER ", 7u) == 0) && (cmd[7] >= '0') && (cmd[7] <= '9'))
    {
        const uint32_t max = (uint32_t)SLIDER_MAX;
        uint32_t v = 0u;
        for (size_t i = 7u; (cmd[i] >= '0') && (cmd[i] <= '9'); i++)
        {
            v = (v * 10u) + ((uint32_t)cmd[i] - (uint32_t)'0');
            v = (v > max) ? max : v;
        }
        state.slider = (uint16_t)v;
        state.slider_on = true;
    }
    else if ((strcmp(cmd, "AUTO 0") == 0) || (strcmp(cmd, "AUTO 1") == 0))
    {
        state.autopilot = (cmd[5] == '1');
    }
    else if (strcmp(cmd, "RADIO BT") == 0)
    {
        state.radio = 0;
    }
    else if (strcmp(cmd, "RADIO SIM") == 0)
    {
        state.radio = 1;
    }
    else if (strcmp(cmd, "STATUS") == 0)
    {
        state.status = true;
    }
    else if (strcmp(cmd, "FRAME") == 0)
    {
        state.dump = true;
    }
    else if (strcmp(cmd, "PANEL") == 0)
    {
        state.readback = true;
    }
    else
    {
        return false;
    }
    return true;
}

void uart_poll(uart_request_t *req)
{
    static char line[24];
    static size_t length;
    static bool overflow;

    uint8_t c;
    while ((cyhal_uart_readable(&cy_retarget_io_uart_obj) != 0u) &&
           (CY_RSLT_SUCCESS == cyhal_uart_getc(&cy_retarget_io_uart_obj, &c, 1u)))
    {
        const char ch = (char)c;
        if ((ch == '\r') || (ch == '\n'))
        {
            line[length] = '\0';
            if ((length != 0u) || overflow)
            {
                const bool ok = !overflow && execute(line);
                (void)printf("%s %s\r\n", ok ? "OK" : "ERR", line);
            }
            length = 0u;
            overflow = false;
        }
        else if ((c >= 0x20u) && (c < 0x7Fu) && (length < (sizeof(line) - 1u)))
        {
            line[length] = ch;
            length++;
        }
        else
        {
            overflow = true;
        }
    }

    *req = state;
    state.btn0 = false;
    state.btn1 = false;
    state.radio = -1;
    state.status = false;
    state.dump = false;
    state.readback = false;
}

/**
 * @brief Send bytes, however many the UART takes at a time.
 */
static void write_all(const uint8_t *data, size_t length)
{
    size_t sent = 0u;
    while (sent < length)
    {
        size_t chunk = length - sent;
        if (CY_RSLT_SUCCESS !=
            cyhal_uart_write(&cy_retarget_io_uart_obj, (void *)&data[sent], &chunk))
        {
            return;
        }
        sent += chunk;
    }
}

void uart_dump_frame(const uint8_t *frame)
{
    (void)printf("FRAME %d %d %d\r\n", SCREEN_W, SCREEN_H, (int)COL_COUNT);
    write_all(&render_palette[0][0], (size_t)COL_COUNT * 3u);
    write_all(frame, FRAME_SIZE);
    (void)printf("\r\nFRAME_END\r\n");
}

void uart_dump_panel(void)
{
    static uint8_t rgb[SCREEN_W * 3];
    (void)printf("PANEL %d %d\r\n", SCREEN_W, SCREEN_H);
    for (uint16_t row = 0u; row < (uint16_t)SCREEN_H; row++)
    {
        display_read_row(row, rgb);
        write_all(rgb, sizeof(rgb));
    }
    (void)printf("\r\nPANEL_END\r\n");
}
