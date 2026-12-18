/***************************************************************************
 * M1-XTP day and night themes
 *
 * Settings > Display > Night Theme picks a theme for the night (19:00-07:00)
 * or Off. At night M1-XTP changes to it, remembering the theme in use as the
 * day theme, and changes back in the morning. It changes at start-up and
 * whenever the main menu comes up (never in the middle of another screen,
 * and loading a theme takes a few seconds).
 *
 * Both Themes and Night Theme are grouped (2026-12-15): style (Cassette,
 * Classic, Modern, Split), then the colours. Groups with no theme files on
 * this iPod are left out (a nano keeps only the themes picked for it).
 ****************************************************************************/
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "settings.h"
#include "rbpaths.h"
#include "string-extra.h"
#include "timefuncs.h"
#include "list.h"
#include "action.h"
#include "splash.h"
#include "misc.h"
#include "lang.h"
#include "m1x_daynight.h"

#define NIGHT_FROM 19
#define NIGHT_TO   7
#define MAX_THEMES 32

#if CONFIG_RTC
static bool is_night(void)
{
    struct tm *tm = get_time();
    return tm && (tm->tm_hour >= NIGHT_FROM || tm->tm_hour < NIGHT_TO);
}
#endif

/* the sbs a theme file sets ("" if none) */
static void theme_sbs(const char *name, char *out, size_t len)
{
    char path[MAX_PATH], line[MAX_PATH];
    out[0] = '\0';
    snprintf(path, sizeof path, THEME_DIR "/%s.cfg", name);
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return;
    while (read_line(fd, line, sizeof line) > 0)
        if (!strncmp(line, "sbs: ", 5))
        {
            strmemccpy(out, line + 5, len);
            break;
        }
    close(fd);
}

/* the theme file whose sbs is the one in use (the day theme to come back to) */
static bool current_theme(char *out, size_t len)
{
    char want[MAX_PATH], sbs[MAX_PATH];
    snprintf(want, sizeof want, WPS_DIR "/%s.sbs", global_settings.sbs_file);
    DIR *dir = opendir(THEME_DIR);
    if (!dir)
        return false;
    bool found = false;
    struct dirent *e;
    while (!found && (e = readdir(dir)))
    {
        size_t n = strlen(e->d_name);
        if (n < 5 || strcasecmp(e->d_name + n - 4, ".cfg"))
            continue;
        char name[64];
        strmemccpy(name, e->d_name, MIN(sizeof name, n - 4 + 1));
        theme_sbs(name, sbs, sizeof sbs);
        if (!strcmp(sbs, want))
        {
            strmemccpy(out, name, len);
            found = true;
        }
    }
    closedir(dir);
    return found;
}

static bool load_theme(const char *name, bool apply)
{
    char path[MAX_PATH];
    snprintf(path, sizeof path, THEME_DIR "/%s.cfg", name);
    if (!file_exists(path))
        return false;
    settings_load_config(path, apply);
    if (apply)
        settings_save();
    return true;
}

/* -1: decide at the next check (start-up, or the Night Theme was changed) */
static int last_period = -1;

/* the night theme's sbs, read from its file once and kept */
static char night_sbs_name[sizeof global_settings.m1x_night_theme];
static char night_sbs_cached[MAX_PATH];
static void get_night_sbs(char *out, size_t len)
{
    if (strcmp(night_sbs_name, global_settings.m1x_night_theme))
    {
        theme_sbs(global_settings.m1x_night_theme, night_sbs_cached, sizeof night_sbs_cached);
        strmemccpy(night_sbs_name, global_settings.m1x_night_theme, sizeof night_sbs_name);
    }
    strmemccpy(out, night_sbs_cached, len);
}

/* Acts only when the evening or morning comes (or at start-up), so the main
 * menu coming back costs no disk reads, a theme picked by hand at night is
 * left alone until morning, and a night theme that can't be loaded is not
 * retried (and the theme folder not searched) every half minute. */
