/***************************************************************************
 * M1-XTP "droid at work" (see m1x_busy.h)
 *
 * The droid is drawn in code (m1x_m1.c), so it costs no picture memory and
 * fits any theme: the cassette body, the label with its cobalt stripe, two
 * eyes that look around.
 ****************************************************************************/
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "lcd.h"
#include "font.h"
#include "screens.h"
#include "screen_access.h"
#include "settings.h"
#include "viewport.h"
#include "fixedpoint.h"
#include "string-extra.h"
#include "m1x_busy.h"
#include "m1x_m1.h"
#include "button.h"
#include "appevents.h"
#include "misc.h"
#include "power.h"
#include "powermgmt.h"
#include "usb.h"
#include "action.h"
#include "backlight.h"
#ifdef SIMULATOR
#include <stdlib.h>
#endif

#ifdef HAVE_LCD_COLOR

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

static void rbox(struct screen *d, int x, int y, int w, int h, int r)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    d->fillrect(x, y + r, w, h - 2 * r);
    for (int i = 0; i < r; i++)
    {
        int dy = r - i;
        int inset = r - isqrt(r * r - dy * dy);
        d->hline(x + inset, x + w - 1 - inset, y + i);
        d->hline(x + inset, x + w - 1 - inset, y + h - 1 - i);
    }
}

void m1x_droid_draw(struct screen *d, int cx, int cy, int scale, int angle_deg,
                     int look, int mood)
{
    /* M1-XTP: it looks around; asleep (mood 1) it goes sleepy */
    int w = 109 * scale / 100, h = m1x_m1_height(w);
    struct m1_args a = { .pose = mood == 1 ? M1_SLEEPY : M1_OPEN,
                         .look = m1x_reduce_motion() ? 0 : look,
                         .stripe = 100, .reel = -1 };
    m1x_m1_draw(d, cx, cy + 2 * scale / 100 - h / 2, w, &a);
    (void)angle_deg;
}

static long next_tick;

void m1x_busy_now(const char *line1, const char *line2, int done, int total)
{
    struct screen *d = &screens[SCREEN_MAIN];
    /* zeroed: viewport_set_fullscreen keeps a non-NULL vp.buffer, and stack
     * left-overs there (deep in a theme load) crashed the iPod Video in
     * lcd_clear_viewport (crash.log 481b1bc7ae, 2026-12-12) */
    struct viewport vp = { 0 };
    if (m1x_skins_loading)
        viewport_set_fullscreen(&vp, SCREEN_MAIN);   /* no status bar to ask yet */
    else
        viewport_set_defaults(&vp, SCREEN_MAIN);
    struct viewport *old = d->set_viewport(&vp);
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned acc = global_settings.lss_color;
    int fh = font_get(vp.font)->height;
    int lines = (line1 ? 1 : 0) + (line2 ? 1 : 0) + (total > 0 ? 1 : 0);
    int text_h = lines * (fh + 6);
    int droid_h = MIN(96, vp.height - text_h - 8);
    int scale = MAX(50, MIN(110, droid_h * 100 / 90));
    int dh = 90 * scale / 100;
    int y0 = MAX(0, (vp.height - dh - text_h) / 2);

    d->set_drawmode(DRMODE_SOLID);
    d->set_background(bg);
    d->clear_viewport();

    /* the eyes look from side to side every three seconds */
    long t = current_tick;
    int angle = (int)((t * 360 / HZ) % 360);
    int phase = (int)(t % (3 * HZ));
    int look = phase < HZ ? -1 : (phase < 2 * HZ ? 0 : 1);
    m1x_droid_draw(d, vp.width / 2, y0 + dh / 2 + 6 * scale / 100, scale, angle, look, 0);

    int y = y0 + dh + 8, w;
    d->set_drawmode(DRMODE_FG);
    if (line1)
    {
        char s[80];
        strmemccpy(s, line1, sizeof s);
        d->getstringsize(s, &w, NULL);
        d->set_foreground(fg);
        d->putsxy((vp.width - w) / 2, y, s);
        y += fh + 4;
    }
    if (line2)
    {
        d->getstringsize(line2, &w, NULL);
        d->set_foreground(mix(fg, bg, 45));
        d->putsxy((vp.width - w) / 2, y, line2);
        y += fh + 6;
    }
    d->set_drawmode(DRMODE_SOLID);
    if (total > 0)
    {
        int bw = vp.width - 64, bx = 32, bh = 6;
        d->set_foreground(mix(bg, fg, 15));
        rbox(d, bx, y + 2, bw, bh, 3);
        int fw = (int)((long long)bw * MIN(done, total) / total);
        if (fw > 0)
        {
            d->set_foreground(acc);
            rbox(d, bx, y + 2, MAX(fw, bh), bh, 3);
        }
    }
    d->update_viewport();
    d->set_viewport(old);
    /* 8 a second is smooth for the eyes moving, and leaves
     * the CPU to the work the droid is waiting on (it was 20) */
    next_tick = current_tick + HZ / 8;
}

