/***************************************************************************
 * M1-XTP startup animation
 *
 * Stock Rockbox shows a still logo built into the firmware, before the disk
 * is mounted. M1-XTP instead shows the droid in the colours of the active
 * theme once the disk and settings are ready: eyes shut, the antenna tip
 * blinks, the cobalt stripe on its label fills with real start-up progress,
 * then the eyes open and the "M1-XTP" wordmark rises in (frames.raw v2).
 *
 * Frames: /.rockbox/wps/<theme sbs name>/boot/01.bmp .. 12.bmp (written by
 * the theme tools, tools/mkboot.py). They play in a small thread while the
 * rest of start-up continues; the main menu waits for the last frame.
 * No frames (any other theme): nothing is shown and nothing waits.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "thread.h"
#include "lcd.h"
#include "bmp.h"
#include "file.h"
#include "settings.h"
#include "rbpaths.h"
#include "string-extra.h"
#include <stdio.h>
#include "m1x_bootanim.h"
#include "m1x_m1.h"
#include "font.h"
#include "core_alloc.h"
#include <string.h>
#ifdef SIMULATOR
#include <stdlib.h>
#include "screendump.h"
#endif

#define BOOTANIM_FRAMES   12   /* the stills (fallback) */
#define BOOTANIM_MAX_FRAMES 48 /* frames.raw */
#define BOOTANIM_MAX_W    160
#define BOOTANIM_MAX_H    176
#define BOOTANIM_HOLD     (HZ/2)                     /* last frame stays */

static fb_data frame_buf[BOOTANIM_MAX_W * BOOTANIM_MAX_H];
static long bootanim_stack[0x1000 / sizeof(long)];
static char theme_name[MAX_FILENAME + 1];
static unsigned int bootanim_thread_id;
static volatile bool bootanim_running = false;
/* the last frame stays in frame_buf: the USB screen shows it as the logo */
static int logo_w, logo_h;

#define FRAME_PIX (BOOTANIM_MAX_W * BOOTANIM_MAX_H)

/* M1-XTP: all frames are read into RAM before the animation starts (about
 * 0.7 MB, given back as soon as it ends). Read one by one while the skins
 * loaded from the same disk, a frame could take over a second and the
 * animation stalled. */
static void draw_frame(int n, const fb_data *src);
static int frames_handle;
static fb_data *frames;            /* BOOTANIM_FRAMES * FRAME_PIX, or NULL */
static short frame_w[BOOTANIM_MAX_FRAMES], frame_h[BOOTANIM_MAX_FRAMES];
static int frames_loaded;
static int frame_stride;           /* pixels from one frame to the next */

/* frames.raw v2 ("M1XTANI2", the M1-XTP start-up): the label stripe is a real
 * progress bar. Frame 1 has it empty and the eyes closed, frame 2 is the same
 * with the antenna tip off (it blinks twice while filling); the firmware fills
 * the stripe as start-up gets on (m1x_bootanim_progress), then plays the
 * remaining frames, each for its own time: the eyes open, a blink, the
 * wordmark rises in. */
static bool anim_v2;
static short stripe_x, stripe_y, stripe_w, stripe_h, blink_frames;
static fb_data stripe_col;
static unsigned short frame_ms[BOOTANIM_MAX_FRAMES];
static volatile int boot_target;   /* start-up progress, 0..100 */

void m1x_bootanim_progress(int pct)
{
    if (pct > boot_target)
        boot_target = MIN(pct, 100);
}

static bool load_frame(int n, fb_data *dst)
{
    char path[MAX_PATH];
    struct bitmap bm;
    snprintf(path, sizeof(path), WPS_DIR "/%s/boot/%02d.bmp", theme_name, n);
    bm.data = (unsigned char *)dst;
    bm.width = 0;
    bm.height = 0;
    if (read_bmp_file(path, &bm, FRAME_PIX * sizeof(fb_data), FORMAT_NATIVE, NULL) <= 0
        || bm.width <= 0 || bm.height <= 0)
        return false;
    frame_w[n - 1] = bm.width;
    frame_h[n - 1] = bm.height;
    return true;
}