void m1x_daynight_check(bool boot)
{
#if CONFIG_RTC
    if (!global_settings.m1x_night_theme[0])
        return;
    static long next_check;
    if (!boot && TIME_BEFORE(current_tick, next_check))
        return;
    next_check = current_tick + 30 * HZ;
    int period = is_night() ? 1 : 0;
    if (!boot && period == last_period)
        return;
    last_period = period;
    char night_sbs[MAX_PATH], want[MAX_PATH];
    get_night_sbs(night_sbs, sizeof night_sbs);
    snprintf(want, sizeof want, WPS_DIR "/%s.sbs", global_settings.sbs_file);
    bool showing_night = night_sbs[0] && !strcmp(night_sbs, want);
    if (is_night() && !showing_night)
    {
        char day[sizeof global_settings.m1x_day_theme];
        if (current_theme(day, sizeof day))
            strmemccpy(global_settings.m1x_day_theme, day, sizeof global_settings.m1x_day_theme);
        load_theme(global_settings.m1x_night_theme, !boot);
    }
    else if (!is_night() && showing_night && global_settings.m1x_day_theme[0])
        load_theme(global_settings.m1x_day_theme, !boot);
#else
    (void)boot;
#endif
}

/* ---- Settings > Display > Night Theme ---- */
static char names[MAX_THEMES][40];
static int count;
static size_t name_skip;        /* the group's "Brand Style - " prefix, not shown */

/* ---------------------------------------------------------------- groups */
/* one brand here: "Classic - Red on White" (the brand list is skipped) */
#define BRANDS 1
static const char *const brand_names[BRANDS] = { "M1-XTP" };
static const char *const brand_prefix[BRANDS] = { "" };
static const char *const style_names[4] = { "Cassette", "Classic", "Modern", "Split" };

static void group_prefix(int b, int s, char *out, size_t len)
{
    snprintf(out, len, "%s%s - ", brand_prefix[b], style_names[s]);
}

/* the theme files of one group, sorted; count = how many */
static void read_group(const char *prefix)
{
    size_t pl = strlen(prefix);
    count = 0;
    name_skip = pl;
    DIR *dir = opendir(THEME_DIR);
    if (dir)
    {
        struct dirent *e;
        while (count < MAX_THEMES && (e = readdir(dir)))
        {
            size_t n = strlen(e->d_name);
            if (n < 5 || n - 4 >= sizeof names[0] || strcasecmp(e->d_name + n - 4, ".cfg")
                || strncmp(e->d_name, prefix, pl))
                continue;
            strmemccpy(names[count], e->d_name, n - 4 + 1);
            count++;
        }
        closedir(dir);
    }
    for (int a = 0; a < count; a++)
        for (int b = a + 1; b < count; b++)
            if (strcasecmp(names[a], names[b]) > 0)
            {
                char t[40];
                strcpy(t, names[a]); strcpy(names[a], names[b]); strcpy(names[b], t);
            }
}

/* which groups have at least one theme file on this iPod */
static bool have[BRANDS][4];
static void scan_groups(void)
{
    memset(have, 0, sizeof have);
    DIR *dir = opendir(THEME_DIR);
    if (!dir)
        return;
    struct dirent *e;
    while ((e = readdir(dir)))
    {
        size_t n = strlen(e->d_name);
        if (n < 5 || strcasecmp(e->d_name + n - 4, ".cfg"))
            continue;
        for (int b = 0; b < BRANDS; b++)
            for (int s = 0; s < 4; s++)
            {
                char p[24];
                group_prefix(b, s, p, sizeof p);
                if (!strncmp(e->d_name, p, strlen(p)))
                    have[b][s] = true;
            }
    }
    closedir(dir);
}

