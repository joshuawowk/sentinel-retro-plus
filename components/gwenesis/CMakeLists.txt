# gwenesis by bzhxx (GPL-3.0-or-later), with its CPUs and sound chips replaced; see PROVENANCE.md.
# The 68000 is components/musashi, the YM2612 components/fm2612, the PSG components/plus_psg; the
# Z80 (components/z80) is compiled into src/sound/z80inst.c.
file(GLOB GWENESIS_SRCS "${CMAKE_CURRENT_LIST_DIR}/src/*/*.c")
idf_component_register(SRCS ${GWENESIS_SRCS}
                       INCLUDE_DIRS "." "src/bus" "src/io" "src/savestate" "src/sound" "src/vdp"
                       REQUIRES musashi fm2612 plus_psg
                       LDFRAGMENTS linker.lf)
# RETRO_GO: load_cartridge() keeps the player's ROM buffer instead of copying it.
target_compile_definitions(${COMPONENT_LIB} PRIVATE RETRO_GO=1)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -fjump-tables -ftree-switch-conversion -Wno-error
                       -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-function
                       -Wno-incompatible-pointer-types)
# The Z80's big opcode switch: -O2 keeps it a third smaller than -O3, kinder to the code cache.
set_source_files_properties(src/sound/z80inst.c PROPERTIES COMPILE_OPTIONS "-O2")
