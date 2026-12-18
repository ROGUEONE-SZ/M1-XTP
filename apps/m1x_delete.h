/* M1-XTP: delete an album or a song on the iPod itself (see m1x_delete.c) */
#ifndef M1X_DELETE_H
#define M1X_DELETE_H

#include <stdbool.h>

/* "m1x_allow_delete" in the config; off unless the Mac app switches it on */
bool m1x_delete_allowed(void);

/* "Delete <name>?" with No (selected) / Yes. true only for Yes. */
bool m1x_confirm(const char *title, const char *yes); /* a card, the safe choice first */
bool m1x_confirm_ex(const char *title, const char *detail, const char *yes);
bool m1x_confirm_delete(const char *what, const char *name, int songs);

/* Deletes one song file, forgets it in the database, logs it for M1-XTP Sync and
   tidies its folder (covers, empty folders). 0 on success. */
int m1x_delete_song_file(const char *path);

/* Long-press "Delete Album" / "Delete Song" in the Music lists: confirm, then delete.
   Return how many songs were deleted (0 = No), or -1 when not possible. */
int m1x_delete_selected_album(void);
int m1x_delete_selected_song(void);
/* Now Playing "Delete This Song": confirm, skip to the next song, then delete */
int m1x_delete_playing_song(void);

#endif
