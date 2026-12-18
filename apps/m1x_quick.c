/***************************************************************************
 * M1-XTP quick settings (Phase 1): Crossfade (Off / Short / Long), the Sleep
 * Timer in Extras (15 / 30 / 60 minutes, end of album) and the play-time
 * counters shown in About.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include <stdio.h>
#include <string.h>
#include "string-extra.h"
#include "config.h"
#include "kernel.h"
#include "action.h"
#include "list.h"
#include "splash.h"
#include "settings.h"
#include "audio.h"
#include "playback.h"
#include "appevents.h"
#include "powermgmt.h"
#include "metadata.h"
#include "misc.h"
#include "m1x_quick.h"
#include "m1x_bootlog.h"
#include "file.h"
#include "dir.h"
#include "version.h"

/* ------------------------------------------------------------ play time */
/* Seconds of music actually playing (not paused), counted once a second
 * from the tick: since the last charge, and in total. Saved with the resume
 * point (system status), so they survive restarts. */
static void m1x_play_tick(void)
{
    static int ticks;
    if (++ticks < HZ)
        return;
    ticks = 0;
    int st = audio_status();
    if ((st & AUDIO_STATUS_PLAY) && !(st & AUDIO_STATUS_PAUSE))
    {
        global_status.m1x_played_charge++;
        global_status.m1x_played_total++;
    }
}

void m1x_quick_init(void)
{
    tick_add_task(m1x_play_tick);
}

void m1x_charge_ended(void)
{
    global_status.m1x_played_charge = 0;
}

/* "3 h 12 min", "12 min" */
char *m1x_hours(char *buf, size_t len, long secs)
{
    long mins = secs / 60;
    if (mins >= 60)
        snprintf(buf, len, "%ld h %02ld min", mins / 60, mins % 60);
    else
        snprintf(buf, len, "%ld min", mins);
    return buf;
}

/* ------------------------------------------------------------ Crossfade */
#ifdef HAVE_CROSSFADE
/* Short and Long fade songs that end on their own into the next one; a skip
 * cuts straight to the new song. Off is gapless. */
static const char * const m1x_xf_names[] = { "Off", "Short", "Long" };
static const int m1x_xf_secs[] = { 0, 2, 6 };

static int m1x_xf_current(void)
{
    if (!global_settings.crossfade)
        return 0;
    return global_settings.crossfade_fade_out_duration <= 3 ? 1 : 2;
}

static const char *m1x_xf_name(int i, void *data, char *buf, size_t len)
{
    (void)data; (void)buf; (void)len;
    return (char *)m1x_xf_names[i];
}

static bool m1x_xf_ticked(int i, void *data)
{
    (void)data;
    return i == m1x_xf_current();
}

static void m1x_xf_choose(int i)
{
    if (i == m1x_xf_current())
        return;
    if (i == 0)
        global_settings.crossfade = 0;
    else
    {
        global_settings.crossfade = 1;                   /* auto track change */
        global_settings.crossfade_fade_in_delay = 0;
        global_settings.crossfade_fade_out_delay = 0;
        global_settings.crossfade_fade_in_duration = m1x_xf_secs[i];
        global_settings.crossfade_fade_out_duration = m1x_xf_secs[i];
        global_settings.crossfade_fade_out_mixmode = 0;  /* crossfade, not mix */
    }
    audio_set_crossfade(global_settings.crossfade);
    settings_save();
}

static int m1x_xf_action(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        m1x_xf_choose(gui_synclist_get_sel_pos(lists));
        return ACTION_STD_CANCEL;      /* back to Settings, like the iPod */
    }
    return action;
}

int m1x_crossfade_screen(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "Crossfade", ARRAYLEN(m1x_xf_names), NULL);
    info.get_name = m1x_xf_name;
    info.get_ticked = m1x_xf_ticked;
    info.action_callback = m1x_xf_action;
    info.selection = m1x_xf_current();
    info.timeout = TIMEOUT_BLOCK;
    simplelist_show_list(&info);
    return 0;
}
#endif /* HAVE_CROSSFADE */

