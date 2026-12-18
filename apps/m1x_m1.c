/***************************************************************************
 * M1-XTP, the cassette-tape droid, drawn in code (2026-12-14)
 *
 * The same droid as the theme pictures (themes/tools/m1droid.py, from the
 * master SVG in the M1-XTP brief, viewBox 0 0 190 160): a black cassette
 * body, a paper label with a stripe in the accent colour, an antenna with an
 * accent tip, two round eyes in a darker panel, two feet. The colours follow
 * the theme with the same rules as m1droid.py: on a light background the body
 * is the text colour and the label the background; on a dark one the body is
 * a shade off the background with a light outline, and the label the text
 * colour. A neutral accent (white, silver, grey, black) becomes the iPod blue.
 *
 * Shown instead of the M1-XTP droid when Settings > Display > Droid is
 * M1-XTP (the M1-XTP themes switch it on): the busy and searching screens,
 * the badges, the clock, the games, and the shutdown.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "font.h"
#include "screens.h"
#include "screen_access.h"
#include "settings.h"
#include "fixedpoint.h"
#include "power.h"
#include "m1x_busy.h"
#include "m1x_m1.h"
#ifdef SIMULATOR
#include <stdlib.h>
#include "button.h"
#include "screendump.h"
#include "m1x_clock.h"
#endif

#ifdef HAVE_LCD_COLOR

bool m1x_reduce_motion(void)
{
    return global_settings.m1x_reduce_motion;
}

static unsigned mix(unsigned a, unsigned b, int pct)   /* pct of b into a */
{
    int ra = RGB_UNPACK_RED(a), ga = RGB_UNPACK_GREEN(a), ba = RGB_UNPACK_BLUE(a);
    int rb = RGB_UNPACK_RED(b), gb = RGB_UNPACK_GREEN(b), bb = RGB_UNPACK_BLUE(b);
    return LCD_RGBPACK(ra + (rb - ra) * pct / 100, ga + (gb - ga) * pct / 100,
                       ba + (bb - ba) * pct / 100);
}

static bool is_dark(unsigned c)
{
    return (RGB_UNPACK_RED(c) * 299 + RGB_UNPACK_GREEN(c) * 587
            + RGB_UNPACK_BLUE(c) * 114) / 1000 < 128;
}

static int isqrt(long n)
{
    if (n <= 0)
        return 0;
    long r = 0;
    while ((r + 1) * (r + 1) <= n)
        r++;
    return (int)r;
}

struct m1_pal {
    unsigned bg, body, label, white, pupil, panel, track, stripe, grey, outline, sad_white, red;
    bool outlined;
};

/* m1droid.py palette() */
static void m1_palette(struct m1_pal *p, int fade)
{
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned acc = LCD_RGBPACK(0x2F, 0x5B, 0xFF);   /* cobalt, always (the brand) */
    unsigned light;
    if (is_dark(bg))
    {
        p->body = mix(bg, fg, 8);
        light = fg;
        p->outlined = true;
    }
    else
    {
        p->body = fg;
        light = bg;
        p->outlined = false;
    }
    p->bg = bg;
    p->outline = fg;
    p->label = p->white = light;
    p->pupil = p->body;
    p->panel = mix(p->body, light, 12);
    p->track = mix(light, p->body, 12);
    p->stripe = acc;
    p->grey = mix(fg, bg, 50);
    p->sad_white = mix(light, p->body, 35);
    p->red = LCD_RGBPACK(0xE5, 0x48, 0x4D);
    if (fade > 0)
    {
        unsigned black = LCD_RGBPACK(0, 0, 0);
        unsigned *all[] = { &p->bg, &p->body, &p->label, &p->white, &p->pupil, &p->panel,
                            &p->track, &p->stripe, &p->grey, &p->outline, &p->sad_white, &p->red };
        for (unsigned i = 0; i < ARRAYLEN(all); i++)
            *all[i] = mix(*all[i], black, MIN(fade, 100));
    }
}

