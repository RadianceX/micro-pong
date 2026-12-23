/** @file @brief Board bring-up and the 60 Hz game task. */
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

#define UART_BAUD       (460800u)
#define FRAME_PERIOD_MS (16u)
#define MAX_FRAME_DT_MS (100u) /* longer stalls (UART dumps) do not advance the game clock */
#define GAME_TASK_STACK (2048u)
#define GAME_TASK_PRIO  (1u) /* below the Bluetooth stack's tasks */
#define CHORD_PRESS_MS  (800u)

static uint8_t frame[SCREEN_W * SCREEN_H] __attribute__((aligned(4)));
static app_t app;
static sim_world_t world;
static link_t ble;
static bool simulated;

uint32_t board_id(void)
{
    const uint64_t uid = Cy_SysLib_GetUniqueId();
    uint32_t h = 2166136261u;
    for (int i = 0; i < 8; i++)
    {
        h = (h ^ (uint8_t)(uid >> (8 * i))) * 16777619u;
    }
    return h;
}

static void halt(const char *what)
{
    printf("FATAL: %s\r\n", what);
    taskDISABLE_INTERRUPTS();
    for (;;)
    {
    }
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    halt(name);
}

void vApplicationMallocFailedHook(void)
{
    halt("out of heap");
}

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
    if (app_set_link(&app, sim ? world.player : ble))
    {
        simulated = sim;
    }
    printf("RADIO %s\r\n", simulated ? "SIM" : "BT");
}

static void print_status(uint32_t frame_us)
{
    static const char *const screens[] = {"MENU", "PAIRING", "CONFIRM", "GAME"};
    static const char *const phases[] = {"SERVE", "PLAY", "OVER"};
    const pong_t *p = &app.pong;
    printf("STATUS screen=%s radio=%s sel=%u peers=%u peer_sel=%u coop=%d side=%u phase=%s "
           "score=%u:%u ball=%ld,%ld paddles=%ld,%ld opponent=%s answers=%u,%u notice='%s' "
           "scans=%lu work_us=%lu heap_used=%d stack_free=%lu\r\n",
           screens[app.screen], simulated ? "SIM" : "BT", app.menu_sel, app.peer_count,
           app.peer_sel, app.coop, app.side, phases[p->phase], p->score[0], p->score[1],
           (long)(p->ball_x / 256), (long)(p->ball_y / 256), (long)(p->paddle[0] / 256),
           (long)(p->paddle[1] / 256), (app.opponent.name[0] != '\0') ? app.opponent.name : "-",
           app.my_answer, app.their_answer, app.notice, (unsigned long)input_scans(),
           (unsigned long)frame_us, (int)mallinfo().uordblks,
           (unsigned long)uxTaskGetStackHighWaterMark(NULL));
    for (int i = 0; (app.screen == SCR_PAIRING) && (i < app.peer_count); i++)
    {
        printf("PEER %d %s %d\r\n", i, app.peers[i].info.name, app.peers[i].info.rssi);
    }
    ble_link_print_status();
}

static void merge_uart(const uart_request_t *req, input_t *in, uint32_t now)
{
    static uint32_t chord_until;
    static ai_t pilot = {.rng = 1u, .aim = Q8(FIELD_W / 2), .speed = Q8(5), .max_error = Q8(34)};

    in->btn0 = in->btn0 || req->btn0;
    in->btn1 = in->btn1 || req->btn1;
    if (req->slider_on)
    {
        in->slider_active = true;
        in->slider = req->slider;
    }
    if (req->autopilot && (app.screen == SCR_GAME))
    {
        bot_play(&app, &pilot, in);
    }
    if (req->chord)
    {
        chord_until = now + CHORD_PRESS_MS;
    }
    if ((int32_t)(chord_until - now) > 0)
    {
        in->btn0 = true;
        in->btn1 = true;
    }
}

static void game_task(void *arg)
{
    (void)arg;
    /* The display driver's delays need a running scheduler. */
    printf("TEST %s: TFT init\r\n", display_init() ? "PASS" : "FAIL");
    printf("TEST %s: CapSense init\r\n", input_init() ? "PASS" : "FAIL");

    uint32_t game_now = 0u;
    TickType_t last = xTaskGetTickCount();
    TickType_t wake = last;
    uint32_t work_us = 0u;
    screen_t shown = SCR_MENU;

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    app_init(&app, ble, board_id(), game_now);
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
        merge_uart(&req, &in, game_now);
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
    printf("\r\nmicro-pong starting\r\n");
    ble = ble_link_init();

    if (pdPASS != xTaskCreate(game_task, "game", GAME_TASK_STACK, NULL, GAME_TASK_PRIO, NULL))
    {
        halt("game task");
    }
    vTaskStartScheduler();
    halt("scheduler returned");
}
