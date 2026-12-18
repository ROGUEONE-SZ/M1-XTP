/* M1-XTP: a short log of starts, so crashes can be seen on the real iPod.
 * /.m1xtp/boot-log.txt gets one line per start: the build, whether the last run
 * ended with a clean shutdown or restart (a panic, a hang or a flat battery leave
 * it "UNCLEAN"), and how long the start took to reach the main menu. */
#ifndef M1X_BOOTLOG_H
#define M1X_BOOTLOG_H
#include <stdbool.h>
void m1x_bootlog_start(void);   /* in main(), just before the main menu */
void m1x_bootlog_clean(bool clean);
void m1x_log_rotate(const char *path, const char *old); /* cap a log, keep one .old */ /* in clean_shutdown(); false if it was cancelled */
#endif
