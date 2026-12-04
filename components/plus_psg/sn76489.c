/*
 * Retro Plus: SN76489 PSG emulation (Sega VDP and TI variants).
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Written from the SMS Power "SN76489" technical notes. Three square-wave
 * tone channels and a noise channel, each with a down-counter clocked at
 * clock/16. Output is box-filtered: every channel's +1/-1 level is
 * integrated over each sample period, with transitions placed at their
 * fractional position, so tones near or above the sample rate alias far
 * less than with point sampling.
 */

#include <math.h>
#include <string.h>
#include "sn76489.h"

static sn76489_context_t psg;

static int32_t step;          /* chip ticks per output sample, 16.16 */
static int64_t step_recip;    /* 2^32 / step, rounded: divides by multiplying */
static uint16_t lfsr_taps;
static int lfsr_top;          /* bit the feedback is shifted into */
static int32_t amplitude[16];

static void build_volume_table(void)
{
  for (int i = 0; i < 15; i++)
    amplitude[i] = (int32_t)lrint(SN76489_MAX_AMPLITUDE * pow(10.0, -2.0 * i / 20.0));
  amplitude[15] = 0;
}

void sn76489_init(uint32_t clock, int sample_rate, int type)
{
  /* clock/16 ticks per second, in 16.16, divided by the sample rate */
  step = (int32_t)(((uint64_t)clock * 4096u + (uint64_t)sample_rate / 2) / (uint64_t)sample_rate);
  if (step < 1)
    step = 1;
  step_recip = (((int64_t)1 << 32) + step / 2) / step;

  if (type == SN76489_TI) {
    lfsr_taps = 0x0003;
    lfsr_top = 14;
  } else {
    lfsr_taps = 0x0009;
    lfsr_top = 15;
  }
  build_volume_table();
  sn76489_reset();
}

void sn76489_reset(void)
{
  memset(&psg, 0, sizeof(psg));
  for (int i = 0; i < 4; i++)
    psg.volume[i] = 15;
  for (int i = 0; i < 3; i++)
    psg.polarity[i] = 1;
  psg.lfsr = (uint16_t)(1u << lfsr_top);
  psg.stereo = 0xFF;
}

void sn76489_write(int data)
{
  int reg;

  if (data & 0x80) {
    /* Latch byte: select a register and set its low 4 bits. */
    psg.latch = (data >> 4) & 7;
    reg = psg.latch;
    if (!(reg & 1) && reg < 6) {
      psg.tone[reg >> 1] = (psg.tone[reg >> 1] & 0x3F0) | (data & 0x0F);
      return;
    }
  } else {
    /* Data byte: tone registers take the high 6 bits, the others their
       low 4 bits, just like a latch byte. */
    reg = psg.latch & 7;
    if (!(reg & 1) && reg < 6) {
      psg.tone[reg >> 1] = (psg.tone[reg >> 1] & 0x00F) | ((data & 0x3F) << 4);
      return;
    }
  }

  if (reg & 1) {
    psg.volume[reg >> 1] = data & 0x0F;
  } else {
    /* Any write to the noise register restarts the shift register. */
    psg.noise = data & 0x07;
    psg.lfsr = (uint16_t)(1u << lfsr_top);
  }
}

void sn76489_stereo_write(int data)
{
  psg.stereo = (uint8_t)data;
}

sn76489_context_t *sn76489_context(void)
{
  return &psg;
}

/* Integral of one tone channel's level over the next `span` (16.16 ticks). */
static int32_t run_tone(int ch, int32_t span)
{
  int32_t period = psg.tone[ch] & 0x3FF;
  int32_t count = psg.count[ch];
  int32_t level = psg.polarity[ch];
  int32_t acc = 0;

  /* Periods 0 and 1 hold the output high: games rely on this to play
     samples by writing the volume register. */
  if (period <= 1) {
    psg.count[ch] = 0;
    psg.polarity[ch] = 1;
    return span;
  }

  if (count < 0)
    count = 0;
  while (count <= span) {
    acc += level * count;
    span -= count;
    level = -level;
    count = period << 16;
  }
  acc += level * span;
  psg.count[ch] = count - span;
  psg.polarity[ch] = (int8_t)level;
  return acc;
}

static void shift_lfsr(void)
{
  uint16_t r = psg.lfsr;
  unsigned feedback;

  if (psg.noise & 4) {
    unsigned t = r & lfsr_taps;
    t ^= t >> 8; t ^= t >> 4; t ^= t >> 2; t ^= t >> 1;
    feedback = t & 1;
  } else {
    feedback = r & 1;   /* periodic noise: the register just rotates */
  }
  psg.lfsr = (uint16_t)((r >> 1) | (feedback << lfsr_top));
}

static int32_t run_noise(int32_t span)
{
  int32_t reload;
  int32_t count = psg.count[3];
  int32_t level = (psg.lfsr & 1) ? 1 : -1;
  int32_t acc = 0;

  if ((psg.noise & 3) == 3) {
    reload = psg.tone[2] & 0x3FF;
    if (reload < 1)
      reload = 1;
  } else {
    reload = 0x10 << (psg.noise & 3);
  }
  reload <<= 16;

  if (count < 0)
    count = 0;
  while (count <= span) {
    acc += level * count;
    span -= count;
    count = reload;
    /* The counter output toggles at every reload; the register shifts on
       each rising edge, i.e. at half the reload rate (clock/512 for rate 0). */
    psg.noise_phase ^= 1;
    if (psg.noise_phase) {
      shift_lfsr();
      level = (psg.lfsr & 1) ? 1 : -1;
    }
  }
  acc += level * span;
  psg.count[3] = count - span;
  return acc;
}

void sn76489_update(int16_t **buffer, int length)
{
  int16_t *left = buffer[0];
  int16_t *right = buffer[1];

  for (int n = 0; n < length; n++) {
    int64_t sum_l = 0, sum_r = 0;

    for (int ch = 0; ch < 4; ch++) {
      int32_t integral = ch < 3 ? run_tone(ch, step) : run_noise(step);
      int64_t v = (int64_t)integral * amplitude[psg.volume[ch] & 15];
      if (psg.stereo & (0x10 << ch))
        sum_l += v;
      if (psg.stereo & (0x01 << ch))
        sum_r += v;
    }
    /* integral/step is the channel's mean level in [-1, 1] over the sample */
    left[n] = (int16_t)((sum_l * step_recip + ((int64_t)1 << 31)) >> 32);
    right[n] = (int16_t)((sum_r * step_recip + ((int64_t)1 << 31)) >> 32);
  }
}
