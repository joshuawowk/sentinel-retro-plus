/*
 * Retro Plus: Z80 CPU interface for the smsplus core.
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The CPU itself is superzazu/z80 (MIT, components/z80); cpu/z80.c adapts it
 * to the calls smsplus makes. Z80 below holds the register file between
 * z80_execute() calls, so save states and memz80.c can use it directly.
 */

#ifndef RETRO_PLUS_SMSPLUS_Z80_H
#define RETRO_PLUS_SMSPLUS_Z80_H

#include <stdint.h>

/* Interrupt line states and lines, as passed to z80_set_irq_line(). */
enum {
  CLEAR_LINE = 0,
  ASSERT_LINE = 1
};

enum {
  INPUT_LINE_IRQ0 = 0,
  INPUT_LINE_NMI = 32
};

/* A 16-bit register kept in a 32-bit slot: save states store 4 bytes each. */
typedef union {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
  struct { uint8_t h3, h2, h, l; } b;
  struct { uint16_t h, l; } w;
#else
  struct { uint8_t l, h, h2, h3; } b;
  struct { uint16_t l, h; } w;
#endif
  uint32_t d;
} z80_pair_t;

typedef struct {
  z80_pair_t pc, sp, af, bc, de, hl, ix, iy, wz;
  z80_pair_t af2, bc2, de2, hl2;
  uint8_t r;            /* refresh counter; bit 7 lives in r2 */
  uint8_t r2;
  uint8_t iff1;
  uint8_t iff2;
  uint8_t halt;
  uint8_t im;
  uint8_t i;
  uint8_t nmi_state;    /* NMI line level */
  uint8_t nmi_pending;  /* NMI edge seen, not yet taken */
  uint8_t irq_state;    /* INT line level */
  uint8_t after_ei;     /* last instruction was EI: INT waits one more */
  int (*irq_callback)(int irqline);
  uint8_t (*mem_read)(uint16_t address);
  void (*mem_write)(uint16_t address, uint8_t data);
  void (*port_write)(uint16_t port, uint8_t data);
  uint8_t (*port_read)(uint16_t port);
} Z80_Regs;

/*
 * Cycles elapsed in the current frame. z80_execute() advances it; the caller
 * subtracts the frame length at the end of each frame.
 */
extern int z80_cycle_count;
extern Z80_Regs Z80;

/* 1 KB pages, filled in by the memory map code in sms.c and memz80.c. */
extern unsigned char *cpu_readmap[64];
extern unsigned char *cpu_writemap[64];

void z80_init(int index, int clock, const void *config, int (*irq_callback)(int));
void z80_reset(void);
void z80_exit(void);
int z80_execute(int cycles);
void z80_burn(int cycles);
void z80_get_context(void *dst);
void z80_set_context(void *src);
void z80_set_irq_line(int irqline, int state);
void z80_reset_cycle_count(void);
int z80_get_elapsed_cycles(void);

#endif /* RETRO_PLUS_SMSPLUS_Z80_H */