/* the droid's chirp: two quick rising notes, if switched on */
void m1x_chirp(void)
{
    if (!global_settings.m1x_chirp)
        return;
    beep_play(1760, 35, 1500);
    sleep(HZ / 25);
    beep_play(2640, 55, 1500);
}

/* shutting down / restarting: the stripe drains, the eyes close,
 * the word underneath; about a second, then the screen stays as it is */
void m1x_goodbye(const char *text)
{
    /* "SEE YOU SOON", the stripe drains, the eyes close; on the charger
     * the iPod stays on, so no fade to black there */
    bool restart = !strcmp(text, "Restarting");
    m1x_m1_goodbye(restart ? "RESTARTING" : "SEE YOU SOON", !charger_inserted());
}

/* ---- Badges: a small box over the current screen for a moment ----
 * Hold turned on: the droid asleep, "Hold is on".
 * Charger plugged in: the droid with a battery, "Charging  64%".
 * Charging finished (charger still in): "Fully charged". */
enum { BADGE_HOLD, BADGE_CHARGING, BADGE_FULL };
static struct timeout badge_tmo;
static bool badge_shown;
static int badge_kind;

static int badge_expire(struct timeout *tmo)
{
    (void)tmo;
    badge_shown = false;
    button_queue_post(BUTTON_REDRAW, 0);   /* the screen draws itself again */
    return 0;
}

/* the battery's fill, as the themes draw it: green, or orange when the accent
 * is itself green or teal */
static unsigned batt_fill_colour(unsigned acc, unsigned bg)
{
    int r = RGB_UNPACK_RED(acc), g = RGB_UNPACK_GREEN(acc), b = RGB_UNPACK_BLUE(acc);
    bool dark = RGB_UNPACK_RED(bg) + RGB_UNPACK_GREEN(bg) + RGB_UNPACK_BLUE(bg) < 384;
    int mx = MAX(r, MAX(g, b)), mn = MIN(r, MIN(g, b));
    bool greenish = mx - mn > 60 && g >= r && g * 5 >= b * 4;
    if (greenish)
        return dark ? LCD_RGBPACK(0xF5, 0x8A, 0x1F) : LCD_RGBPACK(0xE0, 0x6C, 0x00);
    return dark ? LCD_RGBPACK(0x34, 0xC7, 0x59) : LCD_RGBPACK(0x1E, 0x9E, 0x4A);
}

/* the bolt, in tenths of a pixel on a 20 x 24 grid (the status bar's 10 x 12, doubled) */
static bool bolt_inside(int px, int py)
{
    static const short poly[][2] = { {130, 0}, {20, 136}, {92, 136}, {68, 240},
                                     {180, 98}, {108, 98}, {148, 0} };
    bool c = false;
    for (int i = 0, k = 6; i < 7; k = i++)
    {
        int ax = poly[i][0], ay = poly[i][1], bx = poly[k][0], by = poly[k][1];
        if ((ay > py) != (by > py) && px < (bx - ax) * (py - ay) / (by - ay) + ax)
            c = !c;
    }
    return c;
}

