/***************************************************************************
 * M1-XTP Paddle (from Rockbox's pong plugin, GPL): against the droid. The wheel moves my paddle
 * (left); the droid plays the right one and watches the ball from the top.
 * First to 7.
 *
 * Easy: a slow droid and a slow ball. Normal. Hard: a quick droid and a ball
 * that speeds up with every rally; the droid still misjudges now and then,
 * so it can be beaten.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "plugin.h"
#include "lib/m1x_game.h"
#include "lib/helper.h"

#define GAME "paddle"
#define TOP 46                    /* the score bar and the droid */
#define PW 6
#define PH 40
#define BALL 4
#define FP 256                    /* fixed point */
#define FRAME (HZ / 50)
#define WIN 7

static const char * const diff_l[] = { "Easy", "Normal", "Hard" };
static const char * const wheel_l[] = { "Slow", "Normal", "Fast" };
static const int wheel_px[] = { 3, 4, 6 };   /* px per wheel position */
static struct rg_option opts[] = {
    { "difficulty", "Difficulty", diff_l, 3, 1 },
    { "wheel", "Wheel", wheel_l, 3, 1 },   /* how far the paddle goes per turn */
};
/* per difficulty: ball speed, droid paddle speed (px/frame * FP), droid aim error (px) */
static const int ball_v[] = { 2 * FP, 3 * FP - FP / 3, 3 * FP };
static const int droid_v[] = { FP * 3 / 2, FP * 5 / 2, FP * 7 / 2 };
static const int droid_err[] = { 22, 14, 10 };

static int me_y, droid_y;         /* paddle tops, FP */
static int bx, by, vx, vy;        /* ball, FP */
static int me_pts, droid_pts, rally, longest, aim;

static void slot(char *buf, int n) { rb->snprintf(buf, n, "d%d", opts[0].value); }

static void detail(char *buf, int n)
{
    char s[8], key[12];
    slot(s, sizeof s);
    rb->snprintf(key, sizeof key, "wins.d%d", opts[0].value);
    int wins = rg_get(GAME, key, 0);
    int b = rg_best(GAME, s);
    rb->snprintf(buf, n, "Wins: %d. Longest rally: %d.", wins, b);
}

static void serve(int toward)     /* toward: 1 the droid, -1 me */
{
    bx = (LCD_WIDTH / 2) * FP;
    by = ((TOP + LCD_HEIGHT) / 2) * FP;
    vx = toward * ball_v[opts[0].value];
    vy = ((rb->rand() % 2) ? 1 : -1) * (ball_v[opts[0].value] / 2 + rb->rand() % (FP / 2));
    rally = 0;
    aim = (rb->rand() % (2 * droid_err[opts[0].value] + 1)) - droid_err[opts[0].value];
}

static void draw(void)
{
    char s[24];
    rb->lcd_set_background(rg.bg);
    rb->lcd_clear_display();
    /* the score: me on the left, the droid on the right, the droid between */
    rb->lcd_setfont(FONT_UI);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_set_foreground(rg.acc);
    rb->snprintf(s, sizeof s, "Me %d", me_pts);
    rb->lcd_putsxy(10, 12, s);
    rb->lcd_set_foreground(rg.fg);
    rb->snprintf(s, sizeof s, "%d Droid", droid_pts);
    int w;
    rb->lcd_getstringsize(s, &w, NULL);
    rb->lcd_putsxy(LCD_WIDTH - w - 10, 12, s);
    rb->lcd_set_drawmode(DRMODE_SOLID);
    int look = bx / FP < LCD_WIDTH / 2 ? -1 : 1;     /* the droid watches the ball */
    rg_droid_head(LCD_WIDTH / 2, 17, 50, RG_MOOD_NORMAL, look);
    /* the court */
    rb->lcd_set_foreground(rg.panel);
    rb->lcd_fillrect(0, TOP, LCD_WIDTH, LCD_HEIGHT - TOP);
    rb->lcd_set_foreground(rg.line);
    for (int y = TOP + 4; y < LCD_HEIGHT; y += 12)
        rb->lcd_fillrect(LCD_WIDTH / 2 - 1, y, 2, 6);
    /* paddles and ball */
    rb->lcd_set_foreground(rg.acc);
    rg_rbox(8, me_y / FP, PW, PH, 3);
    rb->lcd_set_foreground(rg.fg);
    rg_rbox(LCD_WIDTH - 8 - PW, droid_y / FP, PW, PH, 3);
    rg_disc(bx / FP, by / FP, BALL);
    rb->lcd_update();
}

static void message(const char *text)
{
    draw();
    int w, h;
    rb->lcd_setfont(FONT_UI);
    rb->lcd_getstringsize(text, &w, &h);
    rb->lcd_set_foreground(rg.bg);
    rg_rbox(LCD_WIDTH / 2 - w / 2 - 14, 130, w + 28, h + 14, (h + 14) / 2);
    rb->lcd_set_foreground(rg.fg);
    rg_text_centre(LCD_WIDTH / 2, 137, text);
    rb->lcd_update();
}

