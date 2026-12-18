/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2007 Jonathan Gordon
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/

#include <stdbool.h>
#include <stddef.h>
#include <limits.h>
#include "config.h"
#include "string.h"
#include "lang.h"
#include "action.h"
#include "settings.h"
#include "power.h"
#include "powermgmt.h"
#include "menu.h"
#include "misc.h"
#include "exported_menus.h"
#include "tagcache.h"
#include "m1x_delete.h" /* m1x_confirm */
#include "dsp_proc_settings.h"
#include "eq.h"
#include "m1x_quick.h"
#include "powermgmt.h"
#include "tagcache.h"
#include "m1x_bootanim.h" /* M1X_VERSION */
#include "m1x_info.h"
#include "m1x_busy.h"
#include "tree.h"
#include "storage.h"
#ifdef HAVE_RECORDING
#include "recording.h"
#endif
#include "yesno.h"
#include "keyboard.h"
#include "screens.h"
#include "plugin.h"
#include "talk.h"
#include "splash.h"
#include "debug_menu.h"
#include "version.h"
#include "time.h"
#include "wps.h"
#include "skin_buffer.h"
#include "disk.h"
#include "m1x_daynight.h"

static const struct browse_folder_info config = {ROCKBOX_DIR, SHOW_CFG};
static int show_info(void);
/***********************************/
/*    MANAGE SETTINGS MENU        */

static int reset_settings(void)
{
    static const char *lines[]={ID2P(LANG_ARE_YOU_SURE), ID2P(LANG_RESET)};
    static const char *yes_lines[]={
        ID2P(LANG_SETTINGS),
        ID2P(LANG_RESET_DONE_CLEAR)
    };
    static const char *no_lines[]={
        ID2P(LANG_SETTINGS),
        ID2P(LANG_CANCEL)
    };
    static const struct text_message message={lines, 2};
    static const struct text_message yes_message={yes_lines, 2};
    static const struct text_message no_message={no_lines, 2};

    switch(gui_syncyesno_run(&message, &yes_message, &no_message))
    {
        case YESNO_YES:
            settings_reset();
            settings_save();
            settings_apply(true);
            settings_apply_skins();
            break;
        case YESNO_TMO:
        case YESNO_NO:
            break;
        case YESNO_USB:
            return 1;
    }
    return 0;
}
static int write_settings_file(void* param)
{
    return settings_save_config((intptr_t)param);
}

