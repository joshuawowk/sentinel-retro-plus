/*
 * Retro Plus: Musashi configuration for the Genesis 68000 (gwenesis).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * A plain 68000 tuned for speed: no 010/020/030/040, FPU or PMMU, no trace, address-error,
 * bus-error or instruction hooks. Interrupts are acknowledged through a callback (the VDP clears
 * its pending flags there). Immediate operands and PC-relative data are read straight from the
 * ROM and RAM arrays (gwenesis_m68k_mem.h) instead of through the bus handlers.
 */
#ifndef M68KCONF__HEADER
#define M68KCONF__HEADER

#define M68K_OPT_OFF             0
#define M68K_OPT_ON              1
#define M68K_OPT_SPECIFY_HANDLER 2

#define M68K_COMPILE_FOR_MAME       M68K_OPT_OFF

/* CPU models: only the 68000 */
#define M68K_EMULATE_010            M68K_OPT_OFF
#define M68K_EMULATE_EC020          M68K_OPT_OFF
#define M68K_EMULATE_020            M68K_OPT_OFF
#define M68K_EMULATE_030            M68K_OPT_OFF
#define M68K_EMULATE_040            M68K_OPT_OFF
#define M68K_EMULATE_PMMU           M68K_OPT_OFF

/* Program-space reads use the macros from M68K_PROGRAM_READS_HEADER below, so the separate
 * read functions are not needed. */
#define M68K_SEPARATE_READS         M68K_OPT_OFF
#define M68K_SIMULATE_PD_WRITES     M68K_OPT_OFF

/* gwenesis registers its interrupt acknowledge handler with m68k_set_int_ack_callback() */
#define M68K_EMULATE_INT_ACK        M68K_OPT_ON
#define M68K_INT_ACK_CALLBACK(A)    your_int_ack_handler_function(A)

#define M68K_EMULATE_BKPT_ACK       M68K_OPT_OFF
#define M68K_BKPT_ACK_CALLBACK()    your_bkpt_ack_handler_function()
#define M68K_EMULATE_TRACE          M68K_OPT_OFF
#define M68K_EMULATE_RESET          M68K_OPT_OFF
#define M68K_RESET_CALLBACK()       your_reset_handler_function()
#define M68K_CMPILD_HAS_CALLBACK    M68K_OPT_OFF
#define M68K_CMPILD_CALLBACK(v,r)   your_cmpild_handler_function(v,r)
#define M68K_RTE_HAS_CALLBACK       M68K_OPT_OFF
#define M68K_RTE_CALLBACK()         your_rte_handler_function()
/* TAS never writes back on the Genesis bus (Gargoyles and Ex-Mutants depend on it) */
#define M68K_TAS_HAS_CALLBACK       M68K_OPT_SPECIFY_HANDLER
#define M68K_TAS_CALLBACK()         0
#define M68K_ILLG_HAS_CALLBACK      M68K_OPT_OFF
#define M68K_ILLG_CALLBACK(opcode)  your_op_illg_handler_function(opcode)
#define M68K_TRAP_HAS_CALLBACK      M68K_OPT_OFF
#define M68K_TRAP_CALLBACK(trap)    your_op_trap_handler_function(trap)
#define M68K_EMULATE_FC             M68K_OPT_OFF
#define M68K_SET_FC_CALLBACK(A)     your_set_fc_handler_function(A)
#define M68K_MONITOR_PC             M68K_OPT_OFF
#define M68K_SET_PC_CALLBACK(A)     your_pc_changed_handler_function(A)
#define M68K_INSTRUCTION_HOOK       M68K_OPT_OFF
#define M68K_INSTRUCTION_CALLBACK(pc) your_instruction_hook_function(pc)
#define M68K_EMULATE_PREFETCH       M68K_OPT_OFF

/* Odd-address word accesses do not raise address errors (as in most Genesis emulators tuned for
 * speed). Turning this on works with Musashi's 68000 emulation but costs a check per access. */
#define M68K_EMULATE_ADDRESS_ERROR  M68K_OPT_OFF

#define M68K_LOG_ENABLE             M68K_OPT_OFF
#define M68K_LOG_1010_1111          M68K_OPT_OFF
#define M68K_LOG_TRAP               M68K_OPT_OFF
#define M68K_LOG_FILEHANDLE         some_file_handle

#define M68K_USE_64_BIT             M68K_OPT_ON

/* ---- Options added by Retro Plus (see PROVENANCE.md) ---- */

/* No FPU: SoftFloat is not needed and the FPU registers leave the CPU struct. */
#define M68K_EMULATE_FPU            M68K_OPT_OFF

/* No bus errors: skips saving the 16 registers before every instruction. */
#define M68K_EMULATE_BUS_ERROR      M68K_OPT_OFF

/* Jump and cycle tables as constant data (m68kops_tables.inc), so they sit in flash instead of
 * 576 KB of RAM and need no building at start-up. 68000 only. */
#define M68K_CONST_OPCODE_TABLES    M68K_OPT_ON

/* Fast immediate and PC-relative reads straight from ROM_DATA / M68K_RAM. */
#define M68K_PROGRAM_READS_HEADER   "gwenesis_m68k_mem.h"

/* gwenesis's m68k.h uses these three names for its own API (gwenesis_m68k.c), so Musashi's
 * functions of the same names are renamed. */
#define m68k_init        musashi_init
#define m68k_pulse_reset musashi_pulse_reset
#define m68k_cycles_run  musashi_cycles_run

#endif /* M68KCONF__HEADER */
