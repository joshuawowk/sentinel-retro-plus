/*
 * Retro Plus: SN76489 PSG emulation (Sega VDP and TI variants).
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef RETRO_PLUS_SN76489_H
#define RETRO_PLUS_SN76489_H

#include <stdint.h>

/* Noise shift register flavour. */
enum {
  SN76489_SEGA = 0,   /* SMS/GG/MD VDP: 16 bits, taps 0 and 3 */
  SN76489_TI = 1      /* discrete SN76489 (SG-1000/SC-3000): 15 bits, taps 0 and 1 */
};

/*
 * Peak output of one channel at attenuation 0. sound.c's mixer scales by
 * 2.75; four channels on both sides summed stay under 16 bits:
 * 4 * 2 * 1480 * 2.75 = 32560.
 */
#define SN76489_MAX_AMPLITUDE 1480

/*
 * Chip state. Everything here is clock-independent (time is counted in
 * chip ticks of clock/16), so it can be saved and restored as raw bytes,
 * even into a player running at another sample rate.
 */
typedef struct {
  uint16_t tone[3];     /* 10-bit periods, in ticks */
  uint16_t lfsr;
  int32_t count[4];     /* time to the next counter reload, 16.16 ticks */
  uint8_t volume[4];    /* attenuation, 2 dB steps, 15 = off */
  uint8_t noise;        /* bit 2: white noise; bits 0-1: rate */
  uint8_t latch;        /* register last selected by a latch byte, 0-7 */
  uint8_t stereo;       /* GG port 06h: bits 4-7 left, 0-3 right */
  uint8_t noise_phase;  /* noise counter output; LFSR shifts on its rising edge */
  int8_t polarity[3];   /* tone outputs, +1 or -1 */
  uint8_t reserved;
} sn76489_context_t;

/* Set the PSG clock (Hz), output rate (Hz) and variant, then reset. */
void sn76489_init(uint32_t clock, int sample_rate, int type);
void sn76489_reset(void);
void sn76489_write(int data);
void sn76489_stereo_write(int data);

/* Render length samples into buffer[0] (left) and buffer[1] (right). */
void sn76489_update(int16_t **buffer, int length);

sn76489_context_t *sn76489_context(void);

#endif /* RETRO_PLUS_SN76489_H */
