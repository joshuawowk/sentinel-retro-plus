# Genesis

Emulator: gwenesis by bzhxx (GPL-3.0-or-later), retro-go's version, for the video chip, the
memory map and the controllers. Its 68000 and Z80 cores and its sound chip code were not under
free licenses, so they are replaced: the 68000 is Musashi 4 by Karl Stenerud (MIT), the Z80 is
the z80 core by Nicolas Allemand (MIT), the YM2612 is a C port of MAME's (GPL-2.0-or-later), and
the SN76489 is Retro Plus's own. Glue: `main/core_md.c`. Where each part comes from:
[components/gwenesis/PROVENANCE.md](../../components/gwenesis/PROVENANCE.md).

## Games

- `.md`, `.bin` and `.gen` files in `/sdcard/retro/md`, up to 4 MB. Files in the interleaved
  `.smd` layout are turned back into a plain ROM when they load.
- NTSC and PAL: the console reports the region the cartridge header lists first in the order
  USA, Europe, Japan. A game that switches to the 240-line PAL picture runs at 50 Hz, as gwenesis
  does it; a European game that stays in 224 lines runs at 60 Hz.
- Not supported: Sega CD and 32X games, the six-button controller, a second controller, the
  interlaced picture (two-player Sonic 2 and a few others: the screen stays blank), cartridges
  with extra chips (the SVP, mappers past 4 MB, EEPROM saves), save states.
- Shadow and highlight are not drawn: games that use them show those parts at normal brightness.

## Picture and sound

- 320 x 224 (or 256 wide in the narrow mode, 240 lines on PAL), scaled to fill the screen height.
- The palette of each picture is the one it was drawn with. A change of colours partway down the
  screen shows the last colours for the whole picture.
- Sound at 32 kHz: the YM2612 (six FM channels) and the SN76489 (three tones and noise), mixed
  in mono.

## Controls

Three-button controller.

| Controller | Keyboard | Touch |
|---|---|---|
| D-pad | Arrows | D-pad (left) |
| A | Z or J | left button |
| B | X or K | middle button |
| C | C or L | right button |
| Start | Enter | START |
| Pause menu | Esc | MENU |

## Saves

Cartridge save RAM is kept at the addresses the cartridge header gives (`RA` at `$1B0`); a game
without that entry gets 64 KB at `$200000` when its ROM is 2 MB or less. Games over 2 MB switch
it on and off through `$A130F1`. The save goes to `/sdcard/retro/md/saves/<game>.sav` when the
game is paused or left, only when the game wrote to it and it changed. The file holds the save
RAM's span from its first address to its last.

## Speed on the Tab5

Measured with the test program (`tools/testdata/md_testrom.py`), 2026-12-04: SPEED_PLACEHOLDER
