/*
 * Retro Plus: gwenesis 68000 ROM/RAM layout and fast program-space reads for Musashi.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ROM_DATA holds the cartridge with the bytes of every 16-bit word swapped, so a native 16-bit
 * load at an even address gives the big-endian 68000 word. M68K_RAM (64 KB, mirrored over
 * 0xE00000-0xFFFFFF) is stored the same way. 32-bit accesses are made of two aligned 16-bit
 * ones. Both arrays are defined in gwenesis_bus.c.
 */
#ifndef GWENESIS_M68K_MEM_H
#define GWENESIS_M68K_MEM_H

#include <stdint.h>

extern unsigned char *ROM_DATA;
extern unsigned char M68K_RAM[];

/* 16-bit view of the byte arrays that the compiler may not assume is unaliased */
typedef uint16_t __attribute__((may_alias)) gwenesis_m68k_u16;

#define FETCH8ROM(A)   (ROM_DATA[(A) ^ 1])
#define FETCH16ROM(A)  ((unsigned int)*(const gwenesis_m68k_u16 *)&ROM_DATA[(A)])
#define FETCH32ROM(A)  ((FETCH16ROM(A) << 16) | FETCH16ROM((A) + 2))

#define FETCH8RAM(A)   (M68K_RAM[((A) ^ 1) & 0xFFFF])
#define FETCH16RAM(A)  ((unsigned int)*(const gwenesis_m68k_u16 *)&M68K_RAM[(A) & 0xFFFF])
#define FETCH32RAM(A)  ((FETCH16RAM(A) << 16) | FETCH16RAM((A) + 2))

#define WRITE8RAM(A, V)  (M68K_RAM[((A) ^ 1) & 0xFFFF] = (unsigned char)(V))
#define WRITE16RAM(A, V) (*(gwenesis_m68k_u16 *)&M68K_RAM[(A) & 0xFFFF] = (uint16_t)(V))
#define WRITE32RAM(A, V) gwenesis_m68k_write32ram((A), (V))

static inline void gwenesis_m68k_write32ram(unsigned int address, unsigned int value)
{
    WRITE16RAM(address, value >> 16);
    WRITE16RAM(address + 2, value);
}

/* Program-space reads for Musashi (used through M68K_PROGRAM_READS_HEADER in m68kconf.h):
 * addresses with bit 23 set are RAM, everything else is ROM, as in the original gwenesis CPU.
 * Unlike the original, PC-relative data reads also follow this rule (it read them from ROM
 * only), so PC-relative code running from RAM sees RAM. */
#define m68k_read_immediate_16(A) (((A) & 0x800000) ? FETCH16RAM(A) : FETCH16ROM(A))
#define m68k_read_immediate_32(A) (((A) & 0x800000) ? FETCH32RAM(A) : FETCH32ROM(A))
#define m68k_read_pcrelative_8(A)  (((A) & 0x800000) ? FETCH8RAM(A) : FETCH8ROM(A))
#define m68k_read_pcrelative_16(A) (((A) & 0x800000) ? FETCH16RAM(A) : FETCH16ROM(A))
#define m68k_read_pcrelative_32(A) (((A) & 0x800000) ? FETCH32RAM(A) : FETCH32ROM(A))

#endif /* GWENESIS_M68K_MEM_H */
