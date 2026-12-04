/*
 * Retro Plus: the picture. Game frames are scaled and turned onto the panel by the pixel-processing
 * accelerator (PPA); menus are drawn into a landscape canvas that is turned onto the panel the
 * same way.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The panel is 720x1280 portrait; the app is landscape (1280x720 "logical" coordinates). With
 * quarter turn 1 (counter-clockwise, the launcher's default), logical (lx, ly) is native
 * (ly, 1279 - lx).
 *
 * A game frame is handed to the PPA without waiting: the PPA scales it while the CPU emulates the
 * next frame, and the buffer is shown once the PPA is done (video_poll, or the next frame). The
 * game loop calls video_finish() before the core writes its next picture.
 */
#include <string.h>

#include "board.h"
#include "driver/ppa.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "plus_util.h"
#include "video.h"

static const char *TAG = "video";

static ppa_client_handle_t s_ppa;
static uint16_t *s_canvas;              /* VIDEO_W x VIDEO_H, landscape */
static int s_rot = 1;
static video_stats_t s_stats;
static uint32_t s_layout_id;            /* bumped whenever the screen around the picture changes */
static uint32_t s_buf_layout[BOARD_FB_COUNT];   /* layout each frame buffer holds */
static int s_pic[4];                    /* x, y, w, h of the game picture, logical */
static SemaphoreHandle_t s_done;        /* given when the PPA finishes a frame handed over */
static bool s_pending;                  /* a frame is with the PPA; its buffer not yet shown */

/* Runs for every transfer; arg (the transfer's user_data) is set only for frames handed over. */
static bool IRAM_ATTR on_done(ppa_client_handle_t client, ppa_event_data_t *ev, void *arg)
{
    (void)client;
    (void)ev;
    BaseType_t woke = pdFALSE;
    if (arg) {
        xSemaphoreGiveFromISR(s_done, &woke);
    }
    return woke == pdTRUE;
}

esp_err_t video_init(void)
{
    s_canvas = plus_alloc_dma(VIDEO_W * VIDEO_H * 2);
    if (!s_canvas) {
        return ESP_ERR_NO_MEM;
    }
    s_done = xSemaphoreCreateBinary();
    if (!s_done) {
        return ESP_ERR_NO_MEM;
    }
    ppa_client_config_t cfg = {.oper_type = PPA_OPERATION_SRM, .max_pending_trans_num = 1};
    esp_err_t err = ppa_register_client(&cfg, &s_ppa);
    if (err == ESP_OK) {
        ppa_event_callbacks_t cbs = {.on_trans_done = on_done};
        err = ppa_client_register_event_callbacks(s_ppa, &cbs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "PPA: %s", esp_err_to_name(err));
    }
    return err;
}

uint16_t *video_canvas(void)
{
    return s_canvas;
}

int video_rotation(void)
{
    return s_rot;
}

void video_set_rotation(int quarter_turns)
{
    s_rot = (quarter_turns & 2) | 1;    /* 1 or 3: the two landscape ways round */
    s_layout_id++;
}

/* A logical rectangle as the native rectangle it lands on. */
static void to_native(int lx, int ly, int lw, int lh, int *nx, int *ny, int *nw, int *nh)
{
    if (s_rot == 1) {
        *nx = ly;
        *ny = BOARD_LCD_H - lx - lw;
    } else {
        *nx = BOARD_LCD_W - ly - lh;
        *ny = lx;
    }
    *nw = lh;
    *nh = lw;
}

void video_touch_to_logical(int nx, int ny, int *lx, int *ly)
{
    if (s_rot == 1) {
        *lx = BOARD_LCD_H - 1 - ny;
        *ly = nx;
    } else {
        *lx = ny;
        *ly = BOARD_LCD_W - 1 - nx;
    }
}

/*
 * The PPA stalls for good (no completion interrupt) when the last partial block of a transfer
 * leaves fewer bits than its FIFO holds in a particular way (ESP-IDF 5.4 has no workaround).
 * Shapes are checked the way the engine reads them; every shape this app uses passes, so this
 * only guards against a future picture size.
 */
static bool shape_safe(int w, int h)
{
    int bw = h, bh = w;         /* turned a quarter, the engine reads columns as rows */
    int w_left = bw % 64 ? bw % 64 : 64;
    for (int mb = 16; mb <= 32; mb *= 2) {
        int h_left = bh % mb ? bh % mb : mb;
        if ((bw > 64 || bh > mb) && w_left * h_left * 16 <= 2 * 1536) {
            return false;
        }
    }
    return true;
}

/* Scale and turn a w x h RGB565 image (stride in pixels) onto the back buffer at logical (lx, ly).
 * Blocking, or handed to the PPA (wait = false; on_done fires when it is finished). */