static void rbox(struct screen *d, int x, int y, int w, int h, int r)
{
    if (w <= 0 || h <= 0)
        return;
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    if (r < 0) r = 0;
    d->fillrect(x, y + r, w, h - 2 * r);
    for (int i = 0; i < r; i++)
    {
        int dy = r - i;
        int inset = r - isqrt((long)r * r - (long)dy * dy);
        d->hline(x + inset, x + w - 1 - inset, y + i);
        d->hline(x + inset, x + w - 1 - inset, y + h - 1 - i);
    }
}

/* half the width of an rx x ry ellipse dy rows from its centre, or -1 outside.
 * Measured to the pixel centres of a (2rx+1) x (2ry+1) box, so the top and
 * bottom rows and the sides are flat, not one-pixel spikes. */
static int ell_span(int rx, int ry, int dy)
{
    if (ry <= 0 || dy < -ry || dy > ry)
        return -1;
    long X = 2L * rx + 1, R = 2L * ry + 1, t = R * R - 4L * dy * dy;
    if (t <= 0)
        return -1;
    return MAX(0, (isqrt(X * X * t / (R * R)) - 1) / 2);
}

static void ell(struct screen *d, int cx, int cy, int rx, int ry)
{
    if (ry <= 0)
    {
        d->hline(cx - rx, cx + rx, cy);
        return;
    }
    for (int dy = -ry; dy <= ry; dy++)
    {
        int xo = ell_span(rx, ry, dy);
        d->hline(cx - xo, cx + xo, cy + dy);
    }
}

/* the pupil, only where it lies inside the eye */
static void pupil_in_eye(struct screen *d, int ex, int ey, int erx, int ery,
                         int px, int py, int pr, int pry)
{
    for (int y = py - pry; y <= py + pry; y++)
    {
        int ps = ell_span(pr, pry, y - py), es = ell_span(erx, ery, y - ey);
        if (ps < 0 || es < 0)
            continue;
        int x0 = MAX(px - ps, ex - es), x1 = MIN(px + ps, ex + es);
        if (x1 >= x0)
            d->hline(x0, x1, y);
    }
}

void m1x_m1_colours(unsigned *body, unsigned *label, unsigned *panel, unsigned *accent)
{
    struct m1_pal p;
    m1_palette(&p, 0);
    *body = p.body;
    *label = p.label;
    *panel = p.panel;
    *accent = p.stripe;
}

int m1x_m1_height(int width)
{
    return (int)(139L * width / 190);
}

