/*
 * Retro Plus: PC Engine core, on Mednafen's PCE Fast emulator as Beetle PCE Fast has it
 * (GPL-2.0-or-later; see components/pce_fast for what was taken and changed).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The emulator draws RGB565 straight into a 512-pixel-wide picture as it runs the frame, so there
 * are two pictures: run_frame() draws into one while the video engine may still be reading the
 * other. A picture in the 512-pixel mode is halved to 256 pixels in frame() (each pair of pixels
 * averaged), so that it keeps the shape of the others; the 256 and 352 modes are shown as they are.
 * HuCards only: no CD games, no SuperGrafx.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pce_fast.h"
#include "plus_core.h"
#include "plus_util.h"

#define MAX_ROM (2560 * 1024 + 512)     /* the largest HuCard (2.5 MB) and a copier header */
#define SND_MAX (PLUS_SAMPLE_RATE / 50 + 8)

static bool s_open;
static uint16_t *s_pic[2];
static int s_back;                      /* the picture run_frame() draws into next */
static int s_ready;                     /* the last drawn picture */
static int s_ready_w;                   /* its width as drawn: 256, 352 or 512 */
static bool s_drawn;                    /* s_pic[s_ready] has not been given out by frame() yet */
static plus_frame_t s_frame;
static int16_t *s_snd;
static int s_snd_frames;
static char s_save[256];
static uint32_t s_save_crc;
static bool s_save_failed;
static uint32_t s_frames;
static uint32_t s_crc;
static uint32_t s_rom_size;
static uint32_t s_conv_us;              /* last drawn frame: halving a 512-pixel picture */

static void pce_close(void);

static bool pce_open(const char *path, const char *save_path, char *err, size_t errlen)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errlen, "The file cannot be read");
        return false;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0x2000 || size > MAX_ROM) {
        fclose(f);
        snprintf(err, errlen, "Not a PC Engine HuCard (size %ld)", size);
        return false;
    }
    uint8_t *rom = malloc((size_t)size);
    if (!rom) {
        fclose(f);
        snprintf(err, errlen, "Not enough memory");
        return false;
    }
    size_t got = fread(rom, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(rom);
        snprintf(err, errlen, "The file cannot be read");
        return false;
    }

    s_pic[0] = plus_alloc_pixels(PCE_FAST_PITCH * PCE_FAST_LINES * 2);
    s_pic[1] = plus_alloc_pixels(PCE_FAST_PITCH * PCE_FAST_LINES * 2);
    s_snd = calloc(SND_MAX * 2, sizeof(int16_t));
    if (!s_pic[0] || !s_pic[1] || !s_snd) {
        free(rom);
        snprintf(err, errlen, "Not enough memory");
        pce_close();
        return false;
    }

    uint32_t header = (size & 0x200) ? 512 : 0;
    s_crc = plus_crc32(0, rom + header, (size_t)size - header);
    s_rom_size = (uint32_t)size - header;
    bool ok = pce_fast_open(rom, (uint32_t)size, s_crc, PLUS_SAMPLE_RATE);
    free(rom);
    if (!ok) {
        snprintf(err, errlen, "Not enough memory");
        pce_close();
        return false;
    }
    s_open = true;

    snprintf(s_save, sizeof(s_save), "%s", save_path ? save_path : "");
    s_save_failed = false;
    uint32_t ram_size;
    uint8_t *ram = pce_fast_save_ram(&ram_size);
    if (s_save[0]) {
        f = fopen(s_save, "rb");
        if (f) {
            /* Only a file of the right size: anything else is not this game's save */
            uint8_t *buf = malloc(ram_size + 1);
            if (buf) {
                if (fread(buf, 1, ram_size + 1, f) == ram_size) {
                    memcpy(ram, buf, ram_size);
                }
                free(buf);
            }
            fclose(f);
        }
    }
    s_save_crc = plus_crc32(0, ram, ram_size);

    s_frames = 0;
    s_back = 0;
    s_ready = 1;
    s_ready_w = 256;
    s_drawn = false;
    s_snd_frames = 0;
    s_frame = (plus_frame_t){.pixels = s_pic[1], .w = 256, .h = PCE_FAST_LINES, .stride = PCE_FAST_PITCH};
    return true;
}

