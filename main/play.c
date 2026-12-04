/*
 * Retro Plus: the game loop.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * One frame: read the controls, emulate, hand the picture to the PPA, queue the sound. Writing the
 * sound blocks while the sound buffer is full, which holds the game to the console's own speed;
 * meanwhile the PPA scales the picture. The core turns its next picture into RGB565 only once the
 * PPA has finished with the last one, so one buffer is enough. While the frames take longer than
 * the console's, the next picture is skipped (never two in a row).
 *
 * A core that keeps two pictures (parallel_frame) has each frame finished by a task on the other
 * CPU core, the presenter, while this one emulates the next frame: the core's post_frame() (its
 * sound), then the picture converted and handed to the PPA. The presenter owns the picture and
 * the core's finished state until it is idle again: the game loop waits for that before touching
 * either (menus, reset, leaving) and before handing it the next frame. The sound written each
 * frame is then the frame before's.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "app.h"
#include "audio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "input.h"
#include "plus_util.h"
#include "video.h"

static const char *TAG = "play";

void play_save_path(const plus_core_t *core, const char *path, char *out, size_t len)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *dot = strrchr(base, '.');
    int n = dot ? (int)(dot - base) : (int)strlen(base);
    snprintf(out, len, "%s/%s/saves/%.*s.sav", APP_ROOT, core->id, n, base);
}

static void ensure_dir(const char *file)
{
    char dir[APP_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", file);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = 0;
        if (mkdir(dir, 0777) != 0 && errno != EEXIST) {
            ESP_LOGW(TAG, "mkdir %s: %d", dir, errno);
        }
    }
}

static void layout(const plus_frame_t *f, int *lw, int *lh)
{
    video_game_layout(f->w, f->h, input_draw_controls);
    *lw = f->w;
    *lh = f->h;
}

/* Convert the last drawn picture and hand it to the PPA. */
static void present(const plus_core_t *core, int *lw, int *lh)
{
    video_finish();                     /* the PPA is done with the last picture */
    const plus_frame_t *f = core->frame();
    if (f->w != *lw || f->h != *lh) {
        layout(f, lw, lh);
    }
    video_show_frame(f->pixels, f->w, f->h, f->stride);
    if (g_app.pic_wanted) {
        uint32_t crc = 0;
        for (int y = 0; y < f->h; y++) {
            crc = plus_crc32(crc, f->pixels + y * f->stride, (size_t)f->w * 2);
        }
        g_app.pic_crc = crc;
        g_app.pic_wanted = false;
    }
    g_app.shown++;
}

static struct {
    TaskHandle_t task;
    SemaphoreHandle_t go, idle;
    const plus_core_t *core;
    bool draw;                          /* the frame handed over has a picture */
    int lw, lh;
} s_pres;

static void presenter_task(void *arg)
{
    (void)arg;
    for (;;) {
        xSemaphoreTake(s_pres.go, portMAX_DELAY);
        if (s_pres.core->post_frame) {
            s_pres.core->post_frame();
        }
        if (s_pres.draw) {
            int64_t t0 = esp_timer_get_time();
            present(s_pres.core, &s_pres.lw, &s_pres.lh);
            g_app.present_us = (uint32_t)(esp_timer_get_time() - t0);
            video_finish();             /* shown: nothing left pending for the game loop */
        }
        xSemaphoreGive(s_pres.idle);
    }
}

/* The presenter, on the core the game loop does not run on; false if it cannot be started. */
static bool presenter_start(void)
{
    if (s_pres.task) {
        return true;
    }
    s_pres.go = xSemaphoreCreateBinary();
    s_pres.idle = xSemaphoreCreateBinary();
    if (!s_pres.go || !s_pres.idle) {
        return false;
    }
    xSemaphoreGive(s_pres.idle);
    int other = xPortGetCoreID() == 0 ? 1 : 0;
    if (xTaskCreatePinnedToCore(presenter_task, "present", 6144, NULL, 4, &s_pres.task, other) != pdPASS) {
        s_pres.task = NULL;
        return false;
    }
    return true;
}

/* Wait until the presenter is done with the last picture it was given. */
static void presenter_wait(void)
{
    xSemaphoreTake(s_pres.idle, portMAX_DELAY);
    xSemaphoreGive(s_pres.idle);
}