/* returns 1 I won, 0 the droid won, -1 quit, -2 USB */
static int play(void)
{
    int lo = TOP * FP, hi = (LCD_HEIGHT - PH) * FP;
    me_y = droid_y = ((TOP + LCD_HEIGHT - PH) / 2) * FP;
    me_pts = droid_pts = 0;
    longest = 0;
    serve(1);
    message("First to 7");
    rb->sleep(HZ);
    rg_wheel();                       /* start from where the finger is */
    long last = *rb->current_tick;
    while (true)
    {
        long b = rb->button_get_w_tmo(MAX(0, last + FRAME - *rb->current_tick));
        rg_feed(b);
        switch (b)
        {
            case BUTTON_SCROLL_FWD:
            case BUTTON_SCROLL_FWD | BUTTON_REPEAT:
            case BUTTON_SCROLL_BACK:
            case BUTTON_SCROLL_BACK | BUTTON_REPEAT:
            case BUTTON_NONE:
                break;
            case BUTTON_MENU | BUTTON_REL:
            {
                bool usb;
                rg_screen_end();
                bool resume = rg_pause(&usb);
                rg_screen_begin();
                if (usb) return -2;
                if (!resume) return -1;
                rg_wheel();
                draw();
                rb->sleep(HZ / 2);
                last = *rb->current_tick;
                continue;
            }
            default:
                if (rb->default_event_handler(b) == SYS_USB_CONNECTED)
                    return -2;
                break;
        }
        /* the game moves in real time: as many 20 ms steps as have passed,
         * however long the last screen update took */
        int steps = (*rb->current_tick - last) / FRAME;
        if (steps <= 0)
            continue;
        if (steps > 5)
        {
            steps = 5;
            last = *rb->current_tick;
        }
        else
            last += steps * FRAME;

        /* my paddle follows the finger: half a turn crosses the court */
        /* (read once: MIN/MAX are macros and would read it twice, the
         * second time getting nothing: the paddle never moved, 16b9..5cde) */
        int turn = rg_wheel();
        me_y = MAX(lo, MIN(hi, me_y + turn * wheel_px[opts[1].value] * FP));

        for (int st = 0; st < steps; st++)
        {
            /* the droid: follows where the ball will be, with its own aim
             * error; it only hurries once the ball comes its way */
            int target = (vx > 0 ? by / FP + aim : (TOP + LCD_HEIGHT) / 2) - PH / 2;
            int dv = vx > 0 ? droid_v[opts[0].value] : droid_v[opts[0].value] / 2;
            int dy = target * FP - droid_y;
            if (dy > dv) dy = dv;
            if (dy < -dv) dy = -dv;
            droid_y = MAX(lo, MIN(hi, droid_y + dy));

            bx += vx;
            by += vy;
            if (by < (TOP + BALL) * FP) { by = (TOP + BALL) * FP; vy = -vy; }
            if (by > (LCD_HEIGHT - BALL) * FP) { by = (LCD_HEIGHT - BALL) * FP; vy = -vy; }
            /* my paddle */
            if (vx < 0 && bx - BALL * FP <= (8 + PW) * FP && bx > 4 * FP &&
                by >= me_y - BALL * FP && by <= me_y + (PH + BALL) * FP)
            {
                bx = (8 + PW + BALL) * FP;
                int off = (by - me_y) / FP - PH / 2;           /* -20 .. 20 */
                int speed = ball_v[opts[0].value];
                if (opts[0].value == 2)
                    speed = MIN(speed + rally * FP / 5, 6 * FP);
                vx = speed;
                vy = off * speed / 26;
                rally++;
                longest = MAX(longest, rally);
                aim = (rb->rand() % (2 * droid_err[opts[0].value] + 1)) - droid_err[opts[0].value];
                if (opts[0].value == 2 && rally > 6 && rb->rand() % 5 == 0)
                    aim += (rb->rand() % 2 ? 1 : -1) * 26;      /* hard, but not perfect */
            }
            /* the droid's paddle */
            int dx0 = LCD_WIDTH - 8 - PW;
            if (vx > 0 && bx + BALL * FP >= dx0 * FP && bx < (LCD_WIDTH - 4) * FP &&
                by >= droid_y - BALL * FP && by <= droid_y + (PH + BALL) * FP)
            {
                bx = (dx0 - BALL) * FP;
                int off = (by - droid_y) / FP - PH / 2;
                int speed = ball_v[opts[0].value];
                if (opts[0].value == 2)
                    speed = MIN(speed + rally * FP / 5, 6 * FP);
                vx = -speed;
                vy = off * speed / 26;
                rally++;
                longest = MAX(longest, rally);
            }
            if (bx < 0 || bx > LCD_WIDTH * FP)
            {
                bool mine = bx > 0;
                if (mine) me_pts++; else droid_pts++;
                draw();
                if (me_pts >= WIN || droid_pts >= WIN)
                    return me_pts >= WIN ? 1 : 0;
                message(mine ? "Point to you" : "Point to the droid");
                rb->sleep(HZ * 3 / 4);
                serve(mine ? -1 : 1);
                rg_wheel();
                last = *rb->current_tick;
                break;
            }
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
    while (!usb && rg_start_card("Paddle", GAME, opts, 2, detail, &usb))
    {
        bool again = true;
        while (again && !usb)
        {
            rg_screen_begin();
            backlight_ignore_timeout();
            rg_boost(true);
            rg_perf_begin(GAME, opts[0].value);
            int r = play();
            rg_perf_end();
            rg_boost(false);
            backlight_use_settings();
            rg_screen_end();
            if (r == -2) { usb = true; break; }
            if (r == -1) break;
            char sl[8], key[12], d[64];
            slot(sl, sizeof sl);
            rb->snprintf(key, sizeof key, "wins.d%d", opts[0].value);
            if (r == 1)
            {
                rg_set(GAME, key, rg_get(GAME, key, 0) + 1);
                rg_save();
            }
            bool best = rg_submit(GAME, sl, longest);
            rb->snprintf(d, sizeof d, "%s %d to %d.%s", r == 1 ? "You won" : "The droid won",
                         r == 1 ? me_pts : droid_pts, r == 1 ? droid_pts : me_pts,
                         best ? " Longest rally yet!" : "");
            again = rg_play_again(d, &usb);
        }
    }
    rg_save();
    return usb ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
}
