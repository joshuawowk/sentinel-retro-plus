/*
 * Retro Plus: the menus. The first screen lists the systems, each system lists the games found in
 * its folder on the SD card, and a game's pause menu resumes, resets or leaves it.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "app.h"
#include "board.h"
#include "draw.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "input.h"
#include "sapp.h"
#include "video.h"

/*
 * Layout, from the design guide's screen frame (docs/design/ui.md): the header is 72 px high with
 * its button at y 16..72; the body runs from y 88 to y 704 with 24 px at each side; the hint (the
 * status line) is the last line, ending at y 704.
 */
#define MARGIN   24
#define HEAD_H   72
#define BTN_Y    16
#define BTN_H    56
#define LIST_Y   88
#define ROW_H    51                     /* a row; rows are ROW_STEP apart */
#define ROW_STEP 59
#define ROWS     10
#define MAX_GAMES 1000

static canvas_t s_c;

typedef struct {
    const char *title;
    const char *hint;
    const char *back;           /* the header button (RETURN_LABEL, "< Back"), or NULL for none */
    int count;
    const char *(*label)(int i, char *buf, size_t len);
    const char *(*detail)(int i, char *buf, size_t len);    /* right-hand column, may be NULL */
} list_t;

/* The first screen's way out (the shared rule: a house icon and "Return to Sentinel"). The menus draw their
 * own text in font8x8, which has no house, so the icon is drawn from rectangles. */
#define RETURN_LABEL "Return to Sentinel"
#define HOUSE_W 26
#define HOUSE_GAP 16

static bool has_house(const char *label)
{
    return strcmp(label, RETURN_LABEL) == 0;
}

/* A 26 x 22 house at (x, y): the roof in stepped bars, the walls, the door cut out in the button's colour. */
static void draw_house(int x, int y, uint16_t fg, uint16_t bg)
{
    for (int i = 0; i < 6; i++) {                       /* roof: bars 2 px high, 4 px wider each step */
        int w = 6 + i * 4;
        draw_rect(&s_c, x + (HOUSE_W - w) / 2, y + i * 2, w, 2, fg);
    }
    draw_rect(&s_c, x, y + 12, HOUSE_W, 2, fg);         /* eaves */
    draw_rect(&s_c, x + 3, y + 14, HOUSE_W - 6, 8, fg); /* walls */
    draw_rect(&s_c, x + (HOUSE_W - 6) / 2, y + 15, 6, 7, bg);   /* door */
}

/* The header button's rectangle (right-aligned, ending at the right margin). */
static void back_rect(const char *label, int r[4])
{
    int w = draw_text_width(3, label) + 2 * 26 + (has_house(label) ? HOUSE_W + HOUSE_GAP : 0);
    r[0] = VIDEO_W - MARGIN - w;
    r[1] = BTN_Y;
    r[2] = w;
    r[3] = BTN_H;
}

/* A screen: background, the title at x 24 in 32 px, and the way out as a button when there is one. */
static void begin(const char *title, const char *back)
{
    s_c = (canvas_t){.px = video_canvas(), .w = VIDEO_W, .h = VIDEO_H};
    draw_rect(&s_c, 0, 0, VIDEO_W, VIDEO_H, GFX565_BG);
    draw_text(&s_c, MARGIN, BTN_Y + (BTN_H - 32) / 2, 4, GFX565_TEXT, title);
    if (back) {
        int r[4];
        back_rect(back, r);
        draw_round_rect(&s_c, r[0], r[1], r[2], r[3], 12, GFX565_CARD_HI);
        int tx = r[0] + 26;
        if (has_house(back)) {
            draw_house(tx, r[1] + (r[3] - 22) / 2, GFX565_TEXT, GFX565_CARD_HI);
            tx += HOUSE_W + HOUSE_GAP;
        }
        draw_text(&s_c, tx, r[1] + (r[3] - 24) / 2, 3, GFX565_TEXT, back);
    }
}

/* The status line: the keys, right-aligned, the last line of the screen. */
static void footer(const char *hint)
{
    draw_text(&s_c, VIDEO_W - MARGIN - draw_text_width(2, hint), VIDEO_H - 16 - 16, 2, GFX565_MUTED, hint);
}

