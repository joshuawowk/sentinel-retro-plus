/*
 * Retro Plus: the interface between the player and an emulator core.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * A core is plain C with no ESP-IDF calls, so the host tests build it on a PC as it is.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The console's buttons, as the player hands them to a core. */
#define PAD_UP     0x0001
#define PAD_DOWN   0x0002
#define PAD_LEFT   0x0004
#define PAD_RIGHT  0x0008
#define PAD_A      0x0010
#define PAD_B      0x0020
#define PAD_START  0x0040
#define PAD_SELECT 0x0080
#define PAD_C      0x0100       /* a third button: keyboard C or L */

#define PLUS_SAMPLE_RATE 32000     /* every core's sound, 16-bit stereo */

/* The picture of the last drawn frame: RGB565, `stride` pixels from one line to the next. */
typedef struct {
    const uint16_t *pixels;
    int w, h, stride;
} plus_frame_t;

typedef struct plus_core {
    const char *id;         /* folder under /sdcard/retro and status name: "nes" */
    const char *name;       /* shown in the menu */
    const char *exts;       /* accepted file extensions, lower case, space separated: ".nes" */
    const char *keys;       /* the buttons it uses, for the help line */
    int buttons;            /* face buttons on the touch controls: 2 (B, A) or 3 (B, A, C) */
    /* The core keeps two pictures (and two sounds): frame() and post_frame() may run on the
     * other CPU core while the next run_frame() runs, and the player waits for them to return as
     * soon as that run_frame() ends. */
    bool parallel_frame;

    /*
     * Load the game in `path`; its battery save, if the cartridge has one, lives in `save_path`
     * (read here when it exists). On failure, false with a message for the user in `err`.
     */
    bool (*open)(const char *path, const char *save_path, char *err, size_t errlen);
    /* Emulate one frame with these buttons held; draw it only if `draw`. */
    void (*run_frame)(uint32_t pad, bool draw);
    /* Optional: finish the frame run_frame() emulated last (its sound), on the other CPU core
     * while the next run_frame() runs when parallel_frame is set; audio() then returns that
     * frame's sound. Called once after each run_frame(); NULL if run_frame() does it all. */
    void (*post_frame)(void);
    /* The last drawn picture (valid until the next run_frame). The core turns it into RGB565
     * when this is first called after a drawn frame, into the buffer it gave last time: call it
     * only once the video engine is done with that picture. */
    const plus_frame_t *(*frame)(void);
    /* The sound of the last run_frame (of the last post_frame, for a core that has one):
     * interleaved stereo samples; returns the frame count. */
    int (*audio)(const int16_t **stereo);
    /* Frames per second the console makes (NTSC 60.1, PAL 50). */
    float (*fps)(void);
    void (*reset)(void);
    /* Write the battery save if it changed since the last write; false if writing failed. */
    bool (*flush)(void);
    void (*close)(void);
    /* Core-specific part of the status line. */
    int (*status)(char *buf, size_t len);
} plus_core_t;

extern const plus_core_t core_nes;
extern const plus_core_t core_sms;
extern const plus_core_t core_gg;      /* the Master System core with the Game Gear folder */
extern const plus_core_t core_md;
extern const plus_core_t core_pce;

/* All cores, NULL-terminated, in menu order. */
extern const plus_core_t *const plus_cores[];
