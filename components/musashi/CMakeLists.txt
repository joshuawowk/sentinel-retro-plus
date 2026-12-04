# Retro Plus: Musashi 4 68000 core (MIT) with the gwenesis API glue (GPL-2.0-or-later).
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
# m68kops.c, m68kops.h and m68kops_tables.inc are generated and checked in (see PROVENANCE.md);
# the build needs no host tool. gwenesis REQUIREs this component; the glue calls gwenesis's
# savestate API and the bus's m68k_read/write_memory_* functions, taking the savestate header by
# path so that the two components do not require each other (the symbols resolve at link time).
idf_component_register(
    SRCS "m68kcpu.c" "m68kops.c" "gwenesis_m68k.c"
    INCLUDE_DIRS "."
    PRIV_INCLUDE_DIRS "../gwenesis/src/savestate")

target_compile_options(${COMPONENT_LIB} PRIVATE -O2)
# Upstream Musashi leaves a few variables unused when the 010+/FPU options are compiled out
set_source_files_properties(m68kcpu.c m68kops.c PROPERTIES COMPILE_OPTIONS "-Wno-unused-variable;-Wno-unused-function")
