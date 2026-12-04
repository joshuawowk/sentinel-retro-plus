/*
 * Retro Plus: gwenesis's 68000 API (m68k.h) implemented on Musashi 4.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Musashi counts 68000 cycles down from the number passed to m68k_execute(); gwenesis works in
 * master clocks from the start of the frame. m68k.cycles holds the master clock at the start of
 * the current m68k_execute() call (or now, between calls), and the cycles Musashi has used so far
 * are m68ki_initial_cycles - m68ki_remaining_cycles. Both are zero between calls.
 */
#include "m68k.h"
/* Musashi's internal header has an unused variable in a 68000-only build */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#include "m68kcpu.h"
#pragma GCC diagnostic pop
#include "gwenesis_savestate.h"

#define MCLK M68K_MASTER_CLOCK_DIVIDER

/* Defined in m68kcpu.c, not declared in its headers */
extern int m68ki_initial_cycles;

gwenesis_m68k_clock_t m68k;

void m68k_init(void)
{
    musashi_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k.cycles = 0;
    m68k.cycle_end = 0;
    m68ki_initial_cycles = 0;
    m68ki_remaining_cycles = 0;
}

void m68k_pulse_reset(void)
{
    musashi_pulse_reset();
    /* Musashi keeps the reset time for the next m68k_execute(); count it on the clock now */
    m68k.cycles += (unsigned int)RESET_CYCLES * MCLK;
    RESET_CYCLES = 0;
    m68ki_initial_cycles = 0;
    m68ki_remaining_cycles = 0;
}

void m68k_run(unsigned int target_master_clock)
{
    int used;

    if (m68k.cycles >= target_master_clock)
        return;

    m68k.cycle_end = target_master_clock;

    /* Round up: Musashi runs while cycles remain, so this stops at the first instruction
     * boundary at or past the target, as the original did. */
    used = m68k_execute((int)((target_master_clock - m68k.cycles + MCLK - 1) / MCLK));
    m68k.cycles += (unsigned int)used * MCLK;
    m68ki_initial_cycles = 0;
    m68ki_remaining_cycles = 0;

    /* A stopped (STOP instruction) or halted CPU waits out the rest of the slice exactly */
    if (CPU_STOPPED)
        m68k.cycles = target_master_clock;
}

int m68k_cycles_master(void)
{
    return (int)(m68k.cycles + (unsigned int)(m68ki_initial_cycles - m68ki_remaining_cycles) * MCLK);
}

int m68k_cycles_run(void)
{
    return (int)m68k.cycle_end - m68k_cycles_master();
}

void m68k_rebase(int master_clocks)
{
    m68k.cycles -= (unsigned int)master_clocks;
    m68k.cycle_end -= (unsigned int)master_clocks;
}

void m68k_update_irq(unsigned int mask)
{
    m68k_set_irq((CPU_INT_LEVEL >> 8) | mask);
}

void gwenesis_m68k_save_state(void)
{
    SaveState *state = saveGwenesisStateOpenForWrite("m68k");
    /* Same tags as the original gwenesis CPU; REG_D holds D0-D7 and A0-A7 */
    saveGwenesisStateSetBuffer(state, "REG_D", REG_DA, sizeof(REG_DA));
    saveGwenesisStateSet(state, "SR", (int)m68ki_get_sr());
    saveGwenesisStateSet(state, "REG_PC", (int)REG_PC);
    saveGwenesisStateSet(state, "REG_SP", (int)REG_SP);
    saveGwenesisStateSet(state, "REG_USP", (int)REG_USP);
    saveGwenesisStateSet(state, "REG_ISP", (int)REG_ISP);
    saveGwenesisStateSet(state, "REG_IR", (int)REG_IR);
    saveGwenesisStateSet(state, "m68k_cycle_end", (int)m68k.cycle_end);
    saveGwenesisStateSet(state, "m68k_cycles", (int)m68k.cycles);
    saveGwenesisStateSet(state, "m68k_int_level", (int)CPU_INT_LEVEL);
    saveGwenesisStateSet(state, "m68k_stopped", (int)CPU_STOPPED);
}

void gwenesis_m68k_load_state(void)
{
    SaveState *state = saveGwenesisStateOpenForRead("m68k");
    saveGwenesisStateGetBuffer(state, "REG_D", REG_DA, sizeof(REG_DA));
    /* Setting SR checks for interrupts: keep the level clear until the end */
    CPU_INT_LEVEL = 0;
    m68ki_cpu.nmi_pending = 0;
    CPU_STOPPED = 0;
    m68ki_set_sr((uint)saveGwenesisStateGet(state, "SR"));
    REG_PC = (uint)saveGwenesisStateGet(state, "REG_PC");
    REG_SP = (uint)saveGwenesisStateGet(state, "REG_SP");
    REG_USP = (uint)saveGwenesisStateGet(state, "REG_USP");
    REG_ISP = (uint)saveGwenesisStateGet(state, "REG_ISP");
    REG_IR = (uint)saveGwenesisStateGet(state, "REG_IR");
    REG_PPC = REG_PC;
    m68k.cycle_end = (unsigned int)saveGwenesisStateGet(state, "m68k_cycle_end");
    m68k.cycles = (unsigned int)saveGwenesisStateGet(state, "m68k_cycles");
    CPU_INT_LEVEL = (uint)saveGwenesisStateGet(state, "m68k_int_level");
    CPU_STOPPED = (uint)saveGwenesisStateGet(state, "m68k_stopped");
    RESET_CYCLES = 0;
    m68ki_initial_cycles = 0;
    m68ki_remaining_cycles = 0;
}
