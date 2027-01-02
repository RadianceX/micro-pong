/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Board services used by main.c (CY8CKIT-062-WIFI-BT with the CY8CKIT-028-TFT).
 */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app.h"

/* display.c */
/**
 * @brief Start the display. Needs a running scheduler.
 * @return false if the pins are not available.
 */
bool display_init(void);
/**
 * @brief Send the rows that changed since the last call.
 * @param frame FRAME_SIZE bytes of color_t.
 */
void display_present(const uint8_t *frame);
/**
 * @brief Read a row back from the display's own memory.
 * @param row Row number.
 * @param rgb Result: SCREEN_W * 3 bytes.
 */
void display_read_row(uint16_t row, uint8_t *rgb);

/* input.c */
/**
 * @brief Start CapSense and the SW2 push button.
 * @return false if anything failed.
 */
bool input_init(void);
/**
 * @brief Current state of the CapSense buttons and slider.
 * @param in Result.
 */
void input_poll(input_t *in);
/**
 * @brief Shows that the sensing is alive.
 * @return Completed CapSense scans since start.
 */
uint32_t input_scans(void);
/**
 * @brief Debounced SW2 push button. Call once per frame.
 * @return true once per press.
 */
bool input_sw2_pressed(void);

/* debug_uart.c */
/**
 * @brief What was requested over the debug UART.
 */
typedef struct
{
    bool btn0;       /**< BTN0, for one frame. */
    bool btn1;       /**< BTN1, for one frame. */
    bool slider_on;  /**< A finger is on the slider. */
    uint16_t slider; /**< Where, 0 to SLIDER_MAX. */
    bool autopilot;  /**< The computer moves our paddle. */
    int8_t radio;    /**< -1 no request, 0 Bluetooth, 1 simulated. */
    bool status;     /**< Print the STATUS line. */
    bool dump;       /**< Send the frame. */
    bool readback;   /**< Send the display's memory. */
} uart_request_t;

/**
 * @brief Process received commands. Pulses and requests are reported once, levels persist.
 * @param req Result.
 */
void uart_poll(uart_request_t *req);
/**
 * @brief Send the frame as binary with a text header. Blocks.
 * @param frame FRAME_SIZE bytes of color_t.
 */
void uart_dump_frame(const uint8_t *frame);
/**
 * @brief Send the display's own memory as binary with a text header. Blocks.
 */
void uart_dump_panel(void);

/* ble_link.c */
/**
 * @brief Start the Bluetooth stack (before the scheduler). The link reports progress itself.
 * @return The radio.
 */
link_t ble_link_init(void);
/**
 * @brief Print what the Bluetooth callbacks recorded. They must not print themselves.
 */
void ble_link_print_status(void);

/**
 * @brief A number that differs between boards.
 * @return Hash of the chip's unique ID.
 */
uint32_t board_id(void);

#endif
