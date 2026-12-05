# Resume: Game & Watch in Retro Plus (branch `claude/game-and-watch`)

State on 2026-12-05. The work stopped on 2026-12-04 at 23:33 UTC, when Josh paused the
low-priority threads to save tokens. This branch has not been merged and there is no pull request.
It does not change the app yet: nothing uses `components/lcd_game` so far.

## Goal

Play Game & Watch games in Retro Plus from `.gw` files that the player supplies (made with
LCD-Game-Shrinker from MAME's ROMs and artwork). No ROMs or artwork ship with the app. The
emulator is bzhxx's LCD-Game-Emulator, in the copy retro-go keeps. The app is GPL-3.0-or-later,
and the emulator's licenses fit it.

## Done on this branch

1. `components/lcd_game/`: retro-go's `retro-core/components/gw-emulator` at retro-go commit
   `4ced120`. That is a snapshot of https://github.com/bzhxx/LCD-Game-Emulator at `d3ccf35`. The
   first commit (`ea002ff`) is the copy as it was, so the next commit shows only our changes.
   - `src/gw_sys/*`: GPL-3.0-or-later (bzhxx), as their file headers say. `LICENSE` is the GPL-3.
   - `src/cpus/*`: the Sharp SM500/SM5A/SM510/SM511 cores from MAME (hap, Igor), BSD-3-Clause.
   - Left out: `lz4_depack.c`/`.h`. The blz4 part of it is zlib, but the functions retro-go added
     around it carry no header, so only retro-go's GPL-2 `COPYING` covers them. Also left out:
     `rom_manager.h`, which held the `ROM_DATA` globals that would clash with gwenesis's `ROM_DATA`.
2. Changes to that copy (commit `e8170e8`, each one marked "Retro Plus" in the file):
   - `gw_romloader.c`/`.h`: `gw_romloader_rom2ram(src, len)` takes a buffer that is already
     unpacked, instead of reading globals. The ZLIB, LZMA and JPEG paths and the assert are gone.
     `GW_ROM` (`GW_ROM_SIZE_MAX` = 400000 bytes) is allocated per load and freed by
     `gw_romloader_free()`. Every section pointer is reset before a load (the upstream code kept a
     previous game's `gw_melody`). The size sum is computed in 64 bits. A file without an RGB565
     background gets a white one in the room after the data, where a decoded JPEG background could
     go later.
   - `sm510op.c`/`sm510.h`: an unknown opcode is counted in `sm510_illegal_count` and skipped. The
     upstream code asserted, which would restart the whole app.
   - `gw_system.c`/`.h`: `gw_system_romload()` removed (the player calls the loader itself).
   - `CMakeLists.txt`: new.
3. `components/plus_util/plus_lz4.c`/`.h`: our own LZ4 frame unpacker (GPL-2.0-or-later), written
   from the LZ4 frame and block format descriptions. It checks every read and write against the
   buffer ends and verifies the header, block and content xxHash32 checksums. LCD-Game-Shrinker
   writes `.gw` files as LZ4 frames by default (`lz4.frame.compress`, level 9, 1 MB blocks,
   independent blocks). **Not built or tested yet**, and `components/plus_util/CMakeLists.txt` does
   not list it yet.

## Still to do, in order

1. **Wire up the build**: add `plus_lz4.c` to `components/plus_util/CMakeLists.txt`, and add
   `lcd_game` to `main/CMakeLists.txt` `PRIV_REQUIRES`.
2. **`main/core_gw.c`** (a `plus_core_t` named `core_gw`, id `gw`, folder `/sdcard/retro/gw`,
   extension `.gw`), added to `plus_cores[]` in `main/cores.c` and declared in `plus_core.h`.
   - Load: read the file (at most about 1 MB). An LZ4 frame is unpacked with `plus_lz4_unpack()`;
     a raw file starts with `SM5`. Anything after the frame is the JPEG background, when flag 0x20
     is set.
   - **Check everything before `gw_romloader_rom2ram()`**, because the emulator trusts the file:
     - the CPU name is SM510, SM511, SM512, SM500 or SM5A (the loader only checks for "SM5");
     - `keyboard + keyboard_size == size`, and every `offset + size <= size`, in 64 bits;
     - the x, y, width and height tables are at least 512 bytes, the offset table 1024 (256
       segments each), and the offsets are 2- or 4-byte aligned;
     - every segment with a width and height lies inside 320 x 240, and its pixels lie inside the
       segment data at 8, 4 or 2 bits per pixel (flags 0x10 and 0x100);
     - the background is 0 or at least 153600 bytes;
     - the keyboard table is at least 40 bytes;
     - SM511/SM512 have a melody of at least 256 bytes;
     - the six time addresses are below 128;
     - `program + 4096` fits in the 400000-byte buffer (the CPU reads `gw_program[pc]` with no
       size check).
   - Then call `gw_system_sound_init()`, `gw_system_config()` (false means an unknown CPU or a bad
     melody), `gw_system_start()` and `gw_system_reset()`.
   - Set `melody_rom` (in `sm511core.c`) to NULL on close.
   - Frame: `fps()` = 64. Each frame is 2 x `gw_system_run(GW_SYSTEM_CYCLES)` (256 cycles each, at
     128 Hz). After each run, copy `gw_audio_buffer[0..255]` and set `gw_audio_buffer_copied`.
     That gives 512 samples at 32768 Hz, which become 500 samples at 32000 Hz (a box filter
     through prefix sums, then a DC blocker; about 8000 to 10000 per sample step). Duplicate to
     stereo.
   - Picture: `gw_system_blit()` into a 320 x 240 RGB565 buffer from `plus_alloc_pixels`.
     `parallel_frame` stays false: the blit reads CPU state.
   - Buttons: `unsigned int gw_get_buttons(void)` (a callback the emulator calls) returns the
     frame's buttons. Map arrows to the d-pad, A to `GW_BUTTON_A`, B to `GW_BUTTON_B`, Start
     (Enter) to `GW_BUTTON_GAME` (Game A) and Select (Space) to `GW_BUTTON_TIME` (Game B). C (or L)
     sets bit 10 (the Time soft key). B + Game A is Alarm through `gw_readK`'s own shortcut. Time
     and Alarm work only in files built with LCD-Game-Shrinker's `shortcut_time_alarm`, which is
     off by default.
   - Start-up without a save: retro-go's watch-mode boot (in `retro-core/main/main_gw.c`). User
     keys off; run 2 s; press Time 0.5 s; run 2 s; set the clock; run 1 s; press A 0.5 s; run 1 s.
   - Save: write `gw_state_t` (from `gw_state_save()`) to the save path on `flush()`. On open,
     load it only if the magic and ROM signature match and the fields are in range (`m_pc` and the
     stack entries <= the program mask, `m_o_pins` <= 9, stack levels 1 to 4, `m_clk_div` 2 or 4).
     A bad save on the SD card must not be able to steer the CPU out of bounds.
   - Clock: `gw_system_set_time()` from `time()`/`localtime()` on open, then again when `m_halt`
     changes and the wall clock's seconds are 30 (what retro-go does). It does nothing when a file
     has no time addresses.
   - Status line: CPU, ROM signature, segment bits, JPEG flag, frames, `m_halt`, pc, the illegal
     opcode count, a CRC of `gw_ram`, the buttons, and conversion time.
3. **System time** (device only, `main/`): set the time from `board_rtc_get()` (UTC) when `time()`
   is not set. Take the time zone from the launcher's shared settings: data partition `sn_shared`,
   block "SNSH", version 1, flags 0, 16-bit body length, CRC-32 of the body, then NUL-terminated
   key and value pairs. Key `tz_h` is whole hours from UTC; set `TZ=UTC%+d` with the sign flipped.
   The format is described in sentinel-components `sapp_core/shared/sn_shared.h`. That repository
   is PolyForm now, so write a fresh reader; don't copy its code.
4. **Touch labels**: Start and Select should read "GAME A" and "GAME B" for this core. Add
   optional label fields to `plus_core_t` and pass them to `input.c`, or something similar.
5. **Test data**: `tools/testdata/gw_testrom.py` writes our own SM510 program, background and
   segments, plus a keyboard table, as a raw `.gw` and as an LZ4 frame. The LZ4 encoder is ours
   too, so CI needs no Python `lz4` module. Assembler facts:
   - The program counter's low 6 bits (PL) step as an LFSR (`increment_pc` in `sm510base.c`), so
     instructions sit at LFSR-ordered addresses within each 64-byte page.
   - The reset vector is 0xDC0 (page 3/7) and the wake-up vector is 0x400.
   - A LAX straight after a LAX is skipped. `TL` reaches pages 0 to 11 only.
   - The program should strobe S1, S2 and S3 (WS, WR, WR) and copy KTA results to segment RAM
     0x60 to 0x62. It should show the B and BA pins (TB, TAL) on 0x63. ATR drives the buzzer from
     the S1 row (R1 piezo: a 4096 Hz square wave). TIS should count seconds into 0x70.
6. **Host test**: `tests/host/test_gw.c` plus a `test_gw` function in `tests/host/run.sh`, plain and
   under ASan/UBSan.
   - Rebuild the expected picture: background, then segments multiplied, `(c * v) >> 8` per
     channel.
   - Check keys to segments, the tone's frequency and level, the seconds counter, save and load,
     the time digits under a fixed `TZ`, and the LZ4 unpacker against raw. Also check rejection of
     bad files: truncated, wrong sizes, a segment out of bounds, a bad checksum.
7. **Device test**: add Game & Watch checks to `tests/device/test_plus.sh`. Put the test `.gw` on
   the SD card with `sdput.py`, open it with `plus open`, inject buttons with `plus pad`, and read
   `plus status`. Use the E8 Tab5 with lock `~/.cache/tab5-e8f6.lock`, and build on desktop2 with
   `~/Repos/_build/logs/plus61.sh`.
8. **Docs**: README (systems table, keys), LICENSING.md (parts table, plus why lz4_depack was left
   out), `components/lcd_game/PROVENANCE.md`, `docs/cores/gw.md`, and release notes.
9. Check that no global symbol clashes with the other cores (`nm` over the host objects), the PC
   Engine work on `claude/pce` included.
10. Pull request, CI green, merge, then tag from desktop2 (`git tag -a vX.Y.Z` and push; release.yml
    publishes). Agree the version number with the PC Engine thread first.

Optional: JPEG backgrounds (flag 0x20). These are smaller files made with LCD-Game-Shrinker's
"medium" or "lowest size" settings. The P4's hardware JPEG decoder (`esp_driver_jpeg`) could
decode them on the device into the white area after the data. Until then they play on a white
background.

## What we learned

- Both Game & Watch ports for the Tab5 are GPL-3. The ClickUp note that called them zlib was wrong.
- The SM5xx CPU cores in LCD-Game-Emulator are MAME's, under BSD-3-Clause. Only the system,
  graphics and loader files are bzhxx's GPL-3 code.
- The emulator does no bounds checking at all: segment rectangles, table sizes, the program
  counter, the melody pointer and time addresses all come straight from the file, and saved
  states restore the program counter as they are. The player has to check them.
- retro-go's copy supports raw and LZ4 files only. LCD-Game-Shrinker's default output is LZ4 with
  an RGB565 background.
- In shrinker-made files, Time and Alarm (B + Game B and B + Game A) are wired only when the file
  was built with `shortcut_time_alarm = True`. In the default build they are 0.
- The Tab5's RTC keeps UTC. The vendored `sapp_core` (MIT copy from 2026-12-02) predates the
  launcher's shared time zone, so Retro Plus doesn't know the zone without a reader of its own.