/* ------------------------------------------------------------ Sleep Timer */
enum { SLEEP_OFF, SLEEP_15, SLEEP_30, SLEEP_60, SLEEP_ALBUM, SLEEP_COUNT };
static const char * const m1x_sleep_names[] = {
    "Off", "15 minutes", "30 minutes", "60 minutes", "End of album" };
static const int m1x_sleep_mins[] = { 0, 15, 30, 60, 0 };
static int m1x_sleep_choice;                 /* what was picked */
static char m1x_sleep_album[64];             /* the album playing when picked */
static bool m1x_sleep_album_armed;
static bool m1x_sleep_registered;          /* the track-change handler */

static void m1x_sleep_album_event(unsigned short id, void *data)
{
    (void)id;
    struct track_event *te = data;
    if (!m1x_sleep_album_armed || !te || !te->id3)
        return;
    const char *album = te->id3->album ? te->id3->album : "";
    if (!strcmp(album, m1x_sleep_album))
        return;
    /* the next album has begun: pause it (queued: this runs in the playback
     * thread, which audio_pause() would wait on), then the sleep timer powers off */
    m1x_sleep_album_armed = false;
    m1x_audio_pause_async();
    m1x_sleep_now();
}

static void m1x_sleep_disarm_album(void)
{
    m1x_sleep_album_armed = false;
    if (m1x_sleep_registered)
        remove_event(PLAYBACK_EVENT_TRACK_CHANGE, m1x_sleep_album_event);
    m1x_sleep_registered = false;
}

static int m1x_sleep_current(void)
{
    if (m1x_sleep_choice == SLEEP_ALBUM)
        return m1x_sleep_album_armed ? SLEEP_ALBUM : SLEEP_OFF;
    return get_sleep_timer_active() ? m1x_sleep_choice : SLEEP_OFF;
}

static const char *m1x_sleep_name(int i, void *data, char *buf, size_t len)
{
    (void)data;
    if (i == m1x_sleep_current() && i >= SLEEP_15 && i <= SLEEP_60)
    {
        int left = (get_sleep_timer() + 59) / 60;
        snprintf(buf, len, "%s (%d left)", m1x_sleep_names[i], left);
        return buf;
    }
    return (char *)m1x_sleep_names[i];
}

static bool m1x_sleep_ticked(int i, void *data)
{
    (void)data;
    return i == m1x_sleep_current();
}

static void m1x_sleep_choose(int i)
{
    m1x_sleep_disarm_album();
    set_sleeptimer_duration(0);
    m1x_sleep_choice = i;
    if (i == SLEEP_OFF)
    {
        splash(HZ, "Sleep Timer off");
        return;
    }
    if (i == SLEEP_ALBUM)
    {
        struct mp3entry *id3 = audio_current_track();
        if (!(audio_status() & AUDIO_STATUS_PLAY) || !id3)
        {
            m1x_sleep_choice = SLEEP_OFF;
            splash(HZ*2, "Nothing is playing");
            return;
        }
        strlcpy(m1x_sleep_album, id3->album ? id3->album : "", sizeof m1x_sleep_album);
        add_event(PLAYBACK_EVENT_TRACK_CHANGE, m1x_sleep_album_event);
        m1x_sleep_registered = true;
        m1x_sleep_album_armed = true;
        splash(HZ*2, "M1-XTP sleeps when this album ends");
        return;
    }
    set_sleeptimer_duration(m1x_sleep_mins[i]);
    splashf(HZ*2, "M1-XTP sleeps in %d minutes", m1x_sleep_mins[i]);
}

