/*
 * Retro Plus: host test for the YM2612 FM sound chip (components/fm2612).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ym2612.h"
#include "gwenesis_bus.h"
#include "gwenesis_savestate.h"

/* the globals gwenesis's main.c defines */
int16_t gwenesis_ym2612_buffer[2048];
int ym2612_index;
int ym2612_clock;

/* save states are not tested here */
SaveState *saveGwenesisStateOpenForWrite(const char *name) { (void)name; return NULL; }
SaveState *saveGwenesisStateOpenForRead(const char *name) { (void)name; return NULL; }
void saveGwenesisStateSetBuffer(SaveState *s, const char *tag, void *buf, int len) { (void)s; (void)tag; (void)buf; (void)len; }
void saveGwenesisStateGetBuffer(SaveState *s, const char *tag, void *buf, int len) { (void)s; (void)tag; (void)buf; (void)len; }

static int failures;

#define CHECK(cond, ...) do { \
    if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
                   printf(__VA_ARGS__); printf("\n"); } \
  } while (0)

static void reg(int r, int v)
{
  YM2612Write(0, r, 0);
  YM2612Write(1, v, 0);
}

/* one NTSC frame, 262 lines of 3420 master clocks, run line by line as gwenesis does */
static int frame(void)
{
  ym2612_clock = 0;
  ym2612_index = 0;
  for (int line = 1; line <= LINES_PER_FRAME_NTSC; line++)
    ym2612_run(line * VDP_CYCLES_PER_LINE);
  return ym2612_index;
}

static int peak(int n)
{
  int p = 0;
  for (int i = 0; i < n; i++) p = abs(gwenesis_ym2612_buffer[i]) > p ? abs(gwenesis_ym2612_buffer[i]) : p;
  return p;
}

int main(void)
{
  YM2612Init();
  YM2612Config(14);
  YM2612ResetChip();

  /* channel 1, algorithm 7, only operator 4 audible: MUL 1, AR 31, no decay, fastest release */
  for (int s = 0; s < 4; s++) {
    reg(0x30 + s * 4, 0x01);
    reg(0x40 + s * 4, s == 3 ? 0 : 127);
    reg(0x50 + s * 4, 0x1f);
    reg(0x60 + s * 4, 0);
    reg(0x70 + s * 4, 0);
    reg(0x80 + s * 4, 0x0f);
  }
  reg(0xb0, 0x07);
  reg(0xb4, 0xc0);
  /* F-number 1024, block 4: phase step 1024 << 3 in 10.10 fixed point, a period of 128 samples */
  reg(0xa4, (4 << 3) | (1024 >> 8));
  reg(0xa0, 1024 & 0xff);
  reg(0x28, 0xf0);

  int n = frame();
  CHECK(n == 888, "samples per NTSC frame: %d, expected 888", n);
  n = frame();
  int p = peak(n), crossings = 0;
  for (int i = 1; i < n; i++)
    if ((gwenesis_ym2612_buffer[i - 1] < 0) != (gwenesis_ym2612_buffer[i] < 0)) crossings++;
  double period = crossings ? 2.0 * n / crossings : 0;
  printf("key on: peak %d, period %.1f samples (expected 128)\n", p, period);
  CHECK(p > 4000, "tone too quiet: peak %d", p);
  CHECK(period > 125 && period < 131, "period %.1f samples, expected 128", period);

  reg(0x28, 0x00);
  frame();
  n = frame();
  p = peak(n);
  printf("key off: peak %d two frames later\n", p);
  CHECK(p < 16, "no decay after key off: peak %d", p);

  /* DAC on channel 6: (0xc0 - 0x80) as a 9-bit value, times 32 on the 14-bit scale */
  reg(0x2b, 0x80);
  reg(0x2a, 0xc0);
  n = frame();
  int ok = 1;
  for (int i = 0; i < n; i++) ok &= gwenesis_ym2612_buffer[i] == 4096;
  CHECK(ok, "DAC 0xc0: got %d, expected 4096", gwenesis_ym2612_buffer[0]);
  reg(0x2a, 0x40);
  n = frame();
  ok = 1;
  for (int i = 0; i < n; i++) ok &= gwenesis_ym2612_buffer[i] == -4096;
  CHECK(ok, "DAC 0x40: got %d, expected -4096", gwenesis_ym2612_buffer[0]);
  printf("DAC: 0xc0 -> 4096, 0x40 -> -4096 checked\n");

  printf("%s\n", failures ? "FAILED" : "PASSED");
  return failures ? 1 : 0;
}