/* Draw a list and handle one event; returns the row chosen, -1 to go back, -2 for nothing yet. */
static int list_step(const list_t *l, int *sel, int *top, const char *screen)
{
    if (*sel >= l->count) {
        *sel = l->count - 1;
    }
    if (*sel < 0) {
        *sel = 0;
    }
    if (*sel < *top) {
        *top = *sel;
    }
    if (*sel >= *top + ROWS) {
        *top = *sel - ROWS + 1;
    }
    snprintf(g_app.screen, sizeof(g_app.screen), "%s", screen);
    g_app.sel = *sel;
    g_app.count = l->count;

    begin(l->title, l->back);
    char buf[160], dbuf[64];
    bool scroll = l->count > ROWS;
    int rx = VIDEO_W - MARGIN - (scroll ? 22 : 0);      /* the rows' right edge; a scrollbar needs 22 */
    for (int r = 0; r < ROWS && *top + r < l->count; r++) {
        int i = *top + r, y = LIST_Y + r * ROW_STEP;
        bool on = i == *sel;
        draw_round_rect(&s_c, MARGIN, y, rx - MARGIN, ROW_H, 12, on ? GFX565_ACCENT : GFX565_CARD_HI);
        uint16_t fg = on ? GFX565_ACCENT_FG : GFX565_TEXT;
        int dw = 0;
        if (l->detail) {
            const char *d = l->detail(i, dbuf, sizeof(dbuf));
            dw = draw_text_width(3, d);
            draw_text(&s_c, rx - MARGIN - dw, y + (ROW_H - 24) / 2, 3, on ? GFX565_ACCENT_FG : GFX565_MUTED, d);
        }
        draw_text_fit(&s_c, 2 * MARGIN, y + (ROW_H - 24) / 2, 3, fg, l->label(i, buf, sizeof(buf)),
                      rx - 3 * MARGIN - dw - 24);
    }
    if (scroll) {
        /* a scrollbar: track LINE, thumb amber (the guide's bar) */
        int ty = LIST_Y, th = ROWS * ROW_STEP - (ROW_STEP - ROW_H);
        int bh = th * ROWS / l->count;
        if (bh < 32) {
            bh = 32;
        }
        int by = ty + (th - bh) * *top / (l->count - ROWS);
        draw_round_rect(&s_c, VIDEO_W - MARGIN - 6, ty, 6, th, 3, GFX565_LINE);
        draw_round_rect(&s_c, VIDEO_W - MARGIN - 6, by, 6, bh, 3, GFX565_ACCENT);
    }
    footer(l->hint);
    video_present_canvas();

    static int drag_acc;
    nav_t ev = input_nav(100);
    switch (ev.kind) {
    case NAV_UP: *sel = *sel > 0 ? *sel - 1 : l->count - 1; break;
    case NAV_DOWN: *sel = *sel + 1 < l->count ? *sel + 1 : 0; break;
    case NAV_LEFT: *sel -= ROWS; break;
    case NAV_RIGHT: *sel = *sel + ROWS < l->count ? *sel + ROWS : l->count - 1; break;
    case NAV_OK: return *sel;
    case NAV_BACK: return -1;
    case NAV_TAP:
        if (l->back) {
            int r[4];
            back_rect(l->back, r);
            if (ev.x >= r[0] && ev.x < r[0] + r[2] && ev.y >= r[1] && ev.y < r[1] + r[3]) {
                return -1;              /* the header button */
            }
        }
        if (ev.y >= LIST_Y) {
            int i = *top + (ev.y - LIST_Y) / ROW_STEP;
            if (i < l->count && (ev.y - LIST_Y) / ROW_STEP < ROWS) {
                *sel = i;
                return i;
            }
        }
        break;
    case NAV_DRAG:
        drag_acc += ev.dy;
        while (drag_acc <= -ROW_STEP && *top + ROWS < l->count) {
            drag_acc += ROW_STEP;
            (*top)++;
            if (*sel < *top) {
                *sel = *top;
            }
        }
        while (drag_acc >= ROW_STEP && *top > 0) {
            drag_acc -= ROW_STEP;
            (*top)--;
            if (*sel >= *top + ROWS) {
                *sel = *top + ROWS - 1;
            }
        }
        break;
    default: break;
    }
    return -2;
}

/* ---- messages ---- */

