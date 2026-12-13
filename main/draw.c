/*
 * Retro Plus: drawing into an RGB565 canvas (rectangles and an 8x8 font, scaled).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <math.h>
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

void draw_round_rect(const canvas_t *c, int x, int y, int w, int h, int r, uint16_t color)
{
    if (r * 2 > h) {
        r = h / 2;
    }
    if (r * 2 > w) {
        r = w / 2;
    }
    for (int j = 0; j < h; j++) {
        int dy = j < r ? r - j : (j >= h - r ? j - (h - r) + 1 : 0);   /* rows from the straight part */
        int inset = 0;
        if (dy > 0) {
            float fy = dy - 0.5f;
            inset = (int)ceilf(r - sqrtf((float)(r * r) - fy * fy));
        }
        draw_rect(c, x + inset, y + j, w - 2 * inset, 1, color);
    }
}

void draw_card(const canvas_t *c, int x, int y, int w, int h, int r, uint16_t fill, uint16_t border)
{
    draw_round_rect(c, x, y, w, h, r, border);
    draw_round_rect(c, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 0, fill);
}

/* Bytes in the UTF-8 character at s (1 for a stray continuation byte or the end). */
static int utf8_len(const char *s)
{
    unsigned char b = (unsigned char)*s;
    int n = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
    int i = 1;
    while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80) {
        i++;
    }
    return i;
}

static int utf8_chars(const char *s)
{
    int n = 0;
    while (*s) {
        s += utf8_len(s);
        n++;
    }
    return n;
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
    while (*s) {
        if (x + 8 * scale > c->w) {
            break;
        }
        int n = utf8_len(s);
        glyph(c, x, y, scale, color, n == 1 ? (unsigned char)*s : '?');
        s += n;
        x += 8 * scale;
    }
    return x;
}

int draw_text_width(int scale, const char *s)
{
    return utf8_chars(s) * 8 * scale;
}

int draw_text_fit(const canvas_t *c, int x, int y, int scale, uint16_t color, const char *s, int max_w)
{
    int n = utf8_chars(s), fit = max_w / (8 * scale);
    if (n <= fit) {
        return draw_text(c, x, y, scale, color, s);
    }
    char buf[160];
    if (fit < 3) {
        return x;
    }
    /* keep fit - 2 characters, then ".." (a character is never cut in the middle) */
    size_t keep = 0;
    for (int i = 0; i < fit - 2 && s[keep]; i++) {
        keep += utf8_len(s + keep);
    }
    if (keep > sizeof(buf) - 3) {
        keep = sizeof(buf) - 3;
    }
    memcpy(buf, s, keep);
    buf[keep] = '.';
    buf[keep + 1] = '.';
    buf[keep + 2] = 0;
    return draw_text(c, x, y, scale, color, buf);
}

void draw_text_centered(const canvas_t *c, int cx, int y, int scale, uint16_t color, const char *s)
{
    draw_text(c, cx - draw_text_width(scale, s) / 2, y, scale, color, s);
}
