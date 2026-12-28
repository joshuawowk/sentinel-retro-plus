/*
 * Retro Plus: small helpers shared by the player and the emulator cores.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* CRC-32 as zlib computes it: plus_crc32(0, buf, len) is the file's usual CRC. */
uint32_t plus_crc32(uint32_t crc, const void *buf, size_t len);

/* Memory the pixel accelerator can read: 64-byte aligned, from PSRAM on the Tab5, zeroed. */
void *plus_alloc_dma(size_t size);

/* The same, from internal RAM when there is room: the CPU writes it much faster than PSRAM. */
void *plus_alloc_pixels(size_t size);

/* Zeroed memory from internal RAM when there is room (much faster than PSRAM for data an
 * emulator touches all the time), else from PSRAM. Free it with free(). */
void *plus_alloc_fast(size_t size);

/* Microseconds from a fixed point, for timing. */
int64_t plus_time_us(void);

#ifdef __cplusplus
}
#endif

/* Save files: the old one stays until the new one is completely written. The new content goes to
 * "<path>.tmp"; plus_save_commit() then keeps the old file as "<path>.bak" and puts the new one in
 * place, and plus_save_recover(), before loading, puts the .bak back if that was interrupted (a .tmp is
 * left and the save is missing). */
#include <stdbool.h>
#include <stddef.h>
#define PLUS_SAVE_PATH 264      /* room for a 256-byte path and ".tmp" */
bool plus_save_write(const char *path, const void *data, size_t n);
bool plus_save_commit(const char *path);
void plus_save_recover(const char *path);