void ui_message(const char *title, const char *text)
{
    snprintf(g_app.message, sizeof(g_app.message), "%s", text);
    snprintf(g_app.screen, sizeof(g_app.screen), "message");
    s_c = (canvas_t){.px = video_canvas(), .w = VIDEO_W, .h = VIDEO_H};
    draw_rect(&s_c, 0, 0, VIDEO_W, VIDEO_H, GFX565_BG);
    /* A dialog: a centred card, 960 px wide, as high as its text. The body wraps at word
     * boundaries, 37 characters a line at 24 px. */
    enum { CARD_W = 960, COLS = 37, MAX_LINES = 8 };
    int start[MAX_LINES], len[MAX_LINES], nl = 0;
    const char *p = text;
    while (*p && nl < MAX_LINES) {
        int n = (int)strlen(p), cut = n;
        if (n > COLS) {
            cut = COLS;
            while (cut > 0 && p[cut] != ' ') {
                cut--;
            }
            if (cut == 0) {
                cut = COLS;
            }
        }
        start[nl] = (int)(p - text);
        len[nl++] = cut;
        p += cut;
        while (*p == ' ') {
            p++;
        }
    }
    int btn_w = draw_text_width(3, "OK") + 2 * 26;
    int card_h = 24 + 24 + 24 + nl * 34 + 24 + BTN_H + 24;
    int cx = (VIDEO_W - CARD_W) / 2, cy = (VIDEO_H - card_h) / 2;
    draw_card(&s_c, cx, cy, CARD_W, card_h, 20, GFX565_CARD, GFX565_LINE);
    draw_text_fit(&s_c, cx + MARGIN, cy + 24, 3, GFX565_TEXT, title, CARD_W - 2 * MARGIN);
    int y = cy + 24 + 24 + 24;
    for (int i = 0; i < nl; i++) {
        char line[COLS + 8];
        snprintf(line, sizeof(line), "%.*s", len[i], text + start[i]);
        draw_text(&s_c, cx + MARGIN, y, 3, GFX565_MUTED, line);
        y += 34;
    }
    int by = cy + card_h - 24 - BTN_H;
    draw_round_rect(&s_c, cx + CARD_W - MARGIN - btn_w, by, btn_w, BTN_H, 12, GFX565_ACCENT);
    draw_text(&s_c, cx + CARD_W - MARGIN - btn_w + 26, by + (BTN_H - 24) / 2, 3, GFX565_ACCENT_FG, "OK");
    footer("Enter, Esc or tap: OK");
    video_present_canvas();
    for (;;) {
        nav_t ev = input_nav(100);
        if (ev.kind == NAV_OK || ev.kind == NAV_BACK || ev.kind == NAV_TAP) {
            break;
        }
        char path[APP_PATH_MAX];
        req_kind_t r = app_take_request(path, sizeof(path));
        if (r != REQ_NONE) {
            if (r == REQ_OPEN || r == REQ_HOME) {
                app_request(r, path);   /* for the screen behind this one */
            }
            break;
        }
    }
    g_app.message[0] = 0;
}

/* ---- pause menu ---- */

static const char *const s_pause_items[] = {"Resume", "Reset", "Quit to the game list"};

static const char *pause_label(int i, char *buf, size_t len)
{
    (void)buf;
    (void)len;
    return s_pause_items[i];
}

pause_choice_t ui_pause_menu(const plus_core_t *core)
{
    list_t l = {.title = core->name, .hint = "Enter: choose   Esc: resume", .back = NULL, .count = 3,
                .label = pause_label};   /* no header button: the Resume row is the way back */
    int sel = 0, top = 0;
    for (;;) {
        char path[APP_PATH_MAX];
        req_kind_t r = app_take_request(path, sizeof(path));
        if (r == REQ_MENU) {
            return PAUSE_RESUME;        /* the menu request toggles */
        }
        if (r == REQ_RESET) {
            return PAUSE_RESET;
        }
        if (r == REQ_QUIT) {
            return PAUSE_QUIT;
        }
        if (r == REQ_OPEN || r == REQ_HOME) {
            app_request(r, path);       /* the game loop takes it on resume */
            return PAUSE_RESUME;
        }
        int c = list_step(&l, &sel, &top, "pause");
        if (c == -1 || c == 0) {
            return PAUSE_RESUME;
        }
        if (c == 1) {
            return PAUSE_RESET;
        }
        if (c == 2) {
            return PAUSE_QUIT;
        }
    }
}

/* ---- the games of one system ---- */

static char **s_games;
static int s_ngames;

