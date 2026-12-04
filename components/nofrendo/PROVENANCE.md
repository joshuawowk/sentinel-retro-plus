# Where this nofrendo comes from

nofrendo by Matthew Conte, with changes by Neil Stevens and others (see `CREDITS`), as changed
for retro-go by Alex Duchesne. Taken from retro-go (https://github.com/ducalex/retro-go), commit
`4ced120` (`retro-core/components/nofrendo`), on 2026-12-04. License: GNU Library General Public
License, version 2 (`COPYING`). Section 3 of that license lets a copy be used under the GNU
General Public License (version 2 or a later one) instead, which is how it can be part of Retro
Plus: the app as a whole is under GPL-3.0-or-later, and its complete source code is published with
it (see `LICENSING.md` at the top of the repository).

## Changed (each change is marked "Retro Plus" in the file)

- `nes/utils.h`: no retro-go system layer: logging with `printf`, and real CRC32 values (from
  `plus_util`) so that the game database can recognise games.
- `CMakeLists.txt`: written for this app.
- `docs/` is left out: other people's NES documents and test programs (`nes-test-roms-master.zip`),
  not needed to build and not ours to relicense. The tests use our own test program
  (`tools/testdata/nes_testrom.py`).
