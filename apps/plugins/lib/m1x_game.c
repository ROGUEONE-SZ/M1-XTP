/***************************************************************************
 * M1-XTP games: the shared look and the shared cards (see m1x_game.h)
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "plugin.h"
#include "m1x_game.h"

struct rg_theme rg;

#define RG_FILE "/.m1xtp/games.txt"
#define RG_MAX 96
static struct { char key[40]; int value; } store[RG_MAX];
static int nstore;
static bool store_dirty;

unsigned rg_mix(unsigned a, unsigned b, int pct)
{
    int ra = RGB_UNPACK_RED(a), ga = RGB_UNPACK_GREEN(a), ba = RGB_UNPACK_BLUE(a);
    int rb2 = RGB_UNPACK_RED(b), gb = RGB_UNPACK_GREEN(b), bb = RGB_UNPACK_BLUE(b);
    return LCD_RGBPACK(ra + (rb2 - ra) * pct / 100, ga + (gb - ga) * pct / 100,
                       ba + (bb - ba) * pct / 100);
}

int rg_isqrt(int n)
{
    if (n <= 0)
        return 0;
    int r = 0;
    while ((r + 1) * (r + 1) <= n)
        r++;
    return r;
}

void rg_disc(int cx, int cy, int r)
{
    for (int dy = -r; dy <= r; dy++)
    {
        int xo = rg_isqrt(r * r - dy * dy);
        rb->lcd_hline(cx - xo, cx + xo, cy + dy);
    }
}

void rg_ring(int cx, int cy, int r_in, int r_out)
{
    for (int dy = -r_out; dy <= r_out; dy++)
    {
        int xo = rg_isqrt(r_out * r_out - dy * dy);
        if (dy * dy >= r_in * r_in)
            rb->lcd_hline(cx - xo, cx + xo, cy + dy);
        else
        {
            int xi = rg_isqrt(r_in * r_in - dy * dy);
            if (xo > xi)
            {
                rb->lcd_hline(cx - xo, cx - xi - 1, cy + dy);
                rb->lcd_hline(cx + xi + 1, cx + xo, cy + dy);
            }
        }
    }
}

void rg_rbox(int x, int y, int w, int h, int r)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    if (r < 0) r = 0;
    rb->lcd_fillrect(x, y + r, w, h - 2 * r);
    for (int i = 0; i < r; i++)
    {
        int dy = r - i;
        int inset = r - rg_isqrt(r * r - dy * dy);
        rb->lcd_hline(x + inset, x + w - 1 - inset, y + i);
        rb->lcd_hline(x + inset, x + w - 1 - inset, y + h - 1 - i);
    }
}

void rg_text_centre(int cx, int y, const char *text)
{
    int w;
    rb->lcd_setfont(FONT_UI);
    rb->lcd_getstringsize(text, &w, NULL);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_putsxy(cx - w / 2, y, text);
    rb->lcd_set_drawmode(DRMODE_SOLID);
}

void rg_droid_head(int cx, int y, int w, int mood, int look)
{
    /* happy when it wins, sad when it loses, eyes open for a tie */
    static const int pose[] = { 0 /* open */, 4 /* happy */, 5 /* sad */, 0 };
    int m = mood >= 0 && mood <= RG_MOOD_FLAT ? mood : RG_MOOD_NORMAL;
    rb->m1x_m1_draw_simple(cx, y - w * 27 / 100, w, pose[m],
                            look < 0 ? -1 : look > 0 ? 1 : 0);
}

void rg_screen_begin(void)
{
    FOR_NB_SCREENS(i)
        rb->viewportmanager_theme_enable(i, false, NULL);
    rb->lcd_set_viewport(NULL);
    rb->lcd_set_backdrop(NULL);
    rb->lcd_setfont(FONT_UI);
}

void rg_screen_end(void)
{
    FOR_NB_SCREENS(i)
        rb->viewportmanager_theme_undo(i, false);
}

/* ---- settings and scores ---- */

static void store_load(void)
{
    nstore = 0;
    int fd = rb->open(RG_FILE, O_RDONLY);
    if (fd < 0)
        return;
    char line[64];
    while (nstore < RG_MAX && rb->read_line(fd, line, sizeof line) > 0)
    {
        char *eq = rb->strchr(line, '=');
        if (!eq)
            continue;
        *eq = 0;
        rb->strlcpy(store[nstore].key, line, sizeof store[nstore].key);
        store[nstore].value = rb->atoi(eq + 1);
        nstore++;
    }
    rb->close(fd);
}

