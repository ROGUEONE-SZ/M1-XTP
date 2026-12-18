/***************************************************************************
 * M1-XTP Tic-tac-toe against the droid. I'm X, the droid is O; I go first,
 * then we take turns going first. The droid's face shows how it went:
 * bright when it wins, dim when it loses, a flat line for a tie. A running
 * tally per difficulty.
 *
 * Easy: the droid mostly picks at random. Normal: it wins when it can and
 * blocks my wins. Hard: it never loses (minimax).
 * The wheel moves between squares, Select plays, Menu pauses.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 ****************************************************************************/
#include "plugin.h"
#include "lib/m1x_game.h"

#define GAME "ttt"
#define CELL 62
#define BX 14
#define BY 27
#define PANEL_CX 264

static const char * const diff_l[] = { "Easy", "Normal", "Hard" };
static struct rg_option opts[] = {
    { "difficulty", "Difficulty", diff_l, 3, 1 },
};

static const signed char lines[8][3] = {
    {0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6} };
static char board[9];             /* 0 empty, 1 X (me), 2 O (droid) */
static int cursor, win_line;

static void tally_key(char *buf, int n, const char *who)
{
    rb->snprintf(buf, n, "%s.d%d", who, opts[0].value);
}
static int tally(const char *who)
{
    char k[16];
    tally_key(k, sizeof k, who);
    return rg_get(GAME, k, 0);
}

static void detail(char *buf, int n)
{
    rb->snprintf(buf, n, "Me %d, Droid %d, Ties %d", tally("me"), tally("droid"), tally("ties"));
}

/* 1, 2, 3 for a tie, 0 still playing; *line gets the winning line */
static int winner_line(int *line)
{
    for (int i = 0; i < 8; i++)
    {
        int a = board[lines[i][0]];
        if (a && a == board[lines[i][1]] && a == board[lines[i][2]])
        {
            if (line)
                *line = i;
            return a;
        }
    }
    for (int i = 0; i < 9; i++)
        if (!board[i])
            return 0;
    return 3;
}
static int winner(void) { return winner_line(NULL); }   /* the look-ahead: marks nothing */

static int minimax(int who, int depth)  /* score for the droid (2) */
{
    int w = winner();
    if (w == 2) return 10 - depth;
    if (w == 1) return depth - 10;
    if (w == 3) return 0;
    int best = who == 2 ? -100 : 100;
    for (int i = 0; i < 9; i++)
    {
        if (board[i])
            continue;
        board[i] = who;
        int s = minimax(3 - who, depth + 1);
        board[i] = 0;
        if (who == 2 ? s > best : s < best)
            best = s;
    }
    return best;
}

static int random_empty(void)
{
    int empty[9], n = 0;
    for (int i = 0; i < 9; i++)
        if (!board[i])
            empty[n++] = i;
    return n ? empty[rb->rand() % n] : -1;
}

static int finishing_move(int who)   /* a square that completes a line for who */
{
    for (int i = 0; i < 9; i++)
    {
        if (board[i])
            continue;
        board[i] = who;
        bool w = winner() == who;
        board[i] = 0;
        if (w)
            return i;
    }
    return -1;
}

static int droid_move(void)
{
    int d = opts[0].value, m;
    if (d == 0 && rb->rand() % 100 < 75)
        return random_empty();
    if (d <= 1)
    {
        if ((m = finishing_move(2)) >= 0) return m;
        if ((m = finishing_move(1)) >= 0) return m;
        if (!board[4] && d == 1) return 4;
        return random_empty();
    }
    int best = -100, pick = -1;
    for (int i = 0; i < 9; i++)
    {
        if (board[i])
            continue;
        board[i] = 2;
        int s = minimax(1, 1);
        board[i] = 0;
        if (s > best || (s == best && rb->rand() % 2))
        {
            best = s;
            pick = i;
        }
    }
    return pick;
}

