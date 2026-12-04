/*
 * Retro Plus: Master System and Game Gear core, on smsplus (retro-go's version, GPL-2.0-or-later;
 * see components/smsplus for what was replaced).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * smsplus draws 8-bit palette indexes into a 256-pixel-wide bitmap and keeps a 256-entry
 * palette (32 colors repeated), byte-swapped by retro-go for its displays; this file swaps it
 * back, and frame() turns the visible part into RGB565. Both buffers are in internal RAM when
 * there is room, which is much faster than PSRAM. The Game Gear shows the middle 160x144.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "plus_core.h"
#include "plus_util.h"
#include "shared.h"

#define BMP_W 256
#define BMP_H 256               /* 240 lines in the tallest mode, plus room */

static bool s_open;
static uint8_t *s_bmp;
static uint16_t *s_rgb;
static bool s_drawn;                    /* s_bmp holds a picture not yet turned into s_rgb */
static uint16_t s_pal[256];
static plus_frame_t s_frame;
static int16_t *s_snd;
static int s_snd_frames;
static char s_save[256];
static uint32_t s_save_crc;
static bool s_save_failed;
static uint32_t s_frames;
static uint32_t s_conv_us;             /* last drawn frame: turning it into RGB565 */

static bool has_ext(const char *path, const char *ext)
{
    size_t n = strlen(path), e = strlen(ext);
    return n >= e && strcasecmp(path + n - e, ext) == 0;
}

static void csms_close(void);

static bool csms_open(const char *path, const char *save_path, char *err, size_t errlen)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errlen, "The file cannot be read");
        return false;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    if (size < 0x2000 || size > 4 * 1024 * 1024 + 512) {
        snprintf(err, errlen, "Not a Master System or Game Gear game (size %ld)", size);
        return false;
    }

    s_bmp = plus_alloc_fast(BMP_W * BMP_H);
    s_rgb = plus_alloc_pixels(BMP_W * 240 * 2);
    s_snd = calloc(PLUS_SAMPLE_RATE / 50 * 2 + 16, sizeof(int16_t));
    if (!s_bmp || !s_rgb || !s_snd) {
        snprintf(err, errlen, "Not enough memory");
        csms_close();
        return false;
    }

    system_reset_config();
    option.sndrate = PLUS_SAMPLE_RATE;
    option.overscan = 0;
    option.extra_gg = 0;
    option.console = 0;         /* from the header and smsplus's game list */
    if (!load_rom_file(path)) {
        snprintf(err, errlen, "The file cannot be read");
        csms_close();
        return false;
    }
    if (has_ext(path, ".gg") && !IS_GG) {
        option.console = 3;     /* a Game Gear file without the usual header */
        set_rom_config();
    }
    s_open = true;

    bitmap.width = BMP_W;
    bitmap.height = BMP_H;
    bitmap.pitch = BMP_W;
    bitmap.data = s_bmp;
    system_poweron();

    snprintf(s_save, sizeof(s_save), "%s", save_path ? save_path : "");
    s_save_failed = false;
    if (s_save[0]) {
        f = fopen(s_save, "rb");
        if (f) {
            size_t n = fread(cart.sram, 1, 0x8000, f);
            fclose(f);
            if (n > 0) {
                sms.save = 1;   /* the game finds its data as it left it */
            }
        }
    }
    s_save_crc = plus_crc32(0, cart.sram, 0x8000);
    s_frames = 0;
    s_drawn = false;
    s_frame = (plus_frame_t){.pixels = s_rgb, .w = bitmap.viewport.w, .h = bitmap.viewport.h, .stride = BMP_W};
    return true;
}