/* a plain one-of list: the index picked, or -1 for Back */
static const char *pick_items[4];
static int pick_choice;
static const char *pick_name_cb(int i, void *d, char *b, size_t l)
{ (void)d; (void)b; (void)l; return pick_items[i]; }
static int pick_action_cb(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        pick_choice = gui_synclist_get_sel_pos(lists);
        return ACTION_STD_CANCEL;
    }
    return action;
}
static int pick(const char *title, int n, int sel)
{
    struct simplelist_info info;
    simplelist_info_init(&info, (char *)title, n, NULL);
    info.get_name = pick_name_cb;
    info.action_callback = pick_action_cb;
    info.selection = sel;
    info.timeout = TIMEOUT_BLOCK;
    pick_choice = -1;
    simplelist_show_list(&info);
    return pick_choice;
}

/* brand, then style; open(prefix, title) for the group picked. Back from a
 * group's list comes back to its style list, and so on up. */
static void in_groups(const char *title, void (*open)(const char *prefix, const char *title))
{
    scan_groups();
    int bmap[BRANDS], nb = 0;
    for (int b = 0; b < BRANDS; b++)
        if (have[b][0] || have[b][1] || have[b][2] || have[b][3])
            bmap[nb++] = b;
    if (nb == 0)
    {
        splash(HZ * 2, "No themes on this iPod");
        return;
    }
    /* start on the brand and style of the theme in use, read from its skin's
     * name ("m1xtp-classic-red-white"), not from every theme file */
    static const char *const sbs_brand[BRANDS] = { "m1xtp-" };
    static const char *const sbs_style[4] = { "cassette-", "classic-", "modern-", "split-" };
    int cur_b = -1, cur_s = -1;
    for (int b = 0; b < BRANDS; b++)
    {
        size_t bl = strlen(sbs_brand[b]);
        if (strncmp(global_settings.sbs_file, sbs_brand[b], bl))
            continue;
        for (int s = 0; s < 4; s++)
            if (!strncmp(global_settings.sbs_file + bl, sbs_style[s], strlen(sbs_style[s])))
                cur_b = b, cur_s = s;
    }
    int bsel = 0;
    for (int i = 0; i < nb; i++)
        if (bmap[i] == cur_b)
            bsel = i;
    for (;;)
    {
        int b = bmap[0];
        if (nb > 1)
        {
            for (int i = 0; i < nb; i++)
                pick_items[i] = brand_names[bmap[i]];
            int c = pick(title, nb, bsel);
            if (c < 0)
                return;
            bsel = c;
            b = bmap[c];
        }
        int smap[4], ns = 0, ssel = 0;
        for (int s = 0; s < 4; s++)
            if (have[b][s])
            {
                if (b == cur_b && s == cur_s)
                    ssel = ns;
                smap[ns++] = s;
            }
        /* "M1-XTP Themes": a bare "M1-XTP" is the main menu's title, which the
         * headers show as the brand's word and droid */
        char stitle[32];
        if (nb > 1)
            snprintf(stitle, sizeof stitle, "%s %s", brand_names[b], title);
        else
            strmemccpy(stitle, title, sizeof stitle);
        for (;;)
        {
            for (int i = 0; i < ns; i++)
                pick_items[i] = style_names[smap[i]];
            int c = pick(stitle, ns, ssel);
            if (c < 0)
                break;
            ssel = c;
            char prefix[24], gtitle[32];
            group_prefix(b, smap[c], prefix, sizeof prefix);
            snprintf(gtitle, sizeof gtitle, "%s %s", brand_names[b], style_names[smap[c]]);
            open(prefix, gtitle);
        }
        if (nb == 1)
            return;
    }
}

/* ---------------------------------------------------------------- Themes */
static bool is_current(const char *name)
{
    char sbs[MAX_PATH], want[MAX_PATH];
    snprintf(want, sizeof want, WPS_DIR "/%s.sbs", global_settings.sbs_file);
    theme_sbs(name, sbs, sizeof sbs);
    return sbs[0] && !strcmp(sbs, want);
}

