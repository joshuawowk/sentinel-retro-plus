/*
 * Retro Plus: host test for the Musashi 68000 core behind gwenesis's m68k.h.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Runs a small hand-assembled 68000 program through the gwenesis-facing API (m68k_init,
 * m68k_pulse_reset, m68k_run, m68k_set_irq, m68k_rebase) on a test memory map with gwenesis's
 * byte order (ROM_DATA with swapped bytes, M68K_RAM as native 16-bit words) and checks the
 * results: arithmetic and flags, a DBRA loop, MULU/DIVU, MOVEM, an autovectored level 4
 * interrupt, TRAP #0 and the divide-by-zero trap.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "m68k.h"
#include "gwenesis_savestate.h"

unsigned char *ROM_DATA;
unsigned char M68K_RAM[0x10000];

static unsigned char rom[0x400];
static int done;
static int failures;

/* Vectors: SSP 0x00FFFE00, PC 0x100, divide by zero (5) 0x170, level 4 autovector (28) 0x15E,
 * TRAP #0 (32) 0x166. The program at 0x100:
 *
 *   100 7064            moveq   #100,d0
 *   102 72ff            moveq   #-1,d1
 *   104 d081            add.l   d1,d0          ; d0 = 99, carry set
 *   106 55c2            scs     d2             ; d2.b = ff
 *   108 263c 7fff ffff  move.l  #$7fffffff,d3
 *   10e 5283            addq.l  #1,d3          ; signed overflow
 *   110 59c4            svs     d4             ; d4.b = ff
 *   112 3a3c 04d2       move.w  #1234,d5
 *   116 cafc 0237       mulu.w  #567,d5        ; d5 = 699678 = $000aad1e
 *   11a 2c05            move.l  d5,d6
 *   11c 8cfc 03e8       divu.w  #1000,d6       ; d6 = 678 << 16 | 699 = $02a602bb
 *   120 7e00            moveq   #0,d7
 *   122 7209            moveq   #9,d1
 *   124 5647    loop:   addq.w  #3,d7
 *   126 51c9 fffc       dbra    d1,loop        ; d7 = 30
 *   12a 0c47 001e       cmpi.w  #30,d7
 *   12e 662c            bne.s   fail
 *   130 41f9 00ff 0000  lea     $ff0000,a0
 *   136 48d0 00e1       movem.l d0/d5-d7,(a0)
 *   13a 4cd0 1e00       movem.l (a0),a1-a4     ; a1-a4 = d0, d5, d6, d7
 *   13e 46fc 2000       move.w  #$2000,sr      ; interrupt mask 0
 *   142 13fc 0004 00a1 0001  move.b #4,$a10001 ; test port: raise IRQ 4
 *   14a 4e71            nop
 *   14c 4e71            nop
 *   14e 4e40            trap    #0
 *   150 7600            moveq   #0,d3
 *   152 8cc3            divu.w  d3,d6          ; divide by zero trap, d6 unchanged
 *   154 13fc 0001 00a1 0003  move.b #1,$a10003 ; test port: done
 *   15c 60fe    fail:   bra.s   fail
 *   15e 5279 00ff 0010  irq:  addq.w #1,$ff0010
 *   164 4e73                  rte
 *   166 33fc beef 00ff 0012   trap: move.w #$beef,$ff0012
 *   16e 4e73                  rte
 *   170 5279 00ff 0014  div0: addq.w #1,$ff0014
 *   176 4e73                  rte
 */
