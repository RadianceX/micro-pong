/** @file @brief Board services used by main.c (CY8CKIT-062-WIFI-BT with the CY8CKIT-028-TFT). */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app.h"

/* display.c */
bool display_init(void);
/** @brief Send the rows that changed since the last call (frame: 320x240 color_t). */
void display_present(const uint8_t *frame);
/** @brief Read one panel row back from the display's own memory (320 * 3 bytes RGB). */
void display_read_row(uint16_t row, uint8_t *rgb);

/* input.c */
bool input_init(void);
/** @brief Current CapSense state. */
void input_poll(input_t *in);
/** @brief Completed CapSense scans since start: shows that the sensing is alive. */
uint32_t input_scans(void);
/** @brief True once per press of the SW2 push button. */
bool input_sw2_pressed(void);

/* debug_uart.c */
typedef struct
{
    bool btn0; /**< One-frame pulses. */
    bool btn1;
    bool chord; /**< Hold both buttons long enough to quit a match. */
    bool slider_on;
    uint16_t slider;
    bool autopilot;
    int8_t radio; /**< -1 no request, 0 Bluetooth, 1 simulated. */
    bool status;
    bool dump;
    bool readback;
} uart_request_t;

/** @brief Process received commands. Pulses and requests are reported once, levels persist. */
void uart_poll(uart_request_t *req);
/** @brief Send the frame, or the panel memory, as binary with a text header. Blocks. */
void uart_dump_frame(const uint8_t *frame);
void uart_dump_panel(void);

/* ble_link.c */
/** @brief Start the Bluetooth stack (before the scheduler). The link reports progress itself. */
link_t ble_link_init(void);
/** @brief Print what the Bluetooth callbacks recorded. They must not print themselves. */
void ble_link_print_status(void);

/** @brief Hash of the chip's unique ID. */
uint32_t board_id(void);

#endif
