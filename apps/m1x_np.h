/* M1-XTP: Now Playing modes (centre button: Scrub, Rating; centre hold: Lyrics) */
#ifndef M1X_NP_H
#define M1X_NP_H
#include <stdbool.h>
enum { M1X_MODE_NONE, M1X_MODE_SCRUB, M1X_MODE_RATING, M1X_MODE_LYRICS };
extern int m1x_np_mode;                 /* skins: %rm (1 none, 2 scrub, 3 rating, 4 lyrics) */
bool m1x_lyrics_load(const char *song); /* reads <song>.lrc or .txt; false: none */
const char *m1x_lyric_line(int n);      /* skins: %ry(n), n-th line on screen */
bool m1x_lyric_is_now(int n);            /* skins: %rk(n), that line is being sung now */
void m1x_lyrics_scroll(int lines);
bool m1x_rate(int delta);               /* one droid = 2 points (Rockbox rates 0..10) */
void m1x_rate_commit(void);             /* writes the rating to the database */
#endif
