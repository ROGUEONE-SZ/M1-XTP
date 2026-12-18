/***************************************************************************
 * M1-XTP: the droid stopwatch (Extras > Stopwatch)
 *
 * The time runs large on the droid's label and its reel eyes turn while it
 * runs. Under the droid: the lap running now, then the laps taken, newest
 * first; the wheel scrolls them.
 *
 *   Select   start, pause, carry on
 *   Next     a lap (while it runs)
 *   Previous reset (while it's paused)
 *   Play     plays or pauses the music
 *   Menu     back; the stopwatch keeps running and is there when you return
 *
 * It counts in ticks of the system clock (1/100 s) and shows tenths. It
 * forgets everything when the iPod turns off.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "config.h"
#include "m1x_stopwatch.h"

#if CONFIG_KEYPAD == IPOD_4G_PAD && defined(HAVE_LCD_COLOR)

#include <stdio.h>
#include <string.h>
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "font.h"
#include "screens.h"
#include "screen_access.h"
#include "settings.h"
#include "viewport.h"
#include "action.h"
#include "audio.h"
#include "misc.h"
#include "rbpaths.h"
#include "skin_engine/skin_engine.h"
#include "appevents.h"
#include "m1x_m1.h"

#define MAX_LAPS   99
#define DROID_W    190
#define LINES      3                 /* laps shown under the droid */

/* kept while the iPod is on, so it runs on with the screen closed */
static bool running;
static long started;                 /* tick of the last start */
static long banked;                  /* ticks counted before it */
static long laps[MAX_LAPS];          /* the total at each lap */
static int nlaps;

static long elapsed(void)
{
    return banked + (running ? current_tick - started : 0);
}

/* 1:23.4, 12:03.4, 1:02:03.4 */
static void fmt(long ticks, char *buf, size_t n)
{
    long t = ticks * 10 / HZ;        /* tenths */
    long tenth = t % 10, s = t / 10 % 60, m = t / 600 % 60, h = t / 36000 % 1000;
    if (h)
        snprintf(buf, n, "%ld:%02ld:%02ld.%ld", h, m, s, tenth);
    else
        snprintf(buf, n, "%ld:%02ld.%ld", m, s, tenth);
}

static unsigned mix(unsigned a, unsigned b, int pct)   /* pct of b into a */
{
    int ra = RGB_UNPACK_RED(a), ga = RGB_UNPACK_GREEN(a), ba = RGB_UNPACK_BLUE(a);
    int rb = RGB_UNPACK_RED(b), gb = RGB_UNPACK_GREEN(b), bb = RGB_UNPACK_BLUE(b);
    return LCD_RGBPACK(ra + (rb - ra) * pct / 100, ga + (gb - ga) * pct / 100,
                       ba + (bb - ba) * pct / 100);
}

static int isqrt(int n)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= n)
        r++;
    return r;
}

static void rbox(int x, int y, int w, int h, int r)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    lcd_fillrect(x, y + r, w, h - 2 * r);
    for (int i = 0; i < r; i++)
    {
        int dy = r - i;
        int inset = r - isqrt(r * r - dy * dy);
        lcd_hline(x + inset, x + w - 1 - inset, y + i);
        lcd_hline(x + inset, x + w - 1 - inset, y + h - 1 - i);
    }
}

static int font_huge = -1, font_small = -1, font_row = -1;

static void text_at(int font, int x, int y, const char *s, bool right)
{
    int w = 0;
    lcd_setfont(font);
    if (right)
        lcd_getstringsize(s, &w, NULL);
    lcd_putsxy(x - w, y, s);
}

static void centred(int font, int cx, int y, const char *s)
{
    int w;
    lcd_setfont(font);
    lcd_getstringsize(s, &w, NULL);
    lcd_putsxy(cx - w / 2, y, s);
}

