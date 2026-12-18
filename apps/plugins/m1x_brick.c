/***************************************************************************
 * M1-XTP Brick: brickmania's game (a paddle, a ball, rows of bricks, lives,
 * levels) in the theme's colours, with the droid watching from the top.
 * The wheel moves the paddle, Select launches the ball, Menu pauses.
 *
 * Easy: a slow ball, 5 lives. Normal: 3 lives. Hard: a fast ball, 3 lives
 * and a smaller paddle. Each cleared level brings the next layout, a little
 * faster.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "plugin.h"
#include "lib/m1x_game.h"
#include "lib/helper.h"

#define GAME "brick"
#define TOP 30
#define COLS 10
#define ROWS 6
#define BW 30
#define BH 12
#define GAPX 2
#define FIELD_X ((LCD_WIDTH - (COLS * BW + (COLS - 1) * GAPX)) / 2)
#define FIELD_Y (TOP + 20)
#define PADDLE_Y (LCD_HEIGHT - 16)
#define BALL 4
#define FP 256
#define FRAME (HZ / 50)

static const char * const diff_l[] = { "Easy", "Normal", "Hard" };
static const char * const wheel_l[] = { "Slow", "Normal", "Fast" };
static const int wheel_px[] = { 4, 6, 9 };   /* px per wheel position */
static struct rg_option opts[] = {
    { "difficulty", "Difficulty", diff_l, 3, 1 },
    { "wheel", "Wheel", wheel_l, 3, 1 },   /* how far the paddle goes per turn */
};
static const int ball_v[] = { 2 * FP, 5 * FP / 2, 3 * FP + FP / 2 };
static const int lives_start[] = { 5, 3, 3 };
static const int paddle_w[] = { 56, 48, 36 };

/* layouts: one character per brick, '1'..'3' hits to break, '.' none */
static const char * const layouts[] = {
    "1111111111" "2222222222" "1111111111" "1111111111" ".........." "..........",
    "..2....2.." ".111..111." "1111111111" "1131111311" ".11111111." "..1....1..",
    "3........3" "22......22" "1112222111" "1111111111" "2..1111..2" "3........3",
    /* a cassette: the label's stripe, two reels */
    "1111111111" "1333333331" "1........1" "1.22..22.1" "1........1" "1111111111",
    /* two tape spools */
    ".111..111." "1222112221" "1232112321" "1232112321" "1222112221" ".111..111.",
    /* checkerboard */
    "2.2.2.2.2." ".1.1.1.1.1" "2.2.2.2.2." ".1.1.1.1.1" "3.3.3.3.3." "..........",
    /* the wall: a tough top row */
    "3333333333" "2222222222" "2222222222" "1111111111" "1111111111" "1111111111",
    /* steps */
    "3........." "23........" "123......." "1123......" "11123....." "111123....",
};
#define NLAYOUTS 8

static char bricks[ROWS][COLS];
static int px, bx, by, vx, vy, lives, score, level, left;
static bool stuck;                /* the ball rests on the paddle */

static void slot(char *buf, int n) { rb->snprintf(buf, n, "d%d", opts[0].value); }

static void detail(char *buf, int n)
{
    char s[8];
    slot(s, sizeof s);
    int b = rg_best(GAME, s);
    if (b > 0)
        rb->snprintf(buf, n, "Best: %d", b);
    else
        rb->strlcpy(buf, "Best: no score yet", n);
}

static void load_level(void)
{
    const char *l = layouts[level % NLAYOUTS];
    left = 0;
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
        {
            char ch = l[r * COLS + c];
            bricks[r][c] = ch >= '1' && ch <= '3' ? ch - '0' : 0;
            if (bricks[r][c])
                left++;
        }
}

static int speed(void)
{
    return ball_v[opts[0].value] + MIN(level, 8) * FP / 4;   /* faster each level, up to 8 */
}

static void reset_ball(void)
{
    stuck = true;
    bx = (px + paddle_w[opts[0].value] / 2) * FP;
    by = (PADDLE_Y - BALL - 1) * FP;
}

static void draw(const char *msg)
{
    char s[24];
    rb->lcd_set_background(rg.bg);
    rb->lcd_clear_display();
    rb->lcd_setfont(FONT_UI);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_set_foreground(rg.fg);
    rb->snprintf(s, sizeof s, "%d", score);
    rb->lcd_putsxy(8, 4, s);
    rb->lcd_set_drawmode(DRMODE_SOLID);
    /* lives: little tape spools, top right */
    for (int i = 0; i < lives; i++)
    {
        int cx = LCD_WIDTH - 12 - i * 14;
        rb->lcd_set_foreground(rg.fg);
        rg_disc(cx, 11, 5);
        rb->lcd_set_foreground(rg.bg);
        rg_disc(cx, 11, 2);
    }
    /* the droid, watching the ball */
    int look = bx / FP < LCD_WIDTH / 3 ? -1 : bx / FP > LCD_WIDTH * 2 / 3 ? 1 : 0;
    rg_droid_head(LCD_WIDTH / 2, 12, 34, RG_MOOD_NORMAL, look);
    rb->lcd_set_foreground(rg.panel);
    rb->lcd_fillrect(0, TOP + 4, LCD_WIDTH, LCD_HEIGHT - TOP - 4);
    /* bricks: stronger ones are darker toward the text colour */
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
        {
            int h = bricks[r][c];
            if (!h)
                continue;
            int x = FIELD_X + c * (BW + GAPX), y = FIELD_Y + r * (BH + 3);
            unsigned col = h == 1 ? rg_mix(rg.acc, rg.bg, r * 8)
                         : h == 2 ? rg_mix(rg.acc, rg.fg, 45) : rg.fg;
            rb->lcd_set_foreground(col);
            rg_rbox(x, y, BW, BH, 4);
        }
    rb->lcd_set_foreground(rg.acc);
    rg_rbox(px, PADDLE_Y, paddle_w[opts[0].value], 6, 3);
    rb->lcd_set_foreground(rg.fg);
    rg_disc(bx / FP, by / FP, BALL);
    if (msg)
    {
        int w, h;
        rb->lcd_getstringsize(msg, &w, &h);
        rb->lcd_set_foreground(rg.bg);
        rg_rbox(LCD_WIDTH / 2 - w / 2 - 14, 160, w + 28, h + 12, (h + 12) / 2);
        rb->lcd_set_foreground(rg.fg);
        rg_text_centre(LCD_WIDTH / 2, 166, msg);
    }
    rb->lcd_update();
}