static int batt_pct(void)
{
#ifdef SIMULATOR
    if (getenv("M1X_CHARGESHOT"))
        return TIME_AFTER(current_tick, 14 * HZ) ? 100 : 64;
#endif
    return battery_level();
}

static void badge_draw(void)
{
    struct screen *d = &screens[SCREEN_MAIN];
    struct viewport *old = d->set_viewport(NULL);
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned acc = global_settings.lss_color;
    int w = 150, h = 124, x = (LCD_WIDTH - w) / 2, y = (LCD_HEIGHT - h) / 2 + 8;
    d->set_drawmode(DRMODE_SOLID);
    d->set_foreground(mix(bg, fg, 25));
    rbox(d, x - 1, y - 1, w + 2, h + 2, 10);
    d->set_foreground(mix(bg, fg, 6));
    rbox(d, x, y, w, h, 9);
    char text[32];
    if (badge_kind == BADGE_HOLD)
    {
        m1x_droid_draw(d, LCD_WIDTH / 2, y + 48, 62, 300, 0, 1);
        strcpy(text, "Hold is on");
    }
    else
    {
        int pct = batt_pct();
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        /* the droid on the left, a battery on the right filling in the accent colour */
        m1x_droid_draw(d, x + 44, y + 48, 58, 120, 1, 0);
        /* a plain block like the status bar's: no tip, the fill inside it */
        int bw = 46, bh = 22, bx = x + w - bw - 20, by = y + 34;
        d->set_foreground(fg);
        d->drawrect(bx, by, bw, bh);
        d->drawrect(bx + 1, by + 1, bw - 2, bh - 2);
        d->set_foreground(mix(bg, fg, 6));                     /* round the corners */
        d->drawpixel(bx, by); d->drawpixel(bx + bw - 1, by);
        d->drawpixel(bx, by + bh - 1); d->drawpixel(bx + bw - 1, by + bh - 1);
        int fw = (bw - 6) * pct / 100;
        d->set_foreground(batt_fill_colour(acc, bg));
        if (fw > 0)
            d->fillrect(bx + 3, by + 3, fw, bh - 6);
        if (badge_kind == BADGE_CHARGING)
        {   /* the status bar's bolt, twice the size: text colour, outlined in the background's */
            int ox = bx + bw / 2 - 10, oy = by - 1;
            /* the bolt and its halo as bit rows, worked out once (each point
             * test costs divides, which this CPU does in software) */
            static uint32_t bolt[24], halo[24];
            static bool made;
            if (!made)
            {
                for (int py = 0; py < 24; py++)
                    for (int px = 0; px < 20; px++)
                        if (bolt_inside(px * 10 + 5, py * 10 + 5))
                            bolt[py] |= 1u << px;
                for (int py = 0; py < 24; py++)
                    for (int px = 0; px < 20; px++)
                    {
                        if (bolt[py] & (1u << px))
                            continue;
                        for (int dy = -1; dy <= 1; dy++)
                            for (int dx = -1; dx <= 1; dx++)
                            {
                                int qx = px + dx, qy = py + dy;
                                if (qx >= 0 && qx < 20 && qy >= 0 && qy < 24
                                    && (bolt[qy] & (1u << qx)))
                                    halo[py] |= 1u << px;
                            }
                    }
                made = true;
            }
            for (int pass = 0; pass < 2; pass++)
            {
                const uint32_t *mask = pass == 0 ? halo : bolt;
                d->set_foreground(pass == 0 ? bg : fg);
                for (int py = 0; py < 24; py++)
                    for (int px = 0; px < 20; px++)
                        if (mask[py] & (1u << px))
                            d->drawpixel(ox + px, oy + py);
            }
        }
        if (badge_kind == BADGE_FULL)
            strcpy(text, "Fully charged");
        else
            snprintf(text, sizeof text, "Charging  %d%%", pct);
    }
    d->setfont(FONT_UI);
    int tw;
    d->getstringsize(text, &tw, NULL);
    d->set_drawmode(DRMODE_FG);
    d->set_foreground(fg);
    d->putsxy((LCD_WIDTH - tw) / 2, y + h - 26, text);
    d->set_drawmode(DRMODE_SOLID);
    d->update_rect(x - 1, y - 1, w + 2, h + 2);
    d->set_viewport(old);
}

