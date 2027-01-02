/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/**
 * @file
 * @brief Drawing.
 */
#include "render.h"

#include <stdio.h>
#include <string.h>

#include "font.h"
#include "timing.h"

const uint8_t render_palette[COL_COUNT][3] = {
    [COL_BG] = {8, 12, 24},        [COL_DIM] = {40, 52, 84},      [COL_GRAY] = {136, 148, 172},
    [COL_WHITE] = {248, 252, 248}, [COL_ACCENT] = {64, 200, 248}, [COL_SELECT] = {24, 72, 136},
    [COL_GOOD] = {72, 220, 112},   [COL_BAD] = {240, 72, 72},     [COL_WARN] = {248, 196, 64},
    [COL_THEM] = {248, 140, 72},
};

/**
 * @brief Filled rectangle, clipped to the screen.
 */
static void fill(uint8_t *f, int x, int y, int w, int h, color_t c)
{
    const int x0 = (x < 0) ? 0 : x;
    const int y0 = (y < 0) ? 0 : y;
    const int x1 = ((x + w) > SCREEN_W) ? SCREEN_W : (x + w);
    const int y1 = ((y + h) > SCREEN_H) ? SCREEN_H : (y + h);
    const int width = x1 - x0;
    for (int row = y0; (row < y1) && (width > 0); row++)
    {
        (void)memset(&f[(row * SCREEN_W) + x0], (int)c, (size_t)width);
    }
}

/**
 * @brief Outline, 2 pixels thick.
 */
static void frame_box(uint8_t *f, int x, int y, int w, int h, color_t c)
{
    fill(f, x, y, w, 2, c);
    fill(f, x, y + h - 2, w, 2, c);
    fill(f, x, y, 2, h, c);
    fill(f, x + w - 2, y, 2, h, c);
}

/**
 * @brief Width of a text in pixels.
 */
static int text_width(const char *s, int scale)
{
    return ((int)strlen(s) * 6 * scale) - scale;
}

/**
 * @brief Text with its top left corner at x, y.
 */
static void text(uint8_t *f, int x, int y, const char *s, int scale, color_t c)
{
    int left = x;
    for (size_t i = 0u; s[i] != '\0'; i++)
    {
        uint32_t code = (uint32_t)s[i];
        if ((code >= (uint32_t)'a') && (code <= (uint32_t)'z'))
        {
            code -= 0x20u; /* to upper case */
        }
        if ((code < FONT_FIRST) || (code >= (FONT_FIRST + FONT_GLYPHS)))
        {
            code = (uint32_t)'?';
        }
        const uint8_t *glyph = font_5x7[code - FONT_FIRST];
        for (int col = 0; col < FONT_COLUMNS; col++)
        {
            uint32_t bits = glyph[col];
            for (int row = 0; row < FONT_ROWS; row++)
            {
                if ((bits & 1u) != 0u)
                {
                    fill(f, left + (col * scale), y + (row * scale), scale, scale, c);
                }
                bits >>= 1u;
            }
        }
        left += 6 * scale;
    }
}

/**
 * @brief Text in the middle of the screen.
 */
static void centered(uint8_t *f, int y, const char *s, int scale, color_t c)
{
    text(f, (SCREEN_W - text_width(s, scale)) / 2, y, s, scale, c);
}

/**
 * @brief The message to the player, if there is one.
 */
static void draw_notice(const app_t *a, uint8_t *f, int y)
{
    if (a->notice[0] != '\0')
    {
        fill(f, 0, y, SCREEN_W, 13, COL_WARN);
        centered(f, y + 3, a->notice, 1, COL_BG);
    }
}

/**
 * @brief Rows to choose from, 36 px apart; the first text line is at y.
 */
static void draw_rows(uint8_t *f, int y, const char *const items[], int count, int selected)
{
    for (int i = 0; i < count; i++)
    {
        const int top = y + (i * 36);
        if (i == selected)
        {
            fill(f, 50, top - 7, 220, 28, COL_SELECT);
            frame_box(f, 50, top - 7, 220, 28, COL_ACCENT);
        }
        centered(f, top, items[i], 2, (i == selected) ? COL_WHITE : COL_GRAY);
    }
}

/**
 * @brief Main menu.
 */
static void draw_menu(const app_t *a, uint8_t *f)
{
    static const char *const items[MENU_ITEMS] = {"SINGLE PLAYER", "CO-OP"};
    char line[40];

    centered(f, 34, "MICRO PONG", 4, COL_WHITE);
    fill(f, 60, 70, 60, 4, COL_THEM);
    fill(f, 200, 70, 60, 4, COL_ACCENT);
    fill(f, 156, 68, 8, 8, COL_WHITE);
    draw_rows(f, 100, items, MENU_ITEMS, (int)a->menu_sel);
    (void)snprintf(line, sizeof(line), "RADIO: %s  (SW2 CHANGES)", a->link.ops->label);
    centered(f, 196, line, 1, COL_GRAY);
    draw_notice(a, f, 208);
    centered(f, 226, "SLIDER ENDS: UP/DOWN   BTN0: SELECT", 1, COL_GRAY);
}

