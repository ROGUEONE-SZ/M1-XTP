/***************************************************************************
 * M1-XTP info card (see m1x_info.h)
 *
 * Drawn in the theme's list area under its status bar, in its colours. The
 * status bar repaints that area when it updates (clock, battery), so the card
 * draws itself again after every update, like the quick-scroll letter.
 * The cover is decoded into a short-lived buffer that is freed on exit.
 ****************************************************************************/
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "action.h"
#include "appevents.h"
#include "lcd.h"
#include "font.h"
#include "screens.h"
#include "screen_access.h"
#include "settings.h"
#include "misc.h"
#include "viewport.h"
#include "statusbar-skinned.h"
#include "string-extra.h"
#include "core_alloc.h"
#include "bmp.h"
#include "rbpaths.h"
#include "metadata.h"
#include "splash.h"
#ifdef HAVE_ALBUMART
#include "albumart.h"
#endif
#ifdef HAVE_JPEG
#include "jpeg_load.h"
#endif
#include "m1x_info.h"

#ifdef HAVE_LCD_COLOR

#define ART      56      /* cover / droid box */
#define PAD      12
#define RATE_W   33      /* dj_rate.bmp: two 33x18 frames, lit over dim */
#define RATE_H   18
#define BUF_SIZE (96 * 1024)

static struct m1x_info card;
static int sel = -1, top;   /* sel -1: nothing highlighted until the wheel turns */
static int buf_handle = -1;
static struct bitmap art_bm, rate_bm;
static bool have_art, have_rate;
static bool shown;

struct m1x_info *m1x_info_begin(const char *title)
{
    card.title = title;
    card.big[0] = card.sub[0] = '\0';
    card.art = NULL;
    card.n = 0;
    return &card;
}

void m1x_info_add(struct m1x_info *info, const char *label, const char *fmt, ...)
{
    if (info->n >= M1X_INFO_ROWS)
        return;
    struct m1x_info_row *r = &info->row[info->n];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(r->value, sizeof r->value, fmt, ap);
    va_end(ap);
    if (!r->value[0])
        return;                       /* empty values are left out */
    r->label = label;
    r->droids = -1;
    info->n++;
}

void m1x_info_add_droids(struct m1x_info *info, const char *label, int droids)
{
    if (info->n >= M1X_INFO_ROWS)
        return;
    struct m1x_info_row *r = &info->row[info->n++];
    r->label = label;
    r->droids = MAX(0, MIN(5, droids));
    snprintf(r->value, sizeof r->value, "%d of 5", r->droids);
}

/* ---- colours ---- */
static unsigned mix(unsigned a, unsigned b, int pct)   /* pct of b into a */
{
    int ra = RGB_UNPACK_RED(a), ga = RGB_UNPACK_GREEN(a), ba = RGB_UNPACK_BLUE(a);
    int rb = RGB_UNPACK_RED(b), gb = RGB_UNPACK_GREEN(b), bb = RGB_UNPACK_BLUE(b);
    return LCD_RGBPACK(ra + (rb - ra) * pct / 100, ga + (gb - ga) * pct / 100,
                       ba + (bb - ba) * pct / 100);
}

static void rbox(struct screen *d, int x, int y, int w, int h)
{
    d->fillrect(x + 3, y, w - 6, h);
    d->fillrect(x, y + 3, w, h - 6);
    d->fillrect(x + 1, y + 1, w - 2, h - 2);
}

/* ---- pictures ---- */
/* what the pictures were made from: the cover's folder (or "" for the
 * droid) and the theme. A refresh of the same card (About every few seconds,
 * the next song of the same album) keeps them instead of reading them again,
 * which would spin the disk up while music plays from the buffer. */
static char pictures_key[MAX_PATH + MAX_FILENAME];

static void pictures_key_now(char *key, size_t size)
{
    const char *path = card.art ? card.art->path : "";
    const char *slash = strrchr(path, '/');
    int dir_len = slash ? (int)(slash - path) : (int)strlen(path);
    snprintf(key, size, "%.*s|%s", dir_len, path, global_settings.sbs_file);
}

