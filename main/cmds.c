/*
 * Retro Plus: console commands, for the device tests and for people at a serial console.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *   plus status                 one line: state, screen, game, speed
 *   plus perf                   timing, memory
 *   plus open <path>            start a game
 *   plus quit | reset | menu | home
 *   plus pad <buttons> <ms>     hold buttons (up,down,left,right,a,b,start,select joined by +)
 *   plus nav <up|down|left|right|ok|back>   a menu key
 *   plus tap <x> <y> [ms]       touch a point (landscape coordinates)
 *   plus rawkey <row> <col> <ms|down|up>  a Tab5 Keyboard key by its matrix place (games)
 *   kbd key <usage>             a menu key by USB HID usage (0x29 Esc); menu screens only
 *   plus controls               where the touch controls are
 *   plus volume [0-100]
 *   plus pic                    checksum of the next picture shown
 *   plus file <path> create <size> | write <offset> <base64> | sum | delete
 *                               files under /sdcard/retro (the device test copies its games so)
 *   shot                        the panel's picture, for sappctl.py shot (run-length coded RGB565)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "audio.h"
#include "board.h"
#include "esp_heap_caps.h"
#include "mbedtls/base64.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "input.h"
#include "sapp_console.h"
#include "video.h"

static uint32_t pad_bits(const char *s)
{
    static const struct {
        const char *name;
        uint32_t bit;
    } names[] = {{"up", PAD_UP}, {"down", PAD_DOWN}, {"left", PAD_LEFT}, {"right", PAD_RIGHT}, {"a", PAD_A},
                 {"b", PAD_B}, {"c", PAD_C}, {"start", PAD_START}, {"select", PAD_SELECT}};
    uint32_t bits = 0;
    char buf[96];
    snprintf(buf, sizeof(buf), "%s", s);
    for (char *tok = strtok(buf, "+,"); tok; tok = strtok(NULL, "+,")) {
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
            if (strcmp(tok, names[i].name) == 0) {
                bits |= names[i].bit;
            }
        }
    }
    return bits;
}

/* The checksum of the next picture the game loop shows; 0 when no game is playing. */
static uint32_t next_pic(void)
{
    if (!g_app.core || strcmp(g_app.state, "playing") != 0) {
        return 0;
    }
    g_app.pic_wanted = true;
    for (int i = 0; i < 50 && g_app.pic_wanted; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return g_app.pic_wanted ? 0 : g_app.pic_crc;
}

/* Kept under the console's 400-byte line: timing details are in "plus perf". */
static void status(void)
{
    char core[160] = "";
    if (g_app.core) {
        g_app.core->status(core, sizeof(core));
    }
    console_ok("state=%s screen=%s sel=%d count=%d core=%s path=%s fps=%.1f emu_us=%u kbd=%d raw=%d sd=%d audio=%d "
               "%s%s%s",
               g_app.state, g_app.screen, g_app.sel, g_app.count, g_app.core ? g_app.core->id : "-",
               g_app.core ? g_app.path : "-", g_app.fps, (unsigned)g_app.emu_us, board_kbd_present(), board_kbd_raw(),
               g_app.sd, audio_ready(), core, g_app.message[0] ? " message=" : "",
               g_app.message[0] ? g_app.message : "");
}

static void perf(void)
{
    const video_stats_t *v = video_stats();
    console_ok("frames=%u shown=%u skipped=%u emu_us=%u present_us=%u copy_us=%u wait_us=%u audio_us=%u "
               "scale=%.4f video_failed=%u pad=0x%02x keys=0x%02x src=%s heap_internal=%u heap_largest=%u heap_psram=%u",
               (unsigned)g_app.frames, (unsigned)g_app.shown, (unsigned)g_app.skipped, (unsigned)g_app.emu_us,
               (unsigned)g_app.present_us, (unsigned)v->copy_us, (unsigned)v->wait_us, (unsigned)g_app.audio_us,
               v->scale, (unsigned)v->failed, (unsigned)input_last_pad(), (unsigned)input_last_keys(), input_source(),
               (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
               (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
               (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

/* plus file <path> ...: only under APP_ROOT, and no ".." */
static void cmd_file(int argc, char **argv)
{
    const char *path = argv[2], *op = argc > 3 ? argv[3] : "sum";
    if (strncmp(path, APP_ROOT "/", strlen(APP_ROOT) + 1) != 0 || strstr(path, "..")) {
        console_err("file: only under %s", APP_ROOT);
        return;
    }
    if (strcmp(op, "delete") == 0) {
        if (unlink(path) == 0) {
            console_ok("deleted %s", path);
        } else {
            console_err("no such file %s", path);
        }
    } else if (strcmp(op, "create") == 0 && argc > 4) {
        long size = atol(argv[4]);
        char dir[APP_PATH_MAX];
        snprintf(dir, sizeof(dir), "%s", path);
        for (char *q = dir + strlen(APP_ROOT) + 1; (q = strchr(q, '/')) != NULL; q++) {
            *q = 0;
            mkdir(dir, 0777);
            *q = '/';
        }
        FILE *f = fopen(path, "wb");
        if (!f) {
            console_err("cannot create %s", path);
            return;
        }
        static const uint8_t zero[512];
        bool ok = true;
        for (long left = size; left > 0 && ok; left -= 512) {
            ok = fwrite(zero, 1, left > 512 ? 512 : (size_t)left, f) == (left > 512 ? 512 : (size_t)left);
        }
        ok = fclose(f) == 0 && ok;
        if (ok) {
            console_ok("created %s size=%ld", path, size);
        } else {
            console_err("write failed %s", path);
        }
    } else if (strcmp(op, "write") == 0 && argc > 5) {
        uint8_t buf[600];
        size_t n = 0;
        if (mbedtls_base64_decode(buf, sizeof(buf), &n, (const unsigned char *)argv[5], strlen(argv[5])) != 0) {
            console_err("bad base64");
            return;
        }
        FILE *f = fopen(path, "r+b");
        if (!f) {
            console_err("no such file %s", path);
            return;
        }
        bool ok = fseek(f, atol(argv[4]), SEEK_SET) == 0 && fwrite(buf, 1, n, f) == n;
        ok = fclose(f) == 0 && ok;
        if (ok) {
            console_ok("wrote %u", (unsigned)n);
        } else {
            console_err("write failed");
        }
    } else if (strcmp(op, "sum") == 0) {
        FILE *f = fopen(path, "rb");
        if (!f) {
            console_ok("no such file %s", path);
            return;
        }
        uint32_t h = 2166136261u;
        long size = 0;
        uint8_t buf[512];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
            for (size_t i = 0; i < n; i++) {
                h = (h ^ buf[i]) * 16777619u;     /* FNV-1a */
            }
            size += (long)n;
        }
        fclose(f);
        console_ok("file %s size=%ld fnv=%08x", path, size, (unsigned)h);
    } else {
        console_err("file <path> create <size>|write <offset> <base64>|sum|delete");
    }
}

static void cmd_plus(int argc, char **argv)
{
    const char *sub = argc > 1 ? argv[1] : "status";
    if (strcmp(sub, "status") == 0) {
        status();
    } else if (strcmp(sub, "perf") == 0) {
        perf();
    } else if (strcmp(sub, "open") == 0 && argc > 2) {
        app_request(REQ_OPEN, argv[2]);
        console_ok("opening %s", argv[2]);
    } else if (strcmp(sub, "quit") == 0) {
        app_request(REQ_QUIT, NULL);
        console_ok("quit");
    } else if (strcmp(sub, "reset") == 0) {
        app_request(REQ_RESET, NULL);
        console_ok("reset");
    } else if (strcmp(sub, "menu") == 0) {
        app_request(REQ_MENU, NULL);
        console_ok("menu");
    } else if (strcmp(sub, "home") == 0) {
        app_request(REQ_HOME, NULL);
        console_ok("home");
    } else if (strcmp(sub, "pad") == 0 && argc > 3) {
        uint32_t bits = pad_bits(argv[2]);
        input_inject_pad(bits, atoi(argv[3]));
        console_ok("pad=0x%02x for %d ms", (unsigned)bits, atoi(argv[3]));
    } else if (strcmp(sub, "nav") == 0 && argc > 2) {
        static const char *const names[] = {"", "up", "down", "left", "right", "ok", "back"};
        for (int i = 1; i < 7; i++) {
            if (strcmp(argv[2], names[i]) == 0) {
                input_inject_nav((nav_kind_t)i);
                console_ok("nav %s", names[i]);
                return;
            }
        }
        console_err("nav: up, down, left, right, ok or back");
    } else if (strcmp(sub, "tap") == 0 && argc > 3) {
        int ms = argc > 4 ? atoi(argv[4]) : 120;
        input_inject_touch(atoi(argv[2]), atoi(argv[3]), ms);
        console_ok("tap %d,%d for %d ms", atoi(argv[2]), atoi(argv[3]), ms);
    } else if (strcmp(sub, "rawkey") == 0 && argc > 4) {
        board_kbd_key_t k = {.row = (uint8_t)atoi(argv[2]), .col = (uint8_t)atoi(argv[3])};
        bool up = strcmp(argv[4], "up") == 0, down = strcmp(argv[4], "down") == 0;
        if (!up) {
            k.pressed = true;
            board_kbd_inject_key(&k);
        }
        if (!up && !down) {
            vTaskDelay(pdMS_TO_TICKS(atoi(argv[4])));
        }
        if (!down) {
            k.pressed = false;
            board_kbd_inject_key(&k);
        }
        console_ok("key %d,%d %s (usage 0x%02x)", k.row, k.col, up ? "up" : down ? "down" : "pressed",
                   board_kbd_usage(&k));
    } else if (strcmp(sub, "controls") == 0) {
        char buf[200];
        input_describe(buf, sizeof(buf));
        console_ok("%s", buf);
    } else if (strcmp(sub, "volume") == 0) {
        if (argc > 2) {
            audio_set_volume(atoi(argv[2]));
        }
        console_ok("volume=%d", audio_volume());
    } else if (strcmp(sub, "file") == 0 && argc > 2) {
        cmd_file(argc, argv);
    } else if (strcmp(sub, "pic") == 0) {
        console_ok("pic=%08x", (unsigned)next_pic());
    } else {
        console_err("plus status|perf|open <path>|quit|reset|menu|home|pad <buttons> <ms>|nav <key>|tap <x> <y> [ms]|"
                    "rawkey <row> <col> <ms|down|up>|controls|volume [n]|pic|file <path> ...");
    }
}

/* shot: the frame the panel shows, as "@ image fb <w> <h> rle16 <bytes> <quarter turns>" and data
 * lines of (count - 1, pixel) little-endian 16-bit pairs. */
static void cmd_shot(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const size_t npix = (size_t)BOARD_LCD_W * BOARD_LCD_H;
    uint16_t *snap = heap_caps_malloc(npix * 2, MALLOC_CAP_SPIRAM);
    uint8_t *out = heap_caps_malloc(npix * 4, MALLOC_CAP_SPIRAM);
    if (!snap || !out) {
        free(snap);
        free(out);
        console_err("shot: out of memory");
        return;
    }
    board_framebuffer_invalidate_front();
    memcpy(snap, board_framebuffer(), npix * 2);
    size_t n = 0;
    for (size_t i = 0; i < npix;) {
        uint16_t px = snap[i];
        size_t run = 1;
        while (i + run < npix && run < 65536 && snap[i + run] == px) {
            run++;
        }
        out[n++] = (uint8_t)(run - 1);
        out[n++] = (uint8_t)((run - 1) >> 8);
        out[n++] = (uint8_t)px;
        out[n++] = (uint8_t)(px >> 8);
        i += run;
    }
    free(snap);
    console_line("image fb %d %d rle16 %u %d", BOARD_LCD_W, BOARD_LCD_H, (unsigned)n, video_rotation());
    console_send_blob(out, n);
    free(out);
    console_ok("shot %dx%d", BOARD_LCD_W, BOARD_LCD_H);
}

/* kbd key <usage>: the same console command the other apps have, for the bench's Esc checks. Menu screens only:
 * a game reads the matrix directly (plus rawkey). */
static void cmd_kbd(int argc, char **argv)
{
    if (argc > 2 && strcmp(argv[1], "key") == 0) {
        long u = strtol(argv[2], NULL, 0);
        if (u > 0 && u < 256 && input_inject_usage((uint8_t)u)) {
            console_ok("key 0x%02lx", u);
        } else {
            console_err("kbd key: a menu key (0x28 Enter, 0x29 Esc, 0x2a Backspace, 0x2c Space, 0x4f-0x52 arrows)");
        }
    } else {
        console_err("usage: kbd key <usage>");
    }
}

void cmds_register(void)
{
    console_register("shot", "shot: the panel's picture (for sappctl.py shot)", cmd_shot);
    console_register("kbd", "kbd key <usage>: a menu key (Esc is 0x29), for the device tests", cmd_kbd);
    console_register("plus", "plus status|perf|open|quit|reset|menu|home|pad|nav|tap|rawkey|controls|volume|pic|file: Retro Plus",
                     cmd_plus);
}
