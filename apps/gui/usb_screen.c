/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 Björn Stenberg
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

#include <stdio.h>
#include <stdbool.h>
#include "action.h"
#include "font.h"
#ifdef HAVE_REMOTE_LCD
#include "lcd-remote.h"
#endif
#include "lang.h"
#include "usb.h"
#if defined(HAVE_USBSTACK)
#include "usb_core.h"
#ifdef USB_ENABLE_HID
#include "usb_keymaps.h"
#endif
#endif
#include "settings.h"
#include "led.h"
#include "appevents.h"
#include "usb_screen.h"
#include "m1x_bootlog.h"
#include "powermgmt.h"
#include "power.h"
#include "string-extra.h"
#include "tagcache.h"
#include "dircache.h"
#include "file.h"
#include "version.h"
#ifndef SIMULATOR
extern long m1x_usb_t_connect, m1x_usb_t_granted;
extern int m1x_usb_acks_expected, m1x_usb_reconnects;
int m1x_usb_acks_left(void);
#endif
#include "m1x_daynight.h"
#include "skin_engine/skin_engine.h"
#include "playlist.h"
#include "misc.h"
#include "icons.h"

#include "bitmaps/usblogo.h"
#include "m1x_bootanim.h"

#ifdef HAVE_REMOTE_LCD
#include "bitmaps/remote_usblogo.h"
#endif

#if CONFIG_STORAGE_HAS(MMC)
#include "ata_mmc.h"
#endif

/* M1-XTP: the droid logo is up and draws its own status line under it;
   the keypad mode shows there only after it is changed on the wheel */
static bool m1x_usb_logo = false;
static bool m1x_mode_shown = false;
static long m1x_mode_until;
static long m1x_usb_entered;

#ifndef SIMULATOR
bool usb_storage_m1x_ejected(void);
bool m1x_usb_disk_granted(void);
#endif

/* M1-XTP: 0 waiting for the computer, 1 the computer has the disk, 2 it ejected
 * the disk (OK to unplug), 3 waiting for the database to let go of the disk */
static int m1x_usb_state(void)
{
#ifdef SIMULATOR
#ifdef HAVE_TAGCACHE
    if (tagcache_m1x_busy())   /* screenshots of the library's wait */
        return 3;
#endif
    /* screenshots: connecting, connected at 3 s, ejected at 7 s */
    long t = current_tick - m1x_usb_entered;
    return t < 3 * HZ ? 0 : t < 7 * HZ ? 1 : 2;
#else
    if (!m1x_usb_disk_granted())
    {
#ifdef HAVE_TAGCACHE
        if (TIME_AFTER(current_tick, m1x_usb_entered + HZ) && tagcache_m1x_busy())
            return 3;
#endif
        return 0;
    }
    return usb_storage_m1x_ejected() ? 2 : 1;
#endif
}

static void m1x_usb_battery(char *buf, size_t n)
{
    int pct = battery_level();
#if CONFIG_CHARGING
    if (charging_state())
        snprintf(buf, n, "Charging  %d%%", pct);
    else if (charger_inserted() && pct >= 90)
        strlcpy(buf, "Fully charged", n);
    else
#endif
        snprintf(buf, n, "Battery  %d%%", pct);
}

/* draws the screen again if what it says has changed (or always when forced) */
static bool m1x_usb_redraw(bool force)
{
    static int last_state = -1;
    static char last_batt[24];
    char batt[24];
    int st = m1x_usb_state();
    m1x_usb_battery(batt, sizeof batt);
    if (!force && st == last_state && !strcmp(batt, last_batt))
        return true;
    if (!m1x_bootanim_draw_usb(st, batt))
        return false;
    last_state = st;
    strlcpy(last_batt, batt, sizeof last_batt);
    lcd_update();
    return true;
}

struct usb_screen_vps_t
{
    struct viewport parent;
    struct viewport logo;
#ifndef USB_ENABLE_HID
};
#else
    struct viewport title;
};

