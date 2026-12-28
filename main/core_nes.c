/*
 * Retro Plus: NES core, on nofrendo (retro-go's version, LGPL-2.0; see components/nofrendo).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * nofrendo draws 8-bit palette indexes into a 272-pixel-wide buffer (8 pixels of overdraw on
 * each side); frame() turns the visible part into RGB565. Both buffers are in internal RAM when
 * there is room: writing the RGB565 picture into PSRAM took 3.3 ms a frame. NTSC games hide 8 lines at the top
 * and bottom as a television does (224 lines shown); PAL games show all 240.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nofrendo.h"
#include "plus_core.h"
#include "plus_util.h"

static nes_t *s_nes;
static uint8_t *s_vid;                  /* NES_SCREEN_PITCH x NES_SCREEN_HEIGHT indexes */
static uint16_t *s_rgb;                 /* NES_SCREEN_WIDTH x NES_SCREEN_HEIGHT */
static bool s_drawn;                    /* s_vid holds a picture not yet turned into s_rgb */
static uint16_t s_pal[256];
static plus_frame_t s_frame;
static int16_t *s_snd;                  /* stereo, one frame */
static int s_snd_frames;
static char s_save[256];
static uint32_t s_save_crc;             /* of the battery RAM as last read or written */
static bool s_save_failed;
static uint32_t s_frames;
static uint32_t s_conv_us;             /* last drawn frame: turning it into RGB565 */

static uint32_t sram_crc(void)
{
    rom_t *cart = s_nes->cart;
    if (!cart->battery || cart->prg_ram_banks < 1) {
        return 0;
    }
    return plus_crc32(0, cart->prg_ram, cart->prg_ram_banks * ROM_PRG_BANK_SIZE);
}

static void nes_close(void);

static bool nes_open(const char *path, const char *save_path, char *err, size_t errlen)
{
    s_vid = plus_alloc_fast(NES_SCREEN_PITCH * NES_SCREEN_HEIGHT);
    s_rgb = plus_alloc_pixels(NES_SCREEN_WIDTH * NES_SCREEN_HEIGHT * 2);
    s_snd = calloc(PLUS_SAMPLE_RATE / 50 * 2 + 16, sizeof(int16_t));
    if (!s_vid || !s_rgb || !s_snd) {
        snprintf(err, errlen, "Not enough memory");
        nes_close();
        return false;
    }
    s_nes = nes_init(SYS_DETECT, PLUS_SAMPLE_RATE, true, NULL);
    if (!s_nes) {
        snprintf(err, errlen, "Not enough memory");
        nes_close();
        return false;
    }
    int ret = nes_loadfile(path);
    if (ret < 0) {
        /* nes_insertcart() shut the machine down already */
        s_nes = NULL;
        if (ret == -2) {
            snprintf(err, errlen, "This cartridge type (mapper) is not supported");
        } else if (ret == -3) {
            snprintf(err, errlen, "Disk System games are not supported");
        } else {
            snprintf(err, errlen, "Not a NES game, or the file is damaged");
        }
        nes_close();
        return false;
    }
    uint16_t *pal = nofrendo_buildpalette(NES_PALETTE_PVM, 16);
    if (pal) {
        memcpy(s_pal, pal, sizeof(s_pal));
        free(pal);
    }
    snprintf(s_save, sizeof(s_save), "%s", save_path ? save_path : "");
    s_save_failed = false;
    if (s_save[0] && s_nes->cart->battery && s_nes->cart->prg_ram_banks > 0) {
        plus_save_recover(s_save);
        FILE *f = fopen(s_save, "rb");
        if (f) {
            fclose(f);
            rom_loadsram(s_save);
        }
    }
    s_save_crc = sram_crc();
    s_frames = 0;
    int lines = NES_SCREEN_HEIGHT - 2 * s_nes->overscan;
    s_drawn = false;
    s_frame = (plus_frame_t){.pixels = s_rgb, .w = NES_SCREEN_WIDTH, .h = lines, .stride = NES_SCREEN_WIDTH};
    return true;
}