static bool ext_ok(const plus_core_t *core, const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot || name[0] == '.') {
        return false;
    }
    char ext[12];
    snprintf(ext, sizeof(ext), "%s", dot);
    for (char *q = ext; *q; q++) {
        if (*q >= 'A' && *q <= 'Z') {
            *q += 32;
        }
    }
    const char *e = core->exts;
    size_t n = strlen(ext);
    while ((e = strstr(e, ext)) != NULL) {
        if ((e[n] == 0 || e[n] == ' ')) {
            return true;
        }
        e += n;
    }
    return false;
}

static int cmp_names(const void *a, const void *b)
{
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static void free_games(void)
{
    for (int i = 0; i < s_ngames; i++) {
        free(s_games[i]);
    }
    free(s_games);
    s_games = NULL;
    s_ngames = 0;
}

static int scan(const plus_core_t *core, bool keep)
{
    char dir[APP_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s/%s", APP_ROOT, core->id);
    if (keep) {
        free_games();
        s_games = calloc(MAX_GAMES, sizeof(char *));
    }
    int n = 0;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) != NULL && n < MAX_GAMES) {
            if (e->d_type == DT_DIR || !ext_ok(core, e->d_name)) {
                continue;
            }
            if (keep && s_games) {
                s_games[n] = strdup(e->d_name);
                if (!s_games[n]) {
                    break;
                }
            }
            n++;
        }
        closedir(d);
    }
    if (keep && s_games) {
        s_ngames = n;
        qsort(s_games, n, sizeof(char *), cmp_names);
    }
    return n;
}

static const char *game_label(int i, char *buf, size_t len)
{
    /* the file name without its extension */
    const char *name = s_games[i], *dot = strrchr(name, '.');
    snprintf(buf, len, "%.*s", dot ? (int)(dot - name) : (int)strlen(name), name);
    return buf;
}

static void games_screen(const plus_core_t *core)
{
    char title[64], screen[32], empty[160];
    snprintf(title, sizeof(title), "%s", core->name);
    snprintf(screen, sizeof(screen), "list:%s", core->id);
    int sel = 0, top = 0;
    for (;;) {
        scan(core, true);
        if (s_ngames == 0) {
            snprintf(empty, sizeof(empty), "No games yet. Copy %s files to the SD card, into the folder %s/%s.",
                     core->exts, APP_ROOT, core->id);
            snprintf(g_app.screen, sizeof(g_app.screen), "%s", screen);
            g_app.count = 0;
            ui_message(core->name, empty);
            return;
        }
        list_t l = {.title = title, .hint = "Arrows: choose   Enter: play   Esc: back", .back = "< Back",
                    .count = s_ngames, .label = game_label};
        int c;
        for (;;) {
            char path[APP_PATH_MAX];
            req_kind_t r = app_take_request(path, sizeof(path));
            if (r == REQ_OPEN || r == REQ_HOME) {
                app_request(r, path);
                return;
            }
            c = list_step(&l, &sel, &top, screen);
            if (c != -2) {
                break;
            }
        }
        if (c == -1) {
            return;
        }
        char path[APP_PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s/%s", APP_ROOT, core->id, s_games[c]);
        play_run(core, path);
        char next[APP_PATH_MAX];
        req_kind_t r = app_take_request(next, sizeof(next));
        if (r == REQ_OPEN || r == REQ_HOME) {
            app_request(r, next);
            return;
        }
    }
}

/* ---- about ---- */

static void about_screen(void)
{
    snprintf(g_app.screen, sizeof(g_app.screen), "about");
    begin("About Retro Plus", "< Back");
    draw_card(&s_c, MARGIN, LIST_Y, VIDEO_W - 2 * MARGIN, VIDEO_H - 16 - 16 - 16 - LIST_Y, 16, GFX565_CARD,
              GFX565_LINE);
    static const char *const lines[] = {
        "Free software under the GNU General Public License, version 3",
        "or later. You may share and change it under those terms.",
        "Source code: github.com/joshuawowk/sentinel-retro-plus",
        "",
        "NES: nofrendo, by Matthew Conte and others (LGPL 2.0),",
        "  as changed for retro-go by Alex Duchesne.",
        "Master System, Game Gear: SMS Plus by Charles MacDonald,",
        "  SMS Plus GX changes by Eke-Eke (GPL 2 or later), retro-go.",
        "Genesis: gwenesis by bzhxx (GPL 3 or later); 68000: Musashi by",
        "  Karl Stenerud (MIT); YM2612: from MAME (GPL 2 or later).",
        "Z80: z80 by Nicolas Allemand (MIT).",
        "Board support and app core: sentinel-components (MIT).",
        "Font: font8x8 by Daniel Hepper (public domain).",
        "",
        "No games are included. Play only games you own.",
    };
    int y = LIST_Y + MARGIN;
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
        draw_text(&s_c, 2 * MARGIN, y, 2, i < 3 ? GFX565_TEXT : GFX565_MUTED, lines[i]);
        y += 30;
    }
    char ver[64];
    snprintf(ver, sizeof(ver), "Version %s", esp_app_get_description()->version);
    draw_text(&s_c, 2 * MARGIN, y + 10, 2, GFX565_MUTED, ver);
    footer("Enter, Esc or tap: back");
    video_present_canvas();
    for (;;) {
        nav_t ev = input_nav(100);
        if (ev.kind == NAV_OK || ev.kind == NAV_BACK || ev.kind == NAV_TAP) {
            return;
        }
        char path[APP_PATH_MAX];
        req_kind_t r = app_take_request(path, sizeof(path));
        if (r == REQ_OPEN || r == REQ_HOME) {
            app_request(r, path);
            return;
        }
    }
}

