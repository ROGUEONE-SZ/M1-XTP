/***************************************************************************
 * M1-XTP: delete an album or a song on the iPod itself
 *
 * Long-press the centre button on an album (Albums, Artists, Album Flow) or a
 * song (any song list, Now Playing) for "Delete Album" / "Delete Song".
 * Only shown when "m1x_allow_delete: on" is in the config (off by default;
 * the Mac app's menu builder switches it).
 *
 * A confirmation list comes first, with "No" selected. Then the song files
 * are deleted, the database forgets them at once (on disk and in RAM), cover
 * images are removed from folders left without music, empty folders go, and
 * each deleted path is appended to /.m1xtp/removed-on-ipod.txt so M1-XTP Sync
 * adds it to the "removed by you" list and never puts it back unasked.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "settings.h"
#include "action.h"
#include "file.h"
#include "dir.h"
#include "filetypes.h"
#include "splash.h"
#include "string-extra.h"
#include "pathfuncs.h"
#include "rbpaths.h"
#include "gui/list.h"
#include "tagcache.h"
#include "tagtree.h"
#include "tree.h"
#include "core_alloc.h"
#include "audio.h"
#include "playlist.h"
#include "metadata.h"
#include <stdio.h>
#include "m1x_delete.h"
#include "m1x_busy.h"

#define M1X_LOG_DIR  "/.m1xtp"
#define M1X_LOG_FILE "/.m1xtp/removed-on-ipod.txt"
/* Album Flow (PictureFlow) keeps its own album list; removing it makes Album Flow rebuild it */
#define PF_ALBUM_INDEX PLUGIN_DEMOS_DATA_DIR "/pictureflow/pictureflow_album.idx"

static const char * const cover_names[] = {
    "cover.jpg", "cover.jpeg", "cover.png", "cover.bmp", "folder.jpg", "folder.jpeg",
    "folder.png", "folder.bmp", "front.jpg", "front.png", "albumart.jpg", "albumartsmall.jpg",
};

bool m1x_delete_allowed(void)
{
    return global_settings.m1x_allow_delete;
}

/* ---- confirmation: a card (m1x_busy.c) ---- */

bool m1x_confirm_delete(const char *what, const char *name, int songs)
{
    static char title[MAX_PATH];
    static char yes[48];

    snprintf(title, sizeof title, "Delete %s?", name && *name ? name : what);
    if (songs > 1)
        snprintf(yes, sizeof yes, "Yes, delete %d songs", songs);
    else
        strlcpy(yes, "Yes, delete", sizeof yes);
    return m1x_confirm_ex(title, songs > 1 ? "The songs are removed from the iPod. The Mac won't copy them back unless you ask."
                                            : "The song is removed from the iPod. The Mac won't copy it back unless you ask.", yes);
}

/* "<title>" as a card: the safe button first; "Yes, delete 3 songs" becomes
 * a red "Delete 3 songs" under Keep. True only for the action. */
bool m1x_confirm_ex(const char *title, const char *detail, const char *yes)
{
    char action[48];
    const char *a = yes;
    if (!strncmp(a, "Yes, ", 5))
        a += 5;
    strlcpy(action, a, sizeof action);
    if (action[0] >= 'a' && action[0] <= 'z')
        action[0] -= 'a' - 'A';
    bool destructive = !strncasecmp(action, "Delete", 6);
    return m1x_card(title, detail, action, destructive ? "Keep" : "Cancel",
                     destructive, false, 0, 0) == 1;
}

bool m1x_confirm(const char *title, const char *yes)
{
    return m1x_confirm_ex(title, NULL, yes);
}

/* ---- the deletion itself ---- */