int usb_keypad_mode;
static void draw_usb_keypad_mode(struct viewport *title)
{
    if (m1x_usb_logo)
    {   /* the keypad mode only shows once it is changed on the wheel */
        /* the new keypad mode for 2 s, then the status again */
        m1x_bootanim_draw_logo_status((const char *)str(keypad_mode_name_get(usb_keypad_mode)));
        m1x_mode_shown = true;
        m1x_mode_until = current_tick + 2 * HZ;
        lcd_update();
        return;
    }
    struct screen *screen = &screens[SCREEN_MAIN];
    struct viewport *last_vp = screen->set_viewport(title);
    screen->clear_viewport();
    title->flags |= VP_FLAG_ALIGN_CENTER;
    if (title->width > 1)
        screen->puts_scroll(0, 0, str(keypad_mode_name_get(usb_keypad_mode)));
    screen->set_viewport(last_vp);
}
#endif /* USB_ENABLE_HID */

static void handle_usb_events(struct viewport *title)
{
#if CONFIG_STORAGE_HAS(MMC) && !defined(SIMULATOR)
    int next_update = 0;
#endif /* CONFIG_STORAGE_HAS(MMC) */
    int button;

    /* Don't return until we get SYS_USB_DISCONNECTED */
    while(1)
    {
#ifndef USB_ENABLE_HID
        (void)title;
#else
        if (global_settings.usb_hid)
        {
            button = get_hid_usb_action();
            if (button == ACTION_USB_HID_MODE_SWITCH_NEXT ||
                button == ACTION_USB_HID_MODE_SWITCH_PREV)
                draw_usb_keypad_mode(title);
        }
        else
#endif
        {
            /* hid emits the event in get_action */
            send_event(GUI_EVENT_ACTIONUPDATE, NULL);
            button = button_get_w_tmo(HZ/2);
        }
        if (button == SYS_USB_DISCONNECTED)
            return;
        /* M1-XTP: connecting -> connected -> OK to disconnect, and the battery */
        if (m1x_usb_logo && m1x_mode_shown && TIME_AFTER(current_tick, m1x_mode_until))
        {
            m1x_mode_shown = false;
            m1x_usb_redraw(true);
        }
        else if (m1x_usb_logo && !m1x_mode_shown)
            m1x_usb_redraw(button == BUTTON_REDRAW);
        if (button == SYS_CHARGER_DISCONNECTED)
            reset_runtime();

/* USB-MMC bridge can report activity */
#if CONFIG_STORAGE_HAS(MMC) && !defined(SIMULATOR)
        if(TIME_AFTER(current_tick,next_update))
        {
            if(usb_inserted()) {
                led(mmc_usb_active(HZ));
            }
            next_update=current_tick+HZ/2;
        }
#endif /* CONFIG_STORAGE_HAS(MMC) */
    }
}

static void usb_screen_fix_viewports(struct screen *screen,
        struct usb_screen_vps_t *usb_screen_vps)
{
    int logo_width, logo_height;
    struct viewport *parent = &usb_screen_vps->parent;
    struct viewport *logo = &usb_screen_vps->logo;

#ifdef HAVE_REMOTE_LCD
    if (screen->screen_type == SCREEN_REMOTE)
    {
        logo_width = BMPWIDTH_remote_usblogo;
        logo_height = BMPHEIGHT_remote_usblogo;
    }
    else
#endif
    {
        logo_width = BMPWIDTH_usblogo;
        logo_height = BMPHEIGHT_usblogo;
    }

    /* M1-XTP: with the droid logo the screen is ours alone: no theme status bar */
    viewportmanager_theme_enable(screen->screen_type,
            !(screen->screen_type == SCREEN_MAIN && m1x_bootanim_has_logo()), parent);

    if (logo_width  > parent->width)
        logo_width  = parent->width;
    if (logo_height > parent->height)
        logo_height = parent->height;

