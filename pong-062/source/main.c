/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Board bring-up and the 60 Hz game task.
 */
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "cybsp.h"
#include "cyhal.h"
#include "cy_retarget_io.h"

#include "board.h"
#include "render.h"
#include "sim_peer.h"

#define UART_BAUD       (460800u) /**< Debug UART. */
#define FRAME_PERIOD_MS (16u)     /**< 60 Hz. */
#define MAX_FRAME_DT_MS (100u)    /**< Longer stalls (UART dumps) do not advance the game clock. */
#define GAME_TASK_STACK (2048u)   /**< Words. */
#define GAME_TASK_PRIO  (1u)      /**< Below the Bluetooth stack's tasks. */

static app_t app;         /**< This board's player. */
static sim_world_t world; /**< The simulated players, while they are chosen. */
static link_t bluetooth;  /**< The real radio. */
static bool simulated;    /**< The simulated radio is chosen. */

uint32_t board_id(void)
{
    const uint64_t uid = Cy_SysLib_GetUniqueId();
    uint32_t h = 2166136261u;
    for (uint32_t shift = 0u; shift < 64u; shift += 8u)
    {
        const uint32_t byte = (uint32_t)(uid >> shift) & 0xFFu;
        h = (h ^ byte) * 16777619u;
    }
    return h;
}

/** @brief Print a reason and stop. */
static void halt(const char *what)
{
    (void)printf("FATAL: %s\r\n", what);
    taskDISABLE_INTERRUPTS();
    for (;;)
    {
    }
}

/** @brief FreeRTOS calls this when a task overran its stack. */
void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    halt(name);
}

/** @brief FreeRTOS calls this when the heap is exhausted. */
void vApplicationMallocFailedHook(void)
{
    halt("out of heap");
}

/** @brief Switch between Bluetooth and the simulated players. */
static void choose_radio(bool sim, uint32_t now)
{
    if (sim == simulated)
    {
        return;
    }
    if (sim)
    {
        sim_init(&world, board_id() ^ now, now);
    }
    if (app_set_link(&app, sim ? world.player : bluetooth))
    {
        simulated = sim;
    }
    (void)printf("RADIO %s\r\n", simulated ? "SIM" : "BT");
}

/** @brief Everything a test wants to know, on one line. */
static void print_status(uint32_t frame_us)
{
    static const char *const screens[] = {"MENU", "PAIRING", "CONFIRM", "GAME"};
    static const char *const phases[] = {"SERVE", "PLAY", "OVER"};
    const pong_t *p = &app.pong;
    (void)printf("STATUS screen=%s radio=%s sel=%u peers=%u peer_sel=%u coop=%d side=%u phase=%s "
                 "paused=%d reconnecting=%d "
                 "score=%u:%u ball=%ld,%ld paddles=%ld,%ld opponent=%s answers=%u,%u notice='%s' "
                 "scans=%lu work_us=%lu heap_used=%d stack_free=%lu\r\n",
                 screens[app.screen], simulated ? "SIM" : "BT", app.menu_sel, app.peer_count,
                 app.peer_sel, app.coop, app.side, phases[p->phase], app_paused(&app),
                 app_reconnecting(&app), p->score[0], p->score[1], (long)(p->ball_x / 256),
                 (long)(p->ball_y / 256), (long)(p->paddle[0] / 256), (long)(p->paddle[1] / 256),
                 (app.opponent.name[0] != '\0') ? app.opponent.name : "-", app.my_answer,
                 app.their_answer, app.notice, (unsigned long)input_scans(),
                 (unsigned long)frame_us, (int)mallinfo().uordblks,
                 (unsigned long)uxTaskGetStackHighWaterMark(NULL));
    for (uint8_t i = 0u; (app.screen == SCR_PAIRING) && (i < app.peer_count); i++)
    {
        (void)printf("PEER %u %s %d\r\n", i, app.peers[i].info.name, app.peers[i].info.rssi);
    }
    ble_link_print_status();
}

/** @brief Add the requests from the UART to the real input. */
static void merge_uart(const uart_request_t *req, input_t *in)
{
    static ai_t pilot = {.rng = 1u, .aim = Q8(FIELD_W / 2), .speed = Q8(5), .max_error = Q8(34)};

    in->btn0 = in->btn0 || req->btn0;
    in->btn1 = in->btn1 || req->btn1;
    if (req->slider_on)
    {
        in->slider_active = true;
        in->slider = req->slider;
    }
    if (req->autopilot && (app.screen == SCR_GAME) && !app_paused(&app))
    {
        bot_play(&app, &pilot, in);
    }
}

/** @brief One frame every 16 ms: input, game, drawing, display. */
static void game_task(void *arg)
{
    static uint8_t frame[FRAME_SIZE];
    (void)arg;
    /* The display driver's delays need a running scheduler. */
    (void)printf("TEST %s: TFT init\r\n", display_init() ? "PASS" : "FAIL");
    (void)printf("TEST %s: CapSense init\r\n", input_init() ? "PASS" : "FAIL");

    uint32_t game_now = 0u;
    TickType_t last = xTaskGetTickCount();
    TickType_t wake = last;
    uint32_t work_us = 0u;
    screen_t shown = SCR_MENU;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    app_init(&app, bluetooth, board_id(), game_now);
    for (;;)
    {
        const TickType_t tick = xTaskGetTickCount();
        const uint32_t dt = tick - last;
        last = tick;
        game_now += (dt > MAX_FRAME_DT_MS) ? MAX_FRAME_DT_MS : dt;
        const uint32_t start = DWT->CYCCNT;

        uart_request_t req;
        input_t in;
        uart_poll(&req);
        input_poll(&in);
        merge_uart(&req, &in);
        if (input_sw2_pressed())
        {
            choose_radio(!simulated, game_now);
        }
        if (req.radio >= 0)
        {
            choose_radio(req.radio == 1, game_now);
        }

        if (simulated)
        {
            sim_tick(&world, game_now);
        }
        app_tick(&app, &in, game_now);
        render_app(&app, frame);
        display_present(frame);
        work_us = (DWT->CYCCNT - start) / (SystemCoreClock / 1000000u);

        if (app.screen != shown)
        {
            shown = app.screen;
            print_status(work_us);
        }
        if (req.status)
        {
            print_status(work_us);
        }
        if (req.dump)
        {
            uart_dump_frame(frame);
        }
        if (req.readback)
        {
            uart_dump_panel();
        }
        /* Always give way, even after an overrun. */
        if (xTaskDelayUntil(&wake, FRAME_PERIOD_MS) == pdFALSE)
        {
            wake = xTaskGetTickCount();
            vTaskDelay(1);
        }
    }
}

/** @brief Bring the board up and start the scheduler. */
int main(void)
{
    if (CY_RSLT_SUCCESS != cybsp_init())
    {
        CY_ASSERT(0);
    }
    __enable_irq();
    if (CY_RSLT_SUCCESS != cy_retarget_io_init(CYBSP_DEBUG_UART_TX, CYBSP_DEBUG_UART_RX, UART_BAUD))
    {
        CY_ASSERT(0);
    }
    (void)setvbuf(stdout, NULL, _IONBF, 0);
    (void)printf("\r\nmicro-pong starting\r\n");
    bluetooth = ble_link_init();

    if (pdPASS != xTaskCreate(game_task, "game", GAME_TASK_STACK, NULL, GAME_TASK_PRIO, NULL))
    {
        halt("game task");
    }
    vTaskStartScheduler();
    halt("scheduler returned");
}
