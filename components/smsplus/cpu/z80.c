/*
 * Retro Plus: Z80 CPU adapter for the smsplus core.
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Runs superzazu/z80 (MIT, components/z80) behind the interface smsplus
 * expects. That core is compiled into this file, unmodified, so its
 * z80_init() can be renamed out of the way of ours and its static helpers
 * (process_interrupts, get_f/set_f) can be reused instead of copied.
 *
 * Register file: Z80 (Z80_Regs) is authoritative between z80_execute()
 * calls; it is copied into the superzazu struct on entry and back on exit.
 *
 * Interrupts: superzazu would only check for interrupts after an
 * instruction, and treats INT as a latch. smsplus needs a level-triggered
 * INT (the VDP holds the line until its status is read) that is recognised
 * before the next instruction, so this file decides when to take INT/NMI
 * and only then hands the request to superzazu for one process_interrupts()
 * call. Its int_pending/nmi_pending stay clear while an instruction runs.
 */

#define z80_init zz80_init
#define z80_step zz80_step
#define z80_debug_output zz80_debug_output
#define z80_gen_nmi zz80_gen_nmi
#define z80_gen_int zz80_gen_int
#include "../../z80/z80.c"
#undef z80_init
#undef z80_step
#undef z80_debug_output
#undef z80_gen_nmi
#undef z80_gen_int

#include <string.h>
#include "z80.h"

int z80_cycle_count;
Z80_Regs Z80;
unsigned char *cpu_readmap[64];
unsigned char *cpu_writemap[64];

static z80 core;
static int executing;     /* inside z80_execute(): core holds the registers */
static int watch_fetch;   /* next memory read is an opcode fetch */
static uint8_t fetched;   /* first byte fetched by the last step */
static int exec_base;     /* z80_cycle_count when z80_execute() started */

static uint8_t bus_read(void *userdata, uint16_t addr)
{
  (void)userdata;
  uint8_t v = Z80.mem_read(addr);
  if (watch_fetch) {
    watch_fetch = 0;
    fetched = v;
  }
  return v;
}

static void bus_write(void *userdata, uint16_t addr, uint8_t val)
{
  (void)userdata;
  Z80.mem_write(addr, val);
}

/* memz80.c reads Z80.pc during port reads to fake the open-bus value. */
static uint8_t bus_in(z80 *z, uint8_t port)
{
  Z80.pc.w.l = z->pc;
  return Z80.port_read(port);
}

static void bus_out(z80 *z, uint8_t port, uint8_t val)
{
  Z80.pc.w.l = z->pc;
  Z80.port_write(port, val);
}

static void pair_set(z80_pair_t *p, uint8_t hi, uint8_t lo)
{
  p->d = ((uint32_t)hi << 8) | lo;
}

static void regs_to_core(void)
{
  core.pc = Z80.pc.w.l;
  core.sp = Z80.sp.w.l;
  core.ix = Z80.ix.w.l;
  core.iy = Z80.iy.w.l;
  core.mem_ptr = Z80.wz.w.l;
  core.a = Z80.af.b.h; set_f(&core, Z80.af.b.l);
  core.b = Z80.bc.b.h; core.c = Z80.bc.b.l;
  core.d = Z80.de.b.h; core.e = Z80.de.b.l;
  core.h = Z80.hl.b.h; core.l = Z80.hl.b.l;
  core.a_ = Z80.af2.b.h; core.f_ = Z80.af2.b.l;
  core.b_ = Z80.bc2.b.h; core.c_ = Z80.bc2.b.l;
  core.d_ = Z80.de2.b.h; core.e_ = Z80.de2.b.l;
  core.h_ = Z80.hl2.b.h; core.l_ = Z80.hl2.b.l;
  core.i = Z80.i;
  core.r = (Z80.r & 0x7F) | (Z80.r2 & 0x80);
  core.iff1 = Z80.iff1 != 0;
  core.iff2 = Z80.iff2 != 0;
  core.halted = Z80.halt != 0;
  core.interrupt_mode = Z80.im;
  /* Between steps superzazu never has an EI countdown or a request open. */
  core.iff_delay = 0;
  core.int_pending = 0;
  core.nmi_pending = 0;
}

static void core_to_regs(void)
{
  Z80.pc.d = core.pc;
  Z80.sp.d = core.sp;
  Z80.ix.d = core.ix;
  Z80.iy.d = core.iy;
  Z80.wz.d = core.mem_ptr;
  pair_set(&Z80.af, core.a, get_f(&core));
  pair_set(&Z80.bc, core.b, core.c);
  pair_set(&Z80.de, core.d, core.e);
  pair_set(&Z80.hl, core.h, core.l);
  pair_set(&Z80.af2, core.a_, core.f_);
  pair_set(&Z80.bc2, core.b_, core.c_);
  pair_set(&Z80.de2, core.d_, core.e_);
  pair_set(&Z80.hl2, core.h_, core.l_);
  Z80.i = core.i;
  Z80.r = core.r;
  Z80.r2 = core.r & 0x80;
  Z80.iff1 = core.iff1;
  Z80.iff2 = core.iff2;
  Z80.halt = core.halted;
  Z80.im = core.interrupt_mode;
}

