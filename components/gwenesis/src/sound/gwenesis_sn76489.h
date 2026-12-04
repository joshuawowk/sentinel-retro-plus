/*
 * Retro Plus: the PSG interface gwenesis expects, in front of Retro Plus's own SN76489
 * (components/plus_psg). Replaces gwenesis's copy of Maxim's SN76489 code, which has no clear
 * license.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef _GWENESIS_SN76489_H_
#define _GWENESIS_SN76489_H_

#include <stdint.h>

/* One frame of PSG sound at the YM2612's rate (53.2 kHz; PAL frames are the longest). */
#define GWENESIS_SN76489_BUFFER_LENGTH 1100

/* Mono samples of the current frame; the frame loop sets both counters to 0 at its start. */
extern int16_t gwenesis_sn76489_buffer[GWENESIS_SN76489_BUFFER_LENGTH];
extern int sn76489_index;   /* samples made so far this frame */
extern int sn76489_clock;   /* master clock those samples reach */

void gwenesis_SN76489_Init(int PSGClockValue, int SamplingRate, int freq_divisor);
void gwenesis_SN76489_Reset(void);
/* Make the samples up to master clock `target`, then write `data` to the chip. */
void gwenesis_SN76489_Write(int data, int target);
/* Make the samples up to master clock `target`. */
void gwenesis_SN76489_run(int target);
/* Deferred mode, as the YM2612's (ym2612.h): after gwenesis_SN76489_SetDeferred(n) the two
   calls above only count samples and record up to n writes a frame with the sample each lands on;
   BeginFrame as the frame starts, EndFrame after its last run, then Synth makes that frame's
   samples into `out`, the same samples as without deferral. A frame's Synth must return before
   the frame after next begins. SetDeferred(0) goes back to the direct mode. */
typedef struct {
    int samples;            /* the frame's sample count */
    int n;                  /* writes recorded */
    int lost;               /* writes past the record's room, dropped */
    struct { uint16_t sample; uint8_t data; } w[];
} gwenesis_sn76489_frame_t;
int gwenesis_SN76489_SetDeferred(int writes_per_frame);    /* 0 if out of memory */
void gwenesis_SN76489_BeginFrame(void);
const gwenesis_sn76489_frame_t *gwenesis_SN76489_EndFrame(void);
void gwenesis_SN76489_Synth(const gwenesis_sn76489_frame_t *f, int16_t *out);
void gwenesis_sn76489_save_state(void);
void gwenesis_sn76489_load_state(void);

#endif
