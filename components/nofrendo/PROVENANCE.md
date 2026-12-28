# Where this nofrendo comes from

nofrendo by Matthew Conte, with changes by Neil Stevens and others (see `CREDITS`), as changed
for retro-go by Alex Duchesne. Taken from retro-go (https://github.com/ducalex/retro-go), commit
`4ced120` (`retro-core/components/nofrendo`), on 2026-12-04.

## License

- Most files' headers put them under "version 2 of the GNU Library General Public License", with no
  "or later". The mapper placeholders, `config.h`, `palettes.h`, `mappers/mappers.h`, `nes/utils.h`
  and `database.h` have no license header. `COPYING.LIB` is that license's text, which the original
  nofrendo release (2.0pre1) ships too.
- retro-go ships the GNU General Public License, version 2, as `COPYING` with these files, and its
  README puts everything in its project under the GPL version 2 except the components it lists,
  which do not include nofrendo. It did not change the file headers, and neither does this copy.
- Section 3 of the Library GPL lets a copy be used under the GPL (version 2 or a later one) instead,
  by changing the license notices in that copy. That has not been done here.

Retro Plus as a whole is distributed under GPL-3.0-or-later, and its complete source code, these
files included, is published with it (see `LICENSING.md` at the top of the repository).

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
