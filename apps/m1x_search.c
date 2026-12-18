/***************************************************************************
 * M1-XTP letter-wheel search
 * Music > Search asks for words with this instead of Rockbox's keyboard: the
 * wheel moves along A-Z and 0-9 (the chosen letter large in the middle), the
 * centre button adds it, ⏮ deletes the last one, ⏭ adds a space, Play
 * searches, Menu cancels. Drawn in the theme's colours over the whole screen.
 ****************************************************************************/
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "action.h"
#include "lcd.h"
#include "font.h"
#include "screens.h"
#include "settings.h"
#include "misc.h"
#include "viewport.h"
#include "string-extra.h"
#include "m1x_search.h"

#if CONFIG_KEYPAD == IPOD_4G_PAD && defined(HAVE_LCD_COLOR)
static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
#define NLETTERS ((int)sizeof(letters) - 1)

static unsigned blend(unsigned a, unsigned b, int pct)   /* native colours */
{
    unsigned ra = RGB_UNPACK_RED(a), ga = RGB_UNPACK_GREEN(a), ba = RGB_UNPACK_BLUE(a);
    unsigned rb = RGB_UNPACK_RED(b), gb = RGB_UNPACK_GREEN(b), bb = RGB_UNPACK_BLUE(b);
    return LCD_RGBPACK(ra + ((int)rb - (int)ra) * pct / 100, ga + ((int)gb - (int)ga) * pct / 100,
                       ba + ((int)bb - (int)ba) * pct / 100);
}

static void rbox(struct screen *d, int x, int y, int w, int h)
{
    d->fillrect(x + 3, y, w - 6, h);
    d->fillrect(x, y + 3, w, h - 6);
    d->fillrect(x + 1, y + 1, w - 2, h - 2);
}

static void draw(const char *title, const char *text, int sel, int big)
{
    struct screen *d = &screens[SCREEN_MAIN];
    unsigned fg = global_settings.fg_color, bg = global_settings.bg_color;
    unsigned acc = global_settings.lss_color, acc_text = global_settings.lst_color;
    unsigned muted = blend(fg, bg, 55), field = blend(bg, fg, 8);
    d->set_viewport(NULL);
    d->set_drawmode(DRMODE_SOLID);
    d->set_background(bg);
    d->clear_display();
    d->setfont(FONT_UI);
    int w, h;
    d->getstringsize("A", &w, &h);

    /* title */
    d->set_foreground(fg);
    d->set_drawmode(DRMODE_FG);
    d->putsxy(16, 10, title);

    /* what has been typed so far, with a cursor */
    d->set_drawmode(DRMODE_SOLID);
    d->set_foreground(field);
    rbox(d, 16, 40, LCD_WIDTH - 32, h + 14);
    /* long: show the end, with the cursor (the last 60 bytes, not cut inside
     * a character, then trimmed from the front to fit) */
    char shown[72];
    const char *tail = text;
    size_t tl = strlen(text);
    if (tl > 60)
    {
        tail = text + tl - 60;
        while (((unsigned char)*tail & 0xC0) == 0x80)
            tail++;
    }
    snprintf(shown, sizeof shown, "%s_", tail);
    int tw;
    d->getstringsize(shown, &tw, NULL);
    const char *s = shown;
    while (tw > LCD_WIDTH - 52 && *s)
    {
        s++;
        while (((unsigned char)*s & 0xC0) == 0x80)
            s++;
        d->getstringsize(s, &tw, NULL);
    }
    d->set_foreground(fg);
    d->set_drawmode(DRMODE_FG);
    d->putsxy(26, 47, s);

    /* the letter wheel: the chosen letter large in a box, three each side */
    int cy = 128, cw = 56;
    d->set_drawmode(DRMODE_SOLID);
    d->set_foreground(acc);
    rbox(d, (LCD_WIDTH - cw) / 2, cy - cw / 2, cw, cw);
    char one[2] = { letters[sel], 0 };
    int bw, bh;
    font_getstringsize(one, &bw, &bh, big);
    d->setfont(big);
    d->set_foreground(acc_text);
    d->set_drawmode(DRMODE_FG);
    d->putsxy((LCD_WIDTH - bw) / 2, cy - bh / 2, one);
    d->setfont(FONT_UI);
    for (int k = 1; k <= 3; k++)
        for (int side = -1; side <= 1; side += 2)
        {
            int i = (sel + side * k + NLETTERS) % NLETTERS;
            one[0] = letters[i];
            d->getstringsize(one, &bw, &bh);
            d->set_foreground(blend(fg, bg, 25 + 18 * k));
            d->putsxy(LCD_WIDTH / 2 + side * (cw / 2 + 4 + k * 26 - 13) - bw / 2, cy - bh / 2, one);
        }

    /* what the buttons do */
    d->set_foreground(muted);
    static const char *hint[] = { "Center adds   Play searches   Menu cancels",
                                  "Back deletes   Forward adds a space" };
    for (int i = 0; i < 2; i++)
    {
        d->getstringsize(hint[i], &tw, NULL);
        d->putsxy((LCD_WIDTH - tw) / 2, 184 + i * (h + 4), hint[i]);
    }
    d->set_drawmode(DRMODE_SOLID);
    d->update();
}

int m1x_search_input(const char *title, char *text, int len)
{
    static int sel;                      /* stays where it was last time */
    static int big = -1;
    if (big < 0)
    {
        m1x_reserve_lend();   /* the font goes there, not into the music buffer */
        big = font_load_ex(FONT_DIR "/30-Inter-ExtraBold.fnt", 0, 40);
        m1x_reserve_take_back();   /* the rest of it (the font stays loaded) */
        if (big < 0)
            big = FONT_UI;
    }
    FOR_NB_SCREENS(i)
        viewportmanager_theme_enable(i, false, NULL);
    int result = -1;
    bool done = false;
    while (!done)
    {
        draw(title, text, sel, big);
        int action = get_action(CONTEXT_WPS, TIMEOUT_BLOCK);
        int n = strlen(text);
        switch (action)
        {
        case ACTION_WPS_VOLUP:   sel = (sel + 1) % NLETTERS; break;
        case ACTION_WPS_VOLDOWN: sel = (sel + NLETTERS - 1) % NLETTERS; break;
        case ACTION_WPS_BROWSE:                       /* centre: add the letter */
            if (n < len - 1) { text[n] = letters[sel]; text[n + 1] = '\0'; }
            break;
        case ACTION_WPS_SKIPNEXT:                     /* ⏭: a space */
            if (n > 0 && n < len - 1 && text[n - 1] != ' ') { text[n] = ' '; text[n + 1] = '\0'; }
            break;
        case ACTION_WPS_SKIPPREV:                     /* ⏮: delete */
            if (n > 0) text[n - 1] = '\0';
            break;
        case ACTION_WPS_PLAY:                         /* Play: search */
            while (n > 0 && text[n - 1] == ' ')
                text[--n] = '\0';
            result = n > 0 ? 0 : -1;
            done = true;
            break;
        case ACTION_WPS_MENU:
        case ACTION_WPS_STOP:
            done = true;
            break;
        default:
            if (default_event_handler(action) == SYS_USB_CONNECTED)
                done = true;
            break;
        }
    }
    FOR_NB_SCREENS(i)
        viewportmanager_theme_undo(i, true);
    return result;
}
#endif