static void log_removed(const char *path)
{
    mkdir(M1X_LOG_DIR);
    int fd = open(M1X_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        return;
    fdprintf(fd, "%s\n", path);
    close(fd);
}

static bool is_cover(const char *name)
{
    for (size_t i = 0; i < ARRAYLEN(cover_names); i++)
        if (!strcasecmp(name, cover_names[i]))
            return true;
    /* the ready-sized covers M1-XTP Sync writes: cover.<W>x<H>.jpg */
    if (!strncasecmp(name, "cover.", 6))
    {
        const char *p = name + 6;
        int w = 0, h = 0;
        while (*p >= '0' && *p <= '9') { p++; w++; }
        if (w && (*p == 'x' || *p == 'X'))
        {
            p++;
            while (*p >= '0' && *p <= '9') { p++; h++; }
            if (h && !strcasecmp(p, ".jpg"))
                return true;
        }
    }
    return false;
}

/* true if the folder still holds a song (or anything that isn't a cover or Finder litter) */
static bool folder_still_used(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d)
        return true;
    bool used = false;
    struct dirent *e;
    while (!used && (e = readdir(d)) != NULL)
    {
        const char *n = (const char *)e->d_name;
        if (!strcmp(n, ".") || !strcmp(n, ".."))
            continue;
        if (is_cover(n) || !strncmp(n, "._", 2) || !strcmp(n, ".DS_Store"))
            continue;
        used = true;
    }
    closedir(d);
    return used;
}

/* removes the covers and the folder once it holds no music; then its parents, up to /Music */
static void tidy_folder(const char *file)
{
    char dir[MAX_PATH];
    strlcpy(dir, file, sizeof dir);

    for (int depth = 0; depth < 4; depth++)
    {
        char *slash = strrchr(dir, '/');
        if (!slash || slash == dir)
            return;
        *slash = '\0';                       /* dir is now the folder */
        if (!strcasecmp(dir, "/Music") || !strncmp(dir, "/.", 2))
            return;
        if (folder_still_used(dir))
            return;

        DIR *d = opendir(dir);
        if (d)
        {
            struct dirent *e;
            char path[MAX_PATH];
            while ((e = readdir(d)) != NULL)
            {
                const char *n = (const char *)e->d_name;
                if (!strcmp(n, ".") || !strcmp(n, ".."))
                    continue;
                if (path_append(path, dir, n, sizeof path) >= sizeof path)
                    continue;   /* too long to be ours */
                remove(path);
            }
            closedir(d);
        }
        if (rmdir(dir) < 0)
            return;
    }
}