void m1x_m1_draw(struct screen *d, int cx, int y, int width, const struct m1_args *a)
{
    struct m1_pal p;
    m1_palette(&p, a->fade);
    long k = width * 256L / 190;   /* px per unit, /256 */
#define UX(u) (cx + (int)((((long)(u) - 95) * k + (((long)(u) >= 95) ? 128 : -128)) / 256))
#define UY(u) (y + (int)(((long)(u) * k + 128) / 256))
#define UL(u) MAX(1, (int)(((long)(u) * k + 128) / 256))
    int ow = width >= 80 ? 2 : 1;
    int pose = a->pose;
    d->set_drawmode(DRMODE_SOLID);

    /* antenna: the stem, then the tip */
    unsigned tip = a->tip_grey ? p.grey : a->tip_off ? mix(p.stripe, p.bg, 75) : p.stripe;
    int sw = UL(5);
    if (p.outlined)
    {
        d->set_foreground(p.outline);
        d->fillrect(UX(95) - sw / 2 - ow, UY(8), sw + 2 * ow, UY(20) - UY(8));
        ell(d, UX(95), UY(7), UL(6) + ow, UL(6) + ow);
    }
    d->set_foreground(p.body);
    d->fillrect(UX(95) - sw / 2, UY(8), sw, UY(20) - UY(8));
    d->set_foreground(tip);
    ell(d, UX(95), UY(7), UL(6), UL(6));

    /* body and feet, outlined on a dark background */
    if (p.outlined)
    {
        d->set_foreground(p.outline);
        rbox(d, UX(15) - ow, UY(18) - ow, UL(160) + 2 * ow, UL(104) + 2 * ow, UL(16) + ow);
        if (!a->no_feet)
            for (int fx = 56; fx <= 114; fx += 58)
                rbox(d, UX(fx) - ow, UY(118), UL(20) + 2 * ow, UY(138) - UY(118) + ow, UL(4) + ow);
    }
    d->set_foreground(p.body);
    rbox(d, UX(15), UY(18), UL(160), UL(104), UL(16));
    if (!a->no_feet)
        for (int fx = 56; fx <= 114; fx += 58)
            rbox(d, UX(fx), UY(118), UL(20), UY(138) - UY(118), UL(4));

    /* the label and its stripe */
    d->set_foreground(p.label);
    rbox(d, UX(31), UY(32), UL(128), UL(20), UL(4));
    d->set_foreground(p.track);
    rbox(d, UX(37), UY(38), UL(116), UL(8), UL(2));
    int stripe = pose == M1_LOW_BATTERY ? 20 : MAX(0, MIN(100, a->stripe));
    if (stripe > 0)
    {
        int fw = MAX(UL(4), UL(116) * stripe / 100);
        d->set_foreground(pose == M1_LOW_BATTERY ? p.red : p.stripe);
        rbox(d, UX(37), UY(38), fw, UL(8), UL(2));
    }

    /* the eye panel and the eyes */
    d->set_foreground(p.panel);
    rbox(d, UX(40), UY(62), UL(110), UL(42), UL(21));
    int eye_h = a->eye_h ? a->eye_h
              : (pose == M1_SLEEPY || pose == M1_LOW_BATTERY) ? 45
              : pose == M1_BLINK ? 10 : 100;
    if (eye_h <= 8 && pose != M1_HAPPY)
        pose = M1_CLOSED;
    for (int ex = 66; ex <= 124; ex += 58)
    {
        if (pose == M1_CLOSED)
        {
            d->set_foreground(p.white);
            rbox(d, UX(ex - 16), UY(81), UL(32), MAX(2, UL(4)), UL(2));
            continue;
        }
        if (pose == M1_HAPPY)
        {   /* an upward arc: ^ */
            int acx = UX(ex), acy = UY(89), r = UL(13), st = MAX(2, UL(5));
            d->set_foreground(p.white);
            for (int yy = -r - st; yy <= 0; yy++)
                for (int xx = -r - st; xx <= r + st; xx++)
                {
                    int dist = isqrt((long)xx * xx + (long)yy * yy);
                    if (dist >= r - st / 2 && dist <= r + st / 2 && yy * 1000 < -342 * dist)
                        d->drawpixel(acx + xx, acy + yy);
                }
            continue;
        }
        int ek = pose == M1_SAD ? 80 : 100;
        int rx = UL(16) * ek / 100, ry = MAX(1, rx * eye_h / 100);
        int ecx = UX(ex), ecy = UY(83);
        d->set_foreground(pose == M1_SAD ? p.sad_white : p.white);
        ell(d, ecx, ecy, rx, ry);
        if (ry > 2)
        {
            int pr = MAX(1, UL(6) * ek / 100);
            int pdy = (pose == M1_SLEEPY || pose == M1_SAD || pose == M1_LOW_BATTERY) ? UL(3) : 0;
            d->set_foreground(p.pupil);
            /* squashed with the eye (m1droid.py: min(pr, ry * 0.9)) */
            int pry = MAX(1, MIN(pr, ry * 9 / 10));
            pupil_in_eye(d, ecx, ecy, rx, ry, ecx + a->look * UL(5), ecy + MIN(pdy, ry - pry), pr, pry);
            if (a->reel >= 0 && ry > UL(10))
            {   /* reel eyes: three spokes round the hub */
                int dot = MAX(1, UL(2));   /* thin: at clock size UL(3) read as a fan */
                for (int i = 0; i < 3; i++)
                {
                    long c, s = fp_sincos((unsigned long)((a->reel + 120 * i) % 360)
                                          * (0xFFFFFFFFu / 360), &c);
                    for (int rr = UL(8); rr <= UL(13); rr++)
                        d->fillrect(ecx + (int)(((long long)c * rr) >> 31) - dot / 2,
                                    ecy + (int)(((long long)s * rr) >> 31) - dot / 2, dot, dot);
                }
            }
        }
    }
#undef UX
#undef UY
#undef UL
}

