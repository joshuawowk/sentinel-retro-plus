/*
 * Retro Plus: the picture (see video.c).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

#define VIDEO_W 1280        /* logical (landscape) size */
#define VIDEO_H 720

typedef struct {
    uint32_t frames, failed;
    uint32_t wait_us, copy_us;      /* last frame: waiting for the PPA and a free buffer; starting it */
    float scale;
} video_stats_t;

esp_err_t video_init(void);
int video_rotation(void);
void video_set_rotation(int quarter_turns);
void video_touch_to_logical(int nx, int ny, int *lx, int *ly);

/* Menus: draw into the canvas (VIDEO_W x VIDEO_H RGB565), then present it. */
uint16_t *video_canvas(void);
void video_present_canvas(void);

/*
 * Games: set the picture size; the picture is scaled to the screen height (in 1/16 steps) and
 * centred. draw_around draws the rest of the screen (on-screen controls) into the canvas, given
 * the picture's logical x, y, w, h. Then show each frame.
 */
void video_game_layout(int w, int h, void (*draw_around)(uint16_t *canvas, const int pic[4]));
void video_game_picture(int out[4]);
/* Hand a frame to the PPA (it returns at once). Leave `pixels` alone until video_finish(), or the
 * next video_show_frame(), has returned. */
void video_show_frame(const uint16_t *pixels, int w, int h, int stride);
/* Show the frame handed over if the PPA is done with it (call once a frame, after the sound). */
void video_poll(void);
/* Wait for the PPA and show its frame: before menus, and when a game ends. */
void video_finish(void);
/* The canvas changed (a control lit up): copy it to the buffers again. */
void video_refresh_layout(void);
const video_stats_t *video_stats(void);