bool play_run(const plus_core_t *core, const char *path)
{
    char save[APP_PATH_MAX + 32];
    char err[160];
    play_save_path(core, path, save, sizeof(save));
    ensure_dir(save);
    if (!core->open(path, save, err, sizeof(err))) {
        ESP_LOGW(TAG, "%s: %s", path, err);
        ui_message(core->name, err);
        return false;
    }
    g_app.core = core;
    snprintf(g_app.path, sizeof(g_app.path), "%s", path);
    g_app.state = "playing";
    snprintf(g_app.screen, sizeof(g_app.screen), "game");
    g_app.frames = g_app.shown = g_app.skipped = 0;
    g_app.fps = 0;
    ESP_LOGI(TAG, "playing %s", path);

    input_game_begin();
    input_set_buttons(core->buttons);
    int lw = 0, lh = 0;
    layout(core->frame(), &lw, &lh);
    bool par = core->parallel_frame && presenter_start();
    if (par) {
        s_pres.core = core;
        s_pres.lw = lw;
        s_pres.lh = lh;
    }
    const float frame_us = 1e6f / core->fps();
    bool skip_next = false;
    int64_t behind = 0;                 /* time over the console's frames so far, banked */
    int64_t fps_t0 = esp_timer_get_time();
    uint32_t fps_frames = 0;
    int64_t deadline = fps_t0;
    char next_path[APP_PATH_MAX] = "";

    for (;;) {
        char rpath[APP_PATH_MAX];
        req_kind_t req = app_take_request(rpath, sizeof(rpath));
        bool menu = false;
        uint32_t pad = input_game_poll(&menu);
        if (req == REQ_QUIT || req == REQ_HOME) {
            if (req == REQ_HOME) {
                app_request(REQ_HOME, NULL);    /* for the menus, once the game is closed */
            }
            break;
        }
        if (req == REQ_OPEN) {
            snprintf(next_path, sizeof(next_path), "%s", rpath);
            break;
        }
        if (req == REQ_RESET) {
            if (par) {
                presenter_wait();
            }
            core->reset();
        }
        if (req == REQ_MENU || menu) {
            if (par) {
                presenter_wait();
            }
            video_finish();
            core->flush();
            audio_silence();
            input_game_end();
            g_app.state = "paused";
            pause_choice_t c = ui_pause_menu(core);
            g_app.state = "playing";
            snprintf(g_app.screen, sizeof(g_app.screen), "game");
            if (c == PAUSE_QUIT) {
                break;
            }
            if (c == PAUSE_RESET) {
                core->reset();
            }
            input_game_begin();
            video_refresh_layout();
            deadline = esp_timer_get_time();
            fps_t0 = deadline;
            behind = 0;
            fps_frames = 0;
            continue;
        }

        int64_t t0 = esp_timer_get_time();
        bool draw = !skip_next;
        core->run_frame(pad, draw);
        int64_t t1 = esp_timer_get_time();
        g_app.emu_us = (uint32_t)(t1 - t0);
        g_app.frames++;
        const int16_t *snd;
        int n;
        if (par) {
            presenter_wait();               /* the frame before this one: finished */
            n = core->audio(&snd);          /* its sound */
            s_pres.draw = draw;
            xSemaphoreGive(s_pres.go);
        } else {
            if (core->post_frame) {
                core->post_frame();
            }
            if (draw) {
                present(core, &lw, &lh);
            }
            n = core->audio(&snd);
        }
        if (!draw) {
            g_app.skipped++;
        }
        int64_t t2 = esp_timer_get_time();
        if (!par) {
            g_app.present_us = (uint32_t)(t2 - t1);
        }

        if (audio_ready()) {
            audio_write(snd, n);
            g_app.audio_us = audio_write_us();
            if (!par) {
                video_poll();
            }
        } else {
            /* No codec: keep time with the clock instead */
            deadline += (int64_t)frame_us;
            int64_t now = esp_timer_get_time();
            if (deadline > now) {
                vTaskDelay(pdMS_TO_TICKS((deadline - now) / 1000));
            } else if (now - deadline > 100000) {
                deadline = now;
            }
        }
        /* A picture is skipped (never two in a row) while the frames so far took longer than the
           console's. Time ahead is banked up to one frame (the sound queue holds four), time
           behind up to two, so that a slow patch does not leave pictures skipped long after. */
        behind += (t2 - t0) - (int64_t)frame_us;
        if (behind < -(int64_t)frame_us) {
            behind = -(int64_t)frame_us;
        } else if (behind > 2 * (int64_t)frame_us) {
            behind = 2 * (int64_t)frame_us;
        }
        skip_next = !skip_next && behind > 0;

        fps_frames++;
        int64_t now = esp_timer_get_time();
        if (now - fps_t0 >= 1000000) {
            g_app.fps = fps_frames * 1e6f / (float)(now - fps_t0);
            fps_t0 = now;
            fps_frames = 0;
        }
    }

    if (par) {
        presenter_wait();
    }
    video_finish();
    input_game_end();
    audio_silence();
    if (!core->flush()) {
        ESP_LOGW(TAG, "save failed");
    }
    core->close();
    g_app.core = NULL;
    g_app.state = "menu";
    ESP_LOGI(TAG, "left %s", path);
    if (next_path[0]) {
        app_request(REQ_OPEN, next_path);
    }
    return true;
}
