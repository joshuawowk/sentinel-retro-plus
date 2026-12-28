# gwenesis in Retro Plus

gwenesis is a Genesis emulator by bzhxx, written for small microcontrollers. This copy comes from
retro-go (https://github.com/ducalex/retro-go, commit `4ced120`, `gwenesis/components/gwenesis`),
which holds a snapshot of https://github.com/bzhxx/gwenesis at commit `168e466` (see `README.md`).

gwenesis's own files say "GNU General Public License, version 3 or later" in their headers; the
`LICENSE` file that comes with them is the GNU Affero General Public License, version 3. Both allow
the combination with the rest of the app under version 3 of the GPL (section 13 of each license).

## Kept

`gwenesis.h` (rewritten includes, below), `src/bus`, `src/io`, `src/savestate`, `src/vdp`, and
`src/sound/z80inst.c`, `src/sound/z80inst.h` (the Genesis side of the Z80: its memory map, bank
register, bus request and reset).

## Left out, and what replaces them

| Upstream files | Why | Replaced by |
|---|---|---|
| `src/cpus/M68K/*` | A 68000 core derived from Musashi 3.3, whose license forbids commercial use | Musashi 4 (MIT), `components/musashi`, with the gwenesis API in front of it |
| `src/cpus/Z80/*` | Marat Fayzullin's Z80 core, whose license forbids commercial use | superzazu/z80 (MIT), `components/z80`, compiled into `src/sound/z80inst.c` |
| `src/sound/ym2612.c`, `src/sound/ym2612.h` | The YM2612 FM chip; the file carries copyright lines but no license | A C port of MAME 0.226's `fm2612.cpp` (GPL-2.0-or-later), `components/fm2612` |
| `src/sound/gwenesis_sn76489.c` (the chip code) | Maxim's SN76489, with no clear license | Our SN76489 (GPL-2.0-or-later), `components/plus_psg`, behind a new `src/sound/gwenesis_sn76489.c` with the same interface |
| `CMakeLists.txt` | retro-go's build | A new one (the component list above) |

## Changed (each change is marked "Retro Plus" in the file)

- `gwenesis.h`: takes the 68000 header from `components/musashi` and the YM2612 header from
  `components/fm2612`.
- `src/bus/gwenesis_bus.h`, `src/bus/gwenesis_bus.c`:
  - cartridge save RAM: 64 KB that the player provides, mapped over the ROM at the range the
    cartridge header gives; for a game over 2 MB, switched on and off by bit 0 of `$A130F1`;
  - the pad button names start with `GW_`, so they don't clash with the player's;
  - the PSG's sample rate is the master clock / 1009 (53214 Hz), the rate the bus really takes
    samples at, instead of 888 x 60 (53280 Hz, which played the PSG 0.1% flat).
- `src/sound/z80inst.c`: runs superzazu/z80 instead of Marat Fayzullin's core, calling this
  file's memory functions directly (compiled at -O2, a third smaller). The INT input is a level
  that the core samples before every instruction; the Z80's clock inside an instruction is taken
  from the core's cycle count, so the sound chips catch up to the right time when the Z80 writes
  them.
- `src/sound/gwenesis_sn76489.h`, `src/sound/gwenesis_sn76489.c`: new, ours (GPL-2.0-or-later):
  the gwenesis PSG interface (one mono sample per 1009 master clocks into
  `gwenesis_sn76489_buffer`) on top of `components/plus_psg`, with a deferred mode like the
  YM2612's (writes recorded during the frame, samples made afterwards on the other CPU core).
- `src/vdp/gwenesis_vdp_gfx.c`: a line of a blanked display (register 1 bit 6 clear, or register
  0 bit 0 set), or of the interlaced mode it does not draw, is the backdrop colour instead of
  being left as it was.
- `linker.lf` (new): the video chip (`gwenesis_vdp_gfx`, `gwenesis_vdp_mem`) and the bus
  (`gwenesis_bus`) run from internal RAM.

The frame loop, the save RAM file and the conversion of the VDP's colour indexes to RGB565 are in
`main/core_md.c`. Save states are not used in Retro Plus; the player answers gwenesis's save-state
calls with empty functions. `main/core_md.c` also loads `.smd` files (interleaved, with a 512-byte
header) by making them plain before anything reads them.

## Tests

`tests/host/run.sh md` runs the core on our own test cartridge (`tools/testdata/md_testrom.py`)
and compares every pixel with the picture that program documents; it also checks both sound
chips' tones, the Z80's interrupts, the save RAM file and the PAL mode. `tests/host/run.sh m68k`
tests the 68000 glue and `tests/host/fm2612.test.sh` the YM2612.