/* frames.raw (tools/mkboot.py): "M1XTANI1", count, width, height (uint16 LE),
 * then the frames as native RGB565 pixels. One open and one read, no decoding.
 * Returns the number of frames, 0 if there is no usable file. */
static int load_raw(void)
{
    char path[MAX_PATH];
    snprintf(path, sizeof(path), WPS_DIR "/%s/boot/frames.raw", theme_name);
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    unsigned char hd[14];
    int count = 0, w = 0, h = 0;
    anim_v2 = false;
    if (read(fd, hd, sizeof(hd)) == sizeof(hd)
        && (!memcmp(hd, "M1XTANI1", 8) || !memcmp(hd, "M1XTANI2", 8)))
    {
        count = hd[8] | hd[9] << 8;
        w = hd[10] | hd[11] << 8;
        h = hd[12] | hd[13] << 8;
        anim_v2 = hd[7] == '2';
    }
    if (count < 2 || count > BOOTANIM_MAX_FRAMES || w <= 0 || h <= 0
        || w > LCD_WIDTH || h > LCD_HEIGHT || w * h > FRAME_PIX)
    {
        close(fd);
        return 0;
    }
    if (anim_v2)
    {   /* stripe x, y, w, h, colour, blink frames; then one time per frame (ms) */
        unsigned char ex[12], ms[BOOTANIM_MAX_FRAMES * 2];
        if (read(fd, ex, sizeof ex) != sizeof ex
            || read(fd, ms, count * 2) != count * 2)
        {
            close(fd);
            return 0;
        }
        stripe_x = ex[0] | ex[1] << 8;
        stripe_y = ex[2] | ex[3] << 8;
        stripe_w = ex[4] | ex[5] << 8;
        stripe_h = ex[6] | ex[7] << 8;
        stripe_col = (fb_data)(ex[8] | ex[9] << 8);
        blink_frames = ex[10] | ex[11] << 8;
        for (int i = 0; i < count; i++)
            frame_ms[i] = ms[2 * i] | ms[2 * i + 1] << 8;
        if (blink_frames < 1 || blink_frames >= count
            || stripe_x + stripe_w > w || stripe_y + stripe_h > h)
        {
            close(fd);
            anim_v2 = false;
            return 0;
        }
    }
    size_t bytes = (size_t)count * w * h * sizeof(fb_data);
    frames_handle = core_alloc(bytes);
    if (frames_handle <= 0)
    {
        frames_handle = 0;
        close(fd);
        return 0;
    }
    core_pin(frames_handle);
    frames = core_get_data_pinned(frames_handle);
    /* the first frame alone, so it is up at once; then the rest in one read */
    size_t one = (size_t)w * h * sizeof(fb_data);
    bool ok = read(fd, frames, one) == (ssize_t)one;
    if (ok)
    {
        for (int i = 0; i < count; i++) { frame_w[i] = w; frame_h[i] = h; }
        frame_stride = w * h;
        draw_frame(1, frames);
        ok = read(fd, (char *)frames + one, bytes - one) == (ssize_t)(bytes - one);
    }
    close(fd);
    if (!ok)
    {
        core_free(frames_handle);
        frames_handle = 0;
        frames = NULL;
        return 0;
    }
    return count;
}

/* timing for the boot log: how long the animation played, the frame loads
 * (before it starts) and how late frames went up */
long m1x_anim_ms[5];   /* total, load_max, load_sum, late_max, late_frames */

static void draw_frame(int n, const fb_data *src)
{
    int w = frame_w[n - 1], h = frame_h[n - 1];
    /* the skins load in the main thread meanwhile (main.c): draw on the
     * whole screen and put back whatever viewport it had set */
    struct viewport *old_vp = lcd_set_viewport(NULL);
    lcd_set_drawmode(DRMODE_SOLID);
    int fx = (LCD_WIDTH - w) / 2, fy = (LCD_HEIGHT - h) / 2;
    if (n == 1)
    {
        /* the frame's corner pixel is the theme background */
        lcd_set_background(FB_UNPACK_SCALAR_LCD(src[0]));
        lcd_clear_display();
    }
    lcd_bitmap(src, fx, fy, w, h);
    if (n == 1)
        lcd_update();
    else
        lcd_update_rect(fx, fy, w, h);
    lcd_set_viewport(old_vp);
}

