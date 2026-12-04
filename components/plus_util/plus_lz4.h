/*
 * Retro Plus: an LZ4 frame unpacker, for Game & Watch files made by LCD-Game-Shrinker.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Written from the LZ4 Frame Format Description 1.6.x and the LZ4 Block Format Description (the
 * format the lz4 tool and Python's lz4.frame write). Every read and write is checked against the
 * buffers' ends, so a damaged file cannot make it touch memory outside them.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* True when src starts with an LZ4 frame's magic number. */
bool plus_lz4_is_frame(const uint8_t *src, size_t len);

/*
 * Unpack the LZ4 frame at the start of src into dst. Returns the unpacked size, or -1 when the
 * frame is damaged (a header, block or content checksum that does not match included), needs a
 * preset dictionary, or does not fit in dst_cap. *used, when not NULL, gets the frame's length in
 * src: whatever follows it is not read.
 */
long plus_lz4_unpack(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_cap, size_t *used);

/* xxHash32 of p[0..n) with this seed, as the frame format uses it (exposed for the tests). */
uint32_t plus_xxh32(const void *p, size_t n, uint32_t seed);

#ifdef __cplusplus
}
#endif