/**
 * @brief Strength of the computer player.
 */
static void draw_difficulty(const app_t *a, uint8_t *f)
{
    static const char *const items[AI_LEVELS] = {"EASY", "NORMAL", "HARD"};

    centered(f, 34, "DIFFICULTY", 3, COL_WHITE);
    draw_rows(f, 90, items, AI_LEVELS, (int)a->difficulty);
    centered(f, 226, "BTN0: START   BTN1: BACK", 1, COL_GRAY);
}

/**
 * @brief Four bars.
 */
static void draw_signal(uint8_t *f, int x, int y, int rssi)
{
    static const int8_t steps[4] = {-90, -78, -66, -54};
    for (int i = 0; i < 4; i++)
    {
        const int h = 4 + (i * 3);
        fill(f, x + (i * 5), y + 13 - h, 3, h, (rssi >= steps[i]) ? COL_GOOD : COL_DIM);
    }
}

/**
 * @brief List of opponents.
 */
static void draw_pairing(const app_t *a, uint8_t *f)
{
    char line[40];
    centered(f, 8, "CHOOSE OPPONENT", 2, COL_WHITE);
    if (a->self.name[0] != '\0')
    {
        (void)snprintf(line, sizeof(line), "YOU ARE %s - %s", a->self.name, a->link.ops->label);
        centered(f, 28, line, 1, COL_GRAY);
    }

    const link_status_t status = a->link.ops->status(a->link.ctx);
    if (status == LINK_FAILED)
    {
        centered(f, 110, "BLUETOOTH ERROR", 2, COL_BAD);
    }
    else if (a->peer_count == 0u)
    {
        static const char *const dots[4] = {"", ".", "..", "..."};
        (void)snprintf(line, sizeof(line), "%s%s",
                       (status == LINK_STARTING) ? "STARTING RADIO" : "SEARCHING",
                       dots[(a->now / 400u) % 4u]);
        centered(f, 110, line, 2, COL_GRAY);
    }
    else
    {
        for (int i = 0; i < (int)a->peer_count; i++)
        {
            const link_peer_t *p = &a->peers[i].info;
            const int y = 42 + (i * 20);
            const bool selected = (i == (int)a->peer_sel);
            if (selected)
            {
                fill(f, 10, y, 300, 19, COL_SELECT);
            }
            text(f, 18, y + 3, p->name, 2, selected ? COL_WHITE : COL_GRAY);
            (void)snprintf(line, sizeof(line), "%d DBM", (int)p->rssi);
            text(f, 226, y + 6, line, 1, COL_GRAY);
            draw_signal(f, 284, y + 3, p->rssi);
        }
    }
    draw_notice(a, f, 208);
    centered(f, 226, "SLIDER: UP/DOWN   BTN0: INVITE   BTN1: BACK", 1, COL_GRAY);
}

/**
 * @brief "Play together?"
 */
static void draw_confirm(const app_t *a, uint8_t *f)
{
    char line[40];
    const bool connecting = a->conn == CONN_PICKING;
    frame_box(f, 16, 24, 288, 184, COL_ACCENT);
    centered(f, 44, (a->initiator || connecting) ? "PLAY AGAINST" : "INVITATION FROM", 2, COL_GRAY);
    centered(f, 70, a->opponent.name, 3, COL_WHITE);

    if (a->my_answer == ANSWER_YES)
    {
        centered(f, 118, "YOU SAID YES", 2, COL_GOOD);
    }
    else
    {
        static const char *const options[2] = {"YES", "NO"};
        for (int i = 0; i < 2; i++)
        {
            const int x = 70 + (i * 100);
            const bool selected = (i == (int)a->confirm_sel);
            if (selected)
            {
                fill(f, x, 108, 80, 32, COL_SELECT);
                frame_box(f, x, 108, 80, 32, COL_ACCENT);
            }
            text(f, x + 40 - (text_width(options[i], 2) / 2), 117, options[i], 2,
                 selected ? COL_WHITE : COL_GRAY);
        }
    }

    if (connecting)
    {
        centered(f, 164, "CONNECTING...", 1, COL_WARN);
    }
    else if (a->their_answer == ANSWER_YES)
    {
        (void)snprintf(line, sizeof(line), "%s SAID YES", a->opponent.name);
        centered(f, 164, line, 1, COL_GOOD);
    }
    else
    {
        (void)snprintf(line, sizeof(line), "WAITING FOR %s", a->opponent.name);
        centered(f, 164, line, 1, COL_WARN);
    }
    centered(f, 226, "SLIDER: YES/NO   BTN0: OK   BTN1: CANCEL", 1, COL_GRAY);
}

/**
 * @brief World to screen: the guest sees the field rotated by 180 degrees.
 */
static int view(const app_t *a, int32_t q8, int size)
{
    const int px = (int)(q8 / 256);
    return (a->side == 0u) ? px : (size - px);
}

/**
 * @brief Pause menu on top of the match.
 */
