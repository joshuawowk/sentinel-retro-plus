/*
 * Retro Plus: the controls.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Keyboard in menus: arrows move, Enter opens, Esc goes back (the keyboard's HID mode, one key at a
 * time). In games the keyboard is in raw mode, so keys held together all count: arrows are the
 * d-pad, X or K is A, Z or J is B, C or L is C (Genesis), Enter is Start, Space is Select, Esc
 * opens the menu.
 * Touch in games: a d-pad on the left, A and B (and C for the Genesis) on the right, Start and
 * Select below them, Menu at the top left; several fingers at once.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "draw.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "input.h"
#include "plus_core.h"
#include "video.h"

/* HID usages */
#define K_RIGHT 0x4F
#define K_LEFT  0x50
#define K_DOWN  0x51
#define K_UP    0x52
#define K_ENTER 0x28
#define K_ESC   0x29
#define K_BKSP  0x2A
#define K_SPACE 0x2C
#define K_X     0x1B
#define K_Z     0x1D
#define K_J     0x0D
#define K_K     0x0E
#define K_C     0x06
#define K_L     0x0F

static QueueHandle_t s_navq;
static bool s_held[5][14];
static uint32_t s_test_bits;
static int64_t s_test_until;
static int s_touch_x = -1, s_touch_y, s_touch_ms;
static int64_t s_touch_until;
static uint32_t s_last_pad, s_last_keys;
static const char *s_source = "none";

/* On-screen controls, logical coordinates */
typedef struct {
    int x, y, r;            /* circles (r > 0) */
} circle_t;
static struct {
    circle_t dpad, a, b, c;     /* c.r == 0 when the core has two buttons */
    int start[4], select[4], menu[4];
    bool valid;
} s_ctl;

void input_setup(void)
{
    s_navq = xQueueCreate(16, sizeof(nav_t));
}

void input_inject_nav(nav_kind_t kind)
{
    nav_t ev = {.kind = kind};
    xQueueSend(s_navq, &ev, 0);
}

void input_inject_pad(uint32_t bits, int ms)
{
    s_test_bits = bits;
    s_test_until = esp_timer_get_time() + (int64_t)ms * 1000;
}

void input_inject_touch(int x, int y, int ms)
{
    s_touch_x = x;
    s_touch_y = y;
    s_touch_ms = ms;
    s_touch_until = esp_timer_get_time() + (int64_t)ms * 1000;
}

uint32_t input_last_pad(void)
{
    return s_last_pad;
}

uint32_t input_last_keys(void)
{
    return s_last_keys;
}

const char *input_source(void)
{
    return s_source;
}

/* All fingers on the panel (or the injected one), logical coordinates. */
static int touches(int *xs, int *ys, int max)
{
    if (s_touch_x >= 0) {
        if (esp_timer_get_time() < s_touch_until) {
            xs[0] = s_touch_x;
            ys[0] = s_touch_y;
            return 1;
        }
        s_touch_x = -1;
        return 0;
    }
    board_touch_pt_t pts[BOARD_TOUCH_MAX];
    int n = board_touch_points(pts, BOARD_TOUCH_MAX);
    if (n > max) {
        n = max;
    }
    for (int i = 0; i < n; i++) {
        video_touch_to_logical(pts[i].x, pts[i].y, &xs[i], &ys[i]);
    }
    return n;
}

/* ---- menus ---- */

static nav_kind_t nav_of_usage(uint8_t u)
{
    switch (u) {
    case K_UP: return NAV_UP;
    case K_DOWN: return NAV_DOWN;
    case K_LEFT: return NAV_LEFT;
    case K_RIGHT: return NAV_RIGHT;
    case K_ENTER: case K_SPACE: return NAV_OK;
    case K_ESC: case K_BKSP: return NAV_BACK;
    default: return NAV_NONE;
    }
}

/* Test path: a keyboard key by its USB HID usage, through the same key-to-menu mapping a real key uses. */
bool input_inject_usage(uint8_t usage)
{
    nav_kind_t kind = nav_of_usage(usage);
    if (kind == NAV_NONE) {
        return false;
    }
    input_inject_nav(kind);
    return true;
}