static void load_pictures(void)
{
    char key[sizeof pictures_key];
    pictures_key_now(key, sizeof key);
    if (buf_handle >= 0 && !strcmp(key, pictures_key))
        return;                         /* still the same pictures */
    strlcpy(pictures_key, key, sizeof pictures_key);
    have_art = have_rate = false;
    if (buf_handle >= 0)
        core_unpin(buf_handle);         /* pinned again below */
    if (buf_handle < 0)
    {
        m1x_reserve_lend();   /* the pictures go there, not into the music buffer */
        buf_handle = core_alloc(BUF_SIZE);
    }
    if (buf_handle < 0)
        return;
    core_pin(buf_handle);
    char *buf = core_get_data(buf_handle);
    size_t rate_sz = RATE_W * RATE_H * 2 * sizeof(fb_data) + 64;
    char path[MAX_PATH];
    int fmt = FORMAT_NATIVE | FORMAT_RESIZE | FORMAT_KEEP_ASPECT;

    /* the rating droids, from the theme */
    rate_bm.data = (unsigned char *)buf;
    rate_bm.width = rate_bm.height = 0;
    snprintf(path, sizeof path, WPS_DIR "/%s/dj_rate.bmp", global_settings.sbs_file);
    have_rate = read_bmp_file(path, &rate_bm, rate_sz, FORMAT_NATIVE, NULL) > 0
                && rate_bm.width == RATE_W && rate_bm.height == 2 * RATE_H;

    char *abuf = buf + ALIGN_UP(rate_sz, 4);
    int asz = BUF_SIZE - ALIGN_UP(rate_sz, 4);
    art_bm.data = (unsigned char *)abuf;
    art_bm.width = art_bm.height = ART;
    int ret = -1;
    if (card.art)
    {
#ifdef HAVE_ALBUMART
        /* the small cover M1-XTP Sync writes, else any cover in the folder */
        static const char *const sizes[] = { ".106x106", ".128x128", ".136x136", "" };
        for (unsigned i = 0; i < ARRAYLEN(sizes) && ret <= 0; i++)
        {
            if (!search_albumart_files(card.art, sizes[i], path, sizeof path))
                continue;
            art_bm.width = art_bm.height = ART;
            const char *ext = strrchr(path, '.');
#ifdef HAVE_JPEG
            if (ext && (!strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg")))
                ret = read_jpeg_file(path, &art_bm, asz, fmt, NULL);
            else
#endif
                ret = read_bmp_file(path, &art_bm, asz, fmt, NULL);
        }
#endif
        if (ret <= 0)
        {   /* the theme's "no cover" picture */
            snprintf(path, sizeof path, WPS_DIR "/%s/noart.bmp", global_settings.sbs_file);
            art_bm.width = art_bm.height = ART;
            ret = read_bmp_file(path, &art_bm, asz, fmt, NULL);
        }
    }
    else
    {   /* About: the droid, the last frame of the start-up animation */
        snprintf(path, sizeof path, WPS_DIR "/%s/boot/12.bmp", global_settings.sbs_file);
        art_bm.width = art_bm.height = ART;
        ret = read_bmp_file(path, &art_bm, asz, fmt, NULL);
    }
    have_art = ret > 0;
}

static void free_pictures(void)
{
    if (buf_handle >= 0)
    {
        core_unpin(buf_handle);
        buf_handle = core_free(buf_handle);
        buf_handle = -1;
        m1x_reserve_take_back();
    }
    have_art = have_rate = false;
    pictures_key[0] = '\0';
}

/* ---- text ---- */
/* draws s word-wrapped in w, at most max_lines lines (the last one cut with
 * "..."); returns the lines used */
static int wrap(struct screen *d, int x, int y, int w, int lh, const char *s, int max_lines)
{
    int lines = 0;
    char line[M1X_INFO_VALUE + 4];
    while (*s && lines < max_lines)
    {
        int len = strlen(s), fit = 0, brk = 0, tw;
        for (int i = 1; i <= len; i++)
        {
            memcpy(line, s, i);
            line[i] = '\0';
            d->getstringsize(line, &tw, NULL);
            if (tw > w)
                break;
            fit = i;
            if (s[i] == ' ' || s[i] == '\0')
                brk = i;
        }
        int n = (fit == len) ? len : (brk > 0 ? brk : fit);
        if (n <= 0)
            n = 1;
        memcpy(line, s, n);
        line[n] = '\0';
        if (lines == max_lines - 1 && n < len)
        {   /* last line and more to come: end with "..." */
            int m = n;
            do {
                strcpy(line + m, "...");
                d->getstringsize(line, &tw, NULL);
            } while (tw > w && --m > 0);
        }
        d->putsxy(x, y + lines * lh, line);
        lines++;
        s += n;
        while (*s == ' ')
            s++;
    }
    return lines;
}

/* s cut to fit w, with "..." */
static bool fit(struct screen *d, char *out, size_t outsz, const char *s, int w)
{
    int tw;
    strmemccpy(out, s, outsz);
    d->getstringsize(out, &tw, NULL);
    if (tw <= w)
        return false;
    int m = strlen(out);
    while (m > 0)
    {
        strcpy(out + --m, "...");
        d->getstringsize(out, &tw, NULL);
        if (tw <= w)
            break;
    }
    return true;
}

/* ---- the card ---- */
static struct viewport vp;
static int row_h, head_h, rows_vis;

static void layout(void)
{
    viewport_set_defaults(&vp, SCREEN_MAIN);
    int fh = font_get(vp.font)->height;
    row_h = MAX(fh + 8, RATE_H + 6);
    head_h = ART + 14;
    rows_vis = MAX(1, (vp.height - head_h - 4) / row_h);
}

static void draw(void)
{
    struct screen *d = &screens[SCREEN_MAIN];
    struct viewport *old = d->set_viewport(&vp);
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned acc = global_settings.lss_color, acc_text = global_settings.lst_color;
    unsigned muted = mix(fg, bg, 45), rule = mix(bg, fg, 18);
    int w = vp.width;
    int fh = font_get(vp.font)->height;

    d->set_drawmode(DRMODE_SOLID);
    d->set_background(bg);
    d->clear_viewport();

    /* header: picture, big line, muted line */
    int tx = PAD;
    if (have_art)
    {
        int ax = PAD + (ART - art_bm.width) / 2, ay = 4 + (ART - art_bm.height) / 2;
        d->bitmap((fb_data *)art_bm.data, ax, ay, art_bm.width, art_bm.height);
        tx = PAD + ART + 12;
    }
    int tw = w - tx - PAD;
    d->set_drawmode(DRMODE_FG);
    d->set_foreground(fg);
    /* three lines beside the picture: title up to two, the rest for the artist */
    int lh = fh + 1;
    int lines = wrap(d, tx, 4, tw, lh, card.big, card.sub[0] ? 2 : 3);
    d->set_foreground(muted);
    if (card.sub[0])
        wrap(d, tx, 4 + lines * lh + 1, tw, lh, card.sub, 3 - lines);
    d->set_drawmode(DRMODE_SOLID);
    d->set_foreground(rule);
    d->hline(PAD, w - PAD, head_h - 4);

    /* the table */
    if (sel >= 0 && sel < top)
        top = sel;
    if (sel >= top + rows_vis)
        top = sel - rows_vis + 1;
    for (int i = top; i < card.n && i < top + rows_vis; i++)
    {
        struct m1x_info_row *r = &card.row[i];
        int y = head_h + (i - top) * row_h;
        bool on = (i == sel);
        if (on)
        {
            d->set_foreground(acc);
            rbox(d, PAD / 2, y, w - PAD, row_h - 2);
        }
        int ty = y + (row_h - 2 - fh) / 2;
        int lw;
        d->getstringsize(r->label, &lw, NULL);
        d->set_drawmode(DRMODE_FG);
        d->set_foreground(on ? acc_text : muted);
        d->putsxy(PAD, ty, r->label);
        if (r->droids >= 0 && have_rate)
        {   /* five droids, the lit ones first */
            int gap = 4, x = w - PAD - (5 * RATE_W + 4 * gap);
            int ry = y + (row_h - 2 - RATE_H) / 2;
            /* the picture's background is the theme's: leave those pixels
               out so the droids sit on the highlight too */
            const fb_data *px = (const fb_data *)rate_bm.data;
            fb_data key = px[0];
            d->set_drawmode(DRMODE_SOLID);
            for (int k = 0; k < 5; k++)
            {
                const fb_data *f = px + (k < r->droids ? 0 : RATE_H * RATE_W);
                for (int yy = 0; yy < RATE_H; yy++)
                    for (int xx = 0; xx < RATE_W; xx++)
                    {
                        fb_data c = f[yy * RATE_W + xx];
                        if (c == key)
                            continue;
                        d->set_foreground(FB_UNPACK_SCALAR_LCD(c));
                        d->drawpixel(x + k * (RATE_W + gap) + xx, ry + yy);
                    }
            }
        }
        else
        {
            char v[M1X_INFO_VALUE + 4];
            fit(d, v, sizeof v, r->value, w - 2 * PAD - lw - 16);
            int vw;
            d->getstringsize(v, &vw, NULL);
            d->set_foreground(on ? acc_text : fg);
            d->putsxy(w - PAD - vw, ty, v);
        }
        d->set_drawmode(DRMODE_SOLID);
    }
    if (card.n > rows_vis)
    {   /* where in the table: a thin bar on the right */
        int th = rows_vis * row_h, bh = MAX(8, th * rows_vis / card.n);
        int by = head_h + (th - bh) * top / MAX(1, card.n - rows_vis);
        d->set_foreground(muted);
        d->fillrect(w - 3, by, 2, bh);
    }
    d->update_viewport();
    d->set_viewport(old);
}

/* the status bar repainted the whole screen (a full refresh: a new title,
 * a theme, the backlight coming back): the card draws itself again. Ordinary
 * status bar ticks (clock, battery) leave the card alone, so nothing is
 * redrawn while nothing changes. */
static void after_update(unsigned short id, void *data, void *user)
{
    (void)id; (void)data; (void)user;
    if (shown)
        draw();
}

/* centre: a row's whole value, wrapped, until a button */
static bool show_full(struct m1x_info_row *r)
{
    struct screen *d = &screens[SCREEN_MAIN];
    struct viewport *old = d->set_viewport(&vp);
    int fh = font_get(vp.font)->height;
    d->set_drawmode(DRMODE_SOLID);
    d->set_background(global_settings.bg_color);
    d->clear_viewport();
    d->set_drawmode(DRMODE_FG);
    d->set_foreground(mix(global_settings.fg_color, global_settings.bg_color, 45));
    d->putsxy(PAD, 8, r->label);
    d->set_foreground(global_settings.fg_color);
    wrap(d, PAD, 8 + fh + 8, vp.width - 2 * PAD, fh + 3, r->value, 8);
    d->set_drawmode(DRMODE_SOLID);
    d->update_viewport();
    d->set_viewport(old);
    shown = false;
    int a;
    do
        a = get_action(CONTEXT_LIST, HZ);
    while (a == ACTION_NONE || a == ACTION_UNKNOWN);
    shown = true;
    return default_event_handler(a) == SYS_USB_CONNECTED;
}

int m1x_info_show(struct m1x_info *info, bool (*changed)(void))
{
    (void)info;                     /* always the shared card */
    int result = M1X_INFO_DONE;
    if (sel >= card.n)
        sel = MAX(0, card.n - 1);
    FOR_NB_SCREENS(i)
        sb_set_title_text(card.title, Icon_NOICON, i);
    send_event(GUI_EVENT_ACTIONUPDATE, (void *)1);   /* the title in the status bar */
    layout();
    load_pictures();
    shown = true;
    add_event_ex(GUI_EVENT_NEED_UI_UPDATE, false, after_update, NULL);
    draw();
    long last_check = current_tick;
    while (1)
    {
        int a = get_action(CONTEXT_LIST, changed ? HZ / 2 : TIMEOUT_BLOCK);
        if (a == ACTION_STD_NEXT || a == ACTION_STD_NEXTREPEAT)
        {
            if (card.n)
                sel = (sel + 1) % card.n;          /* from none: the first row */
            draw();
        }
        else if (a == ACTION_STD_PREV || a == ACTION_STD_PREVREPEAT)
        {
            if (card.n)
                sel = sel < 0 ? card.n - 1 : (sel + card.n - 1) % card.n;
            draw();
        }
        else if (a == ACTION_STD_OK && card.n && sel >= 0)
        {
            if (show_full(&card.row[sel]))
            {
                result = M1X_INFO_USB;
                break;
            }
            draw();
        }
        else if (a == ACTION_STD_CANCEL || a == ACTION_STD_MENU)
            break;
        else if (a == ACTION_REDRAW)
            draw();
        else if (a != ACTION_NONE && default_event_handler(a) == SYS_USB_CONNECTED)
        {
            result = M1X_INFO_USB;
            break;
        }
        if (changed && TIME_AFTER(current_tick, last_check + HZ / 2))
        {
            last_check = current_tick;
            if (changed())
            {
                result = M1X_INFO_CHANGED;
                break;
            }
        }
    }
    shown = false;
    remove_event_ex(GUI_EVENT_NEED_UI_UPDATE, after_update, NULL);
    if (result != M1X_INFO_CHANGED)
    {
        free_pictures();       /* kept while the same card is refreshed */
        sel = -1;
        top = 0;
    }
    return result;
}

#else  /* no colour screen: nothing (the stock screens are used) */
struct m1x_info *m1x_info_begin(const char *title) { (void)title; return NULL; }
void m1x_info_add(struct m1x_info *i, const char *l, const char *f, ...) { (void)i; (void)l; (void)f; }
void m1x_info_add_droids(struct m1x_info *i, const char *l, int d) { (void)i; (void)l; (void)d; }
int m1x_info_show(struct m1x_info *i, bool (*c)(void)) { (void)i; (void)c; return 0; }
#endif