static const uint16_t program[] = {
    0x7064, 0x72ff, 0xd081, 0x55c2, 0x263c, 0x7fff, 0xffff, 0x5283, 0x59c4, 0x3a3c, 0x04d2,
    0xcafc, 0x0237, 0x2c05, 0x8cfc, 0x03e8, 0x7e00, 0x7209, 0x5647, 0x51c9, 0xfffc, 0x0c47,
    0x001e, 0x662c, 0x41f9, 0x00ff, 0x0000, 0x48d0, 0x00e1, 0x4cd0, 0x1e00, 0x46fc, 0x2000,
    0x13fc, 0x0004, 0x00a1, 0x0001, 0x4e71, 0x4e71, 0x4e40, 0x7600, 0x8cc3, 0x13fc, 0x0001,
    0x00a1, 0x0003, 0x60fe, 0x5279, 0x00ff, 0x0010, 0x4e73, 0x33fc, 0xbeef, 0x00ff, 0x0012,
    0x4e73, 0x5279, 0x00ff, 0x0014, 0x4e73,
};

/* ROM_DATA keeps every 16-bit word in host order, as gwenesis's loader leaves it */
static void rom_word(unsigned int address, uint16_t value)
{
    memcpy(&rom[address], &value, sizeof value);
}

static void rom_long(unsigned int address, uint32_t value)
{
    rom_word(address, (uint16_t)(value >> 16));
    rom_word(address + 2, (uint16_t)value);
}

unsigned int m68k_read_memory_8(unsigned int address)
{
    address &= 0xffffff;
    if (address < sizeof rom)
        return FETCH8ROM(address);
    if ((address & 0xe00000) == 0xe00000)
        return FETCH8RAM(address);
    return 0xff;
}

unsigned int m68k_read_memory_16(unsigned int address)
{
    address &= 0xffffff;
    if (address < sizeof rom)
        return FETCH16ROM(address);
    if ((address & 0xe00000) == 0xe00000)
        return FETCH16RAM(address);
    return 0xffff;
}

unsigned int m68k_read_memory_32(unsigned int address)
{
    return (m68k_read_memory_16(address) << 16) | m68k_read_memory_16(address + 2);
}

void m68k_write_memory_8(unsigned int address, unsigned int value)
{
    address &= 0xffffff;
    if ((address & 0xe00000) == 0xe00000)
        WRITE8RAM(address, value);
    else if (address == 0xa10001)
        m68k_set_irq(value & 7);
    else if (address == 0xa10003)
        done = 1;
}

void m68k_write_memory_16(unsigned int address, unsigned int value)
{
    address &= 0xffffff;
    if ((address & 0xe00000) == 0xe00000)
        WRITE16RAM(address, value);
}

void m68k_write_memory_32(unsigned int address, unsigned int value)
{
    m68k_write_memory_16(address, value >> 16);
    m68k_write_memory_16(address + 2, value & 0xffff);
}

unsigned int m68k_read_disassembler_8(unsigned int address) { return m68k_read_memory_8(address); }
unsigned int m68k_read_disassembler_16(unsigned int address) { return m68k_read_memory_16(address); }
unsigned int m68k_read_disassembler_32(unsigned int address) { return m68k_read_memory_32(address); }

/* The core's save-state functions are not exercised here */
SaveState *saveGwenesisStateOpenForRead(const char *name) { (void)name; return NULL; }
SaveState *saveGwenesisStateOpenForWrite(const char *name) { (void)name; return NULL; }
int saveGwenesisStateGet(SaveState *state, const char *tag) { (void)state; (void)tag; return 0; }
void saveGwenesisStateSet(SaveState *state, const char *tag, int value) { (void)state; (void)tag; (void)value; }
void saveGwenesisStateGetBuffer(SaveState *state, const char *tag, void *buffer, int length)
{
    (void)state; (void)tag; (void)buffer; (void)length;
}
void saveGwenesisStateSetBuffer(SaveState *state, const char *tag, void *buffer, int length)
{
    (void)state; (void)tag; (void)buffer; (void)length;
}

static int acks;

/* Like gwenesis's VDP: clear the request, autovector */
static int int_ack(int level)
{
    (void)level;
    acks++;
    m68k_set_irq(0);
    return M68K_INT_ACK_AUTOVECTOR;
}