/* ---- the first screen ---- */

static int s_counts[8];
static int s_ncores;

static const char *home_label(int i, char *buf, size_t len)
{
    if (i < s_ncores) {
        return plus_cores[i]->name;
    }
    (void)i;
    snprintf(buf, len, "About");
    return buf;
}

static const char *home_detail(int i, char *buf, size_t len)
{
    if (i >= s_ncores) {
        return "";
    }
    if (s_counts[i] == 1) {
        snprintf(buf, len, "1 game");
    } else {
        snprintf(buf, len, "%d games", s_counts[i]);
    }
    return buf;
}

static const plus_core_t *core_for_path(const char *path)
{
    for (int i = 0; plus_cores[i]; i++) {
        if (ext_ok(plus_cores[i], path)) {
            return plus_cores[i];
        }
    }
    return NULL;
}

static void make_folders(void)
{
    mkdir(APP_ROOT, 0777);
    for (int i = 0; plus_cores[i]; i++) {
        char p[APP_PATH_MAX];
        snprintf(p, sizeof(p), "%s/%s", APP_ROOT, plus_cores[i]->id);
        mkdir(p, 0777);
        snprintf(p, sizeof(p), "%s/%s/saves", APP_ROOT, plus_cores[i]->id);
        mkdir(p, 0777);
    }
}

void ui_run(void)
{
    s_ncores = 0;
    while (plus_cores[s_ncores]) {
        s_ncores++;
    }
    if (g_app.sd) {
        make_folders();
    }
    int sel = 0, top = 0;
    bool rescan = true;
    for (;;) {
        g_app.state = "menu";
        if (!g_app.sd) {
            ui_message("Retro Plus", "No SD card. Put in a card with your games in /retro/nes, /retro/sms, "
                                     "/retro/gg and /retro/md, then restart.");
            continue;
        }
        char path[APP_PATH_MAX];
        req_kind_t r = app_take_request(path, sizeof(path));
        if (r == REQ_OPEN) {
            const plus_core_t *core = core_for_path(path);
            if (core) {
                play_run(core, path);
            } else {
                ui_message("Retro Plus", "No system plays this kind of file.");
            }
            rescan = true;
            continue;
        }
        if (rescan) {
            for (int i = 0; i < s_ncores; i++) {
                s_counts[i] = scan(plus_cores[i], false);
            }
            rescan = false;
        }
        list_t l = {.title = "Retro Plus", .hint = "Arrows: choose   Enter: open   Esc: Return to Sentinel", .back = RETURN_LABEL,
                    .count = s_ncores + 1, .label = home_label, .detail = home_detail};
        int c = list_step(&l, &sel, &top, "home");
        if (c == -2) {
            continue;
        }
        if (c == -1) {
            /* Return to Sentinel in the header, or Esc: back to the launcher (this was the list's last row) */
            board_backlight(0);
            sapp_return_to_launcher();
            continue;
        }
        if (c < s_ncores) {
            games_screen(plus_cores[c]);
            free_games();
            rescan = true;
        } else {
            about_screen();
        }
    }
}