/* the label stripe filled to pct, over the frame on screen */
static void draw_stripe(int pct)
{
    int w = frame_w[0], h = frame_h[0];
    int fx = (LCD_WIDTH - w) / 2 + stripe_x, fy = (LCD_HEIGHT - h) / 2 + stripe_y;
    int fw = stripe_w * pct / 100;
    if (fw <= 0)
        return;
    struct viewport *old_vp = lcd_set_viewport(NULL);
    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_foreground(FB_UNPACK_SCALAR_LCD(stripe_col));
    lcd_fillrect(fx + 1, fy, MAX(fw - 2, 1), stripe_h);          /* rounded ends: */
    lcd_fillrect(fx, fy + 1, fw, MAX(stripe_h - 2, 1));          /* corners left out */
    lcd_update_rect(fx, fy, stripe_w, stripe_h);
    lcd_set_viewport(old_vp);
}

#ifdef SIMULATOR
static bool dumping;
static void dump_now(void)
{
    if (dumping)
    {
        screen_dump();
        sleep(2*HZ);   /* dump names carry the time */
    }
}
#else
#define dump_now() do { } while (0)
#endif

/* v2: the stripe follows start-up, then the wake-up frames */
static void play_v2(long t0)
{
    bool still = m1x_reduce_motion();
    long blink_end = still ? 0 : HZ * 480 / 1000;   /* the tip blinks twice */
    int shown = 0, dumped = -1;
    for (;;)
    {
        long t = current_tick - t0;
        int target = boot_target;
        if (shown < target)    /* catch up smoothly, never faster than ~0.5 s for all of it */
            shown += MIN(6, MAX(1, (target - shown) / 4));
        int f = (t < blink_end) ? (int)((t * 1000 / HZ) / 120) % 2 : 0;
        draw_frame(2, frames + f * frame_stride);
        draw_stripe(shown);
        int mark = shown >= 100 ? 2 : shown >= 50 ? 1 : 0;   /* screenshots at 0, 50, 100 % */
        if (mark > dumped)
        {
            dumped = mark;
            dump_now();
        }
        if (shown >= 100 && TIME_AFTER(current_tick, t0 + blink_end))
            break;
        sleep(MAX(1, HZ * 30 / 1000));
    }
    if (still)
    {   /* stills: straight to the last frame */
        draw_frame(2, frames + (frames_loaded - 1) * frame_stride);
        dump_now();
        sleep(MAX(1, frame_ms[frames_loaded - 1] * HZ / 1000));
        return;
    }
    for (int n = blink_frames; n < frames_loaded; n++)
    {
        long due = current_tick + MAX(1, frame_ms[n] * HZ / 1000);
        draw_frame(2, frames + n * frame_stride);
        dump_now();
        if (TIME_BEFORE(current_tick, due))
            sleep(due - current_tick);
    }
}