    *logo = *parent;
    logo->x = parent->x + parent->width - logo_width;
#ifdef HAVE_LCD_SPLIT
    switch (statusbar_position(screen))
    {
         /* start beyond split */
         case STATUSBAR_OFF:
             logo->y = parent->y + LCD_SPLIT_POS;
             break;
         case STATUSBAR_TOP:
             logo->y = parent->y + LCD_SPLIT_POS - STATUSBAR_HEIGHT;
             break;
         /* start at the top for maximum space */
         default:
             logo->y = parent->y;
             break;
    }
#else
    logo->y = parent->y + (parent->height - logo_height) / 2;
#endif
    logo->width = logo_width;
    logo->height = logo_height;

#ifdef USB_ENABLE_HID
    if (global_settings.usb_hid)
    {
        struct viewport *title = &usb_screen_vps->title;
        int char_height = font_get(parent->font)->height;
        *title = *parent;
        title->y = logo->y + logo->height + char_height;
        title->height = char_height;
        /* try to fit logo and title to parent */
        if (parent->y + parent->height < title->y + title->height)
        {
            logo->y = parent->y;
            title->y = parent->y + logo->height;
        }

        int i =0, langid = LANG_USB_KEYPAD_MODE;
        while (langid >= 0) /* ensure the USB mode strings get cached */
        {
            font_getstringsize(str(langid), NULL, NULL, title->font);
            langid = keypad_mode_name_get(i++);
        }
    }
#endif
}

static void usb_screens_draw(struct usb_screen_vps_t *usb_screen_vps_ar)
{
    struct viewport *last_vp;
    static const struct bitmap* logos[NB_SCREENS] = {
        &bm_usblogo,
#ifdef HAVE_REMOTE_LCD
        &bm_remote_usblogo,
#endif
    };
    FOR_NB_SCREENS(i)
    {
        struct screen *screen = &screens[i];
        struct usb_screen_vps_t *usb_screen_vps = &usb_screen_vps_ar[i];
        struct viewport *parent = &usb_screen_vps->parent;
        struct viewport *logo = &usb_screen_vps->logo;

        last_vp = screen->set_viewport(parent);
        screen->clear_viewport();
        screen->backlight_on();
        /* M1-XTP: the droid and "M1-XTP" from the startup animation */
        if (i == SCREEN_MAIN && m1x_usb_redraw(true))
        {
            m1x_usb_logo = true;
            m1x_mode_shown = false;
            screen->set_viewport(last_vp);
            continue;
        }
        screen->set_viewport(logo);
        screen->bmp(logos[i], 0, 0);
        screen->set_viewport(last_vp);
    }
#ifdef USB_ENABLE_HID
    if (global_settings.usb_hid)
        draw_usb_keypad_mode(&usb_screen_vps_ar[SCREEN_MAIN].title);
#endif
}