static int m1x_sleep_action(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        m1x_sleep_choose(gui_synclist_get_sel_pos(lists));
        return ACTION_STD_CANCEL;
    }
    if (action == ACTION_NONE)
    {   /* the minutes left: redrawn when the shown minute changes, and only
         * while a timer runs */
        static int last_min = -1;
        int min = get_sleep_timer_active() ? (get_sleep_timer() + 59) / 60 : -1;
        if (min != last_min)
        {
            last_min = min;
            return ACTION_REDRAW;
        }
    }
    return action;
}

int m1x_sleep_screen(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "Sleep Timer", SLEEP_COUNT, NULL);
    info.get_name = m1x_sleep_name;
    info.get_ticked = m1x_sleep_ticked;
    info.action_callback = m1x_sleep_action;
    info.selection = m1x_sleep_current();
    info.timeout = HZ;                 /* the minutes left count down */
    simplelist_show_list(&info);
    return 0;
}

/* ------------------------------------------------------------ DJ Droid log */
/* One line per run that showed the droid while playing, written at a clean
 * shutdown (the disk is spinning then anyway): how often it was redrawn, what
 * that cost, and whether the audio ran dry (a skip) while it moved. */
void m1x_droid_log(void)
{
    /* One copy, taken first: every division below uses the same numbers.
     * (It used to read the live ones again after spinning the disk up for the
     * file, and once found frames at 0 by then: "Divide by zero", 16b9fbc.) */
    struct m1x_droid_stats snap = m1x_droid;
    struct m1x_droid_stats *d = &snap;
    if (!d->frames)
        return;
    if (!dir_exists("/.m1xtp"))
        mkdir("/.m1xtp");
    m1x_log_rotate("/.m1xtp/droid.txt", "/.m1xtp/droid.old.txt");
    int fd = open("/.m1xtp/droid.txt", O_WRONLY|O_CREAT|O_APPEND, 0666);
    if (fd < 0)
        return;
    unsigned long secs = d->ticks / HZ;
    /* share of the CPU the droid's redraws took while it moved, in tenths of % */
    unsigned long permille = d->ticks ? d->us / (d->ticks * (1000000 / HZ / 1000)) : 0;
    fdprintf(fd, "droid build=%s@%s moving_s=%lu frames=%lu fps=%lu.%lu avg_us=%lu max_us=%lu "
                 "cpu=%lu.%lu%% skips_droid=%lu skips_all=%lu same=%lu levels=%lu/%lu/%lu/%lu/%lu%%\n",
             rbversion, __TIME__, secs, d->frames,
             d->ticks ? d->frames * HZ / d->ticks : 0,
             d->ticks ? (d->frames * HZ * 10 / d->ticks) % 10 : 0,
             d->us / d->frames, d->us_max, permille / 10, permille % 10,
             d->underruns, m1x_pcm_underruns, d->same,
             d->levels[0] * 100 / d->frames, d->levels[1] * 100 / d->frames,
             d->levels[2] * 100 / d->frames, d->levels[3] * 100 / d->frames,
             d->levels[4] * 100 / d->frames);
    close(fd);
}

/* ------------------------------------------------------------ DJ Droid level */
/* The head's frame (0 .. n-1) from the music level, measured against the song's
 * own recent level (a running average over about a second), so a loud master
 * and a quiet one both nod: below its usual level the head rests, on a peak it
 * bobs. Real silence (under about -40 dB) is always the resting frame.
 * (The first build used Rockbox's fixed dB scale: real music sat on one frame
 * 98% of the time.) */
int m1x_droid_level(int raw, int n)
{
    static long avg;          /* level x 16, smoothed */
    static long last_tick = -1;
    static const int edge[4] = { 75, 92, 105, 120 };   /* % of the usual level */
    if (current_tick != last_tick)
    {
        avg += (raw * 16L - avg) / 8;
        last_tick = current_tick;
    }
    if (raw < 330 || avg < 16)
        return 0;
    long pct = raw * 16L * 100 / avg;
    int band = 0;
    while (band < 4 && pct >= edge[band])
        band++;
    return n > 1 ? band * (n - 1) / 4 : 0;
}

