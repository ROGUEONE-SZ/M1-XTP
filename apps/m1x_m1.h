/* M1-XTP, the cassette-tape droid (see m1x_m1.c) */
#ifndef M1X_M1_H
#define M1X_M1_H
#include <stdbool.h>

struct screen;

/* poses from the M1-XTP brief (2c) */
enum m1_pose {
    M1_OPEN, M1_CLOSED, M1_SLEEPY, M1_BLINK, M1_HAPPY, M1_SAD, M1_LOW_BATTERY
};

struct m1_args {
    int pose;
    int look;        /* pupils: -1 left, 0 centre, 1 right */
    int stripe;      /* label stripe filled, 0..100 */
    int eye_h;       /* eye height in percent (0: the pose's own) */
    int reel;        /* reel eyes: spoke angle in degrees, or -1 for plain eyes */
    int fade;        /* 0..100 toward black (the shutdown's last 400 ms) */
    bool tip_grey;   /* the antenna tip grey (closed, sad) */
    bool no_feet;
    bool tip_off;    /* the tip dimmed (a blink of the antenna) */
};

/* the M1-XTP look is on (Settings > Display > Droid, or an M1-XTP theme) */

/* the droid with the top of its 190 x 160 viewBox at y, centred on cx, width px
 * across the viewBox (the body is 160/190 of it). Theme colours. */
void m1x_m1_draw(struct screen *d, int cx, int y, int width, const struct m1_args *a);

/* for the games: the droid on the main screen, pose and look only */
void m1x_m1_draw_simple(int cx, int y, int width, int pose, int look);

/* the theme's droid colours: body, label (and eye whites), eye panel, accent */
void m1x_m1_colours(unsigned *body, unsigned *label, unsigned *panel, unsigned *accent);

/* height in px of the drawn droid (antenna tip to feet) for a given width */
int m1x_m1_height(int width);

/* Settings > Display > Reduce Motion: stills instead of the droid's animations */
bool m1x_reduce_motion(void);

/* the M1-XTP shutdown: "SEE YOU SOON", the stripe drains, a last blink,
 * sleepy, eyes closed, tip grey, fade to black (about 1.5 s) */
void m1x_m1_goodbye(const char *text, bool fade_out);
#ifdef SIMULATOR
void m1x_m1_tour(void);   /* M1X_M1TOUR=1: every droid screen, Select for the next */
#endif
#endif
