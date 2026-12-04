# Where this YM2612 comes from

`fm2612.c` is a C port of MAME's YM2612 emulation, `src/devices/sound/fm2612.cpp` at tag
`mame0226` (https://github.com/mamedev/mame/blob/mame0226/src/devices/sound/fm2612.cpp), version
1.5.1 (Genesis Plus GX ym2612.c rev. 368). License: GPL-2.0-or-later (`// license:GPL-2.0+` in the
file). Copyright holders: Jarek Burczynski, Tatsuyuki Satoh; with changes by Eke-Eke (Genesis Plus
GX) and others named in the file's history. The file keeps MAME's header and history.

It replaces gwenesis's `src/sound/ym2612.c`, which is a copy of the same code with no license
statement, behind the same interface (`ym2612.h`). No code from gwenesis's file is used.

## Changed (listed in the file's "Retro Plus adaptation (2026)" block)

- C instead of C++; MAME's device, logging, IRQ, busy flag, multi-chip and save-state glue
  removed. One chip in a static struct.
- The chip runs at its own sample rate, so the clock/rate ratio is fixed at 1.0: EG, LFO and
  timer counters count whole samples; `fn_table`/`fn_max` are computed inline.
- 10.10 fixed point phase counter (as on the chip) instead of 16.16; `-DFREQ_SH=16` restores MAME's.
- Timers A and B count inside the sample loop (MAME used host timers); a CSM key-on is kept
  while Timer A keeps overflowing.
- Data writes go to the latched 9-bit address on either data port (YM2612 behaviour).
- Removed the stale lines at the end of `advance_eg_channel` that cancelled the SSG-EG output
  inversion.
- LFO PM key code uses F-number bits 11-8 of the 12-bit LFO F-number (MAME 0.226 used bits 10-7).
- Mono 16-bit output (channels enabled on either side), saturated; `YM2612Config(dac_bits)` is
  MAME's `output_bits`.
- Smaller tables (int16 `tl_tab`, uint16 `sin_tab`, quarter-wave uint8 LFO PM table).
- No left shifts of negative values; per-sample helpers inline; reset also turns the LFO off.
- gwenesis interface added: `ym2612_run`, `YM2612Write`/`YM2612Read` with master-clock sync,
  `gwenesis_ym2612_save_state`/`load_state`.
- Channels with all four operators off and empty feedback and delay memories are skipped in the
  sample loop; the output is the same, bit for bit.
- Deferred mode (`YM2612SetDeferred`, `YM2612BeginFrame`, `YM2612EndFrame`, `YM2612Synth`): a
  second copy of the chip keeps the timers and status flags running during the frame while the
  writes are recorded with their sample; the frame's samples are made from the record later, on
  the Tab5's other CPU core. Samples and status flags are the same as in the direct mode, bit for
  bit (checked over 600 frames of random writes, timers and CSM included).

## Written for Retro Plus (GPL-2.0-or-later, Copyright (C) 2026 Joshua Wowk)

- `ym2612.h`, `CMakeLists.txt`, and `tests/host/test_fm2612.c` (run by `tests/host/fm2612.test.sh`).