static void bootanim_thread(void)
{
    long t0 = current_tick;
#ifdef SIMULATOR
    dumping = getenv("M1X_BOOTDUMP") != NULL;
#endif
    if (anim_v2)
    {
        play_v2(t0);
        goto done;
    }
#ifdef SIMULATOR
    /* M1X_BOOTDUMP=1: save each frame as a screen dump (one per second,
     * since dump names carry the time), to check the animation on a Mac */
    bool dump = getenv("M1X_BOOTDUMP") != NULL;
#endif
    long next = current_tick;
    for (int n = 1; n <= frames_loaded; n++)
    {
        next = t0 + (long)(n - 1) * 3 * HZ / (frames_loaded - 1 > 0 ? frames_loaded - 1 : 1);
        if (n > 1 && TIME_AFTER(current_tick, next + 1))
        {
            long late = current_tick - next;
            m1x_anim_ms[4]++;
            if (late > m1x_anim_ms[3]) m1x_anim_ms[3] = late;
        }
        if (n > 1)   /* frame 1 is already up (m1x_bootanim_start) */
            draw_frame(n, frames + (n - 1) * frame_stride);
#ifdef SIMULATOR
        if (dump)
        {
            screen_dump();
            sleep(2*HZ);
            continue;
        }
#endif
        long due = t0 + (long)n * 3 * HZ / (frames_loaded - 1 > 0 ? frames_loaded - 1 : 1);
        if (n < frames_loaded && TIME_BEFORE(current_tick, due))
            sleep(due - current_tick);
    }
done:;
    /* the last frame stays in frame_buf: the USB screen shows it as the logo */
    int last = frames_loaded;
    memcpy(frame_buf, frames + (last - 1) * frame_stride,
           (size_t)frame_w[last - 1] * frame_h[last - 1] * sizeof(fb_data));
    logo_w = frame_w[last - 1];
    logo_h = frame_h[last - 1];
    m1x_anim_ms[0] = current_tick - t0;
    for (int k = 0; k < 4; k++)   /* ticks to ms (the count stays a count) */
        m1x_anim_ms[k] *= 1000 / HZ;
    if (!anim_v2)                 /* v2 holds its last frame for its own time */
        sleep(BOOTANIM_HOLD);
    bootanim_running = false;
    thread_exit();
}

void m1x_bootanim_start(void)
{
    if (!global_settings.sbs_file[0] || bootanim_running)
        return;
    strmemccpy(theme_name, global_settings.sbs_file, sizeof(theme_name));
    /* a Split theme starts with its Classic twin's frames (same colours; the
     * themes don't carry a second copy, about 2.4 MB each) */
    if (!strncmp(theme_name, "m1x-split-", 11) || !strncmp(theme_name, "m1xtp-split-", 12))
    {
        char twin[MAX_FILENAME + 16];
        bool m1 = theme_name[0] == 'm';
        snprintf(twin, sizeof(twin), "%s-classic-%s", m1 ? "m1xtp" : "m1x",
                 theme_name + (m1 ? 12 : 11));
        strmemccpy(theme_name, twin, sizeof(theme_name));
    }
    long tl = current_tick;
    frames_loaded = load_raw();
    if (frames_loaded > 0)
    {
        m1x_anim_ms[1] = m1x_anim_ms[2] = current_tick - tl;
        goto play;
    }
    frame_stride = FRAME_PIX;
    frames_handle = core_alloc(BOOTANIM_FRAMES * FRAME_PIX * sizeof(fb_data));
    if (frames_handle <= 0)
    {
        frames_handle = 0;
        return;   /* no room: no animation (start-up goes on as usual) */
    }
    core_pin(frames_handle);
    frames = core_get_data_pinned(frames_handle);
    frames_loaded = 0;
    for (int n = 1; n <= BOOTANIM_FRAMES; n++)
    {
        long tf = current_tick;
        if (!load_frame(n, frames + (n - 1) * FRAME_PIX))
            break;
        tf = current_tick - tf;
        m1x_anim_ms[2] += tf;
        if (tf > m1x_anim_ms[1]) m1x_anim_ms[1] = tf;
        frames_loaded = n;
        if (n == 1)
            draw_frame(1, frames);   /* up at once, while the rest load */
    }
    if (frames_loaded == 0)
    {
        core_free(frames_handle);
        frames_handle = 0;
        frames = NULL;
        return;
    }
play:
    bootanim_running = true;
    bootanim_thread_id = create_thread(bootanim_thread, bootanim_stack,
                                       sizeof(bootanim_stack), 0, "m1x boot"
                                       IF_PRIO(, PRIORITY_USER_INTERFACE)
                                       IF_COP(, CPU));
    if (bootanim_thread_id == 0)
    {
        bootanim_running = false;
        core_free(frames_handle);
        frames_handle = 0;
        frames = NULL;
    }
}