static void badge_after_update(unsigned short id, void *data)
{
    (void)id; (void)data;
    if (badge_shown)
        badge_draw();
}

static void badge_show(int kind, int ticks)
{
    static bool hooked;
    if (get_current_activity() == ACTIVITY_PLUGIN
        || get_current_activity() == ACTIVITY_USBSCREEN)  /* it shows the battery itself */
        return;
    if (!hooked)
    {   /* screens repaint on status-bar updates: put the box back on top */
        add_event(GUI_EVENT_ACTIONUPDATE, badge_after_update);
        hooked = true;
    }
    badge_kind = kind;
    badge_shown = true;
    badge_draw();
    timeout_register(&badge_tmo, badge_expire, ticks, 0);
}

void m1x_hold_check(void)
{
    static int last = -1;
    bool hold = button_hold();
#ifdef SIMULATOR
    if (getenv("M1X_HOLDSHOT") && TIME_AFTER(current_tick, 8 * HZ))
        hold = true;                       /* screenshots: the simulator has no switch */
#endif
    if (last >= 0 && hold != (bool)last && hold)
        badge_show(BADGE_HOLD, HZ);
    last = hold;

#if CONFIG_CHARGING
    /* the charger: plugged in (not a computer: that's the USB screen), and finished */
    static int last_in = -1, last_charging = -1;
    bool in = charger_inserted(), charging = charging_state();
#ifdef SIMULATOR
    if (getenv("M1X_CHARGESHOT"))
    {   /* screenshots: unplugged, plugged in at 8 s, full at 14 s */
        in = TIME_AFTER(current_tick, 8 * HZ);
        charging = in && TIME_BEFORE(current_tick, 14 * HZ);
    }
#endif
    if (last_in == 0 && in && !usb_inserted())
        badge_show(BADGE_CHARGING, 2 * HZ);
    else if (last_charging == 1 && !charging && in && batt_pct() >= 90)
        badge_show(BADGE_FULL, 3 * HZ);
    last_in = in;
    last_charging = charging;
#endif
}

/* ---- "please wait" messages (splash with no time limit) become the droid ----
 * The text is kept for a while, so slow work (theme pictures and fonts) can
 * move the droid between steps with m1x_busy_tick(). */
static char hold1[64], hold2[64];
static long hold_until;

void m1x_busy_hold(const char *line1, const char *line2)
{
    strmemccpy(hold1, line1 ? line1 : "", sizeof hold1);
    strmemccpy(hold2, line2 ? line2 : "", sizeof hold2);
    hold_until = current_tick + 20 * HZ;
    m1x_busy_now(hold1, hold2[0] ? hold2 : NULL, 0, 0);
}

static long released;
void m1x_busy_release(void)
{
    if (hold_until)
        released = current_tick;
    hold_until = 0;
}

bool m1x_busy_recent(void)
{
    /* a hold that ran out (a "please wait" nobody released) is not recent */
    return (hold_until && TIME_BEFORE(current_tick, hold_until))
        || (released && TIME_BEFORE(current_tick, released + HZ));
}

void m1x_busy_tick(void)
{
#if defined(SIMULATOR) && defined(M1X_POISON_FREED)
    /* debugging: as slow as the iPod Video, where a theme takes 2 s to load */
    if (getenv("M1X_SLOW_THEME"))
        sleep(HZ / 20);
#endif
    if (hold_until && TIME_BEFORE(current_tick, hold_until))
        m1x_busy(hold1, hold2[0] ? hold2 : NULL, 0, 0);
}

void m1x_busy(const char *line1, const char *line2, int done, int total)
{
    if (TIME_BEFORE(current_tick, next_tick))
        return;
    m1x_busy_now(line1, line2, done, total);
}

/* ---- the question card ----
 * A title, a line on what will happen, and two buttons stacked full width
 * (the wheel moves up and down between them). Select picks, Menu always
 * cancels. Everyday questions start on the action; destructive ones start on
 * Keep and draw the action in red. */

