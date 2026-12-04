/*
 * Retro Plus: host test for the smsplus Z80 adapter (cpu/z80.c).
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Usage: test_z80shim [romdir]
 * Always checks the interrupt and cycle-counting behaviour smsplus relies
 * on. With romdir, also runs prelim.com and zexdoc.cim through the adapter's
 * API, CP/M style: BDOS calls are caught by an IN at 0x0005, like
 * superzazu's own z80_tests.c, so the cycle totals can be compared with it.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "z80.h"

static uint8_t mem[0x10000];
static unsigned long fetches_38, fetches_66;
static int failures;

#define CHECK(cond, ...) do { \
    if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
                   printf(__VA_ARGS__); printf("\n"); } \
  } while (0)

static uint8_t mem_rd(uint16_t a)
{
  if (a == 0x0038) fetches_38++;
  if (a == 0x0066) fetches_66++;
  return mem[a];
}
static void mem_wr(uint16_t a, uint8_t v) { mem[a] = v; }
static uint8_t null_in(uint16_t p) { (void)p; return 0xFF; }
static void null_out(uint16_t p, uint8_t v) { (void)p; (void)v; }

/* Fresh CPU with a program at 0, SP at 0xF000. */
static void setup(const uint8_t *prog, size_t len)
{
  memset(mem, 0, sizeof(mem));
  memcpy(mem, prog, len);
  z80_init(0, 0, NULL, NULL);
  Z80.mem_read = mem_rd;
  Z80.mem_write = mem_wr;
  Z80.port_read = null_in;
  Z80.port_write = null_out;
  z80_reset();
  z80_reset_cycle_count();
  Z80.sp.d = 0xF000;   /* written the way state.c restores registers */
  fetches_38 = fetches_66 = 0;
}

static void test_interrupts(void)
{
  /* IM 1; EI; NOPs ... ; ISR at 38h: EI; RET */
  static const uint8_t prog[] = { 0xED, 0x56, 0xFB, 0x00, 0x00, 0x00, 0x00 };
  int n;

  /* Level INT, EI shadow, taken before the next instruction. */
  setup(prog, sizeof(prog));
  mem[0x38] = 0xFB; mem[0x39] = 0xC9;
  n = z80_execute(1);
  CHECK(n == 8 && Z80.pc.w.l == 2, "IM 1: n=%d pc=%04X", n, Z80.pc.w.l);
  z80_execute(1);                     /* EI */
  z80_set_irq_line(0, ASSERT_LINE);
  n = z80_execute(1);                 /* EI shadow: NOP runs first */
  CHECK(Z80.pc.w.l == 4 && n == 4, "EI shadow: pc=%04X n=%d", Z80.pc.w.l, n);
  n = z80_execute(1);                 /* now the INT */
  CHECK(Z80.pc.w.l == 0x38 && n == 13, "IM 1 accept: pc=%04X n=%d", Z80.pc.w.l, n);
  CHECK(Z80.sp.w.l == 0xEFFE && mem[0xEFFE] == 0x04 && mem[0xEFFF] == 0x00,
        "pushed return address: sp=%04X", Z80.sp.w.l);
  CHECK(!Z80.iff1 && !Z80.iff2, "iffs cleared on accept");
  CHECK(z80_cycle_count == 8 + 4 + 4 + 13, "cycle count %d", z80_cycle_count);

  /* Clearing the line before it is sampled cancels the request. */
  setup(prog, sizeof(prog));
  z80_execute(1); z80_execute(1); z80_execute(1);
  z80_set_irq_line(0, ASSERT_LINE);
  z80_set_irq_line(0, CLEAR_LINE);
  z80_execute(1);
  CHECK(Z80.pc.w.l == 5 && fetches_38 == 0, "cancelled INT: pc=%04X", Z80.pc.w.l);

  /* A held line re-interrupts after every EI; RET; releasing it stops that. */
  {
    static const uint8_t loop[] = { 0xED, 0x56, 0xFB, 0x18, 0xFE };  /* JR $ */
    unsigned long held;
    setup(loop, sizeof(loop));
    mem[0x38] = 0xFB; mem[0x39] = 0xC9;
    z80_execute(12);
    z80_set_irq_line(0, ASSERT_LINE);
    z80_execute(228 * 10);
    held = fetches_38;
    CHECK(held > 20, "level INT retriggers: %lu entries", held);
    z80_set_irq_line(0, CLEAR_LINE);
    z80_execute(228 * 10);
    CHECK(fetches_38 == held, "released line: %lu -> %lu", held, fetches_38);
  }

  /* NMI is edge triggered. NMI handler: RETN. */
  {
    static const uint8_t loop[] = { 0xF3, 0x18, 0xFE };  /* DI; JR $ */
    setup(loop, sizeof(loop));
    mem[0x66] = 0xED; mem[0x67] = 0x45;
    z80_execute(4);
    z80_set_irq_line(INPUT_LINE_NMI, ASSERT_LINE);
    n = z80_execute(1);
    CHECK(Z80.pc.w.l == 0x66 && n == 11, "NMI accept: pc=%04X n=%d", Z80.pc.w.l, n);
    z80_execute(1000);
    CHECK(fetches_66 == 1, "held NMI taken once: %lu", fetches_66);
    z80_set_irq_line(INPUT_LINE_NMI, CLEAR_LINE);
    z80_set_irq_line(INPUT_LINE_NMI, ASSERT_LINE);   /* system.c pulses it */
    z80_set_irq_line(INPUT_LINE_NMI, CLEAR_LINE);
    z80_execute(1000);
    CHECK(fetches_66 == 2, "second edge: %lu", fetches_66);
  }

  /* HALT keeps burning cycles; INT wakes it and returns past the HALT. */
  {
    static const uint8_t halt[] = { 0xED, 0x56, 0xFB, 0x76, 0x00 };
    int before;
    setup(halt, sizeof(halt));
    z80_execute(16);                     /* IM 1, EI, HALT */
    CHECK(Z80.halt && Z80.pc.w.l == 4, "halted: halt=%d pc=%04X", Z80.halt, Z80.pc.w.l);
    before = z80_get_elapsed_cycles();
    n = z80_execute(228);
    CHECK(n >= 228 && n < 232, "halted line: ran %d", n);
    CHECK(z80_get_elapsed_cycles() == before + n, "elapsed follows execute");
    CHECK(Z80.halt && Z80.pc.w.l == 4, "still halted: pc=%04X", Z80.pc.w.l);
    z80_set_irq_line(0, ASSERT_LINE);
    z80_execute(1);
    CHECK(!Z80.halt && Z80.pc.w.l == 0x38 && mem[0xEFFE] == 0x04,
          "INT wakes HALT: pc=%04X ret=%02X", Z80.pc.w.l, mem[0xEFFE]);
  }

  /* Whole instructions until the budget is met; the caller sees the overrun. */
  {
    static const uint8_t nops[16] = { 0 };
    setup(nops, sizeof(nops));
    n = z80_execute(10);
    CHECK(n == 12 && z80_cycle_count == 12, "execute(10): n=%d count=%d", n, z80_cycle_count);
    CHECK(z80_execute(0) == 0, "execute(0) runs nothing");
  }

  /* A saved register file restores to the same execution. */
  {
    static const uint8_t prog2[] = { 0x21, 0x34, 0x12, 0x23, 0x23, 0x23, 0x18, 0xFA };
    Z80_Regs saved, after1, after2;
    setup(prog2, sizeof(prog2));
    z80_execute(30);
    z80_get_context(&saved);
    z80_execute(100);
    z80_get_context(&after1);
    z80_set_context(&saved);
    z80_execute(100);
    z80_get_context(&after2);
    CHECK(after1.hl.d == after2.hl.d && after1.pc.d == after2.pc.d,
          "context round trip: hl %X/%X", after1.hl.d, after2.hl.d);
  }
}

