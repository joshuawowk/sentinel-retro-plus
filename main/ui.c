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

#define ROW_H    56
#define LIST_Y   110
#define LIST_X   80
#define ROWS     ((VIDEO_H - LIST_Y - 70) / ROW_H)
#define MAX_GAMES 1000

static canvas_t s_c;

typedef struct {
    const char *title;
    const char *hint;
    int count;
    const char *(*label)(int i, char *buf, size_t len);
    const char *(*detail)(int i, char *buf, size_t len);    /* right-hand column, may be NULL */
} list_t;

static void begin(const char *title)
{
    s_c = (canvas_t){.px = video_canvas(), .w = VIDEO_W, .h = VIDEO_H};
    draw_rect(&s_c, 0, 0, VIDEO_W, VIDEO_H, C_BLACK);
    draw_rect(&s_c, 0, 0, VIDEO_W, 84, C_PANEL);
    draw_text(&s_c, 40, 26, 4, C_ACCENT, title);
}

static void footer(const char *hint)
{
    draw_text(&s_c, 40, VIDEO_H - 44, 2, C_GREY, hint);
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

    begin(l->title);
    char buf[160], dbuf[64];
    for (int r = 0; r < ROWS && *top + r < l->count; r++) {
        int i = *top + r, y = LIST_Y + r * ROW_H;
        if (i == *sel) {
            draw_rect(&s_c, LIST_X - 20, y - 4, VIDEO_W - 2 * (LIST_X - 20), ROW_H - 8, C_SEL);
        }
        int dw = 0;
        if (l->detail) {
            const char *d = l->detail(i, dbuf, sizeof(dbuf));
            dw = draw_text_width(3, d);
            draw_text(&s_c, VIDEO_W - LIST_X - dw, y + 8, 3, C_GREY, d);
        }
        draw_text_fit(&s_c, LIST_X, y + 8, 3, C_WHITE, l->label(i, buf, sizeof(buf)),
                      VIDEO_W - 2 * LIST_X - dw - 24);
    }
    if (*top > 0) {
        draw_text(&s_c, VIDEO_W - 60, LIST_Y - 24, 2, C_GREY, "^");
    }
    if (*top + ROWS < l->count) {
        draw_text(&s_c, VIDEO_W - 60, LIST_Y + ROWS * ROW_H - 12, 2, C_GREY, "v");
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
        if (ev.y < 84 && ev.x < 400) {
            return -1;                  /* the title bar's left part goes back */
        }
        if (ev.y >= LIST_Y - 4) {
            int i = *top + (ev.y - (LIST_Y - 4)) / ROW_H;
            if (i < l->count && (ev.y - (LIST_Y - 4)) / ROW_H < ROWS) {
                *sel = i;
                return i;
            }
        }
        break;
    case NAV_DRAG:
        drag_acc += ev.dy;
        while (drag_acc <= -ROW_H && *top + ROWS < l->count) {
            drag_acc += ROW_H;
            (*top)++;
            if (*sel < *top) {
                *sel = *top;
            }
        }
        while (drag_acc >= ROW_H && *top > 0) {
            drag_acc -= ROW_H;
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
    begin(title);
    /* Wrap at word boundaries, 40 characters a line at scale 3 */
    const char *p = text;
    int y = 160;
    while (*p && y < VIDEO_H - 120) {
        int n = (int)strlen(p), cut = n;
        if (n > 40) {
            cut = 40;
            while (cut > 0 && p[cut] != ' ') {
                cut--;
            }
            if (cut == 0) {
                cut = 40;
            }
        }
        char line[48];
        snprintf(line, sizeof(line), "%.*s", cut, p);
        draw_text(&s_c, 80, y, 3, C_WHITE, line);
        y += 40;
        p += cut;
        while (*p == ' ') {
            p++;
        }
    }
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
    list_t l = {.title = core->name, .hint = "Enter: choose   Esc: resume", .count = 3, .label = pause_label};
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
        list_t l = {.title = title, .hint = "Arrows: choose   Enter: play   Esc: back", .count = s_ngames,
                    .label = game_label};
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
    begin("About Retro Plus");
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
    int y = 110;
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
        draw_text(&s_c, 60, y, 2, i < 3 ? C_WHITE : C_GREY, lines[i]);
        y += 30;
    }
    char ver[64];
    snprintf(ver, sizeof(ver), "Version %s", esp_app_get_description()->version);
    draw_text(&s_c, 60, y + 10, 2, C_GREY, ver);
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
    snprintf(buf, len, "%s", i == s_ncores ? "About" : "Back to the launcher");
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
        list_t l = {.title = "Retro Plus", .hint = "Arrows: choose   Enter: open", .count = s_ncores + 2,
                    .label = home_label, .detail = home_detail};
        int c = list_step(&l, &sel, &top, "home");
        if (c < 0) {
            continue;
        }
        if (c < s_ncores) {
            games_screen(plus_cores[c]);
            free_games();
            rescan = true;
        } else if (c == s_ncores) {
            about_screen();
        } else {
            board_backlight(0);
            sapp_return_to_launcher();
        }
    }
}