#define CARD_RED_LIGHT LCD_RGBPACK(0xC6, 0x28, 0x28)
#define CARD_RED_DARK  LCD_RGBPACK(0xEF, 0x53, 0x50)

/* wraps text into at most max lines of width w; returns the line count */
static int card_wrap(struct screen *d, const char *text, int w, char lines[][96], int max)
{
    int n = 0;
    const char *p = text;
    while (*p && n < max)
    {
        while (*p == ' ')
            p++;
        const char *best = NULL, *q = p;
        while (true)
        {
            const char *e = q;
            while (*e && *e != ' ')
                e++;
            int len = MIN((int)(e - p), 95);
            char tmp[96];
            memcpy(tmp, p, len); tmp[len] = 0;
            int tw;
            d->getstringsize(tmp, &tw, NULL);
            if (tw > w && best)
                break;
            best = e;
            if (!*e || tw > w)
                break;
            q = e + 1;
        }
        int len = MIN((int)(best - p), 95);
        if (n == max - 1 && *best)
        {   /* last line and more text: end it with dots */
            len = MIN(len, 92);
            memcpy(lines[n], p, len);
            strcpy(lines[n] + len, "...");
            int tw;
            d->getstringsize(lines[n], &tw, NULL);
            while (tw > w && len > 1)
            {
                len--;
                strcpy(lines[n] + len, "...");
                d->getstringsize(lines[n], &tw, NULL);
            }
            return n + 1;
        }
        memcpy(lines[n], p, len);
        lines[n][len] = 0;
        n++;
        p = best;
    }
    return n;
}

/* n buttons stacked; red_idx draws that one in red (-1 none); dot_idx puts a
 * dot on the current pick in a choice list (-1 none) */
