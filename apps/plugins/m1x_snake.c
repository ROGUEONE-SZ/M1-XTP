/***************************************************************************
 * M1-XTP Snake: Rockbox's snake rules (eat, grow, don't bite yourself) in
 * the theme's colours. The food is a tiny tape spool; the snake's head has
 * an eye.
 *
 * Controls: the wheel turns left or right; |<< >>| Select (up) and Play
 * (down) steer directly; Menu pauses.
 * Difficulty: Speed Slow / Normal / Fast; Walls On (the edge ends the game)
 * or Off (wrap around).
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "plugin.h"
#include "lib/m1x_game.h"
#include "lib/helper.h"

#define GAME "snake"
#define CELL 10
#define TOP 22
#define COLS (LCD_WIDTH / CELL)
#define ROWS ((LCD_HEIGHT - TOP) / CELL)
#define MAXLEN (COLS * ROWS)

static const char * const speed_l[] = { "Slow", "Normal", "Fast" };
static const char * const walls_l[] = { "On", "Off" };
static const char * const wheel_l[] = { "Slow", "Normal", "Fast" };
static const int wheel_per[] = { 24, 16, 10 };   /* positions per turn */
static struct rg_option opts[] = {
    { "speed", "Speed", speed_l, 3, 1 },
    { "walls", "Walls", walls_l, 2, 0 },
    { "wheel", "Wheel", wheel_l, 3, 1 },   /* how much turning steers */
};
static const int step_ticks[] = { HZ * 18 / 100, HZ * 12 / 100, HZ * 7 / 100 };

static unsigned char sx[MAXLEN], sy[MAXLEN];   /* the body, head first */
static int len, dir, next_dir, fx, fy, score;
static const int dxs[4] = { 1, 0, -1, 0 }, dys[4] = { 0, 1, 0, -1 };   /* R D L U */

static void slot(char *buf, int n)
{
    rb->snprintf(buf, n, "s%dw%d", opts[0].value, opts[1].value);
}

static void detail(char *buf, int n)
{
    char s[16];
    slot(s, sizeof s);
    int b = rg_best(GAME, s);
    if (b > 0)
        rb->snprintf(buf, n, "Best: %d", b);
    else
        rb->strlcpy(buf, "Best: no score yet", n);
}

static bool on_snake(int x, int y)
{
    for (int i = 0; i < len; i++)
        if (sx[i] == x && sy[i] == y)
            return true;
    return false;
}

static void place_food(void)
{
    do {
        fx = rb->rand() % COLS;
        fy = rb->rand() % ROWS;
    } while (on_snake(fx, fy));
}

static void draw(void)
{
    char s[24];
    rb->lcd_set_background(rg.bg);
    rb->lcd_clear_display();
    /* the score bar */
    rb->lcd_set_foreground(rg.fg);
    rb->snprintf(s, sizeof s, "%d", score);
    rb->lcd_setfont(FONT_UI);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_putsxy(8, 3, s);
    char b[16];
    slot(b, sizeof b);
    rb->snprintf(s, sizeof s, "Best %d", MAX(score, rg_best(GAME, b)));
    int w;
    rb->lcd_getstringsize(s, &w, NULL);
    rb->lcd_set_foreground(rg.dim);
    rb->lcd_putsxy(LCD_WIDTH - w - 8, 3, s);
    rb->lcd_set_drawmode(DRMODE_SOLID);
    /* the field */
    rb->lcd_set_foreground(rg.panel);
    rb->lcd_fillrect(0, TOP, LCD_WIDTH, ROWS * CELL);
    if (opts[1].value == 0)
    {   /* walls: a solid edge */
        rb->lcd_set_foreground(rg.fg);
        rb->lcd_drawrect(0, TOP, LCD_WIDTH, ROWS * CELL);
    }
    else
    {   /* no walls: a dotted edge */
        rb->lcd_set_foreground(rg.line);
        for (int x = 0; x < LCD_WIDTH; x += 6)
        {
            rb->lcd_drawpixel(x, TOP);
            rb->lcd_drawpixel(x, TOP + ROWS * CELL - 1);
        }
        for (int y = TOP; y < TOP + ROWS * CELL; y += 6)
        {
            rb->lcd_drawpixel(0, y);
            rb->lcd_drawpixel(LCD_WIDTH - 1, y);
        }
    }
    /* the food: a little tape spool */
    int cx = fx * CELL + CELL / 2, cy = TOP + fy * CELL + CELL / 2;
    rb->lcd_set_foreground(rg.fg);
    rg_disc(cx, cy, CELL / 2);
    rb->lcd_set_foreground(rg.bg);
    rg_disc(cx, cy, 2);
    /* the body, then the head with its eye */
    for (int i = len - 1; i >= 0; i--)
    {
        int x = sx[i] * CELL, y = TOP + sy[i] * CELL;
        rb->lcd_set_foreground(i == 0 ? rg.fg : rg.acc);
        rg_rbox(x + 1, y + 1, CELL - 2, CELL - 2, 3);
    }
    {
        int x = sx[0] * CELL, y = TOP + sy[0] * CELL;
        rb->lcd_set_foreground(rg.acc);
        if (dxs[dir])
            rb->lcd_fillrect(x + (dxs[dir] > 0 ? 5 : 2), y + 3, 3, 4);
        else
            rb->lcd_fillrect(x + 3, y + (dys[dir] > 0 ? 5 : 2), 4, 3);
    }
    rb->lcd_update();
}