void gui_usb_screen_run(bool early_usb, intptr_t seqnum)
{
#ifdef SIMULATOR /* the sim allows toggling USB fast enough to overflow viewportmanagers stack */
    static bool in_usb_screen = false;
    if (in_usb_screen)
        return;
    in_usb_screen = true;
#endif

    struct usb_screen_vps_t usb_screen_vps_ar[NB_SCREENS];
    struct viewport *title = NULL;
#if defined HAVE_TOUCHSCREEN
    enum touchscreen_mode old_mode = touchscreen_get_mode();

    /* TODO: Paint buttons on screens OR switch to point mode and use
     * touchscreen as a touchpad to move the host's mouse cursor */
    touchscreen_set_mode(TOUCHSCREEN_BUTTON);
#endif

    enum current_activity m1x_from = get_current_activity();
    m1x_usb_entered = current_tick;
    /* what the iPod was busy with when it was plugged in */
    int m1x_db = 0, m1x_dc = 0;
#ifdef HAVE_TAGCACHE
    m1x_db = (tagcache_m1x_busy() ? 1 : 0) + (tagcache_get_commit_step() > 0 ? 2 : 0);
#endif
#ifdef HAVE_DIRCACHE
    {
        struct dircache_info dci;
        dircache_get_info(&dci);
        m1x_dc = dci.status;      /* 0 off, 1 scanning, 2 ready */
    }
#endif
    push_current_activity(ACTIVITY_USBSCREEN);

#ifdef USB_ENABLE_HID
    usb_keypad_mode = global_settings.usb_keypad_mode;
    title = &usb_screen_vps_ar[SCREEN_MAIN].title;
#else
    title = NULL;
#endif

    FOR_NB_SCREENS(i)
    {
        struct screen *screen = &screens[i];
        /* we might be coming from anywhere, and the originating screen
         * can't be practically expected to cleanup the UI because
         * we're invoked via default_event_handler(), therefore we make a
         * generic cleanup here */
        screen->set_viewport(NULL);
        screen->scroll_stop();
        usb_screen_fix_viewports(screen, &usb_screen_vps_ar[i]);
    }

#if 0 /* handled in usb_screen_fix_viewports() */
    /* update the UI before disabling fonts, this maximizes the propability
     * that font cache lookups succeed during USB */
    send_event(GUI_EVENT_ACTIONUPDATE, NULL);
#endif

    if(!early_usb)
    {
        /* The font system leaves the .fnt fd's open, so we need for force close them all */
        font_disable_all();
    }
    usb_acknowledge(SYS_USB_CONNECTED_ACK, seqnum);
    usb_screens_draw(usb_screen_vps_ar);
    handle_usb_events(title);
    /* M1-XTP: read now, before anything else touches them */
    long m1x_t_unplug = current_tick;
#ifdef SIMULATOR   /* the simulator's USB has no acknowledgements */
    long m1x_t_conn = m1x_t_unplug, m1x_t_grant = m1x_t_unplug;
    int m1x_acks = 0, m1x_left = 0, m1x_reconn = 0;
#else
    long m1x_t_conn = m1x_usb_t_connect, m1x_t_grant = m1x_usb_t_granted;
    int m1x_acks = m1x_usb_acks_expected, m1x_left = m1x_usb_acks_left();
    int m1x_reconn = m1x_usb_reconnects;
#endif

#if defined(USB_ENABLE_HID)
    if (global_settings.usb_hid)
        screens[SCREEN_MAIN].scroll_stop_viewport(title);
    if (global_settings.usb_keypad_mode != usb_keypad_mode)
    {
        global_settings.usb_keypad_mode = usb_keypad_mode;
        settings_save();
    }
#endif

#ifdef HAVE_TOUCHSCREEN
    touchscreen_set_mode(old_mode);
#endif

    if(!early_usb)
    {
        font_enable_all();
        /* Not pretty, reload all settings so fonts are loaded again correctly */
        settings_apply(true);
        /* Reload playlist */
        playlist_resume();
        m1x_reload_from_mac(false);   /* M1-XTP: settings the Mac wrote */
#ifdef HAVE_TAGCACHE
        {   /* the computer may have added or removed songs: scan once */
            int fd = open(M1X_RESCAN_FILE, O_WRONLY|O_CREAT|O_TRUNC, 0666);
            if (fd >= 0)
                close(fd);
        }
#endif
    }
    {   /* M1-XTP: one line per USB connection, written after it (the disk is
         * the iPod's again): did the computer get the disk, and how fast */
        m1x_log_rotate("/.m1xtp/usb-log.txt", "/.m1xtp/usb-log.old.txt");
        int fd = open("/.m1xtp/usb-log.txt", O_WRONLY|O_CREAT|O_APPEND, 0666);
        if (fd >= 0)
        {
            fdprintf(fd, "usb build=%s from=%d db=%d dircache=%d threads=%d unanswered=%d reconnect=%d disk_ms=%ld connected_s=%ld\n",
                     rbversion, (int)m1x_from, m1x_db, m1x_dc, m1x_acks, m1x_left, m1x_reconn,
                     m1x_t_grant ? (m1x_t_grant - m1x_t_conn) * 1000 / HZ : -1L,
                     (m1x_t_unplug - m1x_t_conn) / HZ);
            close(fd);
        }
    }

    FOR_NB_SCREENS(i)
    {
        screens[i].backlight_on();
        viewportmanager_theme_undo(i, false);
    }

    pop_current_activity();
#ifdef SIMULATOR
    in_usb_screen = false;
#endif
}
