/***************************************************************************
 * M1-XTP Name That Tune: a clip of a random song from the library, then the
 * title to pick from four (the right one and three other titles, never the
 * same title twice). Ten rounds; the score and the best streak are kept per
 * difficulty and per song pool.
 *
 * Whatever was playing is paused: the playlist (in its play order), the song
 * and the position are saved first and put back afterwards.
 *
 * Easy: 10 s from the start of the song. Normal: 5 s from a random point.
 * Hard: 2 s from a random point. Pick from: Whole Library, Current Artist,
 * Top Rated (rated 3 stars or more).
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "plugin.h"
#include "lib/m1x_game.h"

#define GAME "tune"
#define ROUNDS 10
#define SAVED_PLAYLIST "/.m1xtp/tune-resume.m3u8"

static const char * const diff_l[] = { "Easy", "Normal", "Hard" };
static const char * const pool_l[] = { "Whole Library", "Current Artist", "Top Rated" };
static struct rg_option opts[] = {
    { "difficulty", "Difficulty", diff_l, 3, 1 },
    { "pool", "Pick from", pool_l, 3, 0 },
};
static const int clip_s[] = { 10, 5, 2 };

static struct { int32_t idx, len_ms; } *pool;   /* database entries and their lengths */
static int npool, pool_cap;
static char artist[128];          /* the current artist, when there was one */

/* the playback that was going on before the game */
static struct {
    bool saved;
    int status, index;
    unsigned long elapsed;
} before;

static void slot(char *buf, int n) { rb->snprintf(buf, n, "d%dp%d", opts[0].value, opts[1].value); }

static void detail(char *buf, int n)
{
    char s[12], k[24];
    slot(s, sizeof s);
    rb->snprintf(k, sizeof k, "streak.%s", s);
    int b = rg_best(GAME, s), st = rg_get(GAME, k, 0);
    if (b > 0)
        rb->snprintf(buf, n, "Best: %d of %d. Best streak: %d.", b, ROUNDS, st);
    else
        rb->strlcpy(buf, "Best: no score yet", n);
}

/* ---- the playback before and after ---- */

