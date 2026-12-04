# Where this SMS Plus comes from

SMS Plus by Charles MacDonald, with the SMS Plus GX changes by Eke-Eke, as changed for retro-go by
Alex Duchesne. Taken from retro-go (https://github.com/ducalex/retro-go), commit `4ced120`
(`retro-core/components/smsplus`), on 2026-12-04. License: GPL-2.0-or-later (`COPYING`); authors
in `CREDITS`.

## Left out

These files of retro-go's copy are not here, because they are not under a free license or are
not needed:

| File | Why |
|---|---|
| `cpu/z80.c`, `cpu/z80.h`, `cpu/cpuintrf.h`, `cpu/osd_cpu.h` | The Z80 CPU from MAME, under MAME's old license, which forbids commercial use. Replaced (below). |
| `sound/sn76489.c`, `sound/sn76489.h` | The SN76489 sound chip by Maxim; no clear license. Replaced (below). |
| `sound/emu2413.*`, `sound/ym2413.*`, `sound/fmintf.*`, `sound/2413tone.h`, `sound/vrc7tone.h` | The YM2413 FM sound unit, disabled in retro-go's build. Not needed. |
| `coleco_bios.h` | A ColecoVision BIOS: copyrighted firmware. ColecoVision is not supported. |

## Written for Retro Plus (GPL-2.0-or-later, Copyright (C) 2026 Joshua Wowk)

- `cpu/z80.c`, `cpu/z80.h`: the interface SMS Plus expects from its Z80, in front of the MIT
  `z80` core by Nicolas Allemand (`components/z80`, from https://github.com/superzazu/z80 commit
  `d64fe10`; the one change, marked "Retro Plus", lets a file that includes it name its own
  memory functions). It passes zexdoc (67 of 67) in `tests/host/z80shim.test.sh`.
- The SN76489 that replaces Maxim's: written from the chip's public documentation (the SMS Power
  technical notes), with the Sega and TI noise variants and the Game Gear stereo register. It is
  in `components/plus_psg` (`sn76489.c`, `sn76489.h`), shared with the Genesis core since
  2026-12-04, and checked by `tests/host/psg.test.sh`.

## Changed (each change is marked "Retro Plus" in the file)

- `shared.h`: fixed-width integer types; no FM sound headers; CRC32 from `plus_util` instead of
  retro-go's system layer.
- `loadrom.c`: no embedded ColecoVision BIOS.
- `render.c`: `render_shutdown()` frees the tables `render_init()` allocates (they leaked
  320 KB per game opened); an integer overflow in a shift fixed.
- `sound/sound.c`, `sound/sound.h`, `state.c`: call the new SN76489 code.
- `CMakeLists.txt`: written for this app.
