/* M1-XTP quick settings (Phase 1), see m1x_quick.c */
#ifndef M1X_QUICK_H
#define M1X_QUICK_H
#include <stddef.h>
void m1x_quick_init(void);          /* main(): play-time counter */
void m1x_charge_ended(void);        /* charger unplugged: reset "since last charge" */
char *m1x_hours(char *buf, size_t len, long secs);
int m1x_crossfade_screen(void);     /* Settings > Crossfade */
int m1x_sleep_screen(void);         /* Extras > Sleep Timer */
/* DJ Droid view: what its level refresh costs (skin_display.c) */
struct m1x_droid_stats {
    unsigned long frames, us, us_max;   /* droid redraws, their time in microseconds */
    unsigned long ticks;                /* time the droid was moving, in ticks */
    long last_tick;
    unsigned long underruns, underruns_seen;  /* audio ran dry while it moved */
    unsigned long levels[5];            /* how often each head frame (level) was drawn */
    unsigned long same;                 /* frames skipped: nothing on the droid changed */
};
extern struct m1x_droid_stats m1x_droid;
extern unsigned long m1x_pcm_underruns;     /* pcmbuf.c: every time */
void m1x_droid_log(void);
void m1x_wheel_apply(int speed);    /* Settings > Power & Controls > Wheel Speed */
int m1x_settings_playback(void);    /* Settings > Playback, Sound, Display, Power & Controls */
int m1x_settings_sound(void);
int m1x_settings_display(void);
int m1x_settings_power(void);
int m1x_droid_level(int raw, int n);        /* head frame 0..n-1 from the peak meter */
#endif