static void card_draw_n(struct viewport *vp, const char *title, const char *detail,
                        const char * const *labels, int n, int sel, int red_idx,
                        const char *countdown, int dot_idx)
{
    struct screen *d = &screens[SCREEN_MAIN];
    struct viewport *old = d->set_viewport(vp);
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned acc = global_settings.lss_color;
    bool dark = RGB_UNPACK_RED(bg) + RGB_UNPACK_GREEN(bg) + RGB_UNPACK_BLUE(bg) < 384;
    unsigned red = dark ? CARD_RED_DARK : CARD_RED_LIGHT;

    d->set_drawmode(DRMODE_SOLID);
    d->set_background(bg);
    d->clear_viewport();
    d->setfont(FONT_UI);
    int th = font_get(FONT_UI)->height;

    int cw = vp->width - 24, pad = 14, inner = cw - 2 * pad;
    char tl[2][96], dl[3][96];
    int nt = card_wrap(d, title, inner, tl, 2);
    int nd = detail && *detail ? card_wrap(d, detail, inner, dl, 3) : 0;
    int bh = th + 12, gap = 6;
    int after = 14;                  /* between the text and the buttons */
    if (n > 3)                       /* a longer list: tighter all round */
    {
        bh = th + 8;
        gap = 4;
        after = 8;
        pad = 10;
        inner = cw - 2 * pad;        /* the buttons stay centred */
        if (nd > 1) nd = 1;
    }
    int ch = pad + nt * th + (nd ? 4 + nd * th : 0) + after + n * bh + (n - 1) * gap + pad;
    while (ch > vp->height - 8 && bh > th + 2)
    {                                /* still too tall: slimmer buttons */
        bh--;
        ch -= n;
    }
    if (ch > vp->height - 8)
        ch = vp->height - 8;
    int cx = (vp->width - cw) / 2, cy = (vp->height - ch) / 2;

    d->set_foreground(mix(bg, fg, 22));
    rbox(d, cx - 1, cy - 1, cw + 2, ch + 2, 12);
    d->set_foreground(mix(bg, fg, 6));
    rbox(d, cx, cy, cw, ch, 11);

    int y = cy + pad;
    d->set_drawmode(DRMODE_FG);
    d->set_foreground(fg);
    for (int i = 0; i < nt; i++, y += th)
        d->putsxy(cx + pad, y, tl[i]);
    if (nd)
    {
        y += 4;
        d->set_foreground(mix(bg, fg, 62));
        for (int i = 0; i < nd; i++, y += th)
            d->putsxy(cx + pad, y, dl[i]);
    }
    y = cy + ch - pad - n * bh - (n - 1) * gap;
    for (int b = 0; b < n; b++, y += bh + gap)
    {
        bool on = b == sel, is_red = b == red_idx;
        unsigned tone = is_red ? red : acc;
        d->set_drawmode(DRMODE_SOLID);
        if (on)
        {
            d->set_foreground(tone);
            rbox(d, cx + pad, y, inner, bh, bh / 2);
        }
        else
        {
            d->set_foreground(mix(bg, fg, 30));
            rbox(d, cx + pad, y, inner, bh, bh / 2);
            d->set_foreground(mix(bg, fg, 6));
            rbox(d, cx + pad + 1, y + 1, inner - 2, bh - 2, bh / 2 - 1);
        }
        char text[64];
        if (countdown && on)
            snprintf(text, sizeof text, "%s  %s", labels[b], countdown);
        else
            strlcpy(text, labels[b], sizeof text);
        int tw;
        d->getstringsize(text, &tw, NULL);
        if (tw > inner - 24)
        {   /* too long for the button (a song title): end it with dots */
            int len = strlen(text);
            while (tw > inner - 24 && len > 1)
            {
                len--;
                while (len > 0 && (text[len] & 0xC0) == 0x80)
                    len--;                      /* not inside a UTF-8 character */
                strcpy(text + len, "...");
                d->getstringsize(text, &tw, NULL);
            }
        }
        d->set_drawmode(DRMODE_FG);
        /* text on the filled button: the background colour, or white on red */
        d->set_foreground(on ? (is_red ? LCD_RGBPACK(255, 255, 255) : bg) : (is_red ? red : fg));
        d->putsxy(cx + pad + (inner - tw) / 2, y + (bh - th) / 2, text);
        if (b == dot_idx)
        {   /* the current pick: a dot at the button's left end */
            int r = MAX(2, bh / 7), dx = cx + pad + bh / 2, dy = y + bh / 2;
            d->set_drawmode(DRMODE_SOLID);
            d->set_foreground(on ? bg : acc);
            for (int yy = -r; yy <= r; yy++)
            {
                int xo = 0;
                while ((xo + 1) * (xo + 1) + yy * yy <= r * r) xo++;
                d->hline(dx - xo, dx + xo, dy + yy);
            }
        }
    }
    d->set_drawmode(DRMODE_SOLID);
    d->update_viewport();
    d->set_viewport(old);
}

static void card_draw(struct viewport *vp, const char *title, const char *detail,
                      const char *labels[2], int sel, bool red_action, int action_idx,
                      const char *countdown)
{
    card_draw_n(vp, title, detail, labels, 2, sel, red_action ? action_idx : -1,
                countdown, -1);
}

/* a card with a list of buttons (a start card, a choice list with a dot on
 * the current pick, Resume / Quit). Returns the index picked, -1 when Menu
 * cancels, -2 after USB. */
int m1x_card_list(const char *title, const char *detail, const char * const *labels,
                   int count, int sel, int dot_idx)
{
    struct viewport vp = { 0 };
    FOR_NB_SCREENS(i)
        viewportmanager_theme_enable(i, true, i == SCREEN_MAIN ? &vp : NULL);
    if (sel < 0 || sel >= count)
        sel = 0;
    int result = -3;
    bool dirty = true;
    action_wait_for_release();
    while (result == -3)
    {
        if (dirty)
        {
            card_draw_n(&vp, title, detail, labels, count, sel, -1, NULL, dot_idx);
            dirty = false;
        }
        bool lit = is_backlight_on(false);
        int a = get_action(CONTEXT_STD, HZ / 4);
        switch (a)
        {
            case ACTION_STD_NEXT:
            case ACTION_STD_NEXTREPEAT:
                if (sel < count - 1) { sel++; dirty = true; }
                break;
            case ACTION_STD_PREV:
            case ACTION_STD_PREVREPEAT:
                if (sel > 0) { sel--; dirty = true; }
                break;
            case ACTION_STD_OK:
                if (lit)
                    result = sel;
                break;
            case ACTION_STD_CANCEL:
            case ACTION_STD_MENU:
                if (lit)
                    result = -1;
                break;
            case ACTION_NONE:
                break;
            case ACTION_REDRAW:
                dirty = true;
                break;
            default:
                if (default_event_handler(a) == SYS_USB_CONNECTED)
                    result = -2;
                else if (a == ACTION_UNKNOWN || IS_SYSEVENT(a))
                    dirty = true;
                break;
        }
    }
    FOR_NB_SCREENS(i)
        viewportmanager_theme_undo(i, false);
    return result;
}