static void draw(int scroll)
{
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned body, label, panel, acc;
    m1x_m1_colours(&body, &label, &panel, &acc);
    long now = elapsed();

    lcd_set_viewport(NULL);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_background(bg);
    lcd_clear_display();

    /* the droid, its reels turning with the time while it runs */
    int cx = LCD_WIDTH / 2, top = 2;
    long k = DROID_W * 256L / 190;
#define UX(u) (cx + (int)((((long)(u) - 95) * k) / 256))
#define UY(u) (top + (int)(((long)(u) * k) / 256))
#define UL(u) ((int)(((long)(u) * k) / 256))
    int reel = m1x_reduce_motion() ? 0 : (int)((now * 360 / (HZ * 2)) % 360);
    struct m1_args a = { .pose = M1_OPEN, .stripe = 0, .reel = reel };
    m1x_m1_draw(&screens[SCREEN_MAIN], cx, top, DROID_W, &a);

    /* the time on a taller label */
    char t[24];
    fmt(now, t, sizeof t);
    lcd_set_foreground(label);
    int fh = (int)font_get(font_huge)->height;      /* unsigned in struct font */
    int lh = MAX(UL(34), fh + 2);
    rbox(UX(25), UY(23), UL(140), lh, UL(5));
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(body);
    centred(font_huge, cx, UY(23) + (lh - fh) / 2, t);
    lcd_set_drawmode(DRMODE_SOLID);
#undef UX
#undef UY
#undef UL

    /* under the droid: the lap now, then the laps taken, newest first */
    int y = top + m1x_m1_height(DROID_W) + 4, rh = (int)font_get(font_row)->height + 2;
    int left = 24, right = LCD_WIDTH - 24;
    lcd_set_drawmode(DRMODE_FG);
    if (!running && now == 0)
    {
        lcd_set_foreground(mix(bg, fg, 60));
        centred(font_small, cx, y + rh / 2, "SELECT TO START");
    }
    else
    {
        char a1[24], a2[24], name[12];
        int shown = 0, rows = running ? LINES : LINES - 1;   /* paused: a row for the hint */
        long prev = nlaps ? laps[nlaps - 1] : 0;
        if (scroll == 0)
        {   /* the lap now, in the accent colour */
            snprintf(name, sizeof name, "Lap %d", nlaps + 1);
            fmt(now - prev, a1, sizeof a1);
            lcd_set_foreground(acc);
            text_at(font_row, left, y, name, false);
            text_at(font_row, right, y, a1, true);
            shown++;
        }
        lcd_set_foreground(fg);
        for (int i = nlaps - 1 - MAX(0, scroll - 1); i >= 0 && shown < rows; i--, shown++)
        {
            snprintf(name, sizeof name, "Lap %d", i + 1);
            fmt(laps[i] - (i ? laps[i - 1] : 0), a1, sizeof a1);
            fmt(laps[i], a2, sizeof a2);
            int yy = y + shown * rh;
            text_at(font_row, left, yy, name, false);
            text_at(font_row, right, yy, a1, true);
            lcd_set_foreground(mix(bg, fg, 45));
            text_at(font_small, cx + 40, yy + 2, a2, true);
            lcd_set_foreground(fg);
        }
        if (!running)
        {
            lcd_set_foreground(mix(bg, fg, 50));
            centred(font_small, cx, y + shown * rh + 2, "PAUSED - PREVIOUS TO RESET");
        }
    }
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_setfont(FONT_UI);
    lcd_update();
}

