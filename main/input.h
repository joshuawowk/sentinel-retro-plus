/*
 * Retro Plus: the controls. The Tab5 Keyboard, the touch panel and test injection, turned into
 * menu events and the console's buttons.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    NAV_NONE = 0,
    NAV_UP,
    NAV_DOWN,
    NAV_LEFT,
    NAV_RIGHT,
    NAV_OK,
    NAV_BACK,
    NAV_TAP,        /* x, y: a finger lifted without moving far */
    NAV_DRAG,       /* dy: a finger moved this much since the last event */
} nav_kind_t;

typedef struct {
    nav_kind_t kind;
    int x, y, dy;   /* logical coordinates */
} nav_t;

void input_setup(void);

/* Menus: the next event, waiting up to wait_ms. */
nav_t input_nav(int wait_ms);

/* Games: enter and leave game controls (the keyboard switches to raw keys). */
void input_game_begin(void);
void input_game_end(void);
/* The buttons held now (PAD_* bits); *menu is set once when the menu is asked for. */
uint32_t input_game_poll(bool *menu);
/* Draw the on-screen controls around the picture (logical pic: x, y, w, h). */
/* Face buttons the next controls drawn have: 2 (B, A) or 3 (Genesis A, B, C). */
void input_set_buttons(int buttons);
void input_draw_controls(uint16_t *canvas, const int pic[4]);

/* Tests: hold buttons for ms; inject a menu event; touch a logical point for ms. */
void input_inject_pad(uint32_t bits, int ms);
void input_inject_nav(nav_kind_t kind);
bool input_inject_usage(uint8_t usage);   /* a menu key by USB HID usage (console `kbd key`); false when it has no menu meaning */
void input_inject_touch(int x, int y, int ms);
uint32_t input_last_pad(void);
uint32_t input_last_keys(void);     /* the part of it from keyboard keys */
/* Where the touch controls are (logical centres; the d-pad also its radius). */
void input_describe(char *buf, size_t len);
const char *input_source(void);     /* where the last buttons came from: none/keys/touch/test */
