/* M1-XTP info card: Song Info, album info and About share one look.
 * A header (cover or the DJ Droid, a large line, a muted line), then a
 * two-column table: label in the muted colour on the left, value on the right. */
#ifndef M1X_INFO_H
#define M1X_INFO_H
#include <stdbool.h>

#define M1X_INFO_ROWS 16
#define M1X_INFO_VALUE 120

struct mp3entry;

struct m1x_info_row {
    const char *label;
    char value[M1X_INFO_VALUE];
    int droids;                 /* 0..5 drawn as droids; -1: the value is text */
};

struct m1x_info {
    const char *title;          /* the screen title ("Song Info", "About") */
    char big[M1X_INFO_VALUE];  /* header: song title, album, "M1-XTP" */
    char sub[M1X_INFO_VALUE];  /* header: artist, version */
    const struct mp3entry *art; /* cover from this track; NULL: the DJ Droid */
    int n;
    struct m1x_info_row row[M1X_INFO_ROWS];
};

/* one card at a time: returns the shared, emptied card */
struct m1x_info *m1x_info_begin(const char *title);
void m1x_info_add(struct m1x_info *info, const char *label, const char *fmt, ...);
void m1x_info_add_droids(struct m1x_info *info, const char *label, int droids);

/* Shows the card until Menu. changed() (may be NULL) is asked twice a second;
 * when it says yes the card returns M1X_INFO_CHANGED so the caller rebuilds it.
 * Returns M1X_INFO_DONE, M1X_INFO_USB or M1X_INFO_CHANGED. */
enum { M1X_INFO_DONE = 0, M1X_INFO_USB, M1X_INFO_CHANGED };
int m1x_info_show(struct m1x_info *info, bool (*changed)(void));

#endif