void m1x_m1_draw_simple(int cx, int y, int width, int pose, int look)
{
    struct m1_args a = { .pose = pose, .look = look, .stripe = 100, .reel = -1,
                         .tip_grey = pose == M1_SAD || pose == M1_CLOSED };
    m1x_m1_draw(&screens[SCREEN_MAIN], cx, y, width, &a);
}

/* ---- shutdown ---- */

static void goodbye_frame(const char *text, struct m1_args *a, int text_pct, int fade)
{
    struct screen *d = &screens[SCREEN_MAIN];
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned black = LCD_RGBPACK(0, 0, 0);
    unsigned page = mix(bg, black, fade);
    int width = 95, h = m1x_m1_height(width);   /* as at start-up */
    int fh = font_get(FONT_UI)->height;
    int top = (LCD_HEIGHT - h - 14 - fh) / 2;
    a->fade = fade;
    d->set_drawmode(DRMODE_SOLID);
    d->set_background(page);
    d->clear_display();
    m1x_m1_draw(d, LCD_WIDTH / 2, top, width, a);
    if (text_pct > 0)
    {
        int w;
        d->setfont(FONT_UI);
        d->getstringsize(text, &w, NULL);
        d->set_drawmode(DRMODE_FG);
        d->set_foreground(mix(page, mix(mix(fg, bg, 45), black, fade), text_pct));
        d->putsxy((LCD_WIDTH - w) / 2, top + h + 14, text);
        d->set_drawmode(DRMODE_SOLID);
    }
    d->update();
}

/* the brief's timings, from the start (ms) */
#define DRAIN_MS  400
static int ramp(long t, long t0, long t1, int a, int b)
{
    if (t <= t0) return a;
    if (t >= t1) return b;
    return a + (int)((b - a) * (t - t0) / (t1 - t0));
}

#ifdef SIMULATOR
/* M1X_M1TOUR: screenshots of the shutdown at the brief's moments */
static bool tour_dumps;
static void tour_dump(long *start)
{
    screen_dump();
    long t = current_tick;
    sleep(HZ * 11 / 10);              /* dump names carry the time */
    *start += current_tick - t;
}
#endif

void m1x_m1_goodbye(const char *text, bool fade_out)
{
    struct screen *d = &screens[SCREEN_MAIN];
    d->set_viewport(NULL);
    m1x_chirp();
    struct m1_args a = { .pose = M1_OPEN, .stripe = 100, .reel = -1 };
    if (m1x_reduce_motion())
    {   /* the two stills */
        long s0 = current_tick;
        goodbye_frame(text, &a, 100, 0);
#ifdef SIMULATOR
        if (tour_dumps) tour_dump(&s0);
#endif
        sleep(HZ * 3 / 10);
        a.pose = M1_CLOSED;
        a.tip_grey = true;
        a.stripe = 0;
        goodbye_frame(text, &a, 100, 0);
#ifdef SIMULATOR
        if (tour_dumps) tour_dump(&s0);
#endif
        sleep(HZ * 4 / 10);
        (void)s0;
        return;
    }
    const long T0 = DRAIN_MS;                 /* the stripe is empty */
    const long end = T0 + (fade_out ? 1400 : 1000);
    long start = current_tick;
    for (;;)
    {
        long t = (current_tick - start) * 1000 / HZ;
        if (t > end)
            t = end;
        int text_pct = ramp(t, 0, 200, 0, 100);
        a.stripe = ramp(t, 0, T0, 100, 0);
        a.pose = M1_OPEN;
        a.tip_grey = false;
        if (t < T0)
            a.eye_h = 100;
        else if (t < T0 + 75)                  /* the last blink */
            a.eye_h = ramp(t, T0, T0 + 75, 100, 10);
        else if (t < T0 + 150)
            a.eye_h = ramp(t, T0 + 75, T0 + 150, 10, 100);
        else if (t < T0 + 700)                 /* sleepy over 300 ms, held */
            a.eye_h = ramp(t, T0 + 200, T0 + 500, 100, 45);
        else                                   /* closing to a line */
        {
            a.eye_h = ramp(t, T0 + 700, T0 + 1000, 45, 1);
            a.tip_grey = true;
        }
        if (a.eye_h <= 8)
            a.pose = M1_CLOSED;
        int fade = fade_out ? ramp(t, T0 + 1000, T0 + 1400, 0, 100) : 0;
        goodbye_frame(text, &a, text_pct, fade);
#ifdef SIMULATOR
        if (tour_dumps)
        {
            static const short marks[] = { 150, 300, DRAIN_MS + 100, DRAIN_MS + 450,
                                           DRAIN_MS + 650, DRAIN_MS + 950, DRAIN_MS + 1250 };
            static int next_mark;
            if (t == 0 || t < 40)
                next_mark = 0;
            if (next_mark < (int)ARRAYLEN(marks) && t >= marks[next_mark])
            {
                next_mark++;
                tour_dump(&start);
            }
        }
#endif
        if (t >= end)
            break;
        sleep(HZ / 25);
    }
}

