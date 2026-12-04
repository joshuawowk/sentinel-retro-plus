/*
 * Retro Plus: drawing into an RGB565 canvas (rectangles and an 8x8 font, scaled).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <string.h>

#include "draw.h"
#include "font8x8_basic.h"      /* Daniel Hepper's 8x8 font, public domain */

void draw_rect(const canvas_t *c, int x, int y, int w, int h, uint16_t color)
{
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > c->w) {
        w = c->w - x;
    }
    if (y + h > c->h) {
        h = c->h - y;
    }
    for (int j = 0; j < h; j++) {
        uint16_t *row = c->px + (y + j) * c->w + x;
        for (int i = 0; i < w; i++) {
            row[i] = color;
        }
    }
}

void draw_frame(const canvas_t *c, int x, int y, int w, int h, int t, uint16_t color)
{
    draw_rect(c, x, y, w, t, color);
    draw_rect(c, x, y + h - t, w, t, color);
    draw_rect(c, x, y, t, h, color);
    draw_rect(c, x + w - t, y, t, h, color);
}

static void glyph(const canvas_t *c, int x, int y, int scale, uint16_t color, unsigned ch)
{
    const char *g = font8x8_basic[ch < 128 ? ch : '?'];
    for (int row = 0; row < 8; row++) {
        unsigned bits = (unsigned char)g[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (1u << col)) {       /* least significant bit is the leftmost pixel */
                draw_rect(c, x + col * scale, y + row * scale, scale, scale, color);
            }
        }
    }
}

int draw_text(const canvas_t *c, int x, int y, int scale, uint16_t color, const char *s)
{
    for (; *s; s++) {
        if (x + 8 * scale > c->w) {
            break;
        }
        glyph(c, x, y, scale, color, (unsigned char)*s);
        x += 8 * scale;
    }
    return x;
}

int draw_text_width(int scale, const char *s)
{
    return (int)strlen(s) * 8 * scale;
}

int draw_text_fit(const canvas_t *c, int x, int y, int scale, uint16_t color, const char *s, int max_w)
{
    int n = (int)strlen(s), fit = max_w / (8 * scale);
    if (n <= fit) {
        return draw_text(c, x, y, scale, color, s);
    }
    char buf[160];
    if (fit < 3) {
        return x;
    }
    if (fit > (int)sizeof(buf) - 1) {
        fit = sizeof(buf) - 1;
    }
    memcpy(buf, s, fit - 2);
    buf[fit - 2] = '.';
    buf[fit - 1] = '.';
    buf[fit] = 0;
    return draw_text(c, x, y, scale, color, buf);
}

void draw_text_centered(const canvas_t *c, int cx, int y, int scale, uint16_t color, const char *s)
{
    draw_text(c, cx - draw_text_width(scale, s) / 2, y, scale, color, s);
}
