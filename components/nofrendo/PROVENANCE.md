# Where this nofrendo comes from

nofrendo by Matthew Conte, with changes by Neil Stevens and others (see `CREDITS`), as changed
for retro-go by Alex Duchesne. Taken from retro-go (https://github.com/ducalex/retro-go), commit
`4ced120` (`retro-core/components/nofrendo`), on 2026-12-04.

## License: GPL version 3, changed from the Library GPL on 2026-12-28

- **As received:** the notices in the files placed them under version 2 of the GNU Library General
  Public License, with no "or any later version". (retro-go ships the text of the GNU General Public
  License, version 2, as `COPYING` next to them and leaves the notices as they are.)
- **The change:** section 3 of the Library GPL, version 2, lets anyone apply the ordinary GNU General
  Public License to a given copy instead, in version 2 or a newer one. On 2026-12-28 that was done
  for this copy, choosing version 3. In each notice only the name and version of the license changed;
  copyright lines, authors, the warranty disclaimer and the rest are as before. `COPYING` here is now
  the GPL version 3, and the Library GPL's text is no longer shipped. The notices name version 3
  without "or any later version", so none is added here.
- **It cannot be undone** for this copy: copies and works made from it are under the GPL too.
- **Only this copy.** nofrendo, retro-go and other copies keep their own license; to use nofrendo
  under the Library GPL, take it from there.
- Releases of Retro Plus up to v0.2.6 were made before this change.

Files with no license notice of their own, left as they were: `config.h`, `database.h`,
`palettes.h`, `nes/utils.h`, `mappers/mappers.h` and the placeholders `mappers/map074.c`,
`map119.c`, `map176.c`, `map191.c`, `map192.c`, `map194.c` and `map195.c`. `database.h` says it was
generated from the game database of Mesen (a project published under GPL-3.0).

## Changed (each change is marked "Retro Plus" in the file)

- `nes/utils.h`: no retro-go system layer: logging with `printf`, and real CRC32 values (from
  `plus_util`) so that the game database can recognise games.
- `nes/rom.c`: `rom_loadmem()` refuses an iNES file that is shorter than its header says
  (trainer, PRG and CHR banks). retro-go only logged this. Without it a file under 0x210 bytes with
  the trainer flag made the checksum run over about 4 GB, and a cut-off dump let the mappers read
  past the end of the file's buffer. Tested in `tests/host/test_nes.c`.
- `CMakeLists.txt`: written for this app.
- `docs/` is left out: other people's NES documents and test programs (`nes-test-roms-master.zip`),
  not needed to build and not ours to relicense. The tests use our own test program
  (`tools/testdata/nes_testrom.py`).
