/* M1-XTP day and night themes (see m1x_daynight.c) */
#ifndef M1X_DAYNIGHT_H
#define M1X_DAYNIGHT_H
#include <stdbool.h>

/* boot: before the theme is loaded (settings only); else applies it now */
void m1x_daynight_check(bool boot);
void m1x_night_theme_menu(void);
/* Themes, grouped: brand, style, colour; picking a colour applies it */
void m1x_themes_menu(void);
/* settings written by M1-XTP Sync over USB: re-read config.cfg (boot: just clear the marker) */
void m1x_reload_from_mac(bool boot);

#endif
