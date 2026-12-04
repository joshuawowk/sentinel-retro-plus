/*
 * Retro Plus: the 68000 API that gwenesis expects, on top of Musashi 4.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Clocks are master clocks (68000 cycles x 7), counted from the start of the frame. The frame
 * loop calls m68k_run(target) once per line and m68k_rebase(frame_length) at the end of the
 * frame. Everything else (m68k_set_irq, m68k_set_int_ack_callback, M68K_INT_ACK_AUTOVECTOR,
 * m68k_set_cpu_type, m68k_end_timeslice, m68k_get_reg, the memory callbacks the bus defines)
 * is Musashi's own API from musashi.h.
 */
#ifndef GWENESIS_M68K_H
#define GWENESIS_M68K_H

#include "musashi.h"

/* m68kconf.h renames Musashi's functions with these names; here they mean the gwenesis API */
#undef m68k_init
#undef m68k_pulse_reset
#undef m68k_cycles_run

/* The bus byte-swaps the ROM into host-order words at load time and keeps RAM the same way, as
 * gwenesis_m68k_mem.h's FETCH and WRITE macros expect (the original CPU header defined these) */
#define ROM_SWAP
#define RAM_SWAP

#include "gwenesis_m68k_mem.h"

/* gwenesis_bus.c calls malloc/realloc and got <stdlib.h> through the original CPU header */
#include <stdlib.h>

/* Master clocks per 68000 cycle */
#define M68K_MASTER_CLOCK_DIVIDER 7

/* gwenesis_bus.c uses this type, which the original CPU header provided */
typedef unsigned char uint8;

/* Clock state. cycles: master clock reached so far (at an instruction boundary); cycle_end: the
 * target of the current or last m68k_run(). Kept as a struct named m68k so that code written for
 * the original CPU (m68k.cycles) still builds; new code should use the functions below. */
typedef struct
{
    unsigned int cycles;
    unsigned int cycle_end;
} gwenesis_m68k_clock_t;

extern gwenesis_m68k_clock_t m68k;

/* Set up the core as a 68000 and clear the clock. Also resets the interrupt acknowledge callback
 * to the default, so register gwenesis's after this. */
void m68k_init(void);

/* Pulse RESET: read SP and PC from 0 and 4; the reset takes 40 cycles of the clock. */
void m68k_pulse_reset(void);

/* Run until the master clock reaches target_master_clock (the last instruction may go past it;
 * the excess is carried into the next call). Pending interrupts are taken at the start. */
void m68k_run(unsigned int target_master_clock);

/* Master clock now; inside an instruction, the clock at its start plus any cycles it has
 * already accounted for. */
int m68k_cycles_master(void);

/* Master clocks left until the target of the current m68k_run() */
int m68k_cycles_run(void);

/* Subtract master_clocks from the clock (end of frame), keeping the two above consistent */
void m68k_rebase(int master_clocks);

/* OR mask into the interrupt level (gwenesis's line interrupt) */
void m68k_update_irq(unsigned int mask);

/* Save or restore the CPU through gwenesis's savestate API (section "m68k") */
void gwenesis_m68k_save_state(void);
void gwenesis_m68k_load_state(void);

#endif /* GWENESIS_M68K_H */
