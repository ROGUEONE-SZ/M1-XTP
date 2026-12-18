/***************************************************************************
 * M1-XTP Now Playing modes
 * The centre button goes view -> Scrub -> Rating -> next view. Scrub: the wheel
 * moves through the song. Rating: the wheel sets 0-5 droids. Holding the centre
 * button shows the song's lyrics (a .lrc or .txt file beside it, same name), which
 * the wheel scrolls. Scrub and Rating go back to the view after 5 s untouched.
 * Lyrics: 8 KB of lines, read line by line; [tag:...] lines dropped, long lines
 * wrapped at word breaks. Timed lyrics (.lrc) follow the song: the line being
 * sung sits second from the top and the skin lights it (%rk); scrolling with
 * the wheel stops the following for 4 s.
 ****************************************************************************/
#include <string.h>
#include "config.h"
#include "string-extra.h"
#include "system.h"
#include "file.h"
#include "audio.h"
#include "settings.h"
#include "metadata.h"
#include "tagcache.h"
#include "misc.h"
#include "kernel.h"
#include "m1x_np.h"

int m1x_np_mode;

#define LYR_BUF   8192
#define LYR_LINES 400
#define LYR_WRAP  36          /* characters: about the lyric viewport's width */
#define LYR_NONE  0xFFFF      /* a line with no time */
static char lyr_buf[LYR_BUF];
static unsigned short lyr_line[LYR_LINES];
/* timed lyrics (.lrc): each line's time in tenths of a second, and the first
 * screen line of the lyric line it belongs to (long lines wrap) */
static unsigned short lyr_time[LYR_LINES];
static unsigned short lyr_group[LYR_LINES];
static int lyr_count, lyr_top;
static bool lyr_timed;
static long lyr_scrolled;              /* the wheel scrolled: stop following for a while */
static char lyr_song[MAX_PATH];

static bool open_beside(const char *song, const char *ext, int *fd)
{
    char path[MAX_PATH];
    strlcpy(path, song, sizeof path);
    char *dot = strrchr(path, '.');
    char *slash = strrchr(path, '/');
    if (!dot || (slash && dot < slash))
        return false;
    strlcpy(dot, ext, sizeof path - (dot - path));
    *fd = open(path, O_RDONLY);
    return *fd >= 0;
}

/* "[mm:ss.xx]" -> tenths of a second, or -1 */
static int lrc_time(const char *s, int len)
{
    int m = 0, sec = 0, frac = 0, k = 1, digits = 0;
    if (len < 6 || s[0] != '[')
        return -1;
    while (k < len && s[k] >= '0' && s[k] <= '9') { m = m * 10 + s[k++] - '0'; digits++; }
    if (!digits || k >= len || s[k++] != ':')
        return -1;
    digits = 0;
    while (k < len && s[k] >= '0' && s[k] <= '9') { sec = sec * 10 + s[k++] - '0'; digits++; }
    if (!digits)
        return -1;
    if (k < len && (s[k] == '.' || s[k] == ':'))
    {
        k++;
        if (k < len && s[k] >= '0' && s[k] <= '9')
            frac = s[k] - '0';
    }
    long t = (m * 60L + sec) * 10 + frac;
    return t >= LYR_NONE ? LYR_NONE - 1 : (int)t;
}

/* add one line from the file: drop leading [..] tags (keeping the first time);
 * a line of only tags is skipped */
static int add_line(char *out, int pos, const char *s, int len, bool lrc)
{
    int t = -1;
    if (lrc)
    {
        bool tagged = false;
        while (len > 0 && *s == '[')
        {
            const char *e = memchr(s, ']', len);
            if (!e)
                break;
            if (t < 0)
                t = lrc_time(s, e + 1 - s);
            len -= e + 1 - s; s = e + 1; tagged = true;
        }
        if (tagged && len == 0)
            return pos;                   /* metadata or an empty timed line */
    }
    if (t >= 0)
        lyr_timed = true;
    while (len > 0 && (*s == ' ' || *s == '\t')) { s++; len--; }
    int first = lyr_count;
    while (len > 0)
    {
        if (lyr_count >= LYR_LINES || pos + 2 >= LYR_BUF)
            return pos;
        int take = len;
        if (take > LYR_WRAP)
        {
            take = LYR_WRAP;
            while (take > LYR_WRAP / 2 && s[take] != ' ')
                take--;
            if (s[take] != ' ')
                take = LYR_WRAP;
        }
        if (pos + take + 1 >= LYR_BUF)
            take = LYR_BUF - pos - 2;
        /* never cut inside a UTF-8 character (accents, non-Latin lyrics) */
        while (take > 1 && take < len && ((unsigned char)s[take] & 0xC0) == 0x80)
            take--;
        lyr_time[lyr_count] = t < 0 ? LYR_NONE : t;
        lyr_group[lyr_count] = first;
        lyr_line[lyr_count++] = pos;
        memcpy(out + pos, s, take);
        pos += take;
        out[pos++] = '\0';
        s += take; len -= take;
        while (len > 0 && *s == ' ') { s++; len--; }
    }
    return pos;
}

