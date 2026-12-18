/***************************************************************************
 * M1-XTP games: the shared look and the shared cards
 *
 * Theme colours and font, a few shapes, the droid's head (with moods), the
 * start card (Play, each difficulty setting as a choice list, Best), the
 * Resume / Quit card, "Play again?", and per-game, per-difficulty settings
 * and best scores kept in /.m1xtp/games.txt.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#ifndef M1X_GAME_H
#define M1X_GAME_H

#include "plugin.h"

struct rg_theme {
    unsigned fg, bg, acc, on_acc;   /* text, page, accent, text on accent */
    unsigned dim, line, panel;      /* muted text, hairlines, a raised panel */
    bool dark;
};
extern struct rg_theme rg;

void rg_init(void);                 /* reads the theme, loads settings */
unsigned rg_mix(unsigned a, unsigned b, int pct);   /* pct of b into a */
int rg_isqrt(int n);
void rg_rbox(int x, int y, int w, int h, int r);
void rg_disc(int cx, int cy, int r);
void rg_ring(int cx, int cy, int r_in, int r_out);
void rg_text_centre(int cx, int y, const char *text);   /* FONT_UI, DRMODE_FG */

/* the M1-XTP droid; w is its width, y where its body starts (the antenna
 * rises above). mood: 0 normal, 1 happy, 2 sad, 3 eyes open */
enum { RG_MOOD_NORMAL, RG_MOOD_HAPPY, RG_MOOD_DIM, RG_MOOD_FLAT };
void rg_droid_head(int cx, int y, int w, int mood, int look);

/* the game screen: no status bar while playing */
void rg_screen_begin(void);
void rg_screen_end(void);

/* settings and best scores for one game ("snake", "paddle", ...) */
int rg_get(const char *game, const char *key, int def);
void rg_set(const char *game, const char *key, int value);
void rg_save(void);

/* a difficulty setting on the start card */
struct rg_option {
    const char *key;                /* saved as <game>.<key> */
    const char *name;               /* "Speed" */
    const char * const *labels;     /* "Slow", "Normal", "Fast" */
    int count;
    int value;                      /* in/out */
};

/* the start card: Play, then one row per option (each opens a choice list
 * with a dot on the current pick); detail_fn writes the line under the title
 * (the best score for the options as they are now). Returns true to play,
 * false to leave the game. *usb is set after USB. */
bool rg_start_card(const char *title, const char *game, struct rg_option *opts,
                   int nopts, void (*detail_fn)(char *buf, int n), bool *usb);

/* best score for the current options; rg_submit returns true on a new best */
int rg_best(const char *game, const char *slot);
bool rg_submit(const char *game, const char *slot, int score);

/* Menu during play: Resume (true) or Quit (false); *usb after USB */
bool rg_pause(bool *usb);
/* "Play again?" with a line of detail; true for Play again */
bool rg_play_again(const char *detail, bool *usb);

/* the wheel as movement: positions moved (96 a full turn, clockwise
 * positive) since the last call. On the iPod it follows the finger's own
 * position on the wheel, so it doesn't depend on how fast scroll events come;
 * elsewhere (the simulator) it counts scroll events. Pass every button the
 * game reads to rg_feed. */
void rg_feed(long button);
int rg_wheel(void);
/* whole steps of `per` positions, keeping the rest in *acc */
int rg_wheel_steps(int *acc, int per);

/* frame rate log: /.m1xtp/games-log.txt gets one line per game (counts only) */
void rg_perf_begin(const char *game, int difficulty);
void rg_perf_frame(void);
void rg_perf_end(void);

/* the CPU at full speed while a game moves (no-op where it can't change) */
void rg_boost(bool on);

#endif
