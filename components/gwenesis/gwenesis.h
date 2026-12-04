/* Retro Plus, 2026-12: the 68000 header comes from components/musashi and the YM2612 header from
   components/fm2612 (both on the include path), instead of gwenesis's own CPU and sound chip. */
#include "m68k.h"
#include "src/sound/z80inst.h"
#include "ym2612.h"
#include "src/bus/gwenesis_bus.h"
#include "src/io/gwenesis_io.h"
#include "src/vdp/gwenesis_vdp.h"
#include "src/savestate/gwenesis_savestate.h"
#include "src/sound/gwenesis_sn76489.h"