static int current_index;   /* in names[], or -1 */
static bool applied;        /* a colour was picked: open the list again in the new theme */
static const char *theme_name_cb(int i, void *d, char *b, size_t l)
{ (void)d; (void)b; (void)l; return names[i] + name_skip; }
static bool theme_ticked_cb(int i, void *d)
{ (void)d; return i == current_index; }
static int theme_action_cb(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        int i = gui_synclist_get_sel_pos(lists);
        splash(0, ID2P(LANG_WAIT));
        if (load_theme(names[i], true))
        {
            current_index = i;
            applied = true;
            splash(HZ, ID2P(LANG_SETTINGS_LOADED));
        }
        /* leave this list (it was laid out for the old theme) and open it
         * again, on the same colour, to try the next one */
        return ACTION_STD_CANCEL;
    }
    return action;
}
static void themes_open(const char *prefix, const char *title)
{
    read_group(prefix);
    current_index = -1;
    for (int i = 0; i < count && current_index < 0; i++)
        if (is_current(names[i]))
            current_index = i;
    do
    {
        applied = false;
        struct simplelist_info info;
        simplelist_info_init(&info, (char *)title, count, NULL);
        info.get_name = theme_name_cb;
        info.get_ticked = theme_ticked_cb;
        info.action_callback = theme_action_cb;
        info.selection = MAX(0, current_index);
        info.timeout = TIMEOUT_BLOCK;
        simplelist_show_list(&info);
    } while (applied);
}

void m1x_themes_menu(void)
{
    in_groups("Themes", themes_open);
}

/* ---------------------------------------------------------------- Night Theme */
static const char *name_cb(int i, void *d, char *b, size_t l)
{ (void)d; (void)b; (void)l; return i == 0 ? "Off" : names[i - 1] + name_skip; }

static bool ticked_cb(int i, void *d)
{
    (void)d;
    return i == 0 ? !global_settings.m1x_night_theme[0]
                  : !strcmp(names[i - 1], global_settings.m1x_night_theme);
}

static int action_cb(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        int i = gui_synclist_get_sel_pos(lists);
        if (i == 0)
        {
            /* back to the day theme now if the night one is showing */
            char night_sbs[MAX_PATH], want[MAX_PATH];
            theme_sbs(global_settings.m1x_night_theme, night_sbs, sizeof night_sbs);
            snprintf(want, sizeof want, WPS_DIR "/%s.sbs", global_settings.sbs_file);
            global_settings.m1x_night_theme[0] = '\0';
            last_period = -1;
            if (night_sbs[0] && !strcmp(night_sbs, want) && global_settings.m1x_day_theme[0])
                load_theme(global_settings.m1x_day_theme, true);
        }
        else
        {
            strmemccpy(global_settings.m1x_night_theme, names[i - 1],
                       sizeof global_settings.m1x_night_theme);
            last_period = -1;           /* applies at the next main menu */
        }
        settings_save();
        if (i > 0)
            splash(HZ * 2, "From 19:00 to 07:00");
        return ACTION_STD_CANCEL;
    }
    return action;
}

static void night_open(const char *prefix, const char *title)
{
    read_group(prefix);
    struct simplelist_info info;
    simplelist_info_init(&info, (char *)title, count + 1, NULL);
    info.get_name = name_cb;
    info.get_ticked = ticked_cb;
    info.action_callback = action_cb;
    info.selection = 0;
    for (int i = 0; i < count; i++)
        if (!strcmp(names[i], global_settings.m1x_night_theme))
            info.selection = i + 1;
    info.timeout = TIMEOUT_BLOCK;
    simplelist_show_list(&info);
}

void m1x_night_theme_menu(void)
{
    in_groups("Night Theme", night_open);
}

/* M1-XTP: M1-XTP Sync changed config.cfg while the iPod was plugged in (a theme
 * picked on the Mac, a settings restore, iPod Menus switches) and left this
 * marker. After USB the running firmware would keep its old settings in RAM
 * (and later write them back over the Mac's), so read the file again now. */
#define M1X_RELOAD_MARK "/.m1xtp/reload-settings"
void m1x_reload_from_mac(bool boot)
{
    if (!file_exists(M1X_RELOAD_MARK))
        return;
    remove(M1X_RELOAD_MARK);
    if (boot)       /* config.cfg was just read at start-up */
        return;
    settings_load_config(CONFIGFILE, true);
}
