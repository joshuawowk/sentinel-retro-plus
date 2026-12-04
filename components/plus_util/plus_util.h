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
