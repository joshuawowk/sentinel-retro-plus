/*
 * Retro Plus: interface of the YM2612 FM sound chip (fm2612.c), the same as gwenesis's ym2612.h.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef _H_YM2612_
#define _H_YM2612_

#include <stdint.h>

/* Defined by the caller (gwenesis's main.c). Each frame the caller sets ym2612_clock and
   ym2612_index to 0, then ym2612_run() appends one mono sample per AUDIO_FREQ_DIVISOR master
   clocks to gwenesis_ym2612_buffer; ym2612_index is the sample count so far. */
extern int16_t gwenesis_ym2612_buffer[];
extern int ym2612_index;
extern int ym2612_clock;

/* Retro Plus: deferred synthesis. After YM2612SetDeferred(n), YM2612Write, YM2612Read and
   ym2612_run keep only the chip's timers and status flags running (ym2612_index still counts the
   samples) and record up to n writes a frame with the sample each lands on; nothing is written to
   gwenesis_ym2612_buffer. Call YM2612BeginFrame() as each frame starts (with ym2612_clock and
   ym2612_index at 0) and YM2612EndFrame() after the last ym2612_run() of the frame; then
   YM2612Synth() makes that frame's samples into `out`, the same samples as without deferral. The
   two records are used in turn: a frame's YM2612Synth() must return before the frame after next
   begins. YM2612SetDeferred(0) goes back to the direct mode. */
typedef struct {
	uint16_t sample;    /* sample index in the frame */
	uint8_t a, v;       /* port (0..3) and value, as YM2612Write got them */
} ym2612_write_t;
typedef struct {
	int samples;        /* the frame's sample count */
	int n;              /* writes recorded */
	int lost;           /* writes past the record's room, dropped */
	ym2612_write_t w[];
} ym2612_frame_t;
extern int YM2612SetDeferred(int writes_per_frame);    /* 0 if out of memory */
extern void YM2612BeginFrame(void);
extern const ym2612_frame_t *YM2612EndFrame(void);
extern void YM2612Synth(const ym2612_frame_t *f, int16_t *out);

extern void YM2612Init(void);
extern void YM2612Config(unsigned char dac_bits);
extern void YM2612ResetChip(void);
extern void YM2612Write(unsigned int a, unsigned int v, int target);
extern void ym2612_run(int target);
extern unsigned int YM2612Read(int target);

void gwenesis_ym2612_save_state(void);
void gwenesis_ym2612_load_state(void);

#endif /* _H_YM2612_ */