static void check(const char *what, unsigned int got, unsigned int want)
{
    if (got != want) {
        printf("FAIL %s: got 0x%08x, want 0x%08x\n", what, got, want);
        failures++;
    }
}

static unsigned int reg(m68k_register_t r)
{
    return m68k_get_reg(NULL, r);
}

int main(void)
{
    unsigned int clock = 0;
    int lines = 0;

    rom_long(0x00, 0x00fffe00);
    rom_long(0x04, 0x100);
    rom_long(0x14, 0x170);
    rom_long(0x70, 0x15e);
    rom_long(0x80, 0x166);
    for (unsigned int i = 0; i < sizeof program / sizeof program[0]; i++)
        rom_word(0x100 + 2 * i, program[i]);
    ROM_DATA = rom;

    m68k_init();
    m68k_set_int_ack_callback(int_ack);
    m68k_pulse_reset();
    check("PC after reset", reg(M68K_REG_PC), 0x100);
    check("SP after reset", reg(M68K_REG_SP), 0x00fffe00);
    check("clock after reset (40 cycles x 7)", (unsigned int)m68k_cycles_master(), 280);

    /* Run in gwenesis-sized slices (one line is 3420 master clocks) */
    while (!done && lines < 100) {
        clock += 3420;
        m68k_run(clock);
        lines++;
        if ((unsigned int)m68k_cycles_master() < clock)
            check("clock reached the slice target", (unsigned int)m68k_cycles_master(), clock);
        if (m68k_cycles_run() > 0)
            check("no master clocks left in the slice", (unsigned int)m68k_cycles_run(), 0);
    }
    check("program finished", (unsigned int)done, 1);

    check("D0 (100 + -1)", reg(M68K_REG_D0), 99);
    check("D2 (scs after carry)", reg(M68K_REG_D2) & 0xff, 0xff);
    check("D3", reg(M68K_REG_D3), 0);
    check("D4 (svs after overflow)", reg(M68K_REG_D4) & 0xff, 0xff);
    check("D5 (mulu)", reg(M68K_REG_D5), 0x000aad1e);
    check("D6 (divu, unchanged by the zero divide)", reg(M68K_REG_D6), 0x02a602bb);
    check("D7 (dbra loop)", reg(M68K_REG_D7), 30);
    check("A1 (movem)", reg(M68K_REG_A1), 99);
    check("A2 (movem)", reg(M68K_REG_A2), 0x000aad1e);
    check("A3 (movem)", reg(M68K_REG_A3), 0x02a602bb);
    check("A4 (movem)", reg(M68K_REG_A4), 30);
    check("RAM $ff0000 (movem.l store)", (FETCH16RAM(0xff0000) << 16) | FETCH16RAM(0xff0002), 99);
    check("interrupts taken", FETCH16RAM(0xff0010), 1);
    check("interrupt acknowledges", (unsigned int)acks, 1);
    check("TRAP #0 handler ran", FETCH16RAM(0xff0012), 0xbeef);
    check("divide-by-zero traps", FETCH16RAM(0xff0014), 1);
    check("SP back at the top", reg(M68K_REG_SP), 0x00fffe00);
    check("supervisor, mask 0", reg(M68K_REG_SR) & 0x2700, 0x2000);

    /* End of frame: rebasing keeps the clock and the slice target consistent */
    {
        int before = m68k_cycles_master();
        int left = m68k_cycles_run();
        m68k_rebase((int)clock);
        check("clock after rebase", (unsigned int)m68k_cycles_master(), (unsigned int)(before - (int)clock));
        check("slice remainder after rebase", (unsigned int)m68k_cycles_run(), (unsigned int)left);
        m68k_run(3420);
        check("clock after the first line of the next frame", (unsigned int)m68k_cycles_master() >= 3420, 1);
    }

    if (failures) {
        printf("m68k: %d check(s) failed\n", failures);
        return 1;
    }
    printf("m68k: all checks passed (%d lines)\n", lines);
    return 0;
}