static void pce_run_frame(uint32_t pad, bool draw)
{
    uint8_t p = 0;
    if (pad & PAD_A) p |= PCE_FAST_PAD_I;           /* the right-hand button */
    if (pad & PAD_B) p |= PCE_FAST_PAD_II;
    if (pad & PAD_SELECT) p |= PCE_FAST_PAD_SELECT;
    if (pad & PAD_START) p |= PCE_FAST_PAD_RUN;
    if (pad & PAD_UP) p |= PCE_FAST_PAD_UP;
    if (pad & PAD_RIGHT) p |= PCE_FAST_PAD_RIGHT;
    if (pad & PAD_DOWN) p |= PCE_FAST_PAD_DOWN;
    if (pad & PAD_LEFT) p |= PCE_FAST_PAD_LEFT;

    int w = s_ready_w;
    s_snd_frames = pce_fast_run_frame(p, draw, s_pic[s_back], &w, s_snd, SND_MAX);
    s_frames++;
    if (draw) {
        s_ready = s_back;
        s_ready_w = w;
        s_back ^= 1;
        s_drawn = true;
    }
}

static const plus_frame_t *pce_frame(void)
{
    if (s_drawn && s_open) {
        uint16_t *pic = s_pic[s_ready];
        int w = s_ready_w;
        if (w > 352) {
            /* The 512-pixel mode: average each pair of pixels, in place (dst x <= src 2x) */
            int64_t t0 = plus_time_us();
            int half = w / 2;
            for (int y = 0; y < PCE_FAST_LINES; y++) {
                uint16_t *line = pic + y * PCE_FAST_PITCH;
                for (int x = 0; x < half; x++) {
                    uint32_t a = line[2 * x], b = line[2 * x + 1];
                    /* per channel, rounding down: (a + b) / 2 without carries between them */
                    line[x] = (uint16_t)(((a ^ b) & 0xF7DEu) >> 1) + (uint16_t)(a & b);
                }
            }
            w = half;
            s_conv_us = (uint32_t)(plus_time_us() - t0);
        }
        s_frame = (plus_frame_t){.pixels = pic, .w = w, .h = PCE_FAST_LINES, .stride = PCE_FAST_PITCH};
        s_drawn = false;
    }
    return &s_frame;
}

static int pce_audio(const int16_t **stereo)
{
    *stereo = s_snd;
    return s_snd_frames;
}

static float pce_fps(void)
{
    return s_open ? pce_fast_fps() : 60.0f;
}

static void pce_reset(void)
{
    if (s_open) {
        pce_fast_power();
    }
}

static bool pce_flush(void)
{
    if (!s_open || !s_save[0] || !pce_fast_save_used()) {
        return true;
    }
    uint32_t size;
    const uint8_t *ram = pce_fast_save_ram(&size);
    uint32_t crc = plus_crc32(0, ram, size);
    if (crc == s_save_crc) {
        return !s_save_failed;
    }
    FILE *f = fopen(s_save, "wb");
    bool ok = f && fwrite(ram, 1, size, f) == size;
    if (f && fclose(f) != 0) {
        ok = false;
    }
    s_save_failed = !ok;
    if (ok) {
        s_save_crc = crc;
    }
    return ok;
}

static void pce_close(void)
{
    if (s_open) {
        pce_flush();
        s_open = false;
    }
    pce_fast_close();
    free(s_pic[0]);
    free(s_pic[1]);
    s_pic[0] = s_pic[1] = NULL;
    free(s_snd);
    s_snd = NULL;
    s_snd_frames = 0;
    s_frame = (plus_frame_t){0};
}

static int pce_status(char *buf, size_t len)
{
    if (!s_open) {
        return snprintf(buf, len, "loaded=0");
    }
    uint32_t size;
    pce_fast_save_ram(&size);
    return snprintf(buf, len, "crc=%08X rom=%u width=%d save_ram=%u save_used=%d frames=%u conv_us=%u%s",
                    (unsigned)s_crc, (unsigned)s_rom_size, s_ready_w, (unsigned)size, (int)pce_fast_save_used(),
                    (unsigned)s_frames, (unsigned)s_conv_us, s_save_failed ? " save=failed" : "");
}

const plus_core_t core_pce = {
    .id = "pce",
    .name = "PC Engine",
    .exts = ".pce",
    .keys = "II (B), I (A), Run (Start), Select",
    .buttons = 2,
    .open = pce_open,
    .run_frame = pce_run_frame,
    .frame = pce_frame,
    .audio = pce_audio,
    .fps = pce_fps,
    .reset = pce_reset,
    .flush = pce_flush,
    .close = pce_close,
    .status = pce_status,
};