static void csms_run_frame(uint32_t pad, bool draw)
{
    input.pad[0] = 0;
    input.pad[1] = 0;
    input.system = 0;
    if (pad & PAD_UP) input.pad[0] |= INPUT_UP;
    if (pad & PAD_DOWN) input.pad[0] |= INPUT_DOWN;
    if (pad & PAD_LEFT) input.pad[0] |= INPUT_LEFT;
    if (pad & PAD_RIGHT) input.pad[0] |= INPUT_RIGHT;
    if (pad & PAD_A) input.pad[0] |= INPUT_BUTTON2;     /* the right-hand button */
    if (pad & PAD_B) input.pad[0] |= INPUT_BUTTON1;
    if (IS_GG) {
        if (pad & PAD_START) input.system |= INPUT_START;
    } else {
        if (pad & PAD_START) input.system |= INPUT_PAUSE;   /* the console's Pause button */
        if (pad & PAD_SELECT) input.system |= INPUT_RESET;
    }

    system_frame(!draw);
    s_frames++;

    if (draw) {
        s_drawn = true;
    }

    /* Mix the two streams as retro-go did (x2.75), clipped */
    int n = snd.sample_count;
    int max = PLUS_SAMPLE_RATE / 50 + 8;
    if (n > max) {
        n = max;
    }
    for (int i = 0; i < n; i++) {
        int l = snd.stream[0][i] * 11 / 4;
        int r = snd.stream[1][i] * 11 / 4;
        s_snd[2 * i] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        s_snd[2 * i + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
    }
    s_snd_frames = n;
}

static const plus_frame_t *csms_frame(void)
{
    if (s_drawn && s_open) {
        int64_t t0 = plus_time_us();
        uint16_t pal[256];
        if (render_copy_palette(pal)) {
            for (int i = 0; i < 256; i++) {
                s_pal[i] = (uint16_t)(pal[i] << 8 | pal[i] >> 8);
            }
        }
        int w = bitmap.viewport.w, h = bitmap.viewport.h, x0 = bitmap.viewport.x;
        if (h > 240) {
            h = 240;
        }
        for (int y = 0; y < h; y++) {
            const uint8_t *src = s_bmp + y * BMP_W + x0;
            uint16_t *dst = s_rgb + y * BMP_W;
            for (int x = 0; x < w; x++) {
                dst[x] = s_pal[src[x]];
            }
        }
        s_frame.w = w;
        s_frame.h = h;
        s_drawn = false;
        s_conv_us = (uint32_t)(plus_time_us() - t0);
    }
    return &s_frame;
}

static int csms_audio(const int16_t **stereo)
{
    *stereo = s_snd;
    return s_snd_frames;
}

static float csms_fps(void)
{
    /* 3579545 Hz / (228 cycles x 262 lines), or 313 lines on PAL */
    return s_open && sms.display == DISPLAY_PAL ? 49.70f : 59.92f;
}

static void csms_reset(void)
{
    if (s_open) {
        system_reset();
    }
}

static bool csms_flush(void)
{
    if (!s_open || !s_save[0] || !sms.save) {
        return true;
    }
    uint32_t crc = plus_crc32(0, cart.sram, 0x8000);
    if (crc == s_save_crc) {
        return !s_save_failed;
    }
    FILE *f = fopen(s_save, "wb");
    bool ok = f && fwrite(cart.sram, 1, 0x8000, f) == 0x8000;
    if (f && fclose(f) != 0) {
        ok = false;
    }
    s_save_failed = !ok;
    if (ok) {
        s_save_crc = crc;
    }
    return ok;
}

static void csms_close(void)
{
    if (s_open) {
        csms_flush();
        system_shutdown();
        free(cart.rom);
        cart.rom = NULL;
        free(cart.sram);
        cart.sram = NULL;
        cart.loaded = 0;
        s_open = false;
    }
    free(s_bmp);
    s_bmp = NULL;
    free(s_rgb);
    s_rgb = NULL;
    free(s_snd);
    s_snd = NULL;
    s_snd_frames = 0;
}

static int csms_status(char *buf, size_t len)
{
    if (!s_open) {
        return snprintf(buf, len, "loaded=0");
    }
    return snprintf(buf, len, "console=0x%02X pal=%d mapper=%d crc=%08X sram=%d frames=%u conv_us=%u%s",
                    (unsigned)sms.console, sms.display == DISPLAY_PAL, (int)cart.mapper, (unsigned)cart.crc,
                    (int)sms.save, (unsigned)s_frames, (unsigned)s_conv_us,
                    s_save_failed ? " save=failed" : "");
}

const plus_core_t core_sms = {
    .id = "sms",
    .name = "Master System",
    .exts = ".sms",
    .keys = "1 (B), 2 (A), Pause (Start), Reset (Select)",
    .open = csms_open,
    .run_frame = csms_run_frame,
    .frame = csms_frame,
    .audio = csms_audio,
    .fps = csms_fps,
    .reset = csms_reset,
    .flush = csms_flush,
    .close = csms_close,
    .status = csms_status,
};

const plus_core_t core_gg = {
    .id = "gg",
    .name = "Game Gear",
    .exts = ".gg",
    .keys = "1 (B), 2 (A), Start",
    .open = csms_open,
    .run_frame = csms_run_frame,
    .frame = csms_frame,
    .audio = csms_audio,
    .fps = csms_fps,
    .reset = csms_reset,
    .flush = csms_flush,
    .close = csms_close,
    .status = csms_status,
};
