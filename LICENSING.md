# Licensing

The Retro Plus app, as built and distributed, is under the **GNU General Public License, version 3**
([LICENSE](LICENSE)). It is free: anyone may use, share and change it under those terms,
and whoever gives a copy of the app to others must offer them its source code too.

## The parts

| Part | Where | License |
|---|---|---|
| The player (menus, picture, sound, controls) and the core glue | `main/`, `components/plus_util/`, `tools/`, `tests/` | GPL-2.0-or-later (Copyright (C) 2026 Joshua Wowk) |
| nofrendo (NES), retro-go's version | `components/nofrendo/` | GPL-3.0 (`COPYING`, `CREDITS`); received under LGPL-2.0 and changed to the GPL on 2026-12-28, see [below](#nofrendos-license-change) |
| SMS Plus (Master System, Game Gear), retro-go's version | `components/smsplus/` | GPL-2.0-or-later (`COPYING`, `CREDITS`); see `PROVENANCE.md` for the parts replaced |
| gwenesis (Genesis) by bzhxx, retro-go's snapshot | `components/gwenesis/` | GPL-3.0-or-later in its file headers; the `LICENSE` file with it is the AGPL-3.0, also compatible. See `PROVENANCE.md` for the parts replaced |
| Musashi 4 (68000 CPU) by Karl Stenerud, with our glue | `components/musashi/` | MIT (`LICENSE`); the glue files GPL-2.0-or-later. See `PROVENANCE.md` |
| YM2612 sound chip, a C port of MAME 0.226's `fm2612.cpp` by Jarek Burczynski and Tatsuyuki Satoh | `components/fm2612/` | GPL-2.0-or-later; see `PROVENANCE.md` |
| SN76489 sound chip, written for Retro Plus | `components/plus_psg/` | GPL-2.0-or-later (Copyright (C) 2026 Joshua Wowk) |
| z80 by Nicolas Allemand | `components/z80/` | MIT (`LICENSE`) |
| Tab5 board support and Sentinel app core, from sentinel-components | `components/tab5_board/`, `components/sapp_core/` | MIT (`components/LICENSE-sentinel-components.txt`) |
| font8x8 by Daniel Hepper | `main/font8x8_basic.h` | Public domain |
| ESP-IDF, esp_codec_dev and the other Espressif components the build fetches | not in this repository | Apache-2.0 |

Every part is compatible with the GPL version 3. The whole app is distributed under version 3 of the
GPL, without "or any later version", because the notices in nofrendo's files name version 3 only.
Version 2 would not do: ESP-IDF, which every ESP32 app is built with, is under Apache-2.0, which is
compatible with version 3 of the GPL but not with version 2. For the same reason, code under
GPL-2.0-only cannot go into the app. Each file keeps the license its own notice gives: the project's
own code stays GPL-2.0-or-later so that other projects under either version can reuse it.

## nofrendo's license change

- **Source:** nofrendo by Matthew Conte and others, in the version of
  [retro-go](https://github.com/ducalex/retro-go), commit `4ced120`, taken on 2026-12-04.
- **License as received:** GNU Library General Public License, version 2 (the files' own notices).
- **Changed on 2026-12-28:** section 3 of that license lets the GNU General Public License be applied
  to a given copy instead. This copy is now under the GPL, version 3, and its notices say so.
- The original project, retro-go and other copies are not affected.

Details: [components/nofrendo/PROVENANCE.md](components/nofrendo/PROVENANCE.md).

## Why some upstream files are not here

retro-go's copies of SMS Plus and gwenesis carry parts that are not under a free license; this
repository does not include them:

- SMS Plus's Z80 CPU (`cpu/z80.c` and its headers): MAME code under a non-commercial license.
  Replaced by an adapter to the MIT z80 core.
- SMS Plus's and gwenesis's SN76489 sound chip: Maxim's code, with no clear license. Replaced by new
  code written from the chip's public documentation (`components/plus_psg`).
- SMS Plus's YM2413 FM sound files: disabled in retro-go and left out.
- An embedded ColecoVision BIOS in SMS Plus: copyrighted firmware. Left out; ColecoVision is not
  supported.
- gwenesis's 68000 CPU (derived from Musashi 3.3) and Z80 CPU (Marat Fayzullin's): both under
  licenses that forbid commercial use. Replaced by Musashi 4 (MIT) and the MIT z80 core.
- gwenesis's YM2612 sound chip: copyright lines but no license. Replaced by a port of MAME 0.226's
  YM2612, which MAME publishes under GPL-2.0-or-later.

No games, BIOS files or other copyrighted game data are included or downloaded.

## Contributing

Contributions are accepted under the license of the file they change (GPL-2.0-or-later for the
project's own code).
