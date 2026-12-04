/*
 * Retro Plus: a free add-on for Sentinel on the M5Stack Tab5 that plays NES, Master System, Game
 * Gear and Genesis games from the SD card.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <string.h>

#include "app.h"
#include "audio.h"
#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "input.h"
#include "sapp.h"
#include "video.h"

static const char *TAG = "main";

static const sapp_info_t APP = {.name = "Retro Plus", .id = "retroplus"};

app_status_t g_app = {.state = "menu", .screen = "start"};

static portMUX_TYPE s_req_lock = portMUX_INITIALIZER_UNLOCKED;
static req_kind_t s_req;
static char s_req_path[APP_PATH_MAX];

void app_request(req_kind_t kind, const char *path)
{
    portENTER_CRITICAL(&s_req_lock);
    s_req = kind;
    if (path) {
        strlcpy(s_req_path, path, sizeof(s_req_path));
    } else {
        s_req_path[0] = 0;
    }
    portEXIT_CRITICAL(&s_req_lock);
}

req_kind_t app_take_request(char *path, size_t len)
{
    portENTER_CRITICAL(&s_req_lock);
    req_kind_t k = s_req;
    s_req = REQ_NONE;
    if (path && len) {
        strlcpy(path, s_req_path, len);
    }
    portEXIT_CRITICAL(&s_req_lock);
    return k;
}

/* Menus and games run here: the emulators want a deep stack. */
static void app_task(void *arg)
{
    (void)arg;
    ui_run();
}

void app_main(void)
{
    sapp_init(&APP);
    esp_err_t err = board_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "board: %s", esp_err_to_name(err));
    }
    err = board_display_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "display: %s", esp_err_to_name(err));
    }
    board_touch_init();
    board_kbd_start();
    g_app.sd = board_sd_mount() == ESP_OK;
    if (audio_init(PLUS_SAMPLE_RATE) != ESP_OK) {
        ESP_LOGW(TAG, "no sound");
    }
    if (video_init() != ESP_OK) {
        ESP_LOGE(TAG, "no picture");
    }
    input_setup();
    cmds_register();
    board_backlight(80);
    xTaskCreatePinnedToCore(app_task, "app", 32 * 1024, NULL, 5, NULL, 1);
}
