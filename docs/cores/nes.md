# NES

Emulator: nofrendo, retro-go's version (LGPL-2.0, used under its option to apply the GPL). Glue:
`main/core_nes.c`. Where the code comes from and what was changed:
[components/nofrendo/PROVENANCE.md](../../components/nofrendo/PROVENANCE.md).

## Games

- `.nes` files (iNES headers) in `/sdcard/retro/nes`.
- Cartridge types (mappers): 0, 1, 2, 3, 4, 5, 7, 9, 10, 11, 15, 16, 18, 19, 20, 21, 22, 23, 24,
  25, 30, 31, 32, 33, 34, 40, 41, 42, 46, 50, 64, 65, 66, 70, 71, 73, 74, 75, 76, 78, 79, 85, 87,
  93, 94, 119, 160, 162, 163, 176, 185, 191, 192, 193, 194, 195, 206, 228, 229, 231. That covers
  most games. A game of another type gets a message saying so.
- NTSC and PAL: chosen from the game, as nofrendo does (its database of known games, else NTSC).
- Not supported: the Disk System (`.fds`), Vs. System and PlayChoice.

## Picture and sound

- NTSC games show 256 x 224 (8 lines hidden at the top and bottom, as on a television); PAL
  games all 240 lines. The picture fills the screen height (scale 3 3/16 for NTSC) with the
  touch controls at the sides.
- Palette: nofrendo's "PVM" palette.
- Sound at 32 kHz, all five channels.

## Controls

| NES | Keyboard | Touch |
|---|---|---|
| D-pad | Arrows | D-pad (left) |
| A | X or K | A |
| B | Z or J | B |
| Start | Enter | START |
| Select | Space | SELECT |
| Pause menu | Esc | MENU |

## Saves

Battery-backed cartridge RAM is saved to `/sdcard/retro/nes/saves/<game>.sav` when the game is
paused or left, only when it changed. Save states are not offered yet.

## Speed on the Tab5

Measured with the test program (`tools/testdata/nes_testrom.py`), 2026-12-04: about 11 ms of the
16.6 ms frame for emulation and drawing; the scaling runs on the pixel-processing accelerator
while the next frame is emulated. Games run at full speed and show every frame.