static void save_playback(void)
{
    before.saved = false;
    before.status = rb->audio_status();
    int amount = rb->playlist_amount();
    if (!(before.status & AUDIO_STATUS_PLAY) || amount <= 0)
        return;
    struct mp3entry *id3 = rb->audio_current_track();
    before.elapsed = id3 ? id3->elapsed : 0;
    if (id3 && id3->artist)
        rb->strlcpy(artist, id3->artist, sizeof artist);
    rb->playlist_get_resume_info(&before.index);
    rb->audio_pause();
    rb->mkdir("/.m1xtp");
    int fd = rb->open(SAVED_PLAYLIST, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return;
    struct playlist_track_info info;
    for (int i = 0; i < amount; i++)
    {
        if (rb->playlist_get_track_info(NULL, i, &info) < 0)
            break;
        rb->fdprintf(fd, "%s\n", info.filename);
        if ((i & 63) == 63)
            rb->m1x_busy_now("Saving what was playing", NULL, i, amount);
    }
    rb->close(fd);
    before.saved = true;
}

static void restore_playback(void)
{
    rb->audio_stop();
    if (!before.saved)
        return;
    rb->playlist_create(NULL, NULL);
    rb->playlist_insert_playlist(NULL, SAVED_PLAYLIST, PLAYLIST_INSERT_LAST, false);
    rb->playlist_start(before.index, before.elapsed, 0);
    /* playing before: it plays on; paused before: it stays paused */
    long until = *rb->current_tick + HZ * 2;
    while (!(rb->audio_status() & AUDIO_STATUS_PLAY) && TIME_BEFORE(*rb->current_tick, until))
        rb->sleep(HZ / 20);
    if (before.status & AUDIO_STATUS_PAUSE)
        rb->audio_pause();            /* it was paused before the game */
    before.saved = false;
}

/* ---- the song pool ---- */

static bool build_pool(void)
{
    struct tagcache_search tcs;
    char buf[MAX_PATH];
    npool = 0;
    int mode = opts[1].value;
    if (mode == 1 && !*artist)
        mode = 0;                 /* nothing was playing: the whole library */
    if (!rb->tagcache_search(&tcs, tag_filename))
        return false;
    while (npool < pool_cap && rb->tagcache_get_next(&tcs, buf, sizeof buf))
    {
        if (mode == 2 && rb->tagcache_get_numeric(&tcs, tag_rating) < 6)
            continue;
        if (mode == 1)
        {
            char a[128];
            if (!rb->tagcache_retrieve(&tcs, tcs.idx_id, tag_artist, a, sizeof a) ||
                rb->strcasecmp(a, artist))
                continue;
        }
        pool[npool].idx = tcs.idx_id;
        pool[npool].len_ms = rb->tagcache_get_numeric(&tcs, tag_length);
        npool++;
    }
    rb->tagcache_search_finish(&tcs);
    return npool >= 4;
}

/* the title (and the file) of one entry */
static bool entry_info(int32_t idx, char *title, int tn, char *file, int fn)
{
    struct tagcache_search tcs;
    if (!rb->tagcache_search(&tcs, tag_filename))
        return false;
    bool ok = rb->tagcache_retrieve(&tcs, idx, tag_title, title, tn);
    if (ok && file)
        ok = rb->tagcache_retrieve(&tcs, idx, tag_filename, file, fn);
    rb->tagcache_search_finish(&tcs);
    return ok && *title;
}

/* ---- one round ---- */

static char titles[4][96];
static int right;

/* the song, and three other titles (never the same title twice) */
static bool pick_round(char *file, int fn, long *len_ms)
{
    for (int tries = 0; tries < 20; tries++)
    {
        int p = rb->rand() % npool;
        right = rb->rand() % 4;
        if (!entry_info(pool[p].idx, titles[right], sizeof titles[0], file, fn))
            continue;
        *len_ms = pool[p].len_ms;
        int order[4], n = 0;
        for (int i = 0; i < 4; i++)
            if (i != right)
                order[n++] = i;
        int filled = 0;               /* wrong titles so far */
        for (int guard = 0; filled < 3 && guard < 200; guard++)
        {
            char t[96];
            if (!entry_info(pool[rb->rand() % npool].idx, t, sizeof t, NULL, 0))
                continue;
            bool dup = !rb->strcasecmp(t, titles[right]);
            for (int j = 0; j < filled && !dup; j++)
                dup = !rb->strcasecmp(t, titles[order[j]]);
            if (dup)
                continue;
            rb->strlcpy(titles[order[filled]], t, sizeof titles[0]);
            filled++;
        }
        if (filled == 3)
            return true;
    }
    return false;
}

static void draw_listen(int round, int score, int left_tenths, int frame)
{
    char s[32];
    rb->lcd_set_background(rg.bg);
    rb->lcd_clear_display();
    rb->lcd_set_foreground(rg.dim);
    rb->snprintf(s, sizeof s, "Round %d of %d", round, ROUNDS);
    rb->lcd_setfont(FONT_UI);
    rb->lcd_set_drawmode(DRMODE_FG);
    rb->lcd_putsxy(10, 8, s);
    rb->snprintf(s, sizeof s, "Score %d", score);
    int w;
    rb->lcd_getstringsize(s, &w, NULL);
    rb->lcd_set_foreground(rg.fg);
    rb->lcd_putsxy(LCD_WIDTH - w - 10, 8, s);
    rb->lcd_set_drawmode(DRMODE_SOLID);
    /* the droid listens, looking from side to side */
    int hw = 150, cx = LCD_WIDTH / 2, hy = 58;
    static const int looks[] = { 0, 1, 1, 0, -1, -1 };
    rg_droid_head(cx, hy, hw, RG_MOOD_NORMAL, looks[(frame / 6) % 6]);
    rb->lcd_set_foreground(rg.fg);
    rg_text_centre(cx, 150, "Listen...");
    /* the clip's time, as a bar */
    int bw = 200, bx0 = cx - bw / 2;
    rb->lcd_set_foreground(rg.line);
    rg_rbox(bx0, 182, bw, 8, 4);
    rb->lcd_set_foreground(rg.acc);
    int total = clip_s[opts[0].value] * 10;
    int fill = bw * (total - left_tenths) / MAX(total, 1);
    if (fill > 7)
        rg_rbox(bx0, 182, fill, 8, 4);
    rb->lcd_set_foreground(rg.dim);
    rg_text_centre(cx, 204, "Select to answer now");
    rb->lcd_update();
}

static void draw_result(bool ok, const char *title)
{
    rb->lcd_set_background(rg.bg);
    rb->lcd_clear_display();
    rg_droid_head(LCD_WIDTH / 2, 50, 130, ok ? RG_MOOD_HAPPY : RG_MOOD_DIM, 0);
    rb->lcd_set_foreground(ok ? rg.acc : rg.fg);
    rg_text_centre(LCD_WIDTH / 2, 140, ok ? "Right!" : "Not this time. It was:");
    if (!ok)
    {
        rb->lcd_set_foreground(rg.fg);
        char t[40];
        rb->strlcpy(t, title, sizeof t);
        if (rb->strlen(title) > 36)
            rb->strcpy(t + 33, "...");
        rg_text_centre(LCD_WIDTH / 2, 166, t);
    }
    rb->lcd_update();
}

/* plays the clip and waits; returns 0 to answer, -1 quit, -2 USB */
static int listen(int round, int score, const char *file, long len_ms)
{
    long start = 0;
    if (opts[0].value > 0 && len_ms > 20000)
        start = (len_ms / 10) + rb->rand() % (len_ms * 6 / 10);
    rb->playlist_create(NULL, NULL);
    rb->playlist_insert_track(NULL, file, PLAYLIST_INSERT_LAST, false, true);
    rb->playlist_start(0, start, 0);
    /* the clip's time starts when the sound does */
    long wait_until = *rb->current_tick + HZ * 3;
    while (TIME_BEFORE(*rb->current_tick, wait_until))
    {
        struct mp3entry *id3 = rb->audio_current_track();
        if ((rb->audio_status() & AUDIO_STATUS_PLAY) && id3 &&
            id3->elapsed > (unsigned long)start + 50)
            break;
        rb->sleep(HZ / 25);
    }
    long end = *rb->current_tick + clip_s[opts[0].value] * HZ;
    int frame = 0;
    while (TIME_BEFORE(*rb->current_tick, end))
    {
        draw_listen(round, score, (end - *rb->current_tick) * 10 / HZ, frame++);
        long b = rb->button_get_w_tmo(HZ / 10);
        if (b == (BUTTON_SELECT | BUTTON_REL))
            break;
        if (b == (BUTTON_MENU | BUTTON_REL))
        {
            rb->audio_pause();
            bool usb;
            rg_screen_end();
            bool resume = rg_pause(&usb);
            rg_screen_begin();
            if (usb) return -2;
            if (!resume) return -1;
            rb->audio_resume();
            end += HZ;            /* a moment back for the pause */
        }
        else if (rb->default_event_handler(b) == SYS_USB_CONNECTED)
            return -2;
    }
    rb->audio_pause();
    return 0;
}

/* one game: returns the score, -1 quit, -2 USB; *streak the best streak */
static int play(int *streak)
{
    int score = 0, run = 0;
    *streak = 0;
    char file[MAX_PATH];
    for (int round = 1; round <= ROUNDS; round++)
    {
        long len_ms = 0;
        if (!pick_round(file, sizeof file, &len_ms))
            return score;
        rg_screen_begin();
        int r = listen(round, score, file, len_ms);
        rg_screen_end();
        if (r < 0)
            return r;
        const char *labels[4] = { titles[0], titles[1], titles[2], titles[3] };
        char d[24];
        rb->snprintf(d, sizeof d, "Round %d of %d", round, ROUNDS);
        int pick;
        while (true)
        {
            pick = rb->m1x_card_list("Which song was it?", d, labels, 4, 0, -1);
            if (pick != -1)
                break;
            bool usb;                 /* Menu on the answers: the pause card */
            bool resume = rg_pause(&usb);
            if (usb) return -2;
            if (!resume) return -1;
        }
        if (pick == -2)
            return -2;
        bool ok = pick == right;
        if (ok)
        {
            score++;
            run++;
            *streak = MAX(*streak, run);
        }
        else
            run = 0;
        rg_screen_begin();
        draw_result(ok, titles[right]);
        rb->sleep(ok ? HZ : HZ * 2);
        rg_screen_end();
    }
    return score;
}

enum plugin_status plugin_start(const void *parameter)
{
    (void)parameter;
    rg_init();
    size_t size;
    pool = rb->plugin_get_buffer(&size);
    pool_cap = size / sizeof(*pool);
    bool usb = false;
    artist[0] = 0;
    save_playback();
    while (!usb && rg_start_card("Name That Tune", GAME, opts, 2, detail, &usb))
    {
        if (!build_pool())
        {
            static const char * const ok[] = { "OK" };
            int r = rb->m1x_card_list("Not enough songs",
                opts[1].value == 1 ? "Play a song first, or pick another pool."
                                   : "Name That Tune needs at least 4 songs in this pool.",
                ok, 1, 0, -1);
            if (r == -2) usb = true;
            continue;
        }
        bool again = true;
        while (again && !usb)
        {
            int streak;
            int s = play(&streak);
            rb->audio_stop();
            if (s == -2) { usb = true; break; }
            if (s == -1) break;
            char sl[12], k[24], d[64];
            slot(sl, sizeof sl);
            bool best = rg_submit(GAME, sl, s);
            rb->snprintf(k, sizeof k, "streak.%s", sl);
            if (streak > rg_get(GAME, k, 0))
            {
                rg_set(GAME, k, streak);
                rg_save();
            }
            rb->snprintf(d, sizeof d, "%d of %d right. Best streak %d.%s", s, ROUNDS, streak,
                         best ? " A new best!" : "");
            again = rg_play_again(d, &usb);
        }
    }
    if (!usb)
        restore_playback();
    rg_save();
    return usb ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
}
