/*
 * Retro Plus: host test for the SN76489 PSG emulation.
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "sn76489.h"

#define CLOCK 3579545u
#define RATE 32000

static int16_t left[RATE], right[RATE];
static int failures;

#define CHECK(cond, ...) do { \
    if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
                   printf(__VA_ARGS__); printf("\n"); } \
  } while (0)

static void render(int n)
{
  int16_t *buf[2] = { left, right };
  sn76489_update(buf, n);
}

static void set_tone(int ch, int period, int atten)
{
  sn76489_write(0x80 | (ch << 5) | (period & 0x0F));
  sn76489_write((period >> 4) & 0x3F);
  sn76489_write(0x90 | (ch << 5) | (atten & 0x0F));
}

static int sign_changes(const int16_t *s, int n)
{
  int changes = 0, last = 0;
  for (int i = 0; i < n; i++) {
    int sg = (s[i] > 0) - (s[i] < 0);
    if (sg && last && sg != last) changes++;
    if (sg) last = sg;
  }
  return changes;
}

static double rms(const int16_t *s, int n)
{
  double acc = 0;
  for (int i = 0; i < n; i++) acc += (double)s[i] * s[i];
  return sqrt(acc / n);
}

static void test_frequency(void)
{
  static const int periods[] = { 254, 64, 1000 };
  for (unsigned k = 0; k < sizeof(periods) / sizeof(periods[0]); k++) {
    int p = periods[k];
    double expect = CLOCK / (32.0 * p);
    sn76489_init(CLOCK, RATE, SN76489_SEGA);
    set_tone(0, p, 0);
    render(RATE);                        /* one second */
    double got = sign_changes(left, RATE) / 2.0;
    printf("tone period %4d: %.1f Hz (expected %.1f)\n", p, got, expect);
    CHECK(fabs(got - expect) <= expect * 0.01, "period %d: %.1f Hz vs %.1f", p, got, expect);
  }
}

static void test_attenuation(void)
{
  double ref = 0, step1 = 0, step14 = 0;
  sn76489_init(CLOCK, RATE, SN76489_SEGA);
  for (int a = 0; a <= 15; a++) {
    set_tone(1, 254, a);
    render(RATE / 4);
    double r = rms(left, RATE / 4);
    if (a == 0) {
      ref = r;
    } else if (a < 15) {
      double db = 20 * log10(r / ref);
      CHECK(fabs(db + 2.0 * a) < 0.25, "attenuation %d: %.2f dB", a, db);
      if (a == 1) step1 = db;
      if (a == 14) step14 = db;
    } else {
      int silent = 1;
      for (int i = 0; i < RATE / 4; i++) silent &= left[i] == 0 && right[i] == 0;
      CHECK(silent, "attenuation 15 is not silent");
    }
  }
  printf("attenuation: 1 = %.2f dB, 14 = %.2f dB, 15 = silent\n", step1, step14);
}

/* Shifts until the register state repeats, after settling onto its cycle. */
static long lfsr_period(int type, int noise_ctrl)
{
  sn76489_context_t *ctx;
  uint16_t prev, mark;
  long shifts = 0;

  sn76489_init(CLOCK, RATE, type);
  sn76489_write(0xE0 | noise_ctrl);      /* rate 0: one shift per 512 clocks */
  ctx = sn76489_context();
  prev = ctx->lfsr;
  /* fewer than one shift per sample at this rate, so each change is one shift */
  while (shifts < 70000) {
    render(1);
    if (ctx->lfsr != prev) { shifts++; prev = ctx->lfsr; }
  }
  mark = ctx->lfsr;
  shifts = 0;
  do {
    render(1);
    if (ctx->lfsr != prev) { shifts++; prev = ctx->lfsr; }
  } while ((shifts == 0 || ctx->lfsr != mark) && shifts < 200000);
  return shifts;
}

static void test_lfsr(void)
{
  long w = lfsr_period(SN76489_SEGA, 4), p = lfsr_period(SN76489_SEGA, 0);
  long tw = lfsr_period(SN76489_TI, 4), tp = lfsr_period(SN76489_TI, 0);
  printf("LFSR period: Sega white %ld, periodic %ld; TI white %ld, periodic %ld\n", w, p, tw, tp);
  CHECK(w == 57337, "Sega white noise period %ld", w);
  CHECK(p == 16, "Sega periodic noise period %ld", p);
  CHECK(tw == 32767, "TI white noise period %ld", tw);
  CHECK(tp == 15, "TI periodic noise period %ld", tp);
}

static int all_zero(const int16_t *s, int n)
{
  for (int i = 0; i < n; i++) if (s[i]) return 0;
  return 1;
}

static void test_stereo(void)
{
  sn76489_init(CLOCK, RATE, SN76489_SEGA);
  set_tone(0, 254, 0);
  sn76489_stereo_write(0x10);            /* tone 0 left only */
  render(4000);
  CHECK(!all_zero(left, 4000) && all_zero(right, 4000), "0x10 should be left only");
  sn76489_stereo_write(0x01);            /* tone 0 right only */
  render(4000);
  CHECK(all_zero(left, 4000) && !all_zero(right, 4000), "0x01 should be right only");

  sn76489_write(0x9F);                   /* tone 0 off, noise on */
  sn76489_write(0xE4);
  sn76489_write(0xF0);
  sn76489_stereo_write(0x80);            /* noise left only */
  render(4000);
  CHECK(!all_zero(left, 4000) && all_zero(right, 4000), "0x80 should be noise left only");
  sn76489_stereo_write(0x7F);            /* everything but noise-left */
  render(4000);
  CHECK(all_zero(left, 4000) && !all_zero(right, 4000), "0x7F should drop noise on the left");
  printf("GG stereo routing checked\n");
}

static void test_headroom(void)
{
  int peak = 0;
  sn76489_init(CLOCK, RATE, SN76489_SEGA);
  for (int ch = 0; ch < 3; ch++) set_tone(ch, 1, 0);   /* held high */
  render(100);
  CHECK(left[50] == 3 * SN76489_MAX_AMPLITUDE && right[50] == left[50],
        "period 1 should hold the output high: %d", left[50]);
  sn76489_write(0xE4); sn76489_write(0xF0);
  render(RATE);
  for (int i = 0; i < RATE; i++) {
    int s = abs(left[i]) + abs(right[i]);
    if (s > peak) peak = s;
  }
  printf("peak |L|+|R| = %d, x2.75 = %.0f\n", peak, peak * 2.75);
  CHECK(peak * 2.75 <= 32767, "mixer would clip: %d", peak);
}

int main(void)
{
  test_frequency();
  test_attenuation();
  test_lfsr();
  test_stereo();
  test_headroom();
  printf("%s\n", failures ? "FAILED" : "PASSED");
  return failures ? 1 : 0;
}
