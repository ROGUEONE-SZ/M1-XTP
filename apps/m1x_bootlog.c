/* M1-XTP: start/shutdown log, see m1x_bootlog.h */
#include "m1x_bootanim.h"
#include "font.h"
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "file.h"
#include "dir.h"
#include "string-extra.h"
#include "version.h"
#include "core_alloc.h"
#include "m1x_bootlog.h"
#include "skin_engine/skin_engine.h"

#define M1X_DIR       "/.m1xtp"
#define BOOTLOG        M1X_DIR "/boot-log.txt"
#define BOOTLOG_OLD    M1X_DIR "/boot-log.old.txt"
#define CLEAN_MARK     M1X_DIR "/clean-shutdown"
#define BOOTLOG_MAX    (16*1024)

/* Start-up stages: main.c and settings.c mark ">stage" and "<stage" (CHART).
 * Each pair's time goes into the boot log, so a slower boot shows where. */
#define M1X_CHARTS 48
static const char *chart_name[M1X_CHARTS];
static long chart_tick[M1X_CHARTS];
static int charts;

void m1x_chart(const char *name)
{
    if (charts < M1X_CHARTS)
    {
        chart_name[charts] = name;
        chart_tick[charts++] = current_tick;
    }
}

extern long m1x_skin_ms[][4];
extern char m1x_slow_img[3][40];
extern long m1x_slow_ms[3];

static void m1x_chart_write(int fd)
{
    /* theme loading: read/parse/images/fonts per screen, then the slowest images */
    static const char *const scr[] = { "sbs", "wps", "fms" };
    fdprintf(fd, "  skin_ms");
    for (int k = 0; k < SKINNABLE_SCREENS_COUNT && k < 3; k++)
        fdprintf(fd, " %s=%ld/%ld/%ld/%ld", scr[k], m1x_skin_ms[k][0], m1x_skin_ms[k][1],
                 m1x_skin_ms[k][2], m1x_skin_ms[k][3]);
    for (int k = 0; k < 3 && m1x_slow_ms[k] > 0; k++)
        fdprintf(fd, " %s:%ld", m1x_slow_img[k], m1x_slow_ms[k]);
    fdprintf(fd, "\n");

    /* each font: open+header/setup/.gc open/glyph preload */
    extern long m1x_tc_boot_commit_ms;
    if (m1x_tc_boot_commit_ms >= 0)
        fdprintf(fd, "  db_commit_at_start ms=%ld (an update was cut short last time)\n", m1x_tc_boot_commit_ms);
    fdprintf(fd, "  anim_ms total=%ld load_max=%ld load_sum=%ld late_max=%ld late_frames=%ld\n",
             m1x_anim_ms[0], m1x_anim_ms[1], m1x_anim_ms[2], m1x_anim_ms[3], m1x_anim_ms[4]);
    fdprintf(fd, "  font_ms");
    for (int k = 0; k < m1x_font_count; k++)
        fdprintf(fd, " %s=%ld/%ld/%ld/%ld", m1x_font_ms[k].name, m1x_font_ms[k].ms[0],
                 m1x_font_ms[k].ms[1], m1x_font_ms[k].ms[2], m1x_font_ms[k].ms[3]);
    fdprintf(fd, "\n");

    fdprintf(fd, "  stages_ms");
    for (int i = 0; i < charts; i++)
    {
        if (chart_name[i][0] != '>')
            continue;
        for (int j = i + 1; j < charts; j++)
        {
            if (chart_name[j][0] == '<' && !strcmp(chart_name[j] + 1, chart_name[i] + 1))
            {
                long ms = (chart_tick[j] - chart_tick[i]) * (1000 / HZ);
                if (ms >= 30)
                    fdprintf(fd, " %s=%ld", chart_name[i] + 1, ms);
                break;
            }
        }
    }
    fdprintf(fd, "\n");
}

void m1x_bootlog_start(void)
{
    long ms = current_tick * (1000 / HZ);
    if (!dir_exists(M1X_DIR))
        mkdir(M1X_DIR);

    bool first = !file_exists(BOOTLOG) && !file_exists(BOOTLOG_OLD);
    bool clean = file_exists(CLEAN_MARK);
    remove(CLEAN_MARK);

    m1x_log_rotate(BOOTLOG, BOOTLOG_OLD);
    int fd = open(BOOTLOG, O_WRONLY|O_CREAT|O_APPEND, 0666);
    if (fd < 0)
        return;
    /* the version is the same for every build of a day; the compile time tells
     * builds apart (this file is touched before each iPod build) */
    /* free RAM before any music is buffered (the music buffer takes most of it) */
    fdprintf(fd, "start build=%s@%s last_run=%s menu_ms=%ld ram_free_kb=%lu\n", rbversion, __TIME__,
             first ? "first-log" : (clean ? "clean" : "UNCLEAN"), ms,
             (unsigned long)(core_available() / 1024));
    m1x_chart_write(fd);
    close(fd);
}

/* every M1-XTP log: past BOOTLOG_MAX the file becomes its .old copy (one
 * generation kept), so no log grows without end */
void m1x_log_rotate(const char *path, const char *old)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return;
    long size = ffilesize(fd);
    close(fd);
    if (size > BOOTLOG_MAX)
    {
        remove(old);
        rename(path, old);
    }
}

void m1x_bootlog_clean(bool clean)
{
    if (!clean)
    {
        remove(CLEAN_MARK);
        return;
    }
    int fd = open(CLEAN_MARK, O_WRONLY|O_CREAT|O_TRUNC, 0666);
    if (fd >= 0)
        close(fd);
}
