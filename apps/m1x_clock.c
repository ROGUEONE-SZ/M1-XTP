/***************************************************************************
 * M1-XTP: the droid becomes the clock
 *
 * Analog: the droid's eyes become two dials, hours on the left and minutes
 * on the right, with the date on its label.
 * Digital: the time is big on the label, the date under the eyes, and the
 * reel eyes turn with the seconds.
 *
 * Opened from Extras > Clock, or by itself (Settings > Display > Clock
 * Screen): "On the Charger" shows it after a minute without buttons while
 * the iPod charges and no music plays (a bedside clock); "When Idle" after a
 * minute without buttons anywhere. Menu or Select closes it, Play plays or
 * pauses, the wheel switches between Analog and Digital.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "config.h"

#if CONFIG_KEYPAD == IPOD_4G_PAD && defined(HAVE_LCD_COLOR) && CONFIG_RTC

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "font.h"
#include "screens.h"
#include "screen_access.h"
#include "settings.h"
#include "core_alloc.h"
#include "viewport.h"
#include "action.h"
#include "audio.h"
#include "misc.h"
#include "timefuncs.h"
#include "fixedpoint.h"
#include "backlight.h"
#include "power.h"
#include "usb.h"
#include "rbpaths.h"
#include "skin_engine/skin_engine.h"
#include "appevents.h"
#include "m1x_clock.h"
#include "m1x_m1.h"

#define IDLE_TICKS (60 * HZ)

static const char * const days[] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
static const char * const months[] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                       "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };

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

static void disc(int cx, int cy, int r)
{
    for (int dy = -r; dy <= r; dy++)
    {
        int xo = isqrt(r * r - dy * dy);
        lcd_hline(cx - xo, cx + xo, cy + dy);
    }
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

/* unit vector for a clock angle (0 = 12 o'clock, clockwise), in 1/2^31 */
static void clock_dir(int deg, long *dx, long *dy)
{
    long c, s = fp_sincos((unsigned long)((deg + 270) % 360) * (0xFFFFFFFFu / 360), &c);
    *dx = c;
    *dy = s;
}

static void hand(int cx, int cy, int deg, int from, int len, int width)
{
    long dx, dy;
    clock_dir(deg, &dx, &dy);
    for (int r = from; r <= len; r++)
    {
        int px = cx + (int)(((long long)dx * r) >> 31);
        int py = cy + (int)(((long long)dy * r) >> 31);
        if (width <= 1)
            lcd_drawpixel(px, py);
        else
            disc(px, py, width / 2);
    }
}

static void centred(int font, int cx, int y, const char *text)
{
    int w;
    lcd_setfont(font);
    lcd_getstringsize(text, &w, NULL);
    lcd_putsxy(cx - w / 2, y, text);
}

enum { FACE_ANALOG, FACE_DIGITAL, FACE_COUNT };
static const char * const face_names[FACE_COUNT] = { "Analog", "Digital" };

static int font_big = -1, font_mid = -1, font_small = -1, font_huge = -1;

static int hour_shown(const struct tm *tm)
{
    int h = tm->tm_hour;
    if (global_settings.timeformat)      /* 12-hour */
    {
        h %= 12;
        if (h == 0)
            h = 12;
    }
    return h;
}

static void date_text(const struct tm *tm, char *buf, size_t n)
{
    snprintf(buf, n, "%s %d %s", days[tm->tm_wday % 7], tm->tm_mday, months[tm->tm_mon % 12]);
}

/* the corner label: the face's name and "Select to keep" while trying one,
 * "Kept" once picked */
static void draw_label(int face, bool trying, bool kept, unsigned fg, unsigned bg, unsigned acc,
                       unsigned on_acc)
{
    if (!trying && !kept)
        return;
    int sh = font_get(font_small)->height, w1, w2 = 0;
    const char *l1 = face_names[face], *l2 = kept ? "Kept" : "Select to keep";
    lcd_setfont(font_small);
    lcd_getstringsize(l1, &w1, NULL);
    lcd_getstringsize(l2, &w2, NULL);
    int w = MAX(w1, w2) + 16, h = sh * 2 + 10;
    lcd_set_foreground(kept ? acc : mix(bg, fg, 8));
    rbox(6, 6, w, h, 8);
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(kept ? on_acc : fg);
    lcd_putsxy(14, 10, l1);
    lcd_set_foreground(kept ? on_acc : mix(bg, fg, 60));
    lcd_putsxy(14, 10 + sh, l2);
    lcd_set_drawmode(DRMODE_SOLID);
}

/* M1-XTP (brief 2d): Analog, the eyes become dials, the left the hour hand,
 * the right the minute hand, the date on the label; Digital, the time large
 * on the label, the date under the eyes, the reel eyes turning slowly.
 * Analog and Droid Mood show the analog face, the others the digital one. */