void rg_save(void)
{
    if (!store_dirty)
        return;
    rb->mkdir("/.m1xtp");
    int fd = rb->open(RG_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    for (int i = 0; i < nstore; i++)
        rb->fdprintf(fd, "%s=%d\n", store[i].key, store[i].value);
    rb->close(fd);
    store_dirty = false;
}

static int store_find(const char *game, const char *key, bool add)
{
    char full[40];
    rb->snprintf(full, sizeof full, "%s.%s", game, key);
    for (int i = 0; i < nstore; i++)
        if (!rb->strcmp(store[i].key, full))
            return i;
    if (!add || nstore >= RG_MAX)
        return -1;
    rb->strlcpy(store[nstore].key, full, sizeof store[nstore].key);
    store[nstore].value = 0;
    store_dirty = true;
    return nstore++;
}

int rg_get(const char *game, const char *key, int def)
{
    int i = store_find(game, key, false);
    return i < 0 ? def : store[i].value;
}

void rg_set(const char *game, const char *key, int value)
{
    int i = store_find(game, key, true);
    if (i >= 0 && store[i].value != value)
    {
        store[i].value = value;
        store_dirty = true;
    }
}

int rg_best(const char *game, const char *slot)
{
    char k[32];
    rb->snprintf(k, sizeof k, "best.%s", slot);
    return rg_get(game, k, 0);
}

bool rg_submit(const char *game, const char *slot, int score)
{
    if (score <= rg_best(game, slot))
        return false;
    char k[32];
    rb->snprintf(k, sizeof k, "best.%s", slot);
    rg_set(game, k, score);
    rg_save();
    return true;
}

void rg_init(void)
{
    struct user_settings *s = rb->global_settings;
    rg.fg = s->fg_color;
    rg.bg = s->bg_color;
    rg.acc = s->lss_color;
    rg.on_acc = s->lst_color;
    rg.dark = RGB_UNPACK_RED(rg.bg) + RGB_UNPACK_GREEN(rg.bg) + RGB_UNPACK_BLUE(rg.bg) < 384;
    rg.dim = rg_mix(rg.bg, rg.fg, 55);
    rg.line = rg_mix(rg.bg, rg.fg, 18);
    rg.panel = rg_mix(rg.bg, rg.fg, 6);
    store_load();
    rb->srand(*rb->current_tick);
}

/* ---- the cards ---- */

bool rg_start_card(const char *title, const char *game, struct rg_option *opts,
                   int nopts, void (*detail_fn)(char *buf, int n), bool *usb)
{
    static char rows[6][48];
    const char *labels[6];
    int sel = 0;
    *usb = false;
    for (int i = 0; i < nopts; i++)
        opts[i].value = rg_get(game, opts[i].key, opts[i].value);
    while (true)
    {
        labels[0] = "Play";
        for (int i = 0; i < nopts && i < 5; i++)
        {
            rb->snprintf(rows[i + 1], sizeof rows[0], "%s: %s", opts[i].name,
                         opts[i].labels[opts[i].value]);
            labels[i + 1] = rows[i + 1];
        }
        char detail[64];
        detail_fn(detail, sizeof detail);
        int pick = rb->m1x_card_list(title, detail, labels, nopts + 1, sel, -1);
        if (pick == -2)
        {
            *usb = true;
            return false;
        }
        if (pick < 0)
            return false;
        if (pick == 0)
            return true;
        sel = pick;
        struct rg_option *o = &opts[pick - 1];
        int v = rb->m1x_card_list(o->name, NULL, o->labels, o->count, o->value, o->value);
        if (v == -2)
        {
            *usb = true;
            return false;
        }
        if (v >= 0 && v != o->value)
        {
            o->value = v;
            rg_set(game, o->key, v);
            rg_save();
        }
    }
}

bool rg_pause(bool *usb)
{
    static const char * const l[] = { "Resume", "Quit" };
    int pick = rb->m1x_card_list("Paused", NULL, l, 2, 0, -1);
    *usb = pick == -2;
    return pick == 0 || pick == -1;       /* Menu again resumes */
}

bool rg_play_again(const char *detail, bool *usb)
{
    int r = rb->m1x_card("Play again?", detail, "Play again", "Done", false, true, 0, 0);
    *usb = r == -1;
    return r == 1;
}

/* ---- the wheel ---- */

static int ev_units;              /* from scroll events (no wheel position) */
#ifdef HAVE_WHEEL_POSITION
static int last_pos = -1;
#endif

void rg_feed(long b)
{
    long k = b & ~BUTTON_REPEAT;
    if (k == BUTTON_SCROLL_FWD)
        ev_units += 4;            /* one event is about 4 positions */
    else if (k == BUTTON_SCROLL_BACK)
        ev_units -= 4;
}

/* The wheel moves things by its scroll events (one per few positions, as
 * the menus use them): that path works on the iPod. The finger position
 * (wheel_status) is only watched for the log: on the iPod it gave readings
 * but the paddles didn't move (5cde6f8), so we learn what it does first. */
static unsigned long n_ev, n_reads, n_moves, pos_fwd, pos_back;
#ifdef HAVE_WHEEL_POSITION
static long last_seen;
#endif

static void watch_position(void)
{
#if defined(HAVE_WHEEL_POSITION) && !defined(SIMULATOR)
    long now = *rb->current_tick;
    int w = rb->wheel_status();
    if (w < 0)
        return;
    n_reads++;
    if (last_pos >= 0 && TIME_BEFORE(now, last_seen + HZ / 4) && w != last_pos)
    {
        int d = w - last_pos;
        if (d > 48) d -= 96;
        if (d < -48) d += 96;
        n_moves++;
        if (d > 0) pos_fwd += d; else pos_back -= d;
    }
    last_pos = w;
    last_seen = now;
#endif
}

int rg_wheel(void)
{
    watch_position();
    int ev = ev_units;
    ev_units = 0;
    if (ev)
        n_ev++;
    return ev;
}

int rg_wheel_steps(int *acc, int per)
{
    *acc += rg_wheel();
    int steps = *acc / per;
    *acc -= steps * per;
    return steps;
}

/* ---- the frame rate log ---- */

#define PERF_BUCKET (HZ * 10)
#define PERF_MAX 90               /* 15 minutes of 10 s buckets */
static struct {
    const char *game;
    int diff, n;
    long start;
    unsigned short frames[PERF_MAX];
} perf;

void rg_perf_begin(const char *game, int difficulty)
{
    rb->memset(&perf, 0, sizeof perf);
    n_ev = n_reads = n_moves = pos_fwd = pos_back = 0;
    perf.game = game;
    perf.diff = difficulty;
    perf.start = *rb->current_tick;
}

void rg_perf_frame(void)
{
    int b = (*rb->current_tick - perf.start) / PERF_BUCKET;
    if (b >= 0 && b < PERF_MAX)
    {
        perf.frames[b]++;
        if (b + 1 > perf.n)
            perf.n = b + 1;
    }
}

void rg_perf_end(void)
{
    long secs = (*rb->current_tick - perf.start) / HZ;
    if (!perf.game || secs < 5)
        return;
    int full = MIN(perf.n, (int)(secs / 10));    /* buckets that ran their whole 10 s */
    int first = full > 0 ? perf.frames[0] / 10 : 0;
    int last = full > 0 ? perf.frames[full - 1] / 10 : 0;
    int lo = 9999;
    for (int i = 0; i < full; i++)
        lo = MIN(lo, perf.frames[i] / 10);
    long total = 0;
    for (int i = 0; i < perf.n; i++)
        total += perf.frames[i];
    rb->mkdir("/.m1xtp");
    int fd = rb->open("/.m1xtp/games-log.txt", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        return;
    rb->fdprintf(fd, "%s d%d secs=%ld fps=%ld first10s=%d last10s=%d lowest10s=%d wheel_ev=%lu pos_reads=%lu pos_moves=%lu pos_fwd=%lu pos_back=%lu\n",
                 perf.game, perf.diff, secs, total / MAX(secs, 1), first, last,
                 lo == 9999 ? 0 : lo, n_ev, n_reads, n_moves, pos_fwd, pos_back);
    rb->close(fd);
    perf.game = NULL;
}

void rg_boost(bool on)
{
#ifdef HAVE_ADJUSTABLE_CPU_FREQ
    static bool boosted;
    if (on != boosted)
        rb->cpu_boost(on);
    boosted = on;
#else
    (void)on;
#endif
}
