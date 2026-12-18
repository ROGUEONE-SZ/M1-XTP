/* M1-XTP "droid at work": every progress and waiting screen shows the droid
 * looking around, a line or two of text and, when
 * the amount is known, a progress bar. Drawn in code in the theme's colours. */
#ifndef M1X_BUSY_H
#define M1X_BUSY_H
#include <stdbool.h>

struct screen;

/* Draws one frame; call it again and again (it animates by the clock).
 * line2 may be NULL; total <= 0: no bar. Limits itself to ~20 frames a second. */
void m1x_busy(const char *line1, const char *line2, int done, int total);

/* the same, drawn now whatever the frame limit */
void m1x_busy_now(const char *line1, const char *line2, int done, int total);

/* the droid alone, at (cx, cy) centre, scale in percent (100: ~80 px tall);
 * look -1..1 moves the eyes; mood 0 normal, 1 asleep (sleepy eyes) */
void m1x_droid_draw(struct screen *d, int cx, int cy, int scale, int angle_deg,
                     int look, int mood);

/* two quick notes when Droid Chirp is on (Settings > Sound) */
void m1x_chirp(void);

/* called with every button read: Hold turned on shows the sleeping droid */
void m1x_hold_check(void);

/* "please wait" messages: the droid with the text, kept up to 20 s so slow
 * work can keep the droid moving with m1x_busy_tick(); release when done */
void m1x_busy_hold(const char *line1, const char *line2);
void m1x_busy_tick(void);
void m1x_busy_release(void);
/* a "please wait" droid is up, or was a moment ago */
bool m1x_busy_recent(void);

/* shutting down / restarting: the droid winds down (about a second) */
void m1x_goodbye(const char *text);

/* the question card: title, a line on what happens, two stacked buttons.
 * destructive: the action is red and Keep comes first. timeout > 0 (ticks):
 * a countdown on the selected button, then tmo_result.
 * Returns 1 for the action, 0 for cancel (Menu too), -1 if USB took over. */
/* a card with a list of buttons; dot_idx marks the current pick (-1 none).
 * Returns the index picked, -1 for Menu, -2 after USB */
int m1x_card_list(const char *title, const char *detail, const char * const *labels,
                   int count, int sel, int dot_idx);
int m1x_card(const char *title, const char *detail, const char *action,
              const char *cancel, bool destructive, bool action_first,
              int timeout, int tmo_result);

extern bool m1x_skins_loading;   /* skin_engine.c: a theme is being loaded */
#endif