#define M1_W 270
static void m1_clock(const struct tm *tm, int face)
{
    unsigned body, label, panel, acc;
    m1x_m1_colours(&body, &label, &panel, &acc);
    int cx = LCD_WIDTH / 2, top = (LCD_HEIGHT - m1x_m1_height(M1_W)) / 2;
    long k = M1_W * 256L / 190;
#define UX(u) (cx + (int)((((long)(u) - 95) * k) / 256))
#define UY(u) (top + (int)(((long)(u) * k) / 256))
#define UL(u) ((int)(((long)(u) * k) / 256))
    bool analog = face == FACE_ANALOG;
    struct m1_args a = { .pose = M1_OPEN, .stripe = 0,
                         .reel = analog ? -1 : (m1x_reduce_motion() ? 0 : tm->tm_sec * 6) };
    m1x_m1_draw(&screens[SCREEN_MAIN], cx, top, M1_W, &a);
    char date[24];
    date_text(tm, date, sizeof date);
    int sh = font_get(font_small)->height;
    if (analog)
    {
        lcd_set_foreground(label);                           /* the label: the date */
        rbox(UX(31), UY(32), UL(128), UL(20), UL(4));
        lcd_set_drawmode(DRMODE_FG);
        lcd_set_foreground(body);
        centred(font_small, cx, UY(42) - sh / 2, date);
        lcd_set_drawmode(DRMODE_SOLID);
        lcd_set_foreground(panel);                           /* the panel grows a little */
        rbox(UX(34), UY(58), UL(122), UL(50), UL(25));
        int mins = tm->tm_min, hrs = tm->tm_hour % 12;
        for (int i = 0; i < 2; i++)
        {
            int ex = UX(i ? 124 : 66), ey = UY(83), r = UL(19);
            lcd_set_foreground(label);
            disc(ex, ey, r);
            lcd_set_foreground(body);
            for (int q = 0; q < 4; q++)                      /* dots at 12, 3, 6, 9 */
            {
                long dx, dy;
                clock_dir(q * 90, &dx, &dy);
                disc(ex + (int)(((long long)dx * (r * 4 / 5)) >> 31),
                     ey + (int)(((long long)dy * (r * 4 / 5)) >> 31), 1);
            }
            lcd_set_foreground(acc);
            if (i == 0)
                hand(ex, ey, hrs * 30 + mins / 2, 0, r * 55 / 100, 4);
            else
                hand(ex, ey, mins * 6 + tm->tm_sec / 10, 0, r * 78 / 100, 3);
            lcd_set_foreground(body);
            disc(ex, ey, 3);
        }
        lcd_set_drawmode(DRMODE_FG);
        lcd_set_foreground(mix(label, body, 35));
        centred(font_small, UX(66), UY(109), "HR");
        centred(font_small, UX(124), UY(109), "MIN");
        lcd_set_drawmode(DRMODE_SOLID);
    }
    else
    {
        lcd_set_foreground(label);                           /* a taller label: the time */
        rbox(UX(31), UY(25), UL(128), UL(31), UL(5));
        int h = hour_shown(tm), w, th = font_get(font_huge)->height;
        char t[8], t_colon[8];
        snprintf(t, sizeof t, "%d%c%02d", h, (tm->tm_sec & 1) ? ' ' : ':', tm->tm_min);
        snprintf(t_colon, sizeof t_colon, "%d:%02d", h, tm->tm_min);
        lcd_setfont(font_huge);
        lcd_getstringsize(t_colon, &w, NULL);
        lcd_set_drawmode(DRMODE_FG);
        lcd_set_foreground(body);
        lcd_putsxy(cx - w / 2, UY(25) + (UL(31) - th) / 2, t);
        lcd_set_foreground(mix(label, body, 25));
        centred(font_small, cx, UY(108), date);
        lcd_set_drawmode(DRMODE_SOLID);
    }
#undef UX
#undef UY
#undef UL
}

static void clock_draw(const struct tm *tm, int face, bool trying, bool kept)
{
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned acc = global_settings.lss_color, on_acc = global_settings.lst_color;
    lcd_set_viewport(NULL);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_background(bg);
    lcd_clear_display();
    m1_clock(tm, face);
    draw_label(face, trying, kept, fg, bg, acc, on_acc);
    lcd_setfont(FONT_UI);
    lcd_update();
}

static bool in_clock;

bool m1x_clock_showing(void)
{
    return in_clock;
}

