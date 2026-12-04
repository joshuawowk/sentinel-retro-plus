/*
 * Retro Plus: state shared between the menus, the game loop and the console commands.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "plus_core.h"

#define APP_ROOT "/sdcard/retro"    /* games in APP_ROOT/<core id>/, saves in .../saves/ */
#define APP_PATH_MAX 256

typedef enum {
    REQ_NONE = 0,
    REQ_OPEN,       /* path: start this game */
    REQ_QUIT,       /* leave the game for its list */
    REQ_RESET,
    REQ_MENU,       /* open the pause menu */
    REQ_HOME,       /* back to the first screen */
} req_kind_t;

typedef struct {
    const char *state;              /* menu, playing, paused */
    char screen[32];                /* home, list:<id>, about, message, pause */
    int sel, count;                 /* selected row and rows on a list screen */
    char message[160];              /* the message screen's text */
    const plus_core_t *core;        /* the game's, while one is open */
    char path[APP_PATH_MAX];
    float fps;                      /* frames emulated per second, measured */
    uint32_t emu_us, present_us, audio_us;
    uint32_t frames, shown, skipped;
    uint32_t pic_crc;               /* CRC of the last picture asked for (cmds) */
    volatile bool pic_wanted;
    bool sd;
} app_status_t;

extern app_status_t g_app;

void app_request(req_kind_t kind, const char *path);
req_kind_t app_take_request(char *path, size_t len);

/* ui.c */
void ui_run(void);
void ui_message(const char *title, const char *text);
typedef enum { PAUSE_RESUME, PAUSE_RESET, PAUSE_QUIT } pause_choice_t;
pause_choice_t ui_pause_menu(const plus_core_t *core);

/* play.c: play a game until the player leaves it. Returns false if it did not open. */
bool play_run(const plus_core_t *core, const char *path);
/* The save file of a game: APP_ROOT/<id>/saves/<file name without extension>.sav */
void play_save_path(const plus_core_t *core, const char *path, char *out, size_t len);

/* cmds.c */
void cmds_register(void);