static void core_attach(void)
{
  core.read_byte = bus_read;
  core.write_byte = bus_write;
  core.port_in = bus_in;
  core.port_out = bus_out;
  core.userdata = NULL;
}

static int default_irq_callback(int irqline)
{
  (void)irqline;
  return 0xFF;
}

void z80_init(int index, int clock, const void *config, int (*irq_callback)(int))
{
  (void)index;
  (void)clock;
  (void)config;
  memset(&Z80, 0, sizeof(Z80));
  Z80.irq_callback = irq_callback ? irq_callback : default_irq_callback;
  executing = 0;
  z80_reset();
}

void z80_reset(void)
{
  /* Keep the bus handlers: smsplus installs them before reset. */
  zz80_init(&core);
  core_attach();
  core_to_regs();
  Z80.nmi_state = CLEAR_LINE;
  Z80.nmi_pending = 0;
  Z80.irq_state = CLEAR_LINE;
  Z80.after_ei = 0;
}

void z80_exit(void)
{
}

/*
 * Take a pending NMI, or INT if the line is asserted and enabled. Returns
 * nonzero if one was taken; superzazu adds the acknowledge cycles to cyc.
 */
static int take_interrupt(void)
{
  if (Z80.nmi_pending) {
    Z80.nmi_pending = 0;
    core.nmi_pending = 1;
  } else if (Z80.irq_state != CLEAR_LINE && core.iff1 && !Z80.after_ei) {
    /* IM 1 ignores the bus; IM 2 uses it as the vector's low byte.
       IM 0 would execute it as an opcode, and 0xFF there is RST 38h. */
    core.int_data = (uint8_t)Z80.irq_callback(0);
    if (core.interrupt_mode == 0)
      core.int_data = 0xFF;
    core.int_pending = 1;
  } else {
    return 0;
  }
  process_interrupts(&core);
  core.int_pending = 0;
  core.nmi_pending = 0;
  Z80.after_ei = 0;
  return 1;
}

int z80_execute(int cycles)
{
  if (cycles <= 0)
    return 0;

  core_attach();
  regs_to_core();
  core.cyc = 0;
  exec_base = z80_cycle_count;
  executing = 1;

  while (core.cyc < (unsigned long)cycles) {
    if (take_interrupt()) {
      z80_cycle_count = exec_base + (int)core.cyc;
      continue;
    }
    /* A halted CPU fetches nothing; it runs internal NOPs at 4 cycles each,
       so line timing keeps advancing while a game waits for VBlank. */
    watch_fetch = !core.halted;
    fetched = 0;
    zz80_step(&core);
    watch_fetch = 0;
    Z80.after_ei = (fetched == 0xFB);
    z80_cycle_count = exec_base + (int)core.cyc;
  }

  executing = 0;
  core_to_regs();
  return (int)core.cyc;
}

void z80_burn(int cycles)
{
  if (cycles <= 0)
    return;
  if (executing)
    core.cyc += (unsigned long)cycles;
  else
    z80_cycle_count += cycles;
}

void z80_get_context(void *dst)
{
  if (executing)
    core_to_regs();
  memcpy(dst, &Z80, sizeof(Z80));
}

void z80_set_context(void *src)
{
  memcpy(&Z80, src, sizeof(Z80));
  if (executing)
    regs_to_core();
}

void z80_set_irq_line(int irqline, int state)
{
  if (irqline == INPUT_LINE_NMI) {
    /* NMI is edge triggered: only a rising edge requests it. */
    if (Z80.nmi_state == CLEAR_LINE && state != CLEAR_LINE)
      Z80.nmi_pending = 1;
    Z80.nmi_state = (uint8_t)state;
  } else {
    /* INT is a level: take_interrupt() samples it before every instruction,
       so clearing it first cancels the request. */
    Z80.irq_state = (uint8_t)state;
  }
}

void z80_reset_cycle_count(void)
{
  z80_cycle_count = 0;
  if (executing)
    exec_base = -(int)core.cyc;
}

int z80_get_elapsed_cycles(void)
{
  /* Mid-instruction (port handlers) this already includes the whole
     current instruction: superzazu adds an opcode's cycles before running it. */
  if (executing)
    return exec_base + (int)core.cyc;
  return z80_cycle_count;
}