bool m1x_lyrics_load(const char *song)
{
    if (!song || !*song)
        return false;
    lyr_scrolled = 0;
    if (lyr_count > 0 && !strcmp(song, lyr_song))
    {
        lyr_top = 0;
        return true;
    }
    lyr_count = 0; lyr_top = 0; lyr_song[0] = '\0'; lyr_timed = false;
    int fd;
    bool lrc = true;
    if (!open_beside(song, ".lrc", &fd))
    {
        lrc = false;
        if (!open_beside(song, ".txt", &fd))
            return false;
    }
    /* line by line: no file-sized buffer, and long files are read to the end
     * (or until the 8 KB of lines is full) */
    char line[320];
    int pos = 0, n;
    bool first = true;
    while ((n = read_line(fd, line, sizeof line)) > 0)
    {
        char *s = line;
        if (first && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB
            && (unsigned char)s[2] == 0xBF)
            s += 3;                       /* UTF-8 mark */
        first = false;
        if (!*s)
        {
            /* an empty line: keep one blank line between verses */
            if (lyr_count > 0 && lyr_count < LYR_LINES && pos + 1 < LYR_BUF
                && lyr_buf[lyr_line[lyr_count - 1]] != '\0')
            {
                lyr_time[lyr_count] = LYR_NONE;
                lyr_group[lyr_count] = lyr_count;
                lyr_line[lyr_count++] = pos;
                lyr_buf[pos++] = '\0';
            }
        }
        else
            pos = add_line(lyr_buf, pos, s, strlen(s), lrc);
        if (lyr_count >= LYR_LINES || pos + 2 >= LYR_BUF)
            break;
    }
    close(fd);
    if (lyr_count == 0)
        return false;
    strlcpy(lyr_song, song, sizeof lyr_song);
    return true;
}

/* timed lyrics: the first screen line of the lyric being sung now, or -1 */
static int lyr_now(void)
{
    if (!lyr_timed)
        return -1;
    struct mp3entry *id3 = audio_current_track();
    if (!id3 || strcmp(id3->path, lyr_song))
        return -1;
    long now = (id3->elapsed + 200) / 100;     /* a fifth of a second early reads better */
    int cur = -1;
    for (int i = 0; i < lyr_count; i++)
    {
        if (lyr_time[i] == LYR_NONE)
            continue;
        if (lyr_time[i] > now)
            break;
        cur = lyr_group[i];
    }
    return cur;
}

const char *m1x_lyric_line(int n)
{
    if (m1x_np_mode != M1X_MODE_LYRICS)
        return NULL;
    if (n == 0 && lyr_timed && TIME_AFTER(current_tick, lyr_scrolled + 4 * HZ))
    {   /* follow the song: the line being sung second from the top */
        int cur = lyr_now();
        int top = cur > 0 ? lyr_group[cur - 1] : 0;   /* the whole lyric before it */
        if (top > lyr_count - 3)
            top = lyr_count - 3;
        lyr_top = top < 0 ? 0 : top;
    }
    int i = lyr_top + n;
    if (i < 0 || i >= lyr_count)
        return NULL;
    return lyr_buf + lyr_line[i];
}

bool m1x_lyric_is_now(int n)
{
    int i = lyr_top + n;
    if (m1x_np_mode != M1X_MODE_LYRICS || i < 0 || i >= lyr_count)
        return false;
    int cur = lyr_now();
    return cur >= 0 && lyr_group[i] == cur && lyr_buf[lyr_line[i]] != '\0';
}

void m1x_lyrics_scroll(int lines)
{
    lyr_scrolled = current_tick;
    lyr_top += lines;
    if (lyr_top > lyr_count - 3)
        lyr_top = lyr_count - 3;
    if (lyr_top < 0)
        lyr_top = 0;
}

/* the rating waits to be saved with the song it belongs to: a song change
 * before the save (it happens on leaving Rating mode) must not lose it or put
 * it on the next song */
static bool rating_dirty;
static int rating_idx, rating_value;
bool m1x_rate(int delta)
{
    struct mp3entry *id3 = audio_current_track();
    if (!id3 || !id3->tagcache_idx || !global_settings.runtimedb)
        return false;
    int r = (id3->rating + 1) / 2 * 2 + delta * 2;   /* whole droids */
    if (r < 0) r = 0;
    if (r > 10) r = 10;
    if (r != id3->rating)
    {
        if (rating_dirty && rating_idx != id3->tagcache_idx)
            m1x_rate_commit();          /* an earlier song's, still unsaved */
        id3->rating = r;
        rating_dirty = true;
        rating_idx = id3->tagcache_idx;
        rating_value = r;
    }
    return true;
}

void m1x_rate_commit(void)
{
    if (rating_dirty && rating_idx)
        tagcache_update_numeric(rating_idx - 1, tag_rating, rating_value);
    rating_dirty = false;
}