static bool put(const uint16_t *src, int w, int h, int stride, int lx, int ly, float scale, bool wait)
{
    if (!s_ppa || !shape_safe(w, h)) {
        return false;
    }
    int lw = (int)(w * scale), lh = (int)(h * scale);
    int nx, ny, nw, nh;
    to_native(lx, ly, lw, lh, &nx, &ny, &nw, &nh);
    if (nx < 0 || ny < 0 || nx + nw > BOARD_LCD_W || ny + nh > BOARD_LCD_H) {
        return false;
    }
    ppa_srm_oper_config_t op = {
        .in = {.buffer = src, .pic_w = (uint32_t)stride, .pic_h = (uint32_t)h, .block_w = (uint32_t)w,
               .block_h = (uint32_t)h, .srm_cm = PPA_SRM_COLOR_MODE_RGB565},
        .out = {.buffer = board_framebuffer_back(), .buffer_size = BOARD_LCD_W * BOARD_LCD_H * 2,
                .pic_w = BOARD_LCD_W, .pic_h = BOARD_LCD_H, .block_offset_x = (uint32_t)nx,
                .block_offset_y = (uint32_t)ny, .srm_cm = PPA_SRM_COLOR_MODE_RGB565},
        .rotation_angle = s_rot == 1 ? PPA_SRM_ROTATION_ANGLE_90 : PPA_SRM_ROTATION_ANGLE_270,
        .scale_x = scale,
        .scale_y = scale,
        .mode = wait ? PPA_TRANS_MODE_BLOCKING : PPA_TRANS_MODE_NON_BLOCKING,
        .user_data = wait ? NULL : (void *)1,
    };
    return ppa_do_scale_rotate_mirror(s_ppa, &op) == ESP_OK;
}

/* Wait for the frame with the PPA, then show it. */
static void finish(void)
{
    if (s_pending) {
        if (xSemaphoreTake(s_done, pdMS_TO_TICKS(200)) != pdTRUE) {
            ESP_LOGW(TAG, "PPA did not finish");
            s_stats.failed++;
        }
        board_framebuffer_swap();
        s_pending = false;
    }
}

void video_poll(void)
{
    if (s_pending && xSemaphoreTake(s_done, 0) == pdTRUE) {
        board_framebuffer_swap();
        s_pending = false;
    }
}

void video_finish(void)
{
    finish();
}

void video_present_canvas(void)
{
    finish();
    board_framebuffer_wait();
    /* The canvas is CPU-written: put() writes it back from the cache through the driver. */
    if (!put(s_canvas, VIDEO_W, VIDEO_H, VIDEO_W, 0, 0, 1.0f, true)) {
        ESP_LOGW(TAG, "canvas put failed");
    }
    s_buf_layout[board_framebuffer_back_index()] = 0;   /* holds a menu, not a game layout */
    board_framebuffer_swap();
}

/* Largest scale in sixteenths (the PPA's step) that fits the height; the width is left over. */
static float fit_scale(int w, int h, int max_w)
{
    int s16 = VIDEO_H * 16 / h;
    while (s16 > 16 && w * s16 / 16 > max_w) {
        s16--;
    }
    return s16 / 16.0f;
}

void video_game_layout(int w, int h, void (*draw_around)(uint16_t *canvas, const int pic[4]))
{
    float scale = fit_scale(w, h, VIDEO_W);
    int pw = (int)(w * scale), ph = (int)(h * scale);
    s_pic[0] = (VIDEO_W - pw) / 2;
    s_pic[1] = (VIDEO_H - ph) / 2;
    s_pic[2] = pw;
    s_pic[3] = ph;
    s_stats.scale = scale;
    /* The area around the picture (controls) is drawn once into the canvas, then copied into
     * each frame buffer the first time that buffer shows this layout. */
    memset(s_canvas, 0, VIDEO_W * VIDEO_H * 2);
    if (draw_around) {
        draw_around(s_canvas, s_pic);
    }
    s_layout_id++;
    if (s_layout_id == 0) {
        s_layout_id = 1;
    }
}

void video_game_picture(int out[4])
{
    memcpy(out, s_pic, sizeof(s_pic));
}

void video_show_frame(const uint16_t *pixels, int w, int h, int stride)
{
    int64_t t0 = esp_timer_get_time();
    finish();                           /* the frame before: done and shown */
    board_framebuffer_wait();
    int64_t t1 = esp_timer_get_time();
    int b = board_framebuffer_back_index();
    if (s_buf_layout[b] != s_layout_id) {
        put(s_canvas, VIDEO_W, VIDEO_H, VIDEO_W, 0, 0, 1.0f, true);
        s_buf_layout[b] = s_layout_id;
    }
    float scale = s_stats.scale;
    bool ok = put(pixels, w, h, stride, s_pic[0] + (s_pic[2] - (int)(w * scale)) / 2,
                  s_pic[1] + (s_pic[3] - (int)(h * scale)) / 2, scale, false);
    int64_t t2 = esp_timer_get_time();
    if (ok) {
        s_pending = true;               /* shown by video_poll() or the next frame */
    } else {
        board_framebuffer_swap();       /* the controls at least */
    }
    s_stats.frames++;
    if (!ok) {
        s_stats.failed++;
    }
    s_stats.wait_us = (uint32_t)(t1 - t0);
    s_stats.copy_us = (uint32_t)(t2 - t1);
}

void video_refresh_layout(void)
{
    s_layout_id++;
    if (s_layout_id == 0) {
        s_layout_id = 1;
    }
}

const video_stats_t *video_stats(void)
{
    return &s_stats;
}
