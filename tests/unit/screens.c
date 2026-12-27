/*
 * Copyright (C) 2026 RadianceX
 *
 * SPDX-License-Identifier: 0BSD
 */

/* Draws every screen to PPM files, to look at the UI without a board. */
#include <stdio.h>
#include <string.h>

#include "render.h"
#include "sim_peer.h"

static sim_world_t world;
static app_t me;
static input_t in;
static uint32_t now;
static ai_t ai;

static void run(uint32_t ms, bool pilot)
{
    for (uint32_t t = 0; t < ms; t += 16)
    {
        now += 16;
        if (pilot && (me.screen == SCR_GAME))
        {
            bot_play(&me, &ai, &in);
        }
        sim_tick(&world, now);
        app_tick(&me, &in, now);
    }
}
static void press(void)
{
    in.btn0 = true;
    run(40, false);
    in.btn0 = false;
    run(40, false);
}
static void shot(const char *dir, const char *name)
{
    static uint8_t frame[SCREEN_W * SCREEN_H];
    char path[256];
    (void)snprintf(path, sizeof(path), "%s_%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        perror(path);
        return;
    }
    render_app(&me, frame);
    (void)fprintf(f, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
    for (size_t i = 0; i < sizeof(frame); i++)
    {
        (void)fwrite(render_palette[frame[i]], 1, 3, f);
    }
    (void)fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = (argc > 1) ? argv[1] : "screen";
    sim_init(&world, 5u, now);
    app_init(&me, world.player, 6u, now);
    ai_init(&ai, 3u, Q8(5), Q8(20));
    run(100, false);
    shot(dir, "1menu");
    press();
    shot(dir, "12difficulty");
    press();
    run(500, false);
    shot(dir, "2ready");
    run(9000, true);
    shot(dir, "3single");
    while (me.pong.phase != PHASE_OVER)
    {
        run(16, true);
    }
    run(600, false);
    shot(dir, "4over");
    in.slider_active = false;
    in.btn1 = true;
    run(40, false);
    in.btn1 = false;
    run(40, false);
    me.menu_sel = 1u;
    press();
    shot(dir, "5search");
    run(4000, false);
    shot(dir, "6pairing");
    press();
    run(600, false);
    shot(dir, "7confirm");
    press();
    run(100, false);
    shot(dir, "8waiting");
    run(9000, true);
    shot(dir, "9coop");
    in.slider_active = false;
    in.btn1 = true;
    run(40, false);
    in.btn1 = false;
    run(40, false);
    shot(dir, "10paused");
    run(500, false);
    press();
    run(3500, true);
    shot(dir, "11reconnecting");
    return 0;
}
