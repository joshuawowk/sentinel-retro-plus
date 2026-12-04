# Retro Plus: YM2612 FM sound chip, a C port of MAME 0.226 fm2612.cpp (GPL-2.0-or-later; see
# PROVENANCE.md). fm2612.c includes two gwenesis headers (gwenesis_bus.h for AUDIO_FREQ_DIVISOR and
# GWENESIS_AUDIO_ACCURATE, gwenesis_savestate.h for save states), taken by path so that this
# component and gwenesis do not require each other.
idf_component_register(SRCS fm2612.c INCLUDE_DIRS .
                       PRIV_INCLUDE_DIRS ../gwenesis/src/bus ../gwenesis/src/savestate)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3)
