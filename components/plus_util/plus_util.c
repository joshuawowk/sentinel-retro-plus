/*
 * Retro Plus: small helpers shared by the player and the emulator cores.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdlib.h>
#include <string.h>

#include "plus_util.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_timer.h"
#else
#include <time.h>
#endif

uint32_t plus_crc32(uint32_t crc, const void *buf, size_t len)
{
    static uint32_t table[256];
    if (!table[1]) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            table[i] = c;
        }
    }
    const uint8_t *p = buf;
    crc = ~crc;
    while (len--) {
        crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

void *plus_alloc_dma(size_t size)
{
    size = (size + 63) & ~(size_t)63;
#ifdef ESP_PLATFORM
    void *p = heap_caps_aligned_alloc(64, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    void *p = aligned_alloc(64, size);
#endif
    if (p) {
        memset(p, 0, size);
    }
    return p;
}

/* Internal RAM is used only while this much of it stays free for the system (USB console, SD
 * card, tasks). */
#define KEEP_INTERNAL (96 * 1024)

#ifdef ESP_PLATFORM
static bool internal_room(size_t size)
{
    return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) > size + 64 &&
           heap_caps_get_free_size(MALLOC_CAP_INTERNAL) > size + KEEP_INTERNAL;
}
#endif

void *plus_alloc_pixels(size_t size)
{
    size = (size + 63) & ~(size_t)63;
#ifdef ESP_PLATFORM
    void *p = NULL;
    if (internal_room(size)) {
        p = heap_caps_aligned_alloc(64, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    }
    if (!p) {
        p = heap_caps_aligned_alloc(64, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
#else
    void *p = aligned_alloc(64, size);
#endif
    if (p) {
        memset(p, 0, size);
    }
    return p;
}

void *plus_alloc_fast(size_t size)
{
#ifdef ESP_PLATFORM
    void *p = NULL;
    if (internal_room(size)) {
        p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!p) {
        p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
#else
    void *p = malloc(size);
#endif
    if (p) {
        memset(p, 0, size);
    }
    return p;
}

int64_t plus_time_us(void)
{
#ifdef ESP_PLATFORM
    return esp_timer_get_time();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
#endif
}
