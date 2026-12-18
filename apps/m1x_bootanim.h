/* M1-XTP startup animation (see m1x_bootanim.c) */
#ifndef M1X_BOOTANIM_H
#define M1X_BOOTANIM_H
#define M1X_VERSION "M1-XTP 1.0"
void m1x_bootanim_start(void); /* after the disk is mounted and settings are loaded */
void m1x_bootanim_wait(void);
/* start-up progress (0..100) for a start-up whose stripe is a progress bar */
void m1x_bootanim_progress(int pct);
#include <stdbool.h>
extern long m1x_anim_ms[5]; /* total, load_max, load_sum, late_max (ms), late_frames */
bool m1x_bootanim_has_logo(void); /* the last startup frame is kept */
/* the logo raised, with a small status line under it (USB screen); false if none */
bool m1x_bootanim_draw_logo_status(const char *status); /* droid + "M1-XTP" full screen; false if none */  /* before anything else draws (skins, main menu) */
/* the USB screen: state 0 connecting, 1 connected, 2 OK to disconnect; battery line */
bool m1x_bootanim_draw_usb(int state, const char *battery);
#endif