MENUITEM_FUNCTION_W_PARAM(browse_configs, 0, ID2P(LANG_CUSTOM_CFG),
                          browse_folder, (void*)&config, NULL, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(save_settings_item, 0, ID2P(LANG_SAVE_SETTINGS),
                          write_settings_file, (void*)SETTINGS_SAVE_ALL,
                          NULL, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(save_theme_item, 0, ID2P(LANG_SAVE_THEME),
                          write_settings_file, (void*)SETTINGS_SAVE_THEME,
                          NULL, Icon_NOICON);
MENUITEM_FUNCTION_W_PARAM(save_sound_item, 0, ID2P(LANG_SAVE_SOUND),
                          write_settings_file, (void*)SETTINGS_SAVE_SOUND,
                          NULL, Icon_NOICON);
MENUITEM_FUNCTION(reset_settings_item, MENU_M1X_ACTS, ID2P(LANG_RESET),
                  reset_settings, NULL, Icon_NOICON);

MAKE_MENU(manage_settings, ID2P(LANG_MANAGE_MENU), NULL, Icon_Config,
          &browse_configs, &reset_settings_item,
          &save_settings_item, &save_sound_item, &save_theme_item);
/*    MANAGE SETTINGS MENU        */
/**********************************/

/***********************************/
/*      INFO MENU                  */

static int show_credits(void)
{
    if (plugin_load(VIEWERS_DIR "/credits.rock", NULL) != PLUGIN_OK)
        show_info();
    return 0;
}

static int show_legal(void)
{
    if (plugin_load(VIEWERS_DIR "/text_viewer.rock", ROCKBOX_DIR "/docs/COPYING.txt") != PLUGIN_OK)
        show_info();
    if (plugin_load(VIEWERS_DIR "/text_viewer.rock", ROCKBOX_DIR "/docs/LICENSES.txt") != PLUGIN_OK)
        show_info();
    return 0;
}

#define SIZE_FMT "%s %s"
struct info_data
{
    sector_t size[NUM_VOLUMES];
    sector_t free[NUM_VOLUMES];
    unsigned long name[NUM_VOLUMES];
    bool new_data;
};

enum infoscreenorder
{
    INFO_BATTERY = 0,
    INFO_BUFFER,
#ifdef HAVE_RECORDING
    INFO_REC_DIR_TITLE,
    INFO_REC_DIR,
#endif
    INFO_ROOT_DIR_TITLE,
    INFO_ROOT_DIR,
    INFO_VERSION_TITLE,
    INFO_VERSION,
#if CONFIG_RTC
    INFO_DATE,
    INFO_TIME,
#endif
    INFO_DISK1, /* capacity/free on internal */
    INFO_COUNT
};

/* NOTE:  This code is not quite right for
   (HAVE_MULTIVOLUME && !HAVE_MULTIDRIVE), but there are no
   in-tree matches so.. eh.
*/
static int refresh_data(struct info_data *info)
{
    int i = 0;
#ifdef HAVE_MULTIVOLUME
#ifdef HAVE_MULTIDRIVE
    int max = -1;
    int special = 0;
#endif
    int drive = 0;
    for (i = 0 ; i < NUM_VOLUMES ; i++)
#endif
    {
	volume_size(IF_MV(i,) &info->size[i], &info->free[i]);
#ifdef HAVE_MULTIVOLUME
#ifdef HAVE_MULTIDRIVE
	drive = volume_drive(i);
#endif
	if (drive > 0)
	    info->name[i] = LANG_DISK_NAME_MMC;
	else
#endif
	    info->name[i] = LANG_DISK_NAME_INTERNAL;
#ifdef HAVE_MULTIDRIVE
	if (drive > max) {
	    max = drive;
        } else if (drive < max) {
            if (max == 0) {
                /* Special case, make sure we display a single entry for
                   secondary drive too */
                special = 1;
            }
#endif
#if defined(HAVE_MULTIVOLUME) && (defined(HAVE_HOTSWAP) || defined(HAVE_DIRCACHE) || defined(HAVE_BOOTDATA)) // Is this #ifdef necessary?
            if (volume_partition(i) == -1)
#endif
	    {
#ifdef HAVE_MULTIDRIVE
                if (special)
                    info->name[i] = LANG_DISK_NAME_MMC;
                else
#endif
                    info->name[i] = 0;
#ifdef HAVE_MULTIVOLUME
                break; /* ie stop when we run out of valid partitions */
#endif
            }
#ifdef HAVE_MULTIDRIVE
        }
#endif
    }

    info->new_data = false;
    return i;
}

static int info_speak_item(int selected_item, void * data)
{
    struct info_data *info = (struct info_data*)data;

#if CONFIG_RTC
    struct tm *tm;
#endif
    int i;

    if (info->new_data)
        refresh_data(info);

    switch (selected_item)
    {
        case INFO_VERSION: /* version */
            talk_id(LANG_VERSION, false);
            talk_spell(M1X_VERSION, true);
        case INFO_VERSION_TITLE:  /*fallthrough*/
            break;

#if CONFIG_RTC
        case INFO_TIME:
            talk_id(LANG_CURRENT_TIME, false);
            /* fallthrough */
        case INFO_DATE:
            tm = get_time();

            if (!valid_time(tm))
            {
                talk_id(LANG_UNKNOWN, true);
                break;
            }
            if (selected_item == INFO_DATE)
                talk_date(tm, true);
            else
                talk_time(tm, true);

            break;
#endif

#ifdef HAVE_RECORDING
        case INFO_REC_DIR:
            talk_id(LANG_REC_DIR, false);
            if (global_settings.rec_directory[0])
            {
                talk_fullpath(global_settings.rec_directory, true);
            }
        case INFO_REC_DIR_TITLE:  /*fallthrough*/
            break;
#endif
        case INFO_ROOT_DIR:
            talk_id(LANG_DISPLAY_FULL_PATH, false);
            talk_fullpath(root_realpath(), true);
        case INFO_ROOT_DIR_TITLE: /*fallthrough*/
            break;
        case INFO_BUFFER: /* buffer */
        {
            talk_id(LANG_BUFFER_STAT, false);
            long kib = audio_buffer_size() >> 10; /* to KiB */
            output_dyn_value(NULL, 0, kib, kibyte_units, 3, true);
            break;
        }
        case INFO_BATTERY: /* battery */
#if CONFIG_CHARGING == CHARGING_SIMPLE
            /* Only know if plugged */
            if (charger_inserted())
            {
                talk_id(LANG_BATTERY_CHARGE, true);
                if (battery_level() >= 0)
                    talk_value(battery_level(), UNIT_PERCENT, true);
            }
            else
#elif CONFIG_CHARGING >= CHARGING_MONITOR
            /* Go by what power management reports */
            if (charging_state())
            {
                talk_id(LANG_BATTERY_CHARGE, true);
                if (battery_level() >= 0)
                    talk_value(battery_level(), UNIT_PERCENT, true);
            }
            else
#endif /* CONFIG_CHARGING = */
            if (battery_level() >= 0)
            {
                int time_left = battery_time();
                talk_id(LANG_BATTERY_TIME, false);
                talk_value(battery_level(), UNIT_PERCENT, true);
                if (time_left >= 0)
                    talk_value(time_left * 60, UNIT_TIME, true);
            }
            else talk_id(VOICE_BLANK, false);
            break;
        case INFO_DISK1: /* disk 1 */
        default:
            i = selected_item - INFO_DISK1;
            if (info->size[i]) {
                talk_ids(false, info->name[i], LANG_DISK_FREE_INFO);
                output_dyn_value(NULL, 0, info->free[i], kibyte_units, 3, true);
                talk_id(LANG_DISK_SIZE_INFO, true);
                output_dyn_value(NULL, 0, info->size[i], kibyte_units, 3, true);
#ifdef HAVE_MULTIVOLUME
            } else if (info->name[i]) {
                talk_ids(true, info->name[i], LANG_NOT_PRESENT);
#endif
            }
            break;
    }
    return 0;
}

static int info_action_callback(int action, struct gui_synclist *lists)
{
    struct info_data *info = (struct info_data *)lists->data;
    if (info->new_data)
        refresh_data(info);

    char s1[32];
    char s2[32];
    if (action == ACTION_STD_CANCEL)
    {
        return action;
    }
    else if (action == ACTION_STD_OK
#ifdef HAVE_HOTSWAP
        || action == SYS_FS_CHANGED
#endif
        )
    {
        action = ACTION_REDRAW;
        info->new_data = true;
        splash(0, ID2P(LANG_SCANNING_DISK));
#if (CONFIG_PLATFORM & PLATFORM_NATIVE)
        for (int i = 0; i < NUM_VOLUMES; i++)
            volume_recalc_free(IF_MV(i));
#endif
        gui_synclist_speak_item(lists);
    }
#if CONFIG_RTC
    else if (action == ACTION_NONE)
    {
        static int last_redraw = 0;
        if (TIME_AFTER(current_tick, last_redraw + HZ*5))
        {
            last_redraw = current_tick;
        }
        else
            return action;
    }
#endif
/* Note: these need to be in the same order as enum infoscreenorder */
    simplelist_reset_lines();
    /* M1-XTP: About shows only what matters: the version, how many songs,
     * the battery and the storage. (Long-press-free; select refreshes.) */
    simplelist_setline(M1X_VERSION);

    struct tagcache_stat *tc = tagcache_get_stat();
    if (tc && tc->ready)
        simplelist_addline("Songs: %d", tc->total_entries);
    else
        simplelist_setline("Songs: being counted");

#if CONFIG_CHARGING >= CHARGING_MONITOR
    if (charging_state())
        simplelist_addline("Battery: %d%%, charging", MAX(battery_level(), 0));
    else
#endif
    if (battery_level() >= 0)
    {
        int mins = battery_time();
        if (mins > 0)
            simplelist_addline("Battery: %d%%, about %s left", battery_level(),
                               m1x_hours(s1, sizeof s1, mins * 60L));
        else
            simplelist_addline("Battery: %d%%", battery_level());
    }
    else
        simplelist_setline("Battery: unknown");
    simplelist_addline("Played since last charge: %s",
                       m1x_hours(s1, sizeof s1, global_status.m1x_played_charge));
    simplelist_addline("Total time played: %s",
                       m1x_hours(s1, sizeof s1, global_status.m1x_played_total));

    for (int i = 0; i < NUM_VOLUMES ; i++) {
        if (info->size[i]) {
            output_dyn_value(s1, sizeof s1, info->free[i], kibyte_units, 3, true);
            output_dyn_value(s2, sizeof s2, info->size[i], kibyte_units, 3, true);
            simplelist_addline("Storage: %s free of %s", s1, s2);
        }
    }

    return action;
}

#if CONFIG_KEYPAD == IPOD_4G_PAD && defined(HAVE_LCD_COLOR)
/* M1-XTP: About as an info card: the DJ Droid, the name and version on top,
 * then the library, battery and storage. Refreshed every few seconds. */
static long m1x_about_tick;
static bool m1x_about_due(void)
{
    return TIME_AFTER(current_tick, m1x_about_tick + 5 * HZ);
}

static int m1x_count_tag(int tag)
{   /* how many different albums / artists the database knows */
    struct tagcache_search tcs;
    char buf[TAGCACHE_BUFSZ];
    int n = 0;
    if (!tagcache_search(&tcs, tag))
        return -1;
    while (tagcache_get_next(&tcs, buf, sizeof buf))
        if (tcs.result && tcs.result[0] && strcmp(tcs.result, UNTAGGED))
            n++;
    tagcache_search_finish(&tcs);
    return n;
}

static int m1x_about(void)
{
    static int albums = -1, artists = -1;
    char s1[32], s2[32];
    struct info_data data;
    while (1)
    {
        m1x_about_tick = current_tick;
        refresh_data(&data);
        struct m1x_info *c = m1x_info_begin("About");
        strmemccpy(c->big, M1X_VERSION, sizeof c->big);
        snprintf(c->sub, sizeof c->sub, "build %.7s", rbversion);
        c->art = NULL;                             /* the DJ Droid */

        struct tagcache_stat *tc = tagcache_get_stat();
        if (tc && tc->ready)
        {
            if (albums < 0)
            {
                albums = m1x_count_tag(tag_album);
                artists = m1x_count_tag(tag_artist);
            }
            m1x_info_add(c, "Songs", "%d", tc->total_entries);
            if (albums >= 0)
                m1x_info_add(c, "Albums", "%d", albums);
            if (artists >= 0)
                m1x_info_add(c, "Artists", "%d", artists);
        }
        else
            m1x_info_add(c, "Songs", "being counted");

#if CONFIG_CHARGING >= CHARGING_MONITOR
        if (charging_state())
            m1x_info_add(c, "Battery", "%d%%, charging", MAX(battery_level(), 0));
        else
#endif
        if (battery_level() >= 0)
        {
            int mins = battery_time();
            if (mins > 0)
                m1x_info_add(c, "Battery", "%d%% \xC2\xB7 %s left", battery_level(),
                              m1x_hours(s1, sizeof s1, mins * 60L));
            else
                m1x_info_add(c, "Battery", "%d%%", battery_level());
        }
        m1x_info_add(c, "Played since charge", "%s",
                      m1x_hours(s1, sizeof s1, global_status.m1x_played_charge));
        m1x_info_add(c, "Total played", "%s",
                      m1x_hours(s1, sizeof s1, global_status.m1x_played_total));
        for (int i = 0; i < NUM_VOLUMES; i++)
            if (data.size[i])
            {
                output_dyn_value(s1, sizeof s1, data.free[i], kibyte_units, 3, true);
                output_dyn_value(s2, sizeof s2, data.size[i], kibyte_units, 3, true);
                m1x_info_add(c, "Free", "%s of %s", s1, s2);
            }
        int r = m1x_info_show(c, m1x_about_due);
        if (r != M1X_INFO_CHANGED)
            return r == M1X_INFO_USB ? 1 : 0;
    }
}
#endif

static int show_info(void)
{
#if CONFIG_KEYPAD == IPOD_4G_PAD && defined(HAVE_LCD_COLOR)
    (void)info_speak_item;
    return m1x_about();
#endif
    struct info_data data = {.new_data = true };
    struct simplelist_info info;
    refresh_data(&data);
    simplelist_info_init(&info, str(LANG_ROCKBOX_INFO), 0, (void*)&data);
    simplelist_setline(str(LANG_WAIT)); /* set a line so list is not empty on load */
    /* M1-XTP: lines no longer match the spoken item order; no voice menus */
    info.action_callback = info_action_callback;
    return (simplelist_show_list(&info)) ? 1 : 0;
}


MENUITEM_FUNCTION(show_info_item, 0, ID2P(LANG_ROCKBOX_INFO),
                  show_info, NULL, Icon_NOICON);

#if CONFIG_RTC
int time_screen(void* ignored);
MENUITEM_FUNCTION(timedate_item, MENU_FUNC_CHECK_RETVAL, ID2P(LANG_TIME_MENU),
                  time_screen,  NULL, Icon_Menu_setting );
#endif

MENUITEM_FUNCTION(show_credits_item, 0, ID2P(LANG_CREDITS),
                  show_credits, NULL, Icon_NOICON);

MENUITEM_FUNCTION(show_runtime_item, 0, ID2P(LANG_RUNNING_TIME),
                  view_runtime, NULL, Icon_NOICON);

MENUITEM_FUNCTION(debug_menu_item, 0, ID2P(LANG_DEBUG),
                  debug_menu, NULL, Icon_NOICON);

MENUITEM_FUNCTION(show_legal_item, 0, ID2P(LANG_LEGAL_NOTICES),
                  show_legal, NULL, Icon_NOICON);

MAKE_MENU(info_menu, ID2P(LANG_SYSTEM), 0, Icon_System_menu,
          &show_info_item, &show_credits_item,
          &show_runtime_item, &show_legal_item, &debug_menu_item);
/*      INFO MENU                  */
/***********************************/

static int main_menu_config(void)
{
    plugin_load(PLUGIN_APPS_DIR "/main_menu_config.rock", NULL);
    return 0;
}

MENUITEM_FUNCTION(main_menu_config_item, 0, ID2P(LANG_MAIN_MENU),
                  main_menu_config, NULL, Icon_Rockbox);

/***********************************/
/*    MAIN MENU                    */

/* M1-XTP: the iPod's Settings menu, in the plan's order. Everything else is
 * set from M1-XTP Sync. The full stock menu stays as rockbox_settings_menu_,
 * reachable only if the Mac app adds "rockbox_settings" to the main menu. */
MENUITEM_SETTING(m1x_shuffle, &global_settings.playlist_shuffle, NULL);
MENUITEM_SETTING(m1x_repeat, &global_settings.repeat_mode, NULL);
/* M1-XTP: Volume Limit is a custom setting; the stock callback opens its value screen */
extern int volume_limit_callback(int action, const struct menu_item_ex *this_item,
                                 struct gui_synclist *this_list);
MENUITEM_SETTING(m1x_volume_limit, &global_settings.volume_limit, volume_limit_callback);
MENUITEM_SETTING(m1x_backlight, &global_settings.backlight_timeout, NULL);
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
MENUITEM_SETTING(m1x_brightness, &global_settings.brightness, NULL);
#endif
#ifdef HAVE_HARDWARE_CLICK
MENUITEM_SETTING(m1x_clicker, &global_settings.keyclick_hardware, NULL);
#else
MENUITEM_SETTING(m1x_clicker, &global_settings.keyclick, NULL);
#endif

/* M1-XTP: Equalizer works like the iPod's: a list of presets, the one in use ticked.
 * Presets are /.rockbox/eqs/<Name>.cfg; "Off" turns the equalizer off. */
static const char * const m1x_eq_names[] = {
    "Off", "Acoustic", "Bass Booster", "Bass Reducer", "Classical", "Dance",
    "Electronic", "Hip Hop", "Jazz", "Pop", "Rock", "Treble Booster", "Vocal Booster",
    "Reset EQ",
};
#define M1X_EQ_COUNT ((int)ARRAYLEN(m1x_eq_names))
#define M1X_EQ_RESET (M1X_EQ_COUNT - 1)

static bool m1x_eq_is_current(int i)
{
    if (i == 0)
        return !global_settings.eq_enabled;
    if (i == M1X_EQ_RESET)
        return false;
    return global_settings.eq_enabled && !strcmp(global_settings.m1x_eq_preset, m1x_eq_names[i]);
}

static const char* m1x_eq_get_name(int i, void *data, char *buf, size_t len)
{
    (void)data; (void)buf; (void)len;
    return (char *)m1x_eq_names[i];
}

static bool m1x_eq_ticked(int i, void *data)   /* the theme draws the tick */
{
    (void)data;
    return m1x_eq_is_current(i);
}

static void m1x_eq_apply(void)
{
    dsp_set_eq_precut(global_settings.eq_precut);
    for (int b = 0; b < EQ_NUM_BANDS; b++)
        dsp_set_eq_coefs(b, &global_settings.eq_band_settings[b]);
    dsp_eq_enable(global_settings.eq_enabled);
    settings_save();
}

static void m1x_eq_choose(int i)
{
    if (i == 0)
    {
        global_settings.eq_enabled = false;
        global_settings.m1x_eq_preset[0] = '\0';
    }
    else if (i == M1X_EQ_RESET)
    {   /* flat bands, no cut, off */
        for (int b = 0; b < EQ_NUM_BANDS; b++)
            global_settings.eq_band_settings[b].gain = 0;
        global_settings.eq_precut = 0;
        global_settings.eq_enabled = false;
        global_settings.m1x_eq_preset[0] = '\0';
        m1x_eq_apply();
        splash(HZ, "Equalizer reset");
        return;
    }
    else
    {
        char path[MAX_PATH];
        snprintf(path, sizeof path, ROCKBOX_DIR "/eqs/%s.cfg", m1x_eq_names[i]);
        if (!settings_load_config(path, false))
        {
            splash(HZ*2, "This preset is missing");
            return;
        }
        global_settings.eq_enabled = true;
        strlcpy(global_settings.m1x_eq_preset, m1x_eq_names[i],
                sizeof global_settings.m1x_eq_preset);
    }
    m1x_eq_apply();
}

static int m1x_eq_action(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        m1x_eq_choose(gui_synclist_get_sel_pos(lists));
        return ACTION_STD_CANCEL;      /* back to Settings, like the iPod */
    }
    return action;
}

static int m1x_equalizer(void)
{
    struct simplelist_info info;
    simplelist_info_init(&info, "Equalizer", M1X_EQ_COUNT, NULL);
    info.get_name = m1x_eq_get_name;
    info.get_ticked = m1x_eq_ticked;
    info.action_callback = m1x_eq_action;
    info.selection = 0;
    for (int i = 1; i < M1X_EQ_RESET; i++)
        if (m1x_eq_is_current(i))
            info.selection = i;
    info.timeout = TIMEOUT_BLOCK;
    simplelist_show_list(&info);
    return 0;
}
MENUITEM_FUNCTION(m1x_eq_item, 0, "Equalizer", m1x_equalizer, NULL, Icon_NOICON);
#ifdef HAVE_CROSSFADE
MENUITEM_FUNCTION(m1x_xf_item, 0, "Crossfade", m1x_crossfade_screen, NULL, Icon_NOICON);
#endif

/* M1-XTP: "Themes": brand, style, then the colours; picking one applies it.
 * Only M1-XTP's own "Style - Colour" files are listed (m1x_daynight.c). */
static int m1x_browse_themes(void)
{
    m1x_themes_menu();
    return 0;
}
MENUITEM_FUNCTION(m1x_themes_item, 0, "Themes", m1x_browse_themes,
                  NULL, Icon_Wps);

/* M1-XTP: Refresh Music Library: looks for new and removed songs now, with progress.
 * Menu leaves the screen; the refresh carries on in the background. */
static int m1x_refresh_library(void)
{
    if (!tagcache_m1x_busy())
    {
        if (tagcache_get_stat()->ready)
            tagcache_update();
        else
            tagcache_rebuild();     /* no library yet: build one */
    }
    long start = current_tick;
    bool seen = tagcache_m1x_busy();
    for (;;)
    {
        if (tagcache_m1x_busy())
            seen = true;
        else if (seen || TIME_AFTER(current_tick, start + 5*HZ))
            break;
        struct tagcache_stat *st = tagcache_get_stat();
        char line[48];
        if (st->commit_step > 0)
            m1x_busy("Saving the Music Library", "Menu leaves; it carries on",
                      st->commit_step, TAG_COUNT);
        else
        {
            snprintf(line, sizeof line, "%d files checked", st->processed_entries);
            m1x_busy("Looking for new songs", line, 0, 0);
        }
        int action = get_action(CONTEXT_STD, HZ/20);
        if (action == ACTION_STD_CANCEL || action == ACTION_STD_MENU)
        {
            splash(HZ*2, "It carries on in the background");
            return 0;
        }
        if (default_event_handler(action) == SYS_USB_CONNECTED)
            return 1;
    }
    struct tagcache_stat *st = tagcache_get_stat();
    char line[32] = "";
    if (st->ready && st->total_entries > 0)
        snprintf(line, sizeof line, "%d songs", st->total_entries);
    m1x_busy_now("Music Library is up to date", line[0] ? line : NULL, 1, 1);
    m1x_chirp();
    get_action(CONTEXT_STD, HZ * 2);      /* any button leaves sooner */
    return 0;
}
MENUITEM_FUNCTION(m1x_refresh_item, MENU_M1X_ACTS, "Refresh Music Library", m1x_refresh_library,
                  NULL, Icon_NOICON);

/* M1-XTP: Restart and Shut Down, each with a Yes/No question (No selected).
 * Both go through the normal clean shutdown: settings and the resume point are saved. */
/* M1-XTP: while the database is being saved it cannot be stopped; wait for it
 * with the droid instead of saying "not ready". Menu gives up the wait. */
static bool m1x_wait_database(const char *then)
{
    while (tagcache_get_commit_step() > 0)
    {
        m1x_busy("Readying the database", then, tagcache_get_commit_step(), TAG_COUNT);
        int action = get_action(CONTEXT_STD, HZ/20);
        if (action == ACTION_STD_CANCEL || action == ACTION_STD_MENU)
            return false;
        if (default_event_handler(action) == SYS_USB_CONNECTED)
            return false;
    }
    return true;
}
static int m1x_restart(void)
{
    if (m1x_confirm_ex("Restart M1-XTP?", "Music stops and M1-XTP starts again in a few seconds.", "Yes, restart") &&
        m1x_wait_database("Then M1-XTP restarts by itself"))
        sys_reboot();
    return 0;
}
static int m1x_shut_down(void)
{
    if (m1x_confirm_ex("Shut down M1-XTP?", "Music stops and the iPod switches off. Any button turns it on.", "Yes, shut down") &&
        m1x_wait_database("Then M1-XTP shuts down by itself"))
        sys_poweroff();
    return 0;
}
MENUITEM_FUNCTION(m1x_restart_item, MENU_M1X_ACTS, "Restart", m1x_restart, NULL, Icon_NOICON);
MENUITEM_FUNCTION(m1x_shutdown_item, MENU_M1X_ACTS, "Shut Down", m1x_shut_down, NULL, Icon_NOICON);

MENUITEM_FUNCTION(m1x_set_playback, 0, "Playback", m1x_settings_playback, NULL, Icon_NOICON);
MENUITEM_FUNCTION(m1x_set_sound, 0, "Sound", m1x_settings_sound, NULL, Icon_NOICON);
MENUITEM_FUNCTION(m1x_set_display, 0, "Display", m1x_settings_display, NULL, Icon_NOICON);
MENUITEM_FUNCTION(m1x_set_power, 0, "Power & Controls", m1x_settings_power, NULL, Icon_NOICON);

MAKE_MENU(main_menu_, ID2P(LANG_SETTINGS), NULL, Icon_Submenu_Entered,
        &show_info_item,      /* About */
        &m1x_shuffle,
        &m1x_repeat,
        &m1x_volume_limit,
        &m1x_backlight,
#ifdef HAVE_BACKLIGHT_BRIGHTNESS
        &m1x_brightness,
#endif
        &m1x_themes_item,
        &m1x_eq_item,
#ifdef HAVE_CROSSFADE
        &m1x_xf_item,
#endif
        &m1x_clicker,
        &m1x_set_playback,
        &m1x_set_sound,
        &m1x_set_display,
        &m1x_set_power,
        &m1x_refresh_item,
        &m1x_restart_item,
        &m1x_shutdown_item,
        &reset_settings_item  /* Reset All Settings */
        );

MAKE_MENU(rockbox_settings_menu_, ID2P(LANG_SETTINGS), NULL,
        Icon_Submenu_Entered,
        &sound_settings,
        &playback_settings,
        &settings_menu_item, &theme_menu,
#ifdef HAVE_RECORDING
        &recording_settings,
#endif
#if CONFIG_RTC
        &timedate_item,
#endif
        &main_menu_config_item,
        &manage_settings,
        );
/*    MAIN MENU                    */
/***********************************/
