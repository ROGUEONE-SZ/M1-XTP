/***************************************************************************
 * M1-XTP: This Album
 *
 * Hold Menu in Now Playing, then This Album: every song of the playing song's
 * album, by disc and track number, the playing song ticked and selected.
 *
 * The album is the songs that share its album and album artist in the
 * database (the artist when it has no album artist), so a compilation stays
 * whole and two albums with one name stay apart. A song without an album
 * shows the songs in its folder instead.
 *
 * Picking a song: when the queue is already this album (in any order), it
 * jumps there and the queue stays. Otherwise the album replaces the queue and
 * plays from that song, as Music > Albums does (shuffled when Shuffle is on).
 * Menu goes back with nothing changed.
 *
 * The list lives in memory borrowed for as long as it is shown.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "string-extra.h"
#include "m1x_album.h"
#include "playlist.h"
#include "settings.h"
#include "splash.h"
#include "action.h"
#include "list.h"
#include "core_alloc.h"
#include "filetypes.h"
#include "dir.h"
#include "kernel.h"
#ifdef HAVE_TAGCACHE
#include "tagcache.h"
#endif

#define ALBUM_MAX 200            /* a box set; an untagged folder of more shows its first 200 */
#define TITLE_LEN 72

struct song {
    char path[MAX_PATH];
    char title[TITLE_LEN];
    int16_t disc, track;
    int32_t ms;
};

static struct song *songs;
static int nsongs, playing, chosen;
static char title[TITLE_LEN];          /* the list's title: the album's name */

static bool tagged(const char *s)
{
    return s[0] && strcmp(s, "<Untagged>");
}

/* ---------------------------------------------------------------- the list */

static void add_title(struct song *s, const char *title)
{
    if (title && title[0] && strcmp(title, "<Untagged>"))
        strlcpy(s->title, title, sizeof s->title);
    else
    {   /* the file name without its folder and extension */
        const char *n = strrchr(s->path, '/');
        strlcpy(s->title, n ? n + 1 : s->path, sizeof s->title);
        char *dot = strrchr(s->title, '.');
        if (dot && dot != s->title)
            *dot = '\0';
    }
}

#ifdef HAVE_TAGCACHE
/* The folder the album lives in: the song's folder, or the one above it when the
 * song's folder is a disc of a set ("CD 2", "Disc2", "disk 1"). Ends in '/'. */
static void album_folder(const char *path, char *out, size_t len)
{
    strlcpy(out, path, len);
    char *slash = strrchr(out, '/');
    if (!slash) { out[0] = '\0'; return; }
    *slash = '\0';
    const char *last = strrchr(out, '/');
    last = last ? last + 1 : out;
    bool disc = !strncasecmp(last, "cd", 2) || !strncasecmp(last, "disc", 4) || !strncasecmp(last, "disk", 4);
    if (disc)
    {
        const char *n = last + (tolower((unsigned char)last[0]) == 'c' ? 2 : 4);
        while (*n == ' ' || *n == '_' || *n == '-') n++;
        disc = isdigit((unsigned char)*n);
    }
    if (disc && last != out)
        out[last - out - 1] = '\0';
    strlcat(out, "/", len);
}

static bool from_database(const char *path)
{
    long album, albumartist, artist;
    if (!tagcache_m1x_album_of(path, &album, &albumartist, &artist))
        return false;

    /* the song's own album and album artist, from its database entry */
    struct tagcache_search tcs;
    char buf[MAX_PATH];
    if (!tagcache_find_index(&tcs, path))
        return false;
    bool has_album = tagcache_retrieve(&tcs, tcs.idx_id, tag_album, title, sizeof title) && tagged(title);
    bool by_albumartist = tagcache_retrieve(&tcs, tcs.idx_id, tag_albumartist, buf, sizeof buf) && tagged(buf);
    tagcache_search_finish(&tcs);
    if (!has_album)
        return false;
    (void)albumartist; (void)artist;

    /* the album: songs with this album name that share its album artist, or (no album
     * artist) its artist, or that sit in its album folder. A soundtrack credits a
     * different singer on every song; its folder keeps it together. Two bands' albums
     * of the same name stay apart. */
    char folder[MAX_PATH];
    album_folder(path, folder, sizeof folder);
    size_t flen = strlen(folder);
    char mine[TITLE_LEN], theirs[TITLE_LEN];
    if (!tagcache_find_index(&tcs, path))
        return false;
    if (!tagcache_retrieve(&tcs, tcs.idx_id, by_albumartist ? tag_albumartist : tag_artist, mine, sizeof mine))
        mine[0] = '\0';
    tagcache_search_finish(&tcs);

    if (!tagcache_search(&tcs, tag_filename))
        return false;
    tagcache_search_add_filter(&tcs, tag_album, album);

    while (nsongs < ALBUM_MAX && tagcache_get_next(&tcs, buf, sizeof buf))
    {
        bool same = flen > 1 && !strncmp(buf, folder, flen);
        if (!same && mine[0])
            same = tagcache_retrieve(&tcs, tcs.idx_id, by_albumartist ? tag_albumartist : tag_artist,
                                     theirs, sizeof theirs) && !strcmp(theirs, mine);
        if (!same)
            continue;
        struct song *s = &songs[nsongs++];
        strlcpy(s->path, buf, sizeof s->path);
        s->disc  = tagcache_get_numeric(&tcs, tag_discnumber);
        s->track = tagcache_get_numeric(&tcs, tag_tracknumber);
        s->ms    = tagcache_get_numeric(&tcs, tag_length);
        char title[TITLE_LEN];
        add_title(s, tagcache_retrieve(&tcs, tcs.idx_id, tag_title, title, sizeof title) ? title : NULL);
        if ((nsongs & 15) == 0)
            yield();
    }
    tagcache_search_finish(&tcs);
    return nsongs > 0;
}
#endif