#ifdef SIMULATOR
static void tour_wait(void)
{
    button_clear_queue();
    while (button_get(true) != BUTTON_SELECT)   /* not the screenshot tool's own events */
        ;
}

/* M1X_M1TOUR=1 (simulator): the droid's screens one by one, Select for the
 * next, so the screenshot tool can take each */
void m1x_m1_tour(void)
{
    if (!getenv("M1X_M1TOUR"))
        return;
    struct screen *d = &screens[SCREEN_MAIN];
    m1x_busy_now("Searching...", "Albums, songs and artists", 0, 0);
    tour_wait();
    m1x_busy_now("Updating library", "1,204 of 1,788 songs", 1204, 1788);
    tour_wait();
    /* the games' opponent: wins, loses, a tie */
    d->set_viewport(NULL);
    d->set_background(global_settings.bg_color);
    d->clear_display();
    static const int poses[3] = { M1_HAPPY, M1_SAD, M1_OPEN };
    static const char *const names[3] = { "Droid wins", "You win", "A tie" };
    for (int i = 0; i < 3; i++)
    {
        m1x_m1_draw_simple(55 + i * 105, 70, 90, poses[i], 0);
        int w;
        d->setfont(FONT_UI);
        d->getstringsize(names[i], &w, NULL);
        d->set_drawmode(DRMODE_FG);
        d->set_foreground(global_settings.fg_color);
        d->putsxy(55 + i * 105 - w / 2, 150, names[i]);
        d->set_drawmode(DRMODE_SOLID);
    }
    d->update();
    tour_wait();
    m1x_card("Delete this song?", "It goes from the iPod. The Mac keeps its copy.",
              "Delete Song", "Keep", true, false, 0, 0);
    m1x_card("Play again?", "Best: 3 wins in a row", "Play again", "Done",
              false, true, 0, 0);
    m1x_clock_run();
    tour_dumps = true;
    m1x_m1_goodbye("SEE YOU SOON", true);
    global_settings.m1x_reduce_motion = true;
    m1x_m1_goodbye("SEE YOU SOON", true);
    global_settings.m1x_reduce_motion = false;
    tour_dumps = false;
}
#endif

#else /* no colour screen */
bool m1x_reduce_motion(void) { return true; }
void m1x_m1_draw(struct screen *d, int cx, int y, int width, const struct m1_args *a)
{ (void)d; (void)cx; (void)y; (void)width; (void)a; }
void m1x_m1_draw_simple(int cx, int y, int width, int pose, int look)
{ (void)cx; (void)y; (void)width; (void)pose; (void)look; }
int m1x_m1_height(int width) { return width; }
void m1x_m1_colours(unsigned *body, unsigned *label, unsigned *panel, unsigned *accent)
{ *body = *label = *panel = *accent = 0; }
void m1x_m1_goodbye(const char *text, bool fade_out) { (void)text; (void)fade_out; }
#endif