/* one game; returns the score, or -1 to quit to the start card, -2 for USB */
static int play(void)
{
    len = 3;
    dir = next_dir = 0;
    for (int i = 0; i < len; i++)
    {
        sx[i] = COLS / 2 - i;
        sy[i] = ROWS / 2;
    }
    score = 0;
    place_food();
    int wheel = 0;
    rg_wheel();                       /* start from where the finger is */
    draw();
    rb->sleep(HZ * 3 / 4);            /* a moment to get ready */
    rb->button_clear_queue();
    long next = *rb->current_tick + step_ticks[opts[0].value];
    while (true)
    {
        long b = rb->button_get_w_tmo(MAX(1, next - *rb->current_tick));
        rg_feed(b);
        {   /* a sixth of a turn turns once; one turn per step at most */
            int t = rg_wheel_steps(&wheel, wheel_per[opts[2].value]);
            if (t > 0 && next_dir == dir) next_dir = (dir + 1) % 4;
            if (t < 0 && next_dir == dir) next_dir = (dir + 3) % 4;
        }
        switch (b)
        {
            case BUTTON_SCROLL_FWD:
            case BUTTON_SCROLL_FWD | BUTTON_REPEAT:
            case BUTTON_SCROLL_BACK:
            case BUTTON_SCROLL_BACK | BUTTON_REPEAT:
                break;
            case BUTTON_RIGHT:  if (dir != 2) next_dir = 0; break;
            case BUTTON_PLAY:   if (dir != 3) next_dir = 1; break;
            case BUTTON_LEFT:   if (dir != 0) next_dir = 2; break;
            case BUTTON_SELECT: if (dir != 1) next_dir = 3; break;
            case BUTTON_MENU | BUTTON_REL:
            {
                bool usb;
                rg_screen_end();
                bool resume = rg_pause(&usb);
                rg_screen_begin();
                if (usb) return -2;
                if (!resume) return -1;
                draw();
                next = *rb->current_tick + HZ / 2;
                break;
            }
            default:
                if (rb->default_event_handler(b) == SYS_USB_CONNECTED)
                    return -2;
                break;
        }
        if (TIME_BEFORE(*rb->current_tick, next))
            continue;
        next += step_ticks[opts[0].value];
        if (TIME_AFTER(*rb->current_tick, next))
            next = *rb->current_tick + step_ticks[opts[0].value];
        dir = next_dir;
        int nx = sx[0] + dxs[dir], ny = sy[0] + dys[dir];
        if (nx < 0 || ny < 0 || nx >= COLS || ny >= ROWS)
        {
            if (opts[1].value == 0)
                return score;               /* walls on: the edge ends it */
            nx = (nx + COLS) % COLS;
            ny = (ny + ROWS) % ROWS;
        }
        bool eat = nx == fx && ny == fy;
        /* biting yourself (the tail cell moves away unless we grow) */
        for (int i = 0; i < len - (eat ? 0 : 1); i++)
            if (sx[i] == nx && sy[i] == ny)
                return score;
        if (eat && len < MAXLEN)
            len++;
        for (int i = len - 1; i > 0; i--)
        {
            sx[i] = sx[i - 1];
            sy[i] = sy[i - 1];
        }
        sx[0] = nx;
        sy[0] = ny;
        if (eat)
        {
            score++;
            if (len >= MAXLEN)
                return score;
            place_food();
        }
        draw();
        rg_perf_frame();
    }
}

enum plugin_status plugin_start(const void *parameter)
{
    (void)parameter;
    rg_init();
    bool usb = false;
    while (!usb && rg_start_card("Snake", GAME, opts, 3, detail, &usb))
    {
        bool again = true;
        while (again && !usb)
        {
            rg_screen_begin();
            backlight_ignore_timeout();
            rg_boost(true);
            rg_perf_begin(GAME, opts[0].value);
            int s = play();
            rg_perf_end();
            rg_boost(false);
            backlight_use_settings();
            rg_screen_end();
            if (s == -2) { usb = true; break; }
            if (s == -1) break;
            char sl[16], d[48];
            slot(sl, sizeof sl);
            bool best = rg_submit(GAME, sl, s);
            if (best)
                rb->snprintf(d, sizeof d, "Score %d. A new best!", s);
            else
                rb->snprintf(d, sizeof d, "Score %d. Best %d.", s, rg_best(GAME, sl));
            again = rg_play_again(d, &usb);
        }
    }
    rg_save();
    return usb ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
}