static void from_folder(const char *path)
{
    char dir[MAX_PATH];
    strlcpy(dir, path, sizeof dir);
    char *slash = strrchr(dir, '/');
    if (!slash)
        return;
    *slash = '\0';

    DIR *d = opendir(dir[0] ? dir : "/");
    if (!d)
        return;
    struct dirent *e;
    while (nsongs < ALBUM_MAX && (e = readdir(d)))
    {
        if (e->d_name[0] == '.')
            continue;
        struct dirinfo info = dir_get_info(d, e);
        if (info.attribute & ATTR_DIRECTORY)
            continue;
        if ((filetype_get_attr(e->d_name) & FILE_ATTR_MASK) != FILE_ATTR_AUDIO)
            continue;
        struct song *s = &songs[nsongs];
        if (strlen(dir) + 1 + strlen(e->d_name) >= sizeof s->path)
            continue;                                /* too long to play: left out */
        nsongs++;
        strcpy(s->path, dir);
        strcat(s->path, "/");
        strcat(s->path, e->d_name);
        s->disc = s->track = 0;
        s->ms = 0;
        add_title(s, NULL);
    }
    closedir(d);
}

static int by_track(const void *a, const void *b)
{
    const struct song *x = a, *y = b;
    if (x->disc != y->disc)
        return x->disc - y->disc;
    if (x->track != y->track)
        return x->track - y->track;
    return strcasecmp(x->path, y->path);
}

/* ---------------------------------------------------------------- the screen */

static const char *name_cb(int i, void *data, char *buf, size_t len)
{
    (void)data;
    const struct song *s = &songs[i];
    char num[8] = "";
    if (s->track > 0)
        snprintf(num, sizeof num, "%d. ", s->track);
    if (s->ms > 0)
        snprintf(buf, len, "%s%s  %ld:%02ld", num, s->title,
                 (long)(s->ms / 60000), (long)(s->ms / 1000 % 60));
    else
        snprintf(buf, len, "%s%s", num, s->title);
    return buf;
}

static bool ticked_cb(int i, void *data)
{
    (void)data;
    return i == playing;
}

static int action_cb(int action, struct gui_synclist *lists)
{
    if (action == ACTION_STD_OK)
    {
        chosen = gui_synclist_get_sel_pos(lists);
        return ACTION_STD_CANCEL;
    }
    return action;
}

/* ---------------------------------------------------------------- playing */

static void play(int i)
{
    /* the queue is this album already: jump, keeping its order and Up Next */
    int amount = playlist_amount();
    if (amount == nsongs)
    {
        int at = -1;
        bool same = true;
        struct playlist_track_info info;
        for (int k = 0; k < amount && same; k++)
        {
            same = false;
            if (playlist_get_track_info(NULL, k, &info) < 0)
                break;
            for (int j = 0; j < nsongs; j++)
                if (!strcmp(info.filename, songs[j].path))
                {
                    same = true;
                    if (j == i)
                        at = k;
                    break;
                }
        }
        if (same && at >= 0)
        {
            playlist_start(at, 0, 0);
            return;
        }
    }

    /* otherwise the album, from this song */
    struct playlist_insert_context context;
    if (playlist_create(NULL, NULL) < 0
        || playlist_insert_context_create(NULL, &context, PLAYLIST_INSERT_LAST, false, false) < 0)
    {
        splash(HZ*2, "Couldn't play this album");
        return;
    }
    for (int k = 0; k < nsongs; k++)
        if (playlist_insert_context_add(&context, songs[k].path) < 0)
            break;
    playlist_insert_context_release(&context);

    int start = i;
    if (global_settings.playlist_shuffle)
        start = playlist_shuffle(current_tick, i);
    playlist_start(start, 0, 0);
}

int m1x_this_album(void)
{
    /* the song Now Playing shows: the queue's current one ("5 of 6") */
    static char now[MAX_PATH];
    struct playlist_track_info pti;
    int at = playlist_get_display_index() - 1;
    if (playlist_amount() <= 0 || at < 0 || playlist_get_track_info(NULL, at, &pti) < 0 || !pti.filename[0])
    {
        splash(HZ, "Nothing is playing");
        return 0;
    }
    strlcpy(now, pti.filename, sizeof now);

    int h = core_alloc((size_t)ALBUM_MAX * sizeof(struct song));
    if (h <= 0)
    {
        splash(HZ*2, "Not enough memory for the album");
        return 0;
    }
    core_pin(h);
    songs = core_get_data_pinned(h);
    nsongs = 0;

    bool found = false;
#ifdef HAVE_TAGCACHE
    if (tagcache_is_usable())
        found = from_database(now);
#endif
    if (!found)
    {   /* no album tag (or no database yet): the songs in its folder */
        nsongs = 0;
        strlcpy(title, "This Album", sizeof title);
        from_folder(now);
    }

    if (nsongs == 0)
        splash(HZ*2, "This song's album isn't in the music library");
    else
    {
        qsort(songs, nsongs, sizeof *songs, by_track);
        playing = 0;
        for (int k = 0; k < nsongs; k++)
            if (!strcmp(songs[k].path, now))
                playing = k;

        struct simplelist_info info;
        simplelist_info_init(&info, title, nsongs, NULL);
        info.get_name = name_cb;
        info.get_ticked = ticked_cb;
        info.action_callback = action_cb;
        info.selection = playing;
        info.timeout = TIMEOUT_BLOCK;
        chosen = -1;
        simplelist_show_list(&info);
        if (chosen >= 0)
            play(chosen);
    }

    core_unpin(h);
    core_free(h);
    songs = NULL;
    return 0;
}
