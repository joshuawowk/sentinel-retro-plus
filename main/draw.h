/*
 * Retro Plus: drawing into an RGB565 canvas (rectangles and an 8x8 font, scaled).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stdint.h>

#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))

/*
 * The colours are the Sentinel design guide's tokens (GFX_C_* in sentinel-components' gfx_theme.h),
 * as RGB565. This app draws its menus into a canvas and does not link sapp_gfx or LVGL, so it
 * cannot include that header; keep these values equal to the guide's table (docs/design/ui.md).
 */
#define GFX565_BG        RGB(0x0D, 0x10, 0x14)   /* screen */
#define GFX565_CARD      RGB(0x1A, 0x1F, 0x27)   /* cards, dialogs */
#define GFX565_CARD_HI   RGB(0x24, 0x2B, 0x36)   /* buttons, raised list rows */
#define GFX565_LINE      RGB(0x2C, 0x34, 0x40)   /* card borders, scrollbar track */
#define GFX565_EDGE      RGB(0x6B, 0x76, 0x86)   /* edge that marks a control */
#define GFX565_TEXT      RGB(0xE8, 0xEC, 0xF1)
#define GFX565_MUTED     RGB(0x8A, 0x94, 0xA3)   /* secondary text, hints */
#define GFX565_ACCENT    RGB(0xF5, 0xA5, 0x24)   /* amber: selected row, primary button */
#define GFX565_ACCENT_FG RGB(0x1A, 0x12, 0x04)   /* text on amber */

typedef struct {
    uint16_t *px;
    int w, h;           /* the canvas is w pixels wide, rows follow each other */
} canvas_t;

void draw_rect(const canvas_t *c, int x, int y, int w, int h, uint16_t color);
/* A filled rectangle with rounded corners of radius r; draw_card adds a 1 px border. */
void draw_round_rect(const canvas_t *c, int x, int y, int w, int h, int r, uint16_t color);
void draw_card(const canvas_t *c, int x, int y, int w, int h, int r, uint16_t fill, uint16_t border);
void draw_frame(const canvas_t *c, int x, int y, int w, int h, int t, uint16_t color);
/* Text with the top-left corner at (x, y), each glyph 8*scale pixels; returns the end x. The font
 * is ASCII only: each UTF-8 character that is not ASCII shows as one "?". */
int draw_text(const canvas_t *c, int x, int y, int scale, uint16_t color, const char *s);
int draw_text_width(int scale, const char *s);
/* Text cut to fit max_w pixels (ends in ".." when cut). */
int draw_text_fit(const canvas_t *c, int x, int y, int scale, uint16_t color, const char *s, int max_w);
void draw_text_centered(const canvas_t *c, int cx, int y, int scale, uint16_t color, const char *s);