static void draw_pause(const app_t *a, uint8_t *f)
{
    static const char *const options[2] = {"RESUME", "EXIT"};
    char line[40];
    fill(f, 60, 46, 200, 148, COL_BG);
    frame_box(f, 60, 46, 200, 148, COL_ACCENT);
    centered(f, 58, "PAUSED", 3, COL_WHITE);
    if (a->coop)
    {
        (void)snprintf(line, sizeof(line), "BY %s", a->pause_mine ? "YOU" : a->opponent.name);
        centered(f, 88, line, 1, COL_WARN);
    }
    for (int i = 0; i < 2; i++)
    {
        const int y = 104 + (i * 32);
        const bool selected = (i == (int)a->pause_sel);
        if (selected)
        {
            fill(f, 90, y, 140, 28, COL_SELECT);
            frame_box(f, 90, y, 140, 28, COL_ACCENT);
        }
        centered(f, y + 7, options[i], 2, selected ? COL_WHITE : COL_GRAY);
    }
    centered(f, 176, "BTN0: SELECT  BTN1: RESUME", 1, COL_GRAY);
}

/**
 * @brief Match, final score, and what lies on top of them.
 */
static void draw_match(const app_t *a, uint8_t *f)
{
    const pong_t *p = &a->pong;
    const int me = a->side;
    const int them = 1 - me;
    char line[40];

    for (int x = 4; x < SCREEN_W; x += 16)
    {
        fill(f, x, (SCREEN_H / 2) - 1, 8, 2, COL_DIM);
    }
    (void)snprintf(line, sizeof(line), "%u", (unsigned)p->score[them]);
    text(f, 12, 72, line, 5, COL_DIM);
    (void)snprintf(line, sizeof(line), "%u", (unsigned)p->score[me]);
    text(f, 12, 134, line, 5, COL_DIM);

    fill(f, view(a, p->paddle[them], SCREEN_W) - (PADDLE_W / 2), PADDLE_INSET, PADDLE_W, PADDLE_H,
         COL_THEM);
    fill(f, view(a, p->paddle[me], SCREEN_W) - (PADDLE_W / 2), SCREEN_H - PADDLE_INSET - PADDLE_H,
         PADDLE_W, PADDLE_H, COL_ACCENT);

    if (p->phase == PHASE_OVER)
    {
        const bool won = pong_winner(p) == me;
        fill(f, 50, 66, 220, 108, COL_BG);
        frame_box(f, 50, 66, 220, 108, won ? COL_GOOD : COL_BAD);
        centered(f, 80, won ? "YOU WIN" : "YOU LOSE", 4, won ? COL_GOOD : COL_BAD);
        (void)snprintf(line, sizeof(line), "%u : %u", (unsigned)p->score[me],
                       (unsigned)p->score[them]);
        centered(f, 120, line, 3, COL_WHITE);
        centered(f, 156, a->coop ? "BTN0: OPPONENTS  BTN1: MENU" : "BTN0: AGAIN  BTN1: MENU", 1,
                 COL_GRAY);
        return;
    }

    if (app_paused(a))
    {
        draw_pause(a, f);
        return;
    }
    if (app_reconnecting(a))
    {
        const uint32_t left =
            time_reached(a->now, a->rejoin_deadline) ? 0u : (a->rejoin_deadline - a->now);
        fill(f, 50, 66, 220, 108, COL_BG);
        frame_box(f, 50, 66, 220, 108, COL_WARN);
        centered(f, 80, "RECONNECTING", 2, COL_WARN);
        (void)snprintf(line, sizeof(line), "%u", (unsigned)((left + 999u) / 1000u));
        centered(f, 110, line, 3, COL_WHITE);
        centered(f, 156, "BTN1: EXIT", 1, COL_GRAY);
        return;
    }
    if (!time_reached(a->now, a->resume_at))
    {
        centered(f, 90, "GET READY", 2, COL_WHITE);
    }

    if ((p->phase == PHASE_SERVE) && (p->score[0] == 0u) && (p->score[1] == 0u))
    {
        (void)snprintf(line, sizeof(line), "%s", a->coop ? a->opponent.name : "COMPUTER");
        centered(f, 26, line, 2, COL_THEM);
        centered(f, 196, "BTN1: PAUSE", 1, COL_GRAY);
        centered(f, 90, "GET READY", 2, COL_WHITE);
    }
    fill(f, view(a, p->ball_x, SCREEN_W) - (BALL_SIZE / 2),
         view(a, p->ball_y, SCREEN_H) - (BALL_SIZE / 2), BALL_SIZE, BALL_SIZE, COL_WHITE);
}

void render_app(const app_t *a, uint8_t *frame)
{
    (void)memset(frame, (int)COL_BG, FRAME_SIZE);
    switch (a->screen)
    {
    case SCR_MENU:
        draw_menu(a, frame);
        break;
    case SCR_DIFFICULTY:
        draw_difficulty(a, frame);
        break;
    case SCR_PAIRING:
        draw_pairing(a, frame);
        break;
    case SCR_CONFIRM:
        draw_confirm(a, frame);
        break;
    case SCR_GAME:
    default:
        draw_match(a, frame);
        break;
    }
}
