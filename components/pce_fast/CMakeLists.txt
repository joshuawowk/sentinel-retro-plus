# Mednafen's PCE Fast emulator as Beetle PCE Fast has it (GPL-2.0-or-later; Blip_Buffer
# LGPL-2.1-or-later), cut to HuCards for Retro Plus. See COPYING and PROVENANCE.md.
idf_component_register(SRCS "huc6280.c" "vdc.c" "psg.c" "pce.c" "Blip_Buffer.c" INCLUDE_DIRS ".")
target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -fjump-tables -ftree-switch-conversion -Wno-error
                       -Wno-unused-variable -Wno-unused-parameter -Wno-unused-function)