void m1x_clock_run(void)
{
    if (in_clock)
        return;
    in_clock = true;
#ifdef SIMULATOR
    printf("m1x: clock opens, %lu bytes free\n", (unsigned long)core_allocatable()); fflush(stdout);
#endif
    m1x_reserve_lend();   /* the fonts go there, not into the music buffer */
    font_big = font_load(FONT_DIR "/26-Inter-ExtraBold.fnt");
    font_small = font_load(FONT_DIR "/12-Inter-ExtraBold.fnt");
    font_mid = font_load(FONT_DIR "/22-Inter-ExtraBold.fnt");
    if (font_mid < 0)
        font_mid = FONT_UI;
    font_huge = font_load(FONT_DIR "/30-Inter-ExtraBold.fnt");
    if (font_huge < 0)
        font_huge = FONT_UI;
    if (font_big < 0)
        font_big = FONT_UI;
    if (font_small < 0)
        font_small = FONT_UI;
    FOR_NB_SCREENS(i)
        viewportmanager_theme_enable(i, false, NULL);
    send_event(GUI_EVENT_ACTIONUPDATE, NULL);

    int last_sec = -1;
    bool done = false;
    /* the wheel tries faces; Select keeps the one shown (or closes when it is
     * already the kept one); Menu closes and leaves the kept face as it was */
    int kept = global_settings.m1x_clock_style;
    if (kept < 0 || kept >= FACE_COUNT)
        kept = 0;
    int face = kept;
    long kept_until = 0;
    action_wait_for_release();
    while (!done)
    {
        struct tm *tm = get_time();
        if (tm->tm_sec != last_sec)
        {
            last_sec = tm->tm_sec;
            if (lcd_active())
                clock_draw(tm, face, face != kept,
                           kept_until && TIME_BEFORE(current_tick, kept_until));
        }
        if (kept_until && !TIME_BEFORE(current_tick, kept_until))
        {
            kept_until = 0;           /* the "Kept" label goes */
            last_sec = -1;
        }
        int a = get_action(CONTEXT_TREE, HZ / 5);
        switch (a)
        {
            case ACTION_STD_MENU:
            case ACTION_STD_CANCEL:
                done = true;
                break;
            case ACTION_STD_OK:
                if (face == kept)
                    done = true;
                else
                {
                    kept = face;
                    global_settings.m1x_clock_style = face;
                    settings_save();
                    kept_until = current_tick + HZ * 3 / 2;
                    last_sec = -1;
                }
                break;
            case ACTION_STD_NEXT:
            case ACTION_STD_PREV:
                face = (face + (a == ACTION_STD_NEXT ? 1 : FACE_COUNT - 1)) % FACE_COUNT;
                kept_until = 0;
                last_sec = -1;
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
            case ACTION_STD_NEXTREPEAT:
            case ACTION_STD_PREVREPEAT:
                break;
            case ACTION_REDRAW:
                last_sec = -1;
                break;
            default:
                if (default_event_handler(a) == SYS_USB_CONNECTED)
                    done = true;
                else
                    last_sec = -1;     /* something drew over us */
                break;
        }
    }

    if (font_huge != FONT_UI)
        font_unload(font_huge);
    if (font_mid != FONT_UI)
        font_unload(font_mid);
    if (font_small != FONT_UI)
        font_unload(font_small);
    if (font_big != FONT_UI)
        font_unload(font_big);
    font_small = font_mid = font_big = font_huge = -1;
    m1x_reserve_take_back();
    FOR_NB_SCREENS(i)
        viewportmanager_theme_undo(i, false);
    skin_request_full_update(WPS);
    in_clock = false;
}

int m1x_clock_menu(void)
{
    m1x_clock_run();
    return 0;
}

/* called with every action read: opens the clock after a minute without
 * buttons, where the setting allows it */
int m1x_clock_check(int action)
{
    static long last_input;
    /* Only a quiet moment (nothing read) may open the clock. Every other
     * action goes back untouched: a system event above all, or "USB
     * connected" would be swallowed, nobody would answer it and the disk
     * would never be handed over (the hang and crash on plugging in, c5fc334).
     * Buttons restart the minute; system events don't (nobody is there). */
    if (action != ACTION_NONE || !last_input)
    {
        if (!last_input || (action != ACTION_REDRAW && !IS_SYSEVENT(action)))
            last_input = current_tick;
        return action;
    }
    if (usb_inserted())
        return action;                /* on the computer: it's the USB screen's turn */
    int mode = global_settings.m1x_clock_screen;     /* 0 off, 1 charger, 2 idle */
    if (mode == 0 || in_clock || TIME_BEFORE(current_tick, last_input + IDLE_TICKS))
        return action;
    enum current_activity act = get_current_activity();
    if (act != ACTIVITY_MAINMENU && act != ACTIVITY_WPS && act != ACTIVITY_DATABASEBROWSER)
        return action;
    if (mode == 1)
    {
#if CONFIG_CHARGING
        if (!charger_inserted())
            return action;
#endif
        int st = audio_status();
        if ((st & AUDIO_STATUS_PLAY) && !(st & AUDIO_STATUS_PAUSE))
            return action;
    }
    m1x_clock_run();
    last_input = current_tick;
    return ACTION_REDRAW;
}

#else
#include "m1x_clock.h"
void m1x_clock_run(void) {}
int m1x_clock_menu(void) { return 0; }
int m1x_clock_check(int action) { return action; }
bool m1x_clock_showing(void) { return false; }
#endif