/* ------------------------------------------------ Settings groups (install H)
 * Settings > Playback / Sound / Display / Power & Controls. Each item has a
 * few plain choices that map onto Rockbox's own settings; picking one applies
 * it at once and saves. */
#include "sound.h"
#include "dsp_proc_settings.h"
#include "scroll_engine.h"
#include "screens.h"
#include "timefuncs.h"

struct m1x_opt {
    const char *name;
    const char * const *labels;   /* NULL: an action (run when picked) */
    int count;
    int  (*get)(void);
    void (*set)(int);
};

static const char * const onoff[] = { "On", "Off" };
static const char * const speed3[] = { "Slow", "Normal", "Fast" };

#define BOOLOPT(fn, field) \
    static int fn##_get(void) { return global_settings.field ? 0 : 1; } \
    static void fn##_set(int i) { global_settings.field = (i == 0); }

/* Playback */
static const char * const unplug_l[] = { "Pause", "Pause, Resume When Back", "Keep Playing" };
static int unplug_get(void) { int m = global_settings.unplug_mode; return m == 0 ? 2 : m - 1; }
static void unplug_set(int i) { global_settings.unplug_mode = i == 2 ? 0 : i + 1; }
static int startres_get(void) { return global_settings.start_in_screen == 4 ? 0 : 1; }
static void startres_set(int i) { global_settings.start_in_screen = i == 0 ? 4 : 1; }
BOOLOPT(needphones, unplug_autoresume)
BOOLOPT(chirp, m1x_chirp)
BOOLOPT(npresume, m1x_np_on_resume)
static const char * const rg_l[] = { "Off", "By Song", "By Album" };
static int rg_get(void) { int t = global_settings.replaygain_settings.type;
                          return t == REPLAYGAIN_TRACK ? 1 : t == REPLAYGAIN_ALBUM ? 2 : 0; }
static void rg_set(int i) { global_settings.replaygain_settings.type =
                            i == 1 ? REPLAYGAIN_TRACK : i == 2 ? REPLAYGAIN_ALBUM : REPLAYGAIN_OFF;
                            replaygain_update(); }
BOOLOPT(fade, fade_on_stop)
static int scrub_get(void) { int a = global_settings.ff_rewind_accel;   /* 0 very fast .. 4 very slow */
                             return a >= 3 ? 0 : a == 2 ? 1 : 2; }
static void scrub_set(int i) { global_settings.ff_rewind_accel = 3 - i; }
BOOLOPT(runtime, runtimedb)

/* Sound */
static const char * const cf_l[] = { "Off", "On" };
static int cf_get(void) { return global_settings.crossfeed ? 1 : 0; }
static void cf_set(int i) { global_settings.crossfeed = i; dsp_set_crossfeed_type(i); }
static const char * const ch_l[] = { "Stereo", "Mono", "Swap Left & Right" };
static int ch_get(void) { int c = global_settings.channel_config;
                          return c == SOUND_CHAN_MONO ? 1 : c == SOUND_CHAN_SWAP ? 2 : 0; }   /* custom/karaoke show as Stereo */
static void ch_set(int i) { global_settings.channel_config =
                            i == 1 ? SOUND_CHAN_MONO : i == 2 ? SOUND_CHAN_SWAP : SOUND_CHAN_STEREO;
                            sound_set_channels(global_settings.channel_config); }

