/*
 * Retro Plus: an LZ4 frame unpacker (see plus_lz4.h).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Frame: magic 0x184D2204, a descriptor (FLG, BD, the content size and dictionary ID when their
 * flags are set, and a header checksum), blocks (a 32-bit size whose top bit marks a block stored
 * as it is, the data, and a block checksum when FLG says so) up to a zero size, then a content
 * checksum when FLG says so. Block: sequences of a token (literal length in the top 4 bits, match
 * length - 4 in the bottom 4, 15 meaning more length bytes follow), the literals, then a 16-bit
 * offset back into the output and the extra match length bytes; the last sequence has literals
 * only.
 */
#include <string.h>

#include "plus_lz4.h"

#define MAGIC 0x184D2204u

#define P1 0x9E3779B1u
#define P2 0x85EBCA77u
#define P3 0xC2B2AE3Du
#define P4 0x27D4EB2Fu
#define P5 0x165667B1u

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t rotl(uint32_t v, int n)
{
    return v << n | v >> (32 - n);
}

uint32_t plus_xxh32(const void *data, size_t n, uint32_t seed)
{
    const uint8_t *p = data, *end = p + n;
    uint32_t h;
    if (n >= 16) {
        uint32_t v1 = seed + P1 + P2, v2 = seed + P2, v3 = seed, v4 = seed - P1;
        while (end - p >= 16) {
            v1 = rotl(v1 + rd32(p) * P2, 13) * P1;
            v2 = rotl(v2 + rd32(p + 4) * P2, 13) * P1;
            v3 = rotl(v3 + rd32(p + 8) * P2, 13) * P1;
            v4 = rotl(v4 + rd32(p + 12) * P2, 13) * P1;
            p += 16;
        }
        h = rotl(v1, 1) + rotl(v2, 7) + rotl(v3, 12) + rotl(v4, 18);
    } else {
        h = seed + P5;
    }
    h += (uint32_t)n;
    while (end - p >= 4) {
        h = rotl(h + rd32(p) * P3, 17) * P4;
        p += 4;
    }
    while (p < end) {
        h = rotl(h + *p++ * P5, 11) * P1;
    }
    h ^= h >> 15;
    h *= P2;
    h ^= h >> 13;
    h *= P3;
    h ^= h >> 16;
    return h;
}

bool plus_lz4_is_frame(const uint8_t *src, size_t len)
{
    return len >= 4 && rd32(src) == MAGIC;
}

/* A length nibble of 15 goes on in the following bytes (each added, until one is not 255). */
static bool more_length(const uint8_t **ip, const uint8_t *end, size_t *len)
{
    if (*len != 15) {
        return true;
    }
    for (;;) {
        if (*ip >= end) {
            return false;
        }
        uint8_t b = *(*ip)++;
        *len += b;
        if (*len > (size_t)1 << 30) {
            return false;       /* far beyond any output we accept */
        }
        if (b != 255) {
            return true;
        }
    }
}

/* One compressed block, src[0..n), into dst at *pos; matches may reach back to `floor`. */
static bool block(const uint8_t *src, size_t n, uint8_t *dst, size_t cap, size_t *pos, size_t floor)
{
    const uint8_t *ip = src, *end = src + n;
    size_t op = *pos;
    while (ip < end) {
        uint8_t token = *ip++;
        size_t lit = token >> 4;
        if (!more_length(&ip, end, &lit) || lit > (size_t)(end - ip) || lit > cap - op) {
            return false;
        }
        memcpy(dst + op, ip, lit);
        ip += lit;
        op += lit;
        if (ip == end) {
            break;              /* the last sequence: literals only */
        }
        if (end - ip < 2) {
            return false;
        }
        size_t off = (size_t)ip[0] | (size_t)ip[1] << 8;
        ip += 2;
        size_t len = token & 15;
        if (!more_length(&ip, end, &len)) {
            return false;
        }
        len += 4;
        if (off == 0 || off > op - floor || len > cap - op) {
            return false;
        }
        const uint8_t *m = dst + op - off;
        for (size_t i = 0; i < len; i++) {
            dst[op + i] = m[i];     /* byte by byte: a match may overlap what it writes */
        }
        op += len;
    }
    *pos = op;
    return true;
}

long plus_lz4_unpack(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_cap, size_t *used)
{
    const uint8_t *ip = src, *end = src + src_len;
    if (src_len < 7 || rd32(ip) != MAGIC) {
        return -1;
    }
    const uint8_t *desc = ip + 4;
    uint8_t flg = desc[0], bd = desc[1];
    if ((flg >> 6) != 1 || (flg & 0x02) || (bd & 0x8F) || ((bd >> 4) & 7) < 4) {
        return -1;              /* version 01, reserved bits clear, block size 64 KB to 4 MB */
    }
    if (flg & 0x01) {
        return -1;              /* a preset dictionary: we have none to give it */
    }
    bool indep = flg & 0x20, bsum = flg & 0x10, csize = flg & 0x08, csum = flg & 0x04;
    size_t dlen = 2 + (csize ? 8 : 0);
    if ((size_t)(end - desc) < dlen + 1) {
        return -1;
    }
    if (((plus_xxh32(desc, dlen, 0) >> 8) & 0xFF) != desc[dlen]) {
        return -1;
    }
    uint64_t declared = 0;
    if (csize) {
        declared = rd32(desc + 2) | (uint64_t)rd32(desc + 6) << 32;
        if (declared > dst_cap) {
            return -1;
        }
    }
    size_t block_max = (size_t)1 << (8 + 2 * ((bd >> 4) & 7));     /* 4: 64 KB ... 7: 4 MB */
    ip = desc + dlen + 1;

    size_t pos = 0;
    for (;;) {
        if (end - ip < 4) {
            return -1;
        }
        uint32_t bsz = rd32(ip);
        ip += 4;
        if (bsz == 0) {
            break;              /* EndMark */
        }
        bool stored = bsz & 0x80000000u;
        bsz &= 0x7FFFFFFFu;
        if (bsz > block_max || bsz > (size_t)(end - ip) || (bsum && (size_t)(end - ip) - bsz < 4)) {
            return -1;
        }
        if (bsum && plus_xxh32(ip, bsz, 0) != rd32(ip + bsz)) {
            return -1;
        }
        size_t start = pos;
        if (stored) {
            if (bsz > dst_cap - pos) {
                return -1;
            }
            memcpy(dst + pos, ip, bsz);
            pos += bsz;
        } else if (!block(ip, bsz, dst, dst_cap, &pos, indep ? pos : 0)) {
            return -1;
        }
        if (pos - start > block_max) {
            return -1;
        }
        ip += bsz + (bsum ? 4 : 0);
    }
    if (csum) {
        if (end - ip < 4 || plus_xxh32(dst, pos, 0) != rd32(ip)) {
            return -1;
        }
        ip += 4;
    }
    if (csize && declared != pos) {
        return -1;
    }
    if (used) {
        *used = (size_t)(ip - src);
    }
    return (long)pos;
}