int m1x_delete_song_file(const char *path)
{
    if (!path || path[0] != '/' || !strncmp(path, "/.", 2))
        return -1;                                     /* never inside .rockbox or .m1xtp */
    if ((filetype_get_attr(path) & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
        return -1;                                     /* songs only */
#ifdef HAVE_TAGCACHE
    /* the library being checked or saved: the database files are being
     * rewritten, a delete now could damage them; try again in a moment */
    if (tagcache_m1x_locked())
        return -1;
    long idx = tagcache_m1x_find(path);   /* found while the file still exists */
#endif
    if (remove(path) < 0)
        return -1;                         /* still there: still in the lists */
#ifdef HAVE_TAGCACHE
    tagcache_m1x_forget_idx(idx);         /* gone from the lists at once */
#endif
    {   /* its lyrics (<song>.lrc / .txt beside it) go with it */
        char lyr[MAX_PATH];
        const char *dot = strrchr(path, '.');
        size_t stem = dot ? (size_t)(dot - path) : strlen(path);
        if (stem + 5 <= sizeof lyr)
        {
            memcpy(lyr, path, stem);
            strcpy(lyr + stem, ".lrc"); remove(lyr);
            strcpy(lyr + stem, ".txt"); remove(lyr);
        }
    }
    remove(PF_ALBUM_INDEX);   /* Album Flow rebuilds its album list next time */
    log_removed(path);
    tidy_folder(path);
    return 0;
}

/* ---- an album from the Music lists (Albums, Artists, Genres) ---- */

static char *collect_buf;
static int collect_count, collect_cap;

static bool count_cb(const char *file)
{
    if (file)
        collect_count++;
    return true;
}

static bool store_cb(const char *file)
{
    if (!file)
        return true;
    if (collect_count >= collect_cap)
        return false;
    strlcpy(collect_buf + collect_count * MAX_PATH, file, MAX_PATH);
    collect_count++;
    return true;
}

int m1x_delete_selected_album(void)
{
#ifdef HAVE_TAGCACHE
    struct tree_context *tc = tree_get_context();
    struct tagcache_search tcs;
    static char name[MAX_PATH];
    static char fbuf[MAX_PATH];

    if (!tagtree_m1x_selected_is_album(tc))
        return -1;
    if (!tagtree_get_entry_name(tc, tc->selected_item, name, sizeof name))
        name[0] = '\0';

    collect_count = 0;
    if (!tagtree_entries_iterate(&tcs, count_cb, fbuf, sizeof fbuf) || collect_count == 0)
        return -1;
    int n = collect_count;
    if (n > 500)
    {   /* an "album" of hundreds of untagged songs: not one press */
        splash(HZ*2, "Too many songs to delete at once");
        return -1;
    }
    if (tagcache_m1x_locked())
    {
        splash(HZ*2, "The music library is updating. Try again in a minute");
        return -1;
    }
    if (!m1x_confirm_delete("this album", name, n))
        return 0;

    m1x_reserve_lend();   /* the list goes there, not into the music buffer */
    int h = core_alloc((size_t)n * MAX_PATH);
    if (h <= 0)
    {
        m1x_reserve_take_back();
        splash(HZ*2, "Not enough memory");
        return -1;
    }
    core_pin(h);
    collect_buf = core_get_data_pinned(h);
    collect_cap = n;
    collect_count = 0;
    tagtree_entries_iterate(&tcs, store_cb, fbuf, sizeof fbuf);

    int done = 0;
    cpu_boost(true);
    for (int i = 0; i < collect_count; i++)
    {
        splash_progress(i, collect_count, "Deleting… %d of %d", i + 1, collect_count);
        if (m1x_delete_song_file(collect_buf + i * MAX_PATH) == 0)
            done++;
    }
    cpu_boost(false);
    core_unpin(h);
    core_free(h);
    m1x_reserve_take_back();
    collect_buf = NULL;
    splashf(HZ, "Deleted %d song%s", done, done == 1 ? "" : "s");
    return done;
#else
    return -1;
#endif
}

int m1x_delete_selected_song(void)
{
#ifdef HAVE_TAGCACHE
    struct tree_context *tc = tree_get_context();
    static char path[MAX_PATH];
    static char title[MAX_PATH];
    if (tagtree_get_attr(tc) != FILE_ATTR_AUDIO || tagtree_get_filename(tc, path, sizeof path) < 0)
        return -1;
    if (!tagtree_get_entry_name(tc, tc->selected_item, title, sizeof title))
        title[0] = '\0';
    if (!m1x_confirm_delete("this song", title, 1))
        return 0;
    if (m1x_delete_song_file(path) != 0)
    {
        splash(HZ*2, "Couldn't delete it");
        return -1;
    }
    splash(HZ, "Deleted");
    return 1;
#else
    return -1;
#endif
}

/* ---- Now Playing: "Delete This Song" ---- */

int m1x_delete_playing_song(void)
{
    static char path[MAX_PATH];
    static char title[MAX_PATH];
    struct mp3entry *id3 = audio_current_track();
    if (!id3 || !id3->path[0])
        return -1;
    strlcpy(path, id3->path, sizeof path);
    if (id3->title && id3->title[0])
        strlcpy(title, id3->title, sizeof title);
    else
    {
        const char *base = strrchr(path, '/');
        strlcpy(title, base ? base + 1 : path, sizeof title);
    }
    if (!m1x_confirm_delete("this song", title, 1))
        return 0;

    /* move on first, so the song isn't playing when it goes */
    struct playlist_info *pl = playlist_get_current();
    int index = pl->index;
    bool moved = false;
    if (playlist_amount() > 1)
    {
        audio_next();
        for (int i = 0; i < 30 && !moved; i++)
        {
            sleep(HZ/10);
            struct mp3entry *now = audio_current_track();
            moved = now && strcmp(now->path, path) != 0;
        }
    }
    if (!moved)
        audio_stop();

    struct playlist_track_info info;
    if (playlist_get_track_info(pl, index, &info) == 0 && !strcmp(info.filename, path))
        playlist_delete(pl, index);

    int rc = -1;
    for (int tries = 0; tries < 10 && rc != 0; tries++)
    {
        rc = m1x_delete_song_file(path);
        if (rc != 0)
            sleep(HZ/5);   /* the old song may still be closing */
    }
    splash(HZ, rc == 0 ? "Deleted" : "Couldn't delete it");
    return rc == 0 ? 1 : -1;
}
