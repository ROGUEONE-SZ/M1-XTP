/* M1-XTP: the droid clock (Extras > Clock, and the Clock Screen setting) */
#ifndef M1X_CLOCK_H
#define M1X_CLOCK_H
#include <stdbool.h>
void m1x_clock_run(void);
int m1x_clock_menu(void);
/* with every action read: opens the clock when idle long enough; returns
 * ACTION_REDRAW after it, else the action unchanged */
int m1x_clock_check(int action);
bool m1x_clock_showing(void);
#endif
