# Licensing

The Retro Plus app, as built and distributed, is under the **GNU General Public License, version 3
or later** ([LICENSE](LICENSE)). It is free: anyone may use, share and change it under those terms,
and whoever gives a copy of the app to others must offer them its source code too.

## The parts

| Part | Where | License |
|---|---|---|
| The player (menus, picture, sound, controls) and the core glue | `main/`, `components/plus_util/`, `tools/`, `tests/` | GPL-2.0-or-later (Copyright (C) 2026 Joshua Wowk) |
| nofrendo (NES), retro-go's version | `components/nofrendo/` | LGPL-2.0 (`COPYING`, `CREDITS`), which section 3 makes compatible with the GPL; see `PROVENANCE.md` |
| SMS Plus (Master System, Game Gear), retro-go's version | `components/smsplus/` | GPL-2.0-or-later (`COPYING`, `CREDITS`); see `PROVENANCE.md` for the parts replaced |
| z80 by Nicolas Allemand | `components/z80/` | MIT (`LICENSE`) |
| Tab5 board support and Sentinel app core, from sentinel-components | `components/tab5_board/`, `components/sapp_core/` | MIT (`components/LICENSE-sentinel-components.txt`) |
| font8x8 by Daniel Hepper | `main/font8x8_basic.h` | Public domain |
| ESP-IDF, esp_codec_dev and the other Espressif components the build fetches | not in this repository | Apache-2.0 |

Every part is compatible with the GPL version 3. The whole app is distributed under GPL-3.0-or-later
because ESP-IDF, which every ESP32 app is built with, is under Apache-2.0, which is compatible with
version 3 of the GPL but not with version 2. For the same reason, code under GPL-2.0-only cannot go
into the app. The project's own code stays GPL-2.0-or-later so that other projects under either
version can reuse it.

## Why some upstream files are not here

retro-go's copy of SMS Plus carries parts that are not under a free license; this repository does
not include them:

- The Z80 CPU (`cpu/z80.c` and its headers): MAME code under a non-commercial license. Replaced by
  an adapter to the MIT z80 core.
- The SN76489 sound chip (`sound/sn76489.c`): no clear license. Replaced by new code written from the
  chip's public documentation.
- The YM2413 FM sound files: disabled in retro-go and left out.
- An embedded ColecoVision BIOS: copyrighted firmware. Left out; ColecoVision is not supported.

No games, BIOS files or other copyrighted game data are included or downloaded.

## Contributing

Contributions are accepted under the license of the file they change (GPL-2.0-or-later for the
project's own code).