bool m1x_bootanim_has_logo(void)
{
    return logo_w > 0 && !bootanim_running;
}

/* droid + "M1-XTP" raised a little, a clear gap, then a small status line */
bool m1x_bootanim_draw_logo_status(const char *status)
{
    if (logo_w <= 0 || bootanim_running)
        return false;
    fb_data bg = frame_buf[0];
    unsigned bgv = FB_UNPACK_SCALAR_LCD(bg);
    int r = RGB_UNPACK_RED(bgv), g = RGB_UNPACK_GREEN(bgv), b = RGB_UNPACK_BLUE(bgv);
    bool dark_bg = (r * 299 + g * 587 + b * 114) / 1000 < 128;

    lcd_set_viewport(NULL);
    lcd_setfont(FONT_UI);
    int tw = 0, th = 0;
    lcd_getstringsize(status, &tw, &th);
    int gap = th;                                   /* clear space of one line */
    int block = logo_h + gap + th;
    int top = (LCD_HEIGHT - block) / 2;
    if (top < 0)
        top = 0;

    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_background(bgv);
    lcd_clear_display();
    lcd_bitmap(frame_buf, (LCD_WIDTH - logo_w) / 2, top, logo_w, logo_h);

    int ty = top + logo_h + gap;
    if (ty + th > LCD_HEIGHT)
        ty = LCD_HEIGHT - th;
    lcd_set_foreground(dark_bg ? LCD_RGBPACK(190, 190, 190) : LCD_RGBPACK(110, 110, 110));
    lcd_set_drawmode(DRMODE_FG);
    lcd_putsxy((LCD_WIDTH - tw) / 2, ty, status);
    lcd_set_drawmode(DRMODE_SOLID);
    return true;
}

/* distance test: is (fx, fy) within w of the segment (x0,y0)-(x1,y1)? (units: 1/100 r) */
static bool near_segment(long fx, long fy, long x0, long y0, long x1, long y1, long w)
{
    long dx = x1 - x0, dy = y1 - y0, L2 = dx * dx + dy * dy;
    long t = ((fx - x0) * dx + (fy - y0) * dy) * 1000 / L2;
    if (t < 0) t = 0;
    if (t > 1000) t = 1000;
    long ex = fx - (x0 + dx * t / 1000), ey = fy - (y0 + dy * t / 1000);
    return ex * ex + ey * ey <= w * w;
}

/* a filled circle with a white check mark, radius r px, centred at (cx, cy);
 * 4x4 samples a pixel so the edges are smooth */
static void draw_check_badge(int cx, int cy, int r, unsigned fill, unsigned bg)
{
    for (int y = -r; y < r; y++)
        for (int x = -r; x < r; x++)
        {
            int disc = 0, mark = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++)
                {
                    /* sample position in 1/100 of r, centre at 0 */
                    long fx = ((x * 4 + sx) * 2 + 1) * 100L / (8 * r);
                    long fy = ((y * 4 + sy) * 2 + 1) * 100L / (8 * r);
                    if (fx * fx + fy * fy > 100 * 100)
                        continue;
                    disc++;
                    if (near_segment(fx, fy, -45, 2, -12, 34, 12) ||
                        near_segment(fx, fy, -12, 34, 46, -30, 12))
                        mark++;
                }
            if (!disc)
                continue;
            int a = disc * 16, m = mark * 256 / disc;   /* /256 */
            int rr = (RGB_UNPACK_RED(fill) * a + RGB_UNPACK_RED(bg) * (256 - a)) >> 8;
            int gg = (RGB_UNPACK_GREEN(fill) * a + RGB_UNPACK_GREEN(bg) * (256 - a)) >> 8;
            int bb = (RGB_UNPACK_BLUE(fill) * a + RGB_UNPACK_BLUE(bg) * (256 - a)) >> 8;
            rr = (255 * m + rr * (256 - m)) >> 8;
            gg = (255 * m + gg * (256 - m)) >> 8;
            bb = (255 * m + bb * (256 - m)) >> 8;
            lcd_set_foreground(LCD_RGBPACK(rr, gg, bb));
            lcd_drawpixel(cx + x, cy + y);
        }
}

