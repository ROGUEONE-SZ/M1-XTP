/* M1-XTP cover wall: album covers cross-fading in a skin viewport (%rw).
 * See m1x_coverwall.h for the cover files M1-XTP Sync writes.
 *
 * Covers are held in a small ring in RAM (static, so loading a theme never
 * takes memory from the music buffer). On a hard disk (iPod Video) the ring
 * has 8 covers and a cover is only replaced while the disk is already
 * spinning for the music, so the wall never wakes the disk by itself; on
 * flash (Nano 3G) two covers are enough, the next one read just in time.
 *
 * Animation: each cover holds for CW_HOLD, then fades into the next over
 * CW_FADE. During a fade a kernel timeout asks the menus to redraw about 12
 * times a second; otherwise the wall draws only with the menus' own refresh.
 * Nothing runs while the menus are not drawing the wall (another screen, or
 * the backlight off: the menus skip their refresh then).
 */
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "lcd.h"
#include "screen_access.h"
#include "storage.h"
#include "button.h"
#include "gui/statusbar-skinned.h"
#include "m1x_coverwall.h"

#if defined(HAVE_LCD_COLOR) && LCD_DEPTH == 16

#define CW_W        152
#define CW_H        209
#define CW_PIX      (CW_W * CW_H)
#define CW_HOLD     (HZ * 5)
#define CW_FADE     (HZ * 6 / 5)
#define CW_STEP     (HZ / 12 > 0 ? HZ / 12 : 1)
#define CW_DIR      "/.m1xtp/covers"
#define CW_MAX      999

#if CONFIG_STORAGE_HAS(ATA)
#define CW_SLOTS    8
#else
#define CW_SLOTS    2
#endif

#if defined(SIMULATOR) || !CONFIG_STORAGE_HAS(ATA)
#define DISK_AWAKE() true
#else
#define DISK_AWAKE() storage_disk_is_active()
#endif

static fb_data slot_px[CW_SLOTS][CW_PIX];
static short slot_cover[CW_SLOTS];
static fb_data row[CW_W];

static int count = -1;                 /* covers on disk; -1 not looked yet */
static int cur, nxt;                   /* slots shown and fading in */
static bool fading;
static long phase_start;
static long last_draw;
static struct viewport *marked;
static struct timeout tmo;
static volatile bool tmo_armed;
static bool stale;          /* a cover file went missing: a sync changed them */

static unsigned long frames, us_max;

static unsigned long usec(void)
{
#ifdef USEC_TIMER
    return USEC_TIMER;
#else
    return current_tick * (1000000 / HZ);
#endif
}

static void cover_path(char *buf, size_t size, int i)
{
    snprintf(buf, size, CW_DIR "/c%03d.m1c", i);
}

static void count_covers(void)
{
    char path[48];
    count = 0;
    for (int i = 0; i < CW_MAX; i++)
    {
        cover_path(path, sizeof path, i);
        if (!file_exists(path))
            break;
        count++;
    }
    for (int s = 0; s < CW_SLOTS; s++)
        slot_cover[s] = -1;
}

static bool load(int s, int i)
{
    char path[48];
    unsigned char head[8];
    cover_path(path, sizeof path, i);
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    bool ok = read(fd, head, 8) == 8 && !memcmp(head, "M1CW", 4) &&
              (head[4] | head[5] << 8) == CW_W && (head[6] | head[7] << 8) == CW_H &&
              read(fd, slot_px[s], sizeof slot_px[s]) == (ssize_t)sizeof slot_px[s];
    close(fd);
#ifdef ROCKBOX_BIG_ENDIAN
    /* the files are little-endian */
    if (ok)
        for (int p = 0; p < CW_PIX; p++)
            slot_px[s][p] = swap16(slot_px[s][p]);
#endif
    slot_cover[s] = ok ? i : -1;
    if (!ok)
        stale = true;
    return ok;
}

static bool in_ring(int i)
{
    for (int s = 0; s < CW_SLOTS; s++)
        if (slot_cover[s] == i)
            return true;
    return false;
}

/* a cover not already in the ring (when there are enough of them) */
static int pick(void)
{
    int i = rand() % count;
    for (int tries = 0; tries < 16 && count > CW_SLOTS && in_ring(i); tries++)
        i = rand() % count;
    return i;
}

static int ring_size(void)
{
    return count < CW_SLOTS ? count : CW_SLOTS;
}

