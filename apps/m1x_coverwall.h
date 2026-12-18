/* M1-XTP cover wall: album covers that cross-fade into one another in a skin
 * viewport (%rw), like the stock iPod's main-menu panel.
 *
 * The covers are prepared by M1-XTP Sync at sync time, already cropped to the
 * panel and in the LCD's own pixel format, so the iPod never decodes a JPEG:
 *   /.m1xtp/covers/c000.m1c, c001.m1c, ...   "M1CW", u16 width, u16 height,
 *                                            then width*height RGB565 pixels (LE)
 */
#ifndef M1X_COVERWALL_H
#define M1X_COVERWALL_H

#include <stdbool.h>

struct viewport;
struct screen;

/* true when there is at least one cover to show (the skin's %?rw<...|...>) */
bool m1x_coverwall_available(void);

/* the skin rendered %rw in this viewport: draw it with the images */
void m1x_coverwall_mark(struct viewport *vp);
/* called with the viewport's images: draws the wall if it was marked */
void m1x_coverwall_draw(struct screen *display, struct viewport *vp);

/* for the boot log: covers found, KB of RAM held, frames drawn */
void m1x_coverwall_stats(int *covers, int *kb, unsigned long *frames, unsigned long *us_max);

#endif