/* The USB screen: the droid and "M1-XTP", then what's happening (state 0:
 * waiting for the computer, 1: connected, 2: ejected, OK to disconnect, with
 * a green check, 3: waiting for the database to finish), then the battery
 * line. */
bool m1x_bootanim_draw_usb(int state, const char *battery)
{
    if (logo_w <= 0 || bootanim_running)
        return false;
    static const char *const titles[4] = { "Connecting to Mac...", "Connected to Mac",
                                           "OK to disconnect", "Finishing library..." };
    static const char *const notes[4] = { "", "Eject on the Mac before unplugging", "",
                                          "Then the Mac gets it" };
    if (state < 0 || state > 3)
        state = 0;
    const char *title = titles[state];
    const char *note = notes[state];
    fb_data bg = frame_buf[0];
    unsigned bgv = FB_UNPACK_SCALAR_LCD(bg);
    int r = RGB_UNPACK_RED(bgv), g = RGB_UNPACK_GREEN(bgv), b = RGB_UNPACK_BLUE(bgv);
    bool dark_bg = (r * 299 + g * 587 + b * 114) / 1000 < 128;
    unsigned ink = dark_bg ? LCD_RGBPACK(235, 235, 235) : LCD_RGBPACK(40, 40, 40);
    unsigned grey = dark_bg ? LCD_RGBPACK(170, 170, 170) : LCD_RGBPACK(115, 115, 115);
    unsigned green = dark_bg ? LCD_RGBPACK(0x34, 0xC7, 0x59) : LCD_RGBPACK(0x1E, 0x9E, 0x4A);

    lcd_set_viewport(NULL);
    lcd_setfont(FONT_UI);
    int tw, th, nw = 0, bw = 0;
    lcd_getstringsize(title, &tw, &th);
    if (*note) lcd_getstringsize(note, &nw, NULL);
    if (battery && *battery) lcd_getstringsize(battery, &bw, NULL);
    int badge = state == 2 ? th : 0;               /* the check is one line tall */
    int lines = 3;                     /* always room for three: the droid never jumps */
    int gap = th * 3 / 4;
    int block = logo_h + gap + lines * th + (lines - 1) * (th / 4);
    int top = (LCD_HEIGHT - block) / 2;
    if (top < 0)
        top = 0;

    lcd_set_drawmode(DRMODE_SOLID);
    lcd_set_background(bgv);
    lcd_clear_display();
    lcd_bitmap(frame_buf, (LCD_WIDTH - logo_w) / 2, top, logo_w, logo_h);

    int y = top + logo_h + gap;
    int x = (LCD_WIDTH - tw - (badge ? badge + th / 3 : 0)) / 2;
    if (badge)
    {
        draw_check_badge(x + badge / 2, y + th / 2, badge / 2, green, bgv);
        x += badge + th / 3;
    }
    lcd_set_drawmode(DRMODE_FG);
    lcd_set_foreground(state == 2 ? green : ink);
    lcd_putsxy(x, y, title);
    y += th + th / 4;
    lcd_set_foreground(grey);
    if (*note)
    {
        lcd_putsxy((LCD_WIDTH - nw) / 2, y, note);
        y += th + th / 4;
    }
    if (battery && *battery)
        lcd_putsxy((LCD_WIDTH - bw) / 2, y, battery);
    lcd_set_drawmode(DRMODE_SOLID);
    return true;
}

void m1x_bootanim_wait(void)
{
    m1x_bootanim_progress(100);   /* start-up is done: the stripe fills */
    if (!bootanim_thread_id)
        return;
    thread_wait(bootanim_thread_id);
    bootanim_thread_id = 0;
    bootanim_running = false;
    if (frames_handle > 0)
    {
        core_free(frames_handle);
        frames_handle = 0;
        frames = NULL;
    }
}
