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
void gwenesis_sn76489_save_state(void);
void gwenesis_sn76489_load_state(void);

#endif