static void draw(int mood, const char *status, bool show_cursor)
{
    rb->lcd_set_background(rg.bg);
    rb->lcd_clear_display();
    /* the board */
    rb->lcd_set_foreground(rg.panel);
    rg_rbox(BX - 6, BY - 6, CELL * 3 + 12, CELL * 3 + 12, 12);
    rb->lcd_set_foreground(rg.line);
    for (int i = 1; i < 3; i++)
    {
        rb->lcd_fillrect(BX + i * CELL - 1, BY + 4, 3, CELL * 3 - 8);
        rb->lcd_fillrect(BX + 4, BY + i * CELL - 1, CELL * 3 - 8, 3);
    }
    if (show_cursor)
    {
        int x = BX + (cursor % 3) * CELL, y = BY + (cursor / 3) * CELL;
        rb->lcd_set_foreground(rg_mix(rg.bg, rg.acc, 25));
        rg_rbox(x + 5, y + 5, CELL - 10, CELL - 10, 10);
    }
    for (int i = 0; i < 9; i++)
    {
        int cx = BX + (i % 3) * CELL + CELL / 2, cy = BY + (i / 3) * CELL + CELL / 2;
        if (board[i] == 1)
        {   /* X in the accent colour */
            rb->lcd_set_foreground(rg.acc);
            for (int t = -15; t <= 15; t++)
            {
                rg_disc(cx + t, cy + t, 3);
                rg_disc(cx + t, cy - t, 3);
            }
        }
        else if (board[i] == 2)
        {   /* O: a tape reel, the droid's */
            rb->lcd_set_foreground(rg.fg);
            rg_ring(cx, cy, 11, 18);
            rg_ring(cx, cy, 3, 6);
        }
    }
    if (win_line >= 0)
    {   /* the winning line */
        int a = lines[win_line][0], c = lines[win_line][2];
        int x0 = BX + (a % 3) * CELL + CELL / 2, y0 = BY + (a / 3) * CELL + CELL / 2;
        int x1 = BX + (c % 3) * CELL + CELL / 2, y1 = BY + (c / 3) * CELL + CELL / 2;
        rb->lcd_set_foreground(rg.fg);
        for (int t = 0; t <= 64; t++)
            rg_disc(x0 + (x1 - x0) * t / 64, y0 + (y1 - y0) * t / 64, 2);
    }
    /* the droid and the tally */
    rg_droid_head(PANEL_CX, 30, 76, mood, 0);
    int th = rb->font_get(FONT_UI)->height;
    rb->lcd_set_foreground(rg.fg);
    rg_text_centre(PANEL_CX, 86, status);
    char s[24];
    const char *who[3] = { "me", "droid", "ties" }, *name[3] = { "Me", "Droid", "Ties" };
    for (int i = 0; i < 3; i++)
    {
        int y = 130 + i * (th + 8);
        rb->lcd_set_foreground(rg.panel);
        rg_rbox(PANEL_CX - 46, y - 3, 92, th + 6, (th + 6) / 2);
        rb->lcd_setfont(FONT_UI);
        rb->lcd_set_drawmode(DRMODE_FG);
        rb->lcd_set_foreground(i == 0 ? rg.acc : rg.dim);
        rb->lcd_putsxy(PANEL_CX - 38, y, name[i]);
        rb->snprintf(s, sizeof s, "%d", tally(who[i]));
        int w;
        rb->lcd_getstringsize(s, &w, NULL);
        rb->lcd_set_foreground(rg.fg);
        rb->lcd_putsxy(PANEL_CX + 38 - w, y, s);
        rb->lcd_set_drawmode(DRMODE_SOLID);
    }
    rb->lcd_update();
}

static void record(int result)
{
    char k[16];
    tally_key(k, sizeof k, result == 1 ? "me" : result == 2 ? "droid" : "ties");
    rg_set(GAME, k, rg_get(GAME, k, 0) + 1);
    rg_save();
}

static void end_screen(int w)
{
    int mood = w == 2 ? RG_MOOD_HAPPY : w == 1 ? RG_MOOD_DIM : RG_MOOD_FLAT;
    draw(mood, w == 1 ? "You win" : w == 2 ? "Droid wins" : "A tie", false);
}