int m1x_card(const char *title, const char *detail, const char *action,
              const char *cancel, bool destructive, bool action_first,
              int timeout, int tmo_result)
{
    struct viewport vp = { 0 };
    FOR_NB_SCREENS(i)
        viewportmanager_theme_enable(i, true, i == SCREEN_MAIN ? &vp : NULL);
    /* the buttons, top to bottom: the one picked first sits on top */
    const char *labels[2];
    int action_idx = action_first ? 0 : 1;
    labels[action_idx] = action;
    labels[1 - action_idx] = cancel;
    int sel = 0, result = -2;
    long end = timeout > 0 ? current_tick + timeout : 0;
    int last_left = -1;
    bool dirty = true;

    action_wait_for_release();
    while (result == -2)
    {
        char cd[16] = "";
        if (end)
        {
            int left = (end - current_tick + HZ - 1) / HZ;
            if (left < 0) left = 0;
            snprintf(cd, sizeof cd, "(%d)", left);
            if (left != last_left)
                dirty = true;
            last_left = left;
        }
        if (dirty)
        {
            card_draw(&vp, title, detail, labels, sel, destructive, action_idx, end ? cd : NULL);
            dirty = false;
        }
        bool lit = is_backlight_on(false);
        int a = get_action(CONTEXT_STD, HZ / 4);
        switch (a)
        {
            case ACTION_STD_NEXT:
            case ACTION_STD_NEXTREPEAT:
                if (sel != 1) { sel = 1; dirty = true; }
                break;
            case ACTION_STD_PREV:
            case ACTION_STD_PREVREPEAT:
                if (sel != 0) { sel = 0; dirty = true; }
                break;
            case ACTION_STD_OK:
                if (lit)
                    result = sel == action_idx ? 1 : 0;
                break;
            case ACTION_STD_CANCEL:
            case ACTION_STD_MENU:
                if (lit)
                    result = 0;
                break;
            case ACTION_NONE:
                if (end && TIME_AFTER(current_tick, end))
                    result = tmo_result;
                break;
            case ACTION_REDRAW:
                dirty = true;
                break;
            default:
                if (default_event_handler(a) == SYS_USB_CONNECTED)
                    result = -1;
                else if (a == ACTION_UNKNOWN || IS_SYSEVENT(a))
                    dirty = true;
                break;
        }
    }
    FOR_NB_SCREENS(i)
        viewportmanager_theme_undo(i, false);
    return result;
}

#else
void m1x_chirp(void) {}
void m1x_hold_check(void) {}
void m1x_goodbye(const char *text) { (void)text; }
void m1x_busy_hold(const char *a, const char *b) { (void)a; (void)b; }
void m1x_busy_release(void) {}
bool m1x_busy_recent(void) { return false; }
void m1x_busy_tick(void) {}
void m1x_busy(const char *a, const char *b, int c, int t) { (void)a; (void)b; (void)c; (void)t; }
void m1x_busy_now(const char *a, const char *b, int c, int t) { (void)a; (void)b; (void)c; (void)t; }
int m1x_card(const char *t, const char *d, const char *a, const char *c, bool x, bool f, int tm, int r)
{ (void)t; (void)d; (void)a; (void)c; (void)x; (void)f; (void)tm; return r; }
int m1x_card_list(const char *t, const char *d, const char * const *l, int n, int s, int o)
{ (void)t; (void)d; (void)l; (void)n; (void)o; return s; }
#endif
