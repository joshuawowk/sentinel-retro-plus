/*
 * Retro Plus: the PC Engine machine in components/pce_fast, as the core glue uses it.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Plain C with no ESP-IDF calls: the host tests build it on a PC as it is. One machine at a time.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The joypad's buttons, as pce_fast_run_frame() takes them (set = held) */
#define PCE_FAST_PAD_I      0x01
#define PCE_FAST_PAD_II     0x02
#define PCE_FAST_PAD_SELECT 0x04
#define PCE_FAST_PAD_RUN    0x08
#define PCE_FAST_PAD_UP     0x10
#define PCE_FAST_PAD_RIGHT  0x20
#define PCE_FAST_PAD_DOWN   0x40
#define PCE_FAST_PAD_LEFT   0x80

/* The picture: RGB565, PCE_FAST_LINES lines, PCE_FAST_PITCH pixels from one line to the next. A
 * line is 256, 352 or 512 pixels wide, as the game sets the dot clock. */
#define PCE_FAST_PITCH 512
#define PCE_FAST_LINES 240

/*
 * Load a HuCard image (a 512-byte copier header, if there is one, is skipped) and switch the
 * console on, with its sound made at sample_rate. `crc` is the CRC-32 of the image without the
 * header (one game needs a fix that it selects). The image is copied: the caller may free it.
 * false if there is not enough memory or the image is empty.
 */
bool pce_fast_open(const uint8_t *rom, uint32_t size, uint32_t crc, int sample_rate);

/*
 * Emulate one frame with the `pad` buttons held. The picture goes into `pixels` (always a valid
 * PCE_FAST_PITCH x PCE_FAST_LINES buffer) only if `draw`; *width is then the width of its lines.
 * The frame's sound goes into `stereo` (interleaved left, right; room for max_frames); returns the
 * number of sample frames written.
 */
int pce_fast_run_frame(uint8_t pad, bool draw, uint16_t *pixels, int *width, int16_t *stereo,
                       int max_frames);

/* Frames per second the console makes now: 262 or 263 lines a frame, as the game sets it. */
float pce_fast_fps(void);

/* The Run + Select reset of a real console is up to the game; this switches it off and on. */
void pce_fast_power(void);

/* The memory a save file keeps: the 2 KB backup RAM, or the 32 KB on the one cartridge that has
 * RAM of its own. Its contents can be read and written while the machine is open. */
uint8_t *pce_fast_save_ram(uint32_t *size);

/* True when the save memory holds more than a formatted, empty backup RAM. */
bool pce_fast_save_used(void);

void pce_fast_close(void);

#ifdef __cplusplus
}
#endif