static void fill_ring(void)
{
    if (count <= CW_SLOTS)
    {
        for (int s = 0; s < count; s++)
            load(s, s);
        return;
    }
    for (int s = 0; s < CW_SLOTS; s++)
        load(s, pick());
}

bool m1x_coverwall_available(void)
{
    if (count < 0 || stale)
    {
        /* first use, or the files changed under us: count again, refill */
        stale = false;
        count_covers();
    }
    return count > 0;
}

void m1x_coverwall_mark(struct viewport *vp)
{
    marked = vp;
}

static int cw_tick(struct timeout *t)
{
    (void)t;
    /* stop when the menus no longer draw the wall */
    if (TIME_AFTER(current_tick, last_draw + HZ))
    {
        tmo_armed = false;
        return 0;
    }
    /* redraw often only while fading, or to start a fade that can start */
    if (fading || (TIME_AFTER(current_tick, phase_start + CW_HOLD) &&
                   slot_cover[nxt] >= 0))
    {
        sb_skin_force_next_update();
        button_queue_post(BUTTON_NONE, 0);
    }
    return CW_STEP;
}

/* blend two RGB565 pixels, a = 0..32 parts of q */
static inline fb_data blend(unsigned p, unsigned q, unsigned a)
{
    unsigned long x = (p | p << 16) & 0x07E0F81F;
    unsigned long y = (q | q << 16) & 0x07E0F81F;
    unsigned long r = ((x * (32 - a) + y * a) >> 5) & 0x07E0F81F;
    return (fb_data)(r | r >> 16);
}

void m1x_coverwall_draw(struct screen *display, struct viewport *vp)
{
    if (marked != vp || !vp)
        return;
    marked = NULL;
    if (!m1x_coverwall_available())
        return;
    unsigned long t0 = usec();

    if (slot_cover[cur] < 0)
    {
        fill_ring();
        cur = 0;
        nxt = ring_size() > 1 ? 1 : 0;
        fading = false;
        phase_start = current_tick;
    }

    long now = current_tick;
    int a = 0;
    if (!fading && ring_size() > 1 && slot_cover[nxt] >= 0 &&
        TIME_AFTER(now, phase_start + CW_HOLD))
    {
        fading = true;
        phase_start = now;
    }
    if (fading)
    {
        a = (now - phase_start) * 32 / CW_FADE;
        if (a >= 32)
        {
            /* the fade is done: show the next cover, get the one after */
            fading = false;
            phase_start = now;
            cur = nxt;
            nxt = (cur + 1) % ring_size();
            a = 0;
            if (count > CW_SLOTS && DISK_AWAKE())
                load(nxt, pick());
        }
    }

    /* the covers are made for the panel; a different viewport shows the middle */
    int w = MIN(vp->width, CW_W), h = MIN(vp->height, CW_H);
    int sx = (CW_W - w) / 2, sy = (CW_H - h) / 2;
    int dx = (vp->width - w) / 2, dy = (vp->height - h) / 2;
    display->set_viewport(vp);
    if (a == 0)
        display->bitmap_part(slot_px[cur], sx, sy, CW_W, dx, dy, w, h);
    else
    {
        const fb_data *p = slot_px[cur], *q = slot_px[nxt];
        for (int y = 0; y < h; y++)
        {
            int o = (sy + y) * CW_W + sx;
            for (int x = 0; x < w; x++)
                row[x] = blend(p[o + x], q[o + x], a);
            display->bitmap(row, dx, dy + y, w, 1);
        }
    }

    last_draw = current_tick;
    if (!tmo_armed && ring_size() > 1)
    {
        tmo_armed = true;
        timeout_register(&tmo, cw_tick, CW_STEP, 0);
    }
    unsigned long us = usec() - t0;
    frames++;
    if (us > us_max)
        us_max = us;
}

void m1x_coverwall_stats(int *covers, int *kb, unsigned long *f, unsigned long *um)
{
    *covers = count;
    *kb = (int)(sizeof slot_px / 1024);
    *f = frames;
    *um = us_max;
}

#else  /* no 16-bit colour screen: no wall */

bool m1x_coverwall_available(void) { return false; }
void m1x_coverwall_mark(struct viewport *vp) { (void)vp; }
void m1x_coverwall_draw(struct screen *display, struct viewport *vp)
{
    (void)display; (void)vp;
}
void m1x_coverwall_stats(int *covers, int *kb, unsigned long *f, unsigned long *um)
{
    *covers = 0; *kb = 0; *f = 0; *um = 0;
}

#endif
