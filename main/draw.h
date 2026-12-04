/*
 * Retro Plus: drawing into an RGB565 canvas (rectangles and an 8x8 font, scaled).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stdint.h>

#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))

#define C_BLACK  RGB(0, 0, 0)
#define C_WHITE  RGB(255, 255, 255)
#define C_GREY   RGB(150, 150, 160)
#define C_DIM    RGB(70, 70, 80)
#define C_PANEL  RGB(28, 30, 38)
#define C_ACCENT RGB(255, 170, 40)
#define C_SEL    RGB(60, 90, 160)
#define C_RED    RGB(230, 70, 60)

typedef struct {
    uint16_t *px;
    int w, h;           /* the canvas is w pixels wide, rows follow each other */
} canvas_t;

void draw_rect(const canvas_t *c, int x, int y, int w, int h, uint16_t color);
void draw_frame(const canvas_t *c, int x, int y, int w, int h, int t, uint16_t color);
/* Text with the top-left corner at (x, y), each glyph 8*scale pixels; returns the end x. */
int draw_text(const canvas_t *c, int x, int y, int scale, uint16_t color, const char *s);
int draw_text_width(int scale, const char *s);
/* Text cut to fit max_w pixels (ends in ".." when cut). */
int draw_text_fit(const canvas_t *c, int x, int y, int scale, uint16_t color, const char *s, int max_w);
void draw_text_centered(const canvas_t *c, int cx, int y, int scale, uint16_t color, const char *s);