/* returns the result 1, 2, 3, or -1 quit, -2 USB */
static int play(bool droid_first)
{
    rb->memset(board, 0, sizeof board);
    win_line = -1;
    cursor = 4;
    bool my_turn = !droid_first;
    while (true)
    {
        int w = winner_line(&win_line);
        if (w)
        {
            if (w == 3) win_line = -1;
            return w;
        }
        if (!my_turn)
        {
            draw(RG_MOOD_NORMAL, "Thinking...", false);
            rb->sleep(HZ / 2);
            int m = droid_move();
            if (m >= 0)
                board[m] = 2;
            my_turn = true;
            continue;
        }
        draw(RG_MOOD_NORMAL, "Your turn", true);
        long b = rb->button_get(true);
        rg_feed(b);
        switch (b)
        {
            case BUTTON_SCROLL_FWD:
            case BUTTON_SCROLL_FWD | BUTTON_REPEAT:
            case BUTTON_SCROLL_BACK:
            case BUTTON_SCROLL_BACK | BUTTON_REPEAT:
            {   /* an eighth of a turn moves one square */
                static int acc;
                int st = rg_wheel_steps(&acc, 12);
                cursor = ((cursor + st) % 9 + 9) % 9;
                break;
            }
            case BUTTON_RIGHT:
                cursor = (cursor + 1) % 9;
                break;
            case BUTTON_LEFT:
                cursor = (cursor + 8) % 9;
                break;
            case BUTTON_SELECT | BUTTON_REL:
                if (!board[cursor])
                {
                    board[cursor] = 1;
                    my_turn = false;
                }
                break;
            case BUTTON_MENU | BUTTON_REL:
            {
                bool usb;
                rg_screen_end();
                bool resume = rg_pause(&usb);
                rg_screen_begin();
                if (usb) return -2;
                if (!resume) return -1;
                break;
            }
            default:
                if (rb->default_event_handler(b) == SYS_USB_CONNECTED)
                    return -2;
                break;
        }
    }
}

enum plugin_status plugin_start(const void *parameter)
{
    (void)parameter;
    rg_init();
    bool usb = false;
#ifdef SIMULATOR
    {   /* screenshots: M1X_TTT_SHOW=win|loss|tie shows that end screen */
        extern char *getenv(const char *);
        const char *e = getenv("M1X_TTT_SHOW");
        if (e)
        {
            static const char wins[9] = { 1,1,1, 2,2,0, 0,0,0 };
            static const char loss[9] = { 2,1,1, 0,2,1, 0,0,2 };
            static const char tie[9]  = { 1,2,1, 1,2,2, 2,1,1 };
            const char *src = e[0] == 'w' ? wins : e[0] == 'l' ? loss : tie;
            rb->memcpy(board, src, 9);
            win_line = -1;
            int w = winner_line(&win_line);
            if (w == 3) win_line = -1;
            rg_screen_begin();
            end_screen(w);
            rb->sleep(HZ * 4);
            rg_screen_end();
            return PLUGIN_OK;
        }
    }
#endif
    while (!usb && rg_start_card("Tic-Tac-Toe", GAME, opts, 1, detail, &usb))
    {
        bool again = true;
        while (again && !usb)
        {
            bool droid_first = rg_get(GAME, "first", 0) == 1;
            rg_screen_begin();
            int w = play(droid_first);
            if (w > 0)
            {
                record(w);
                rg_set(GAME, "first", droid_first ? 0 : 1);   /* take turns going first */
                rg_save();
                end_screen(w);
                rb->sleep(HZ * 3 / 2);
            }
            rg_screen_end();
            if (w == -2) { usb = true; break; }
            if (w == -1) break;
            char d[64];
            rb->snprintf(d, sizeof d, "%s Me %d, Droid %d, Ties %d.",
                         w == 1 ? "You win!" : w == 2 ? "The droid wins." : "A tie.",
                         tally("me"), tally("droid"), tally("ties"));
            again = rg_play_again(d, &usb);
        }
    }
    rg_save();
    return usb ? PLUGIN_USB_CONNECTED : PLUGIN_OK;
}