/* Display */
static const char * const clock_l[] = { "12-Hour", "24-Hour" };
static int clock_get(void) { return global_settings.timeformat ? 0 : 1; }
static void clock_set(int i) { global_settings.timeformat = (i == 0); }
static void settime_run(int i)
{
    (void)i;
#if CONFIG_RTC
    struct tm tm = *get_time();
    set_time_screen("Set Time & Date", &tm, true);
    if (tm.tm_year != -1)
        set_time(&tm);
#endif
}
BOOLOPT(npclock, m1x_np_clock)
static const char * const clockscr_l[] = { "Off", "On the Charger", "When Idle" };
static int clockscr_get(void) { return global_settings.m1x_clock_screen; }
static void clockscr_set(int i) { global_settings.m1x_clock_screen = i; }
static const char * const clockstyle_l[] = { "Analog", "Digital" };   /* m1x_clock.c order */
static int clockstyle_get(void) { return global_settings.m1x_clock_style; }
static void clockstyle_set(int i) { global_settings.m1x_clock_style = i; }
BOOLOPT(battpct, m1x_batt_pct)
/* the droid drawn in code (busy screens, clock, games, shutdown); the M1-XTP
 * themes switch it on with their own pictures */

static const char * const offon[] = { "Off", "On" };
static int motion_get(void) { return global_settings.m1x_reduce_motion ? 1 : 0; }
static void motion_set(int i) { global_settings.m1x_reduce_motion = (i == 1); }
static const char * const npopen_l[] = { "Last View Used", "Album Art", "DJ Droid" };
static int npopen_get(void) { return global_settings.m1x_np_open; }
static void npopen_set(int i) { global_settings.m1x_np_open = i; }
static const int scroll_v[] = { 4, 9, 14 };
static int scroll_get(void) { int s = global_settings.scroll_speed; return s < 7 ? 0 : s < 12 ? 1 : 2; }
static void scroll_set(int i) { global_settings.scroll_speed = scroll_v[i]; lcd_scroll_speed(scroll_v[i]); }

/* Power & Controls */
static const char * const off_l[] = { "5 Minutes", "10 Minutes", "15 Minutes", "30 Minutes", "Never" };
static const int off_v[] = { 5, 10, 15, 30, 0 };
static int off_get(void) { for (int i = 0; i < 5; i++) if (global_settings.poweroff == off_v[i]) return i; return 1; }
static void off_set(int i) { global_settings.poweroff = off_v[i]; set_poweroff_timeout(off_v[i]); }
BOOLOPT(menuhold, m1x_menu_hold_np)
static int wheel_get(void) { return global_settings.m1x_wheel; }
static void wheel_set(int i) { global_settings.m1x_wheel = i; m1x_wheel_apply(i); }

#if (CONFIG_PLATFORM & PLATFORM_NATIVE) && CONFIG_KEYPAD == IPOD_4G_PAD \
    && !defined(IPOD_NANO) && !defined(IPOD_NANO2G)
extern int m1x_wheel_sensitivity;    /* button-clickwheel.c */
#endif
void m1x_wheel_apply(int speed)
{
#if (CONFIG_PLATFORM & PLATFORM_NATIVE) && CONFIG_KEYPAD == IPOD_4G_PAD \
    && !defined(IPOD_NANO) && !defined(IPOD_NANO2G)
#ifdef IPOD_NANO3G
    /* a smaller wheel: the same finger movement turns it further, so each
     * step needs more of it (stock Rockbox uses 6 on the small Nanos) */
    static const int clicks[] = { 9, 6, 4 };
#else
    static const int clicks[] = { 6, 4, 3 };
#endif
    m1x_wheel_sensitivity = clicks[speed < 0 || speed > 2 ? 1 : speed];
#else
    (void)speed;
#endif
}

