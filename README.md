# Retro Plus

A free add-on app for [Sentinel](https://github.com/joshuawowk/sentinel-components) on the M5Stack
Tab5. It plays games for these systems from the SD card:

| System | Files | Folder on the SD card | Emulator |
|---|---|---|---|
| NES | `.nes` | `/retro/nes` | nofrendo (LGPL-2.0), retro-go's version |
| Master System | `.sms` | `/retro/sms` | SMS Plus (GPL-2.0-or-later), retro-go's version |
| Game Gear | `.gg` | `/retro/gg` | SMS Plus |
| Genesis | `.md`, `.bin`, `.gen`, `.smd` | `/retro/md` | gwenesis (GPL-3.0-or-later) with Musashi 4 (MIT) and a YM2612 from MAME |

Retro Plus is free software under the GNU General Public License, version 3 or later (see
[LICENSING.md](LICENSING.md)). It is separate from Sentinel's Retro app, whose emulators are all
under permissive licenses; the emulators here are under the GPL, so they live in their own app.

No games, BIOS files or other copyrighted game data are included. Play only games you own.

## Using it

- Copy games into the folders above. The app makes the folders the first time it starts.
- Pick a system, then a game. Battery saves are kept in `saves/` next to the games, written when
  the game is paused or left.
- **Tab5 Keyboard:** arrows are the d-pad, X (or K) is A, Z (or J) is B, Enter is Start, Space is
  Select, Esc opens the pause menu. Keys held together all count. In the menus: arrows, Enter, Esc (Esc on the first screen leaves for the launcher).
- **Touch:** a d-pad on the left, A and B on the right, Start and Select below them, Menu at the top
  left. Several fingers at once work.
- Master System: Start is the console's Pause button, Select its Reset button. Button 1 is B,
  button 2 is A.
- Genesis: three buttons, A, B and C from left to right, on Z, X and C (or J, K and L) of the
  keyboard and on three touch buttons; Enter is Start.

See [docs/cores/nes.md](docs/cores/nes.md), [docs/cores/sms.md](docs/cores/sms.md) and
[docs/cores/md.md](docs/cores/md.md) for what each system supports.

## Building

ESP-IDF 6.1 (or 5.4.1):

```sh
idf.py set-target esp32p4
idf.py build
```

`build/sentinel-retro-plus.bin` installs from the Sentinel launcher.

`tools/package.sh` also writes `build/sentinel-retro-plus-merged.bin`, to flash at 0x0 without
Sentinel.

Tests on a PC (gcc, Python 3): `tests/host/run.sh`. On a Tab5 under Sentinel:
`tests/device/test_plus.sh`. The test games are made by `tools/testdata/*.py`; they are our own
programs, not commercial games.

## Credits

- nofrendo: Matthew Conte, Neil Stevens and others; retro-go changes by Alex Duchesne (ducalex).
- SMS Plus: Charles MacDonald; SMS Plus GX changes by Eke-Eke; retro-go changes by Alex Duchesne.
- gwenesis: bzhxx; retro-go changes by Alex Duchesne.
- Musashi: Karl Stenerud (MIT).
- YM2612: Jarek Burczynski and Tatsuyuki Satoh, from MAME.
- z80: Nicolas Allemand (MIT).
- Board support and app core: sentinel-components (MIT).
- 8x8 font: Daniel Hepper (public domain).

Trademarks belong to their owners. This project is not affiliated with or endorsed by any console
maker.