static void nes_run_frame(uint32_t pad, bool draw)
{
    int buttons = 0;
    if (pad & PAD_UP) buttons |= NES_PAD_UP;
    if (pad & PAD_DOWN) buttons |= NES_PAD_DOWN;
    if (pad & PAD_LEFT) buttons |= NES_PAD_LEFT;
    if (pad & PAD_RIGHT) buttons |= NES_PAD_RIGHT;
    if (pad & PAD_A) buttons |= NES_PAD_A;
    if (pad & PAD_B) buttons |= NES_PAD_B;
    if (pad & PAD_START) buttons |= NES_PAD_START;
    if (pad & PAD_SELECT) buttons |= NES_PAD_SELECT;
    input_update(0, buttons);

    nes_setvidbuf(s_vid);           /* nes_reset() drops it, so set it every frame */
    nes_emulate(draw);
    s_frames++;

    if (draw) {
        s_drawn = true;
    }

    /* nofrendo leaves one frame of interleaved stereo in apu->buffer */
    int n = s_nes->apu->samples_per_frame;
    int max = PLUS_SAMPLE_RATE / 50 + 8;
    if (n > max) {
        n = max;
    }
    memcpy(s_snd, s_nes->apu->buffer, (size_t)n * 2 * sizeof(int16_t));
    s_snd_frames = n;
}

static const plus_frame_t *nes_frame(void)
{
    if (s_drawn && s_nes) {
        int64_t t0 = plus_time_us();
        int top = s_nes->overscan;
        int lines = NES_SCREEN_HEIGHT - 2 * top;
        for (int y = 0; y < lines; y++) {
            const uint8_t *src = NES_SCREEN_GETPTR(s_vid, 0, y + top);
            uint16_t *dst = s_rgb + y * NES_SCREEN_WIDTH;
            for (int x = 0; x < NES_SCREEN_WIDTH; x++) {
                dst[x] = s_pal[src[x]];
            }
        }
        s_frame.h = lines;
        s_drawn = false;
        s_conv_us = (uint32_t)(plus_time_us() - t0);
    }
    return &s_frame;
}

static int nes_audio(const int16_t **stereo)
{
    *stereo = s_snd;
    return s_snd_frames;
}

static float nes_fps(void)
{
    if (!s_nes) {
        return 60.0f;
    }
    /* The real rates: cpu clock / cycles per frame */
    return s_nes->system == SYS_NES_PAL ? 50.007f : 60.0988f;
}

static void nes_reset_game(void)
{
    if (s_nes) {
        nes_reset(false);
    }
}

static bool nes_flush(void)
{
    if (!s_nes || !s_save[0]) {
        return true;
    }
    uint32_t crc = sram_crc();
    if (crc == s_save_crc) {
        return !s_save_failed;
    }
    char tmp[PLUS_SAVE_PATH];
    snprintf(tmp, sizeof(tmp), "%s.tmp", s_save);
    rom_savesram(tmp);
    /* rom_savesram() does not report errors: read the new file back before it replaces the old one */
    FILE *f = fopen(tmp, "rb");
    bool ok = false;
    if (f) {
        size_t len = s_nes->cart->prg_ram_banks * ROM_PRG_BANK_SIZE;
        uint8_t *buf = malloc(len);
        if (buf) {
            ok = fread(buf, 1, len, f) == len && plus_crc32(0, buf, len) == crc;
            free(buf);
        }
        fclose(f);
    }
    if (ok) {
        ok = plus_save_commit(s_save);
    } else {
        remove(tmp);
    }
    s_save_failed = !ok;
    if (ok) {
        s_save_crc = crc;
    }
    return ok;
}

static void nes_close(void)
{
    if (s_nes) {
        nes_flush();
        nes_shutdown();
        s_nes = NULL;
    }
    free(s_vid);
    s_vid = NULL;
    free(s_rgb);
    s_rgb = NULL;
    free(s_snd);
    s_snd = NULL;
    s_snd_frames = 0;
}

static int nes_status(char *buf, size_t len)
{
    if (!s_nes) {
        return snprintf(buf, len, "loaded=0");
    }
    rom_t *cart = s_nes->cart;
    return snprintf(buf, len, "mapper=%d pal=%d battery=%d crc=%08X frames=%u conv_us=%u%s",
                    (int)cart->mapper_number, s_nes->system == SYS_NES_PAL, (int)cart->battery,
                    (unsigned)cart->checksum, (unsigned)s_frames, (unsigned)s_conv_us,
                    s_save_failed ? " save=failed" : "");
}

const plus_core_t core_nes = {
    .id = "nes",
    .name = "NES",
    .exts = ".nes",
    .keys = "A B Start Select",
    .open = nes_open,
    .run_frame = nes_run_frame,
    .frame = nes_frame,
    .audio = nes_audio,
    .fps = nes_fps,
    .reset = nes_reset_game,
    .flush = nes_flush,
    .close = nes_close,
    .status = nes_status,
};
