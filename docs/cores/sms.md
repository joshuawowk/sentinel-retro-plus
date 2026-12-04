# Master System and Game Gear

Emulator: SMS Plus, retro-go's version (GPL-2.0-or-later), with a new Z80 adapter (on the MIT z80
core by Nicolas Allemand) and new SN76489 sound code in place of the parts that were not under a
free license. Glue: `main/core_sms.c`. Where each part comes from:
[components/smsplus/PROVENANCE.md](../../components/smsplus/PROVENANCE.md).

## Games

- Master System: `.sms` files in `/sdcard/retro/sms`.
- Game Gear: `.gg` files in `/sdcard/retro/gg`. A `.gg` file whose header does not say Game Gear
  still runs as one.
- NTSC and PAL: chosen from SMS Plus's list of known games (else NTSC).
- Cartridge types: SMS Plus's (the standard mapper and the common others it knows).
- Not supported: the FM sound unit, SG-1000, SC-3000 and ColecoVision games (no BIOS is
  included), light gun and paddle games.

## Picture and sound

- Master System: 256 x 192 (or 224 or 240 lines when a game uses them), scaled to fill the screen
  height. Game Gear: the 160 x 144 screen, scaled 5 times.
- Sound at 32 kHz: the SN76489's three tone channels and noise, in stereo on the Game Gear.

## Controls

| Console | Keyboard | Touch |
|---|---|---|
| D-pad | Arrows | D-pad (left) |
| Button 2 (right) | X or K | A |
| Button 1 (left) | Z or J | B |
| Master System Pause, or Game Gear Start | Enter | START |
| Master System Reset | Space | SELECT |
| Pause menu | Esc | MENU |

## Saves

Cartridge RAM (32 KB) is saved to `/sdcard/retro/<sms or gg>/saves/<game>.sav` when the game is
paused or left, only when the game used it and it changed. Save states are not offered yet.

## Speed on the Tab5

Measured with the test program (`tools/testdata/sms_testrom.py`), 2026-12-04: about 10 to 13 ms
of the 16.7 ms frame for emulation and drawing. Games run at full speed and show every frame.