/* its own keys: Select, Next and Previous mean different things here */
static const struct button_mapping keys[] = {
    { ACTION_STD_OK,          BUTTON_SELECT|BUTTON_REL,         BUTTON_SELECT },
    { ACTION_WPS_SKIPNEXT,    BUTTON_RIGHT|BUTTON_REL,          BUTTON_RIGHT },
    { ACTION_WPS_SKIPPREV,    BUTTON_LEFT|BUTTON_REL,           BUTTON_LEFT },
    { ACTION_STD_MENU,        BUTTON_MENU|BUTTON_REL,           BUTTON_MENU },
    { ACTION_TREE_WPS,        BUTTON_PLAY|BUTTON_REL,           BUTTON_PLAY },
    { ACTION_STD_NEXT,        BUTTON_SCROLL_FWD,                BUTTON_NONE },
    { ACTION_STD_NEXT,        BUTTON_SCROLL_FWD|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_STD_PREV,        BUTTON_SCROLL_BACK,               BUTTON_NONE },
    { ACTION_STD_PREV,        BUTTON_SCROLL_BACK|BUTTON_REPEAT, BUTTON_NONE },
    LAST_ITEM_IN_LIST
};
static const struct button_mapping *keymap(int context)
{
    (void)context;
    return keys;
}

int m1x_stopwatch_menu(void)
{
    m1x_reserve_lend();   /* the fonts go there, not into the music buffer */
    font_huge = font_load(FONT_DIR "/30-Inter-ExtraBold.fnt");
    font_row = FONT_UI;               /* the theme's own list font */
    font_small = font_load(FONT_DIR "/12-Inter-ExtraBold.fnt");
    if (font_huge < 0) font_huge = FONT_UI;
    if (font_small < 0) font_small = FONT_UI;
    FOR_NB_SCREENS(i)
        viewportmanager_theme_enable(i, false, NULL);
    send_event(GUI_EVENT_ACTIONUPDATE, NULL);
    action_wait_for_release();

    int scroll = 0;              /* 0: the lap now on top; n: n rows down */
    bool done = false, dirty = true;
    long shown_tenth = -1;
    while (!done)
    {
        long tenth = elapsed() * 10 / HZ;
        if ((dirty || tenth != shown_tenth) && lcd_active())
        {
            draw(scroll);
            shown_tenth = tenth;
            dirty = false;
        }
        int a = get_custom_action(CONTEXT_PLUGIN, running ? HZ / 20 : HZ / 2, keymap);
        switch (a)
        {
            case ACTION_STD_OK:                      /* start, pause, carry on */
                if (running)
                    banked += current_tick - started;
                else
                    started = current_tick;
                running = !running;
                dirty = true;
                break;
            case ACTION_WPS_SKIPNEXT:                /* a lap */
                if (running && nlaps < MAX_LAPS)
                {
                    laps[nlaps++] = elapsed();
                    scroll = 0;
                    dirty = true;
                }
                break;
            case ACTION_WPS_SKIPPREV:                /* reset, when paused */
                if (!running)
                {
                    banked = 0;
                    nlaps = 0;
                    scroll = 0;
                    dirty = true;
                }
                break;
            case ACTION_STD_NEXT:                    /* the wheel scrolls the laps */
                if (scroll < nlaps)
                    scroll++, dirty = true;
                break;
            case ACTION_STD_PREV:
                if (scroll > 0)
                    scroll--, dirty = true;
                break;
            case ACTION_STD_MENU:
                done = true;
                break;
            case ACTION_TREE_WPS:
            {
                int st = audio_status();
                if ((st & AUDIO_STATUS_PLAY) && (st & AUDIO_STATUS_PAUSE))
                    audio_resume();
                else if (st & AUDIO_STATUS_PLAY)
                    audio_pause();
                break;
            }
            case ACTION_NONE:
            case ACTION_UNKNOWN:
                break;
            case ACTION_REDRAW:
                dirty = true;
                break;
            default:
                if (default_event_handler(a) == SYS_USB_CONNECTED)
                    done = true;
                else
                    dirty = true;                    /* something drew over us */
                break;
        }
    }

    if (font_small != FONT_UI) font_unload(font_small);
    if (font_huge != FONT_UI) font_unload(font_huge);
    font_small = font_row = font_huge = -1;
    m1x_reserve_take_back();
    FOR_NB_SCREENS(i)
        viewportmanager_theme_undo(i, false);
    skin_request_full_update(WPS);
    return 0;
}

#else
int m1x_stopwatch_menu(void) { return 0; }
#endif