#include "m1x_daynight.h"
static void nighttheme_run(int i) { (void)i; m1x_night_theme_menu(); }
#define OPT(n, l, f) { n, l, ARRAYLEN(l), f##_get, f##_set }
static const struct m1x_opt opt_playback[] = {
    OPT("Headphones Unplugged", unplug_l, unplug),
    OPT("Resume at Power-On", onoff, startres),
    OPT("Resume Only With Headphones", onoff, needphones),
    OPT("Play Opens Now Playing", onoff, npresume),
    OPT("Volume Levelling", rg_l, rg),
    OPT("Fade on Pause", onoff, fade),
    OPT("Scrub Speed", speed3, scrub),
    OPT("Count Plays & Ratings", onoff, runtime),
};
static const struct m1x_opt opt_sound[] = {
    OPT("Crossfeed", cf_l, cf),
    OPT("Channels", ch_l, ch),
    OPT("Droid Chirp", onoff, chirp),
};
static const struct m1x_opt opt_display[] = {
    OPT("Clock", clock_l, clock),
    { "Set Time & Date", NULL, 0, NULL, settime_run },
    OPT("Clock on Now Playing", onoff, npclock),
    OPT("Clock Screen", clockscr_l, clockscr),
    OPT("Clock Style", clockstyle_l, clockstyle),
    OPT("Battery %", onoff, battpct),
    OPT("Reduce Motion", offon, motion),
    OPT("Now Playing Opens On", npopen_l, npopen),
    OPT("Title Scroll Speed", speed3, scroll),
    { "Night Theme", NULL, 0, NULL, nighttheme_run },
};
static const struct m1x_opt opt_power[] = {
    OPT("Auto Power-Off", off_l, off),
    OPT("Hold Menu for Now Playing", onoff, menuhold),
    OPT("Wheel Speed", speed3, wheel),
};

static const struct m1x_opt *opt_cur;      /* the item whose choices are shown */
static const struct m1x_opt *grp_cur;      /* the group list shown */
static const char *grp_title;

static const char *opt_choice_name(int i, void *d, char *b, size_t l)
{ (void)d; (void)b; (void)l; return (char *)opt_cur->labels[i]; }
static bool opt_choice_ticked(int i, void *d) { (void)d; return i == opt_cur->get(); }
static int opt_choice_action(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        int i = gui_synclist_get_sel_pos(lists);
        if (i != opt_cur->get())
        {
            opt_cur->set(i);
            settings_save();
        }
        return ACTION_STD_CANCEL;      /* back to the group, like the iPod */
    }
    return action;
}

static void opt_choices(const struct m1x_opt *o)
{
    if (!o->labels)
    {
        o->set(0);
        return;
    }
    opt_cur = o;
    struct simplelist_info info;
    simplelist_info_init(&info, (char *)o->name, o->count, NULL);
    info.get_name = opt_choice_name;
    info.get_ticked = opt_choice_ticked;
    info.action_callback = opt_choice_action;
    info.selection = o->get();
    info.timeout = TIMEOUT_BLOCK;
    simplelist_show_list(&info);
}

static const char *opt_group_name(int i, void *d, char *b, size_t l)
{ (void)d; (void)b; (void)l; return (char *)grp_cur[i].name; }
static int opt_group_action(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        const struct m1x_opt *g = grp_cur;
        opt_choices(&g[gui_synclist_get_sel_pos(lists)]);
        grp_cur = g;
        gui_synclist_set_title(lists, (char *)grp_title, Icon_NOICON);  /* header: the group again */
        return ACTION_REDRAW;
    }
    return action;
}

static int opt_group(const char *title, const struct m1x_opt *g, int n)
{
    grp_cur = g;
    grp_title = title;
    struct simplelist_info info;
    simplelist_info_init(&info, (char *)title, n, NULL);
    info.get_name = opt_group_name;
    info.action_callback = opt_group_action;
    info.timeout = TIMEOUT_BLOCK;
    simplelist_show_list(&info);
    return 0;
}

int m1x_settings_playback(void) { return opt_group("Playback", opt_playback, ARRAYLEN(opt_playback)); }
int m1x_settings_sound(void)    { return opt_group("Sound", opt_sound, ARRAYLEN(opt_sound)); }
int m1x_settings_display(void)  { return opt_group("Display", opt_display, ARRAYLEN(opt_display)); }
int m1x_settings_power(void)    { return opt_group("Power & Controls", opt_power, ARRAYLEN(opt_power)); }
