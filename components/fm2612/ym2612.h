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

extern void YM2612Init(void);
extern void YM2612Config(unsigned char dac_bits);
extern void YM2612ResetChip(void);
extern void YM2612Write(unsigned int a, unsigned int v, int target);
extern void ym2612_run(int target);
extern unsigned int YM2612Read(int target);

void gwenesis_ym2612_save_state(void);
void gwenesis_ym2612_load_state(void);

#endif /* _H_YM2612_ */