/* --- CP/M harness for the exercisers --- */

static int finished;
static long long chunk_base, finish_cycles;
static char line[256];
static size_t line_len;
static int groups_ok, groups_err;

static void con_putc(char ch)
{
  putchar(ch);
  if (ch == '\n') {
    line[line_len] = 0;
    if (strstr(line, "ERROR")) groups_err++;
    else if (strstr(line, "OK")) groups_ok++;
    line_len = 0;
  } else if (line_len < sizeof(line) - 1) {
    line[line_len++] = ch;
  }
}

static uint8_t bdos_in(uint16_t port)
{
  Z80_Regs r;
  (void)port;
  z80_get_context(&r);
  if (r.bc.b.l == 2) {
    con_putc((char)r.de.b.l);
  } else if (r.bc.b.l == 9) {
    uint16_t a = r.de.w.l;
    while (mem[a] != '$') con_putc((char)mem[a++]);
  }
  fflush(stdout);
  return 0xFF;
}

static void warm_boot_out(uint16_t port, uint8_t v)
{
  (void)port; (void)v;
  if (finished)
    return;
  finished = 1;
  finish_cycles = chunk_base + z80_get_elapsed_cycles();
  /* The chunk keeps running after this OUT: park the CPU on a HALT
     (interrupts are off) instead of letting it rerun the BDOS stub. */
  mem[0x0002] = 0x76;
}

static int run_cpm(const char *dir, const char *name, long long expected)
{
  char path[1024];
  FILE *f;
  size_t len;

  snprintf(path, sizeof(path), "%s/%s", dir, name);
  f = fopen(path, "rb");
  if (!f) { printf("FAIL cannot open %s\n", path); return 1; }
  memset(mem, 0, sizeof(mem));
  len = fread(&mem[0x100], 1, sizeof(mem) - 0x100, f);
  fclose(f);
  if (len == 0) { printf("FAIL empty %s\n", path); return 1; }

  z80_init(0, 0, NULL, NULL);
  Z80.mem_read = mem_rd;
  Z80.mem_write = mem_wr;
  Z80.port_read = bdos_in;
  Z80.port_write = warm_boot_out;
  z80_reset();
  Z80.pc.d = 0x100;
  mem[0x0000] = 0xD3; mem[0x0001] = 0x00;                     /* OUT (0),A */
  mem[0x0005] = 0xDB; mem[0x0006] = 0x00; mem[0x0007] = 0xC9; /* IN A,(0); RET */

  printf("*** %s\n", name);
  finished = 0;
  chunk_base = 0;
  groups_ok = groups_err = 0;
  line_len = 0;
  while (!finished) {
    z80_reset_cycle_count();
    chunk_base += z80_execute(1 << 24);
  }
  printf("\n*** %s: %lld cycles (superzazu reference %lld)\n", name, finish_cycles, expected);
  return finish_cycles != expected;
}

int main(int argc, char **argv)
{
  test_interrupts();
  printf("interrupt/cycle checks: %s\n", failures ? "FAIL" : "PASS");

  if (argc > 1) {
    int r = run_cpm(argv[1], "prelim.com", 8721LL);
    r += run_cpm(argv[1], "zexdoc.cim", 46734978649LL);
    printf("zexdoc groups: %d OK, %d ERROR\n", groups_ok, groups_err);
    if (r || groups_err || groups_ok == 0) failures++;
  }
  printf("%s\n", failures ? "FAILED" : "PASSED");
  return failures ? 1 : 0;
}