nav_t input_nav(int wait_ms)
{
    static bool down;
    static int x0, y0, last_y, moved;
    int64_t until = esp_timer_get_time() + (int64_t)wait_ms * 1000;
    for (;;) {
        nav_t ev;
        if (xQueueReceive(s_navq, &ev, 0) == pdTRUE) {
            return ev;
        }
        board_kbd_event_t k;
        while (board_kbd_get(&k)) {
            if (k.keycode) {
                nav_kind_t kind = nav_of_usage(k.keycode);
                if (kind != NAV_NONE) {
                    return (nav_t){.kind = kind};
                }
            }
        }
        board_kbd_key_t rk;     /* raw mode is only on in games; drain anything left over */
        while (board_kbd_get_key(&rk)) {
        }
        int xs[BOARD_TOUCH_MAX], ys[BOARD_TOUCH_MAX];
        int n = touches(xs, ys, BOARD_TOUCH_MAX);
        if (n > 0) {
            if (!down) {
                down = true;
                x0 = xs[0];
                y0 = last_y = ys[0];
                moved = 0;
            } else if (abs(ys[0] - y0) > 24 || moved) {
                int dy = ys[0] - last_y;
                last_y = ys[0];
                if (dy) {
                    moved = 1;
                    return (nav_t){.kind = NAV_DRAG, .dy = dy};
                }
            }
        } else if (down) {
            down = false;
            if (!moved) {
                return (nav_t){.kind = NAV_TAP, .x = x0, .y = y0};
            }
        }
        if (esp_timer_get_time() >= until) {
            return (nav_t){.kind = NAV_NONE};
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

/* ---- games ---- */

void input_game_begin(void)
{
    memset(s_held, 0, sizeof(s_held));
    board_kbd_set_raw(true);
    board_kbd_event_t k;
    while (board_kbd_get(&k)) {
    }
}

void input_game_end(void)
{
    board_kbd_set_raw(false);
    memset(s_held, 0, sizeof(s_held));
}

static uint32_t pad_of_usage(uint8_t u)
{
    switch (u) {
    case K_UP: return PAD_UP;
    case K_DOWN: return PAD_DOWN;
    case K_LEFT: return PAD_LEFT;
    case K_RIGHT: return PAD_RIGHT;
    case K_X: case K_K: return PAD_A;
    case K_Z: case K_J: return PAD_B;
    case K_C: case K_L: return PAD_C;
    case K_ENTER: return PAD_START;
    case K_SPACE: return PAD_SELECT;
    default: return 0;
    }
}

static bool in_rect(const int r[4], int x, int y)
{
    return x >= r[0] && y >= r[1] && x < r[0] + r[2] && y < r[1] + r[3];
}

static bool in_circle(const circle_t *c, int x, int y, float slack)
{
    float dx = (float)(x - c->x), dy = (float)(y - c->y), r = c->r * slack;
    return c->r > 0 && dx * dx + dy * dy <= r * r;
}

static uint32_t dpad_bits(int x, int y)
{
    float dx = (float)(x - s_ctl.dpad.x), dy = (float)(y - s_ctl.dpad.y);
    if (dx * dx + dy * dy < (s_ctl.dpad.r * 0.2f) * (s_ctl.dpad.r * 0.2f)) {
        return 0;               /* the middle: nothing */
    }
    /* Eight sectors of 45 degrees, centred on the directions */
    float a = atan2f(dy, dx) * 180.0f / (float)M_PI;     /* 0 = right, 90 = down */
    if (a < 0) {
        a += 360.0f;
    }
    int sector = (int)((a + 22.5f) / 45.0f) % 8;
    static const uint32_t dirs[8] = {PAD_RIGHT, PAD_RIGHT | PAD_DOWN, PAD_DOWN, PAD_DOWN | PAD_LEFT,
                                     PAD_LEFT, PAD_LEFT | PAD_UP, PAD_UP, PAD_UP | PAD_RIGHT};
    return dirs[sector];
}

uint32_t input_game_poll(bool *menu)
{
    *menu = false;
    uint32_t keys = 0, touch = 0, test = 0;

    board_kbd_key_t k;
    while (board_kbd_get_key(&k)) {
        if (k.row < 5 && k.col < 14) {
            s_held[k.row][k.col] = k.pressed;
            if (k.pressed && board_kbd_usage(&k) == K_ESC) {
                *menu = true;
            }
        }
    }
    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < 14; c++) {
            if (s_held[r][c]) {
                board_kbd_key_t kk = {.row = (uint8_t)r, .col = (uint8_t)c};
                keys |= pad_of_usage(board_kbd_usage(&kk));
            }
        }
    }
    board_kbd_event_t ev;       /* HID events, if the keyboard dropped back to HID mode */
    while (board_kbd_get(&ev)) {
        if (ev.keycode == K_ESC) {
            *menu = true;
        }
    }

    static bool menu_down;
    bool menu_now = false;
    if (s_ctl.valid) {
        int xs[BOARD_TOUCH_MAX], ys[BOARD_TOUCH_MAX];
        int n = touches(xs, ys, BOARD_TOUCH_MAX);
        for (int i = 0; i < n; i++) {
            int x = xs[i], y = ys[i];
            if (in_rect(s_ctl.menu, x, y)) {
                menu_now = true;
            } else if (in_circle(&s_ctl.dpad, x, y, 1.5f)) {
                touch |= dpad_bits(x, y);
            } else if (in_circle(&s_ctl.a, x, y, s_ctl.c.r ? 1.15f : 1.35f)) {
                touch |= PAD_A;
            } else if (in_circle(&s_ctl.b, x, y, s_ctl.c.r ? 1.15f : 1.35f)) {
                touch |= PAD_B;
            } else if (in_circle(&s_ctl.c, x, y, 1.15f)) {
                touch |= PAD_C;
            } else if (in_rect(s_ctl.start, x, y)) {
                touch |= PAD_START;
            } else if (in_rect(s_ctl.select, x, y)) {
                touch |= PAD_SELECT;
            }
        }
    }
    if (menu_down && !menu_now) {
        *menu = true;           /* on release, so the finger is not on a game button next */
    }
    menu_down = menu_now;

    if (s_test_bits && esp_timer_get_time() < s_test_until) {
        test = s_test_bits;
    } else {
        s_test_bits = 0;
    }

    uint32_t pad = keys | touch | test;
    if (pad) {
        s_source = test ? "test" : touch ? "touch" : "keys";
    }
    s_last_pad = pad;
    s_last_keys = keys;
    return pad;
}

void input_describe(char *buf, size_t len)
{
    if (!s_ctl.valid) {
        snprintf(buf, len, "touch=none");
        return;
    }
    int n = snprintf(buf, len, "dpad=%d,%d,%d a=%d,%d b=%d,%d start=%d,%d select=%d,%d menu=%d,%d", s_ctl.dpad.x,
                     s_ctl.dpad.y, s_ctl.dpad.r, s_ctl.a.x, s_ctl.a.y, s_ctl.b.x, s_ctl.b.y,
                     s_ctl.start[0] + s_ctl.start[2] / 2, s_ctl.start[1] + s_ctl.start[3] / 2,
                     s_ctl.select[0] + s_ctl.select[2] / 2, s_ctl.select[1] + s_ctl.select[3] / 2,
                     s_ctl.menu[0] + s_ctl.menu[2] / 2, s_ctl.menu[1] + s_ctl.menu[3] / 2);
    if (s_ctl.c.r > 0 && n > 0 && (size_t)n < len) {
        snprintf(buf + n, len - (size_t)n, " c=%d,%d", s_ctl.c.x, s_ctl.c.y);
    }
}

static void ring(const canvas_t *c, const circle_t *ci, uint16_t color)
{
    /* A circle outline 4 pixels wide */
    for (int y = -ci->r; y <= ci->r; y++) {
        for (int x = -ci->r; x <= ci->r; x++) {
            int d2 = x * x + y * y;
            if (d2 <= ci->r * ci->r && d2 >= (ci->r - 4) * (ci->r - 4)) {
                int px = ci->x + x, py = ci->y + y;
                if (px >= 0 && py >= 0 && px < c->w && py < c->h) {
                    c->px[py * c->w + px] = color;
                }
            }
        }
    }
}

static void button_rect(const canvas_t *c, const int r[4], const char *label)
{
    draw_frame(c, r[0], r[1], r[2], r[3], 3, GFX565_EDGE);
    draw_text_centered(c, r[0] + r[2] / 2, r[1] + (r[3] - 16) / 2, 2, GFX565_MUTED, label);
}

static int s_buttons = 2;

void input_set_buttons(int buttons)
{
    s_buttons = buttons >= 3 ? 3 : 2;
}

void input_draw_controls(uint16_t *px, const int pic[4])
{
    canvas_t c = {.px = px, .w = VIDEO_W, .h = VIDEO_H};
    int lw = pic[0], rx = pic[0] + pic[2], rw = VIDEO_W - rx;
    memset(&s_ctl, 0, sizeof(s_ctl));
    if (lw < 100 || rw < 100) {
        s_ctl.valid = false;    /* no room: keyboard only */
        return;
    }
    int dr = lw / 2 - 16;
    if (dr > 130) {
        dr = 130;
    }
    s_ctl.dpad = (circle_t){.x = lw / 2, .y = VIDEO_H * 58 / 100, .r = dr};
    int br = rw / 5;
    if (br > 58) {
        br = 58;
    }
    if (s_buttons >= 3) {
        /* Genesis: B, A, C left to right and rising, as the pad's A, B, C */
        int sr = rw * 3 / 20;
        if (sr > 48) {
            sr = 48;
        }
        s_ctl.b = (circle_t){.x = rx + rw * 20 / 100, .y = VIDEO_H * 64 / 100, .r = sr};
        s_ctl.a = (circle_t){.x = rx + rw * 50 / 100, .y = VIDEO_H * 56 / 100, .r = sr};
        s_ctl.c = (circle_t){.x = rx + rw * 80 / 100, .y = VIDEO_H * 48 / 100, .r = sr};
    } else {
        s_ctl.a = (circle_t){.x = rx + rw * 70 / 100, .y = VIDEO_H * 52 / 100, .r = br};
        s_ctl.b = (circle_t){.x = rx + rw * 32 / 100, .y = VIDEO_H * 66 / 100, .r = br};
    }
    int bw = rw - 40 < 150 ? rw - 40 : 150;
    int start[4] = {rx + (rw - bw) / 2, VIDEO_H - 84, bw, 56};
    int lbw = lw - 40 < 150 ? lw - 40 : 150;
    int select[4] = {(lw - lbw) / 2, VIDEO_H - 84, lbw, 56};
    int menu[4] = {(lw - lbw) / 2, 24, lbw, 56};
    memcpy(s_ctl.start, start, sizeof(start));
    memcpy(s_ctl.select, select, sizeof(select));
    memcpy(s_ctl.menu, menu, sizeof(menu));
    s_ctl.valid = true;

    ring(&c, &s_ctl.dpad, GFX565_EDGE);
    int d = s_ctl.dpad.r * 6 / 10;
    draw_text_centered(&c, s_ctl.dpad.x, s_ctl.dpad.y - d - 8, 2, GFX565_MUTED, "^");
    draw_text_centered(&c, s_ctl.dpad.x, s_ctl.dpad.y + d - 8, 2, GFX565_MUTED, "v");
    draw_text_centered(&c, s_ctl.dpad.x - d, s_ctl.dpad.y - 8, 2, GFX565_MUTED, "<");
    draw_text_centered(&c, s_ctl.dpad.x + d, s_ctl.dpad.y - 8, 2, GFX565_MUTED, ">");
    /* With three buttons the labels are the Genesis pad's: A, B, C from the left */
    bool three = s_ctl.c.r > 0;
    ring(&c, &s_ctl.a, GFX565_EDGE);
    draw_text_centered(&c, s_ctl.a.x, s_ctl.a.y - 12, 3, GFX565_MUTED, three ? "B" : "A");
    ring(&c, &s_ctl.b, GFX565_EDGE);
    draw_text_centered(&c, s_ctl.b.x, s_ctl.b.y - 12, 3, GFX565_MUTED, three ? "A" : "B");
    if (three) {
        ring(&c, &s_ctl.c, GFX565_EDGE);
        draw_text_centered(&c, s_ctl.c.x, s_ctl.c.y - 12, 3, GFX565_MUTED, "C");
    }
    button_rect(&c, s_ctl.start, "START");
    button_rect(&c, s_ctl.select, "SELECT");
    button_rect(&c, s_ctl.menu, "MENU");
}