/* the ball against one brick; true when it hit */
static bool hit_brick(int r, int c)
{
    int x = FIELD_X + c * (BW + GAPX), y = FIELD_Y + r * (BH + 3);
    int cx = bx / FP, cy = by / FP;
    if (cx + BALL < x || cx - BALL > x + BW || cy + BALL < y || cy - BALL > y + BH)
        return false;
    /* bounce on the side it came through */
    int ox = MIN(cx + BALL - x, x + BW - (cx - BALL));
    int oy = MIN(cy + BALL - y, y + BH - (cy - BALL));
    if (ox < oy) vx = -vx; else vy = -vy;
    if (--bricks[r][c] == 0)
    {
        left--;
        score += 10;
    }
    else
        score += 2;
    return true;
}

/* returns the score, -1 quit, -2 USB */
static int play(void)
{
    int pw = paddle_w[opts[0].value];
    lives = lives_start[opts[0].value];
    score = 0;
    level = 0;
    px = (LCD_WIDTH - pw) / 2;
    load_level();
    reset_ball();
    rg_wheel();                       /* start from where the finger is */
    long last = *rb->current_tick;
    while (true)
    {
        long b = rb->button_get_w_tmo(MAX(0, last + FRAME - *rb->current_tick));
        rg_feed(b);
        switch (b)
        {
            case BUTTON_SELECT | BUTTON_REL:
            case BUTTON_PLAY | BUTTON_REL:
                if (stuck)
                {
                    stuck = false;
                    vx = speed() / 2 * ((rb->rand() % 2) ? 1 : -1);
                    vy = -speed();
                }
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
                draw(NULL);
                rb->sleep(HZ / 2);
                last = *rb->current_tick;
                continue;
            }
            default:
                if (!(b & (BUTTON_SCROLL_FWD | BUTTON_SCROLL_BACK)) &&
                    rb->default_event_handler(b) == SYS_USB_CONNECTED)
                    return -2;
                break;
        }
        /* real time: as many 20 ms steps as have passed */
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

        /* the paddle follows the finger: half a turn crosses the screen */
        int turn = rg_wheel();        /* once: MIN/MAX would read it twice */
        px = MAX(0, MIN(LCD_WIDTH - pw, px + turn * wheel_px[opts[1].value]));
        if (stuck)
        {
            bx = (px + pw / 2) * FP;
            draw("Select to launch");
            rg_perf_frame();
            continue;
        }
        bool lost = false;
        for (int st = 0; st < steps && !lost; st++)
        {
            bx += vx;
            by += vy;
            if (bx < BALL * FP) { bx = BALL * FP; vx = -vx; }
            if (bx > (LCD_WIDTH - BALL) * FP) { bx = (LCD_WIDTH - BALL) * FP; vx = -vx; }
            if (by < (TOP + 4 + BALL) * FP) { by = (TOP + 4 + BALL) * FP; vy = -vy; }
            /* the paddle: where it lands sets the angle */
            if (vy > 0 && by + BALL * FP >= PADDLE_Y * FP && by < (PADDLE_Y + 6) * FP &&
                bx >= (px - BALL) * FP && bx <= (px + pw + BALL) * FP)
            {
                int off = bx / FP - (px + pw / 2);                 /* -pw/2 .. pw/2 */
                vx = off * speed() / (pw / 2 + 4);
                vy = -MAX(speed() * 2 / 3, speed() - (off < 0 ? -off : off) * speed() / (pw * 2));
                by = (PADDLE_Y - BALL) * FP;
            }
            bool done = false;
            for (int r = 0; r < ROWS && !done; r++)
                for (int c = 0; c < COLS && !done; c++)
                    if (bricks[r][c] && hit_brick(r, c))
                        done = true;
            if (left == 0)
            {
                level++;
                draw("Level cleared!");
                rb->sleep(HZ);
                load_level();
                reset_ball();
                last = *rb->current_tick;
                lost = true;          /* (the next level starts on the paddle) */
                break;
            }
            if (by > LCD_HEIGHT * FP)
            {
                if (--lives <= 0)
                {
                    draw("Game over");
                    rb->sleep(HZ);
                    return score;
                }
                reset_ball();
                lost = true;
            }
        }
        draw(NULL);
        rg_perf_frame();
    }
}

enum plugin_status plugin_start(const void *parameter)
{
    (void)parameter;
    rg_init();
    bool usb = false;
    while (!usb && rg_start_card("Brick", GAME, opts, 2, detail, &usb))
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
            char sl[8], d[48];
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
