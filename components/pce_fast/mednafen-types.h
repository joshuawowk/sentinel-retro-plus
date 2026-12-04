/*
 * Retro Plus: the Mednafen types and macros the PC Engine files use, in place of Beetle PCE Fast's
 * mednafen-types.h and libretro-common's boolean.h and retro_inline.h.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef __MDFN_TYPES
#define __MDFN_TYPES

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef int8_t int8;
typedef int16_t int16;
typedef int32_t int32;
typedef int64_t int64;
typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;

#ifndef INLINE
#define INLINE inline
#endif
#define NO_INLINE __attribute__((noinline))
#define FORCE_INLINE inline __attribute__((always_inline))
#define MDFN_FASTCALL
#define MDFN_ALIGN(n) __attribute__((aligned(n)))
#define MDFN_LIKELY(n) __builtin_expect((n) != 0, 1)
#define MDFN_UNLIKELY(n) __builtin_expect((n) != 0, 0)
#define MDFN_HOT __attribute__((hot))
#define MDFN_COLD __attribute__((cold))

#endif
