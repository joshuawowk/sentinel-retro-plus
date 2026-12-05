# Retro Plus: where the work stands

State on 2026-12-05. Each section belongs to one piece of work. Update your own section and
leave the others as they are.

## Released

- **v0.1.0** (2026-12-04): NES, Master System and Game Gear.
- **v0.2.0** (2026-12-04): Genesis. The guide is [docs/cores/md.md](docs/cores/md.md).
- Since v0.2.0, on `main`: release notes with absolute links (#5), the app image signed with the
  Sentinel app key (#6), and third-party notices published with each release (#7).

Other branches that are open now (`claude/game-and-watch`, `claude/pce`) belong to the Game &
Watch and PC Engine work. Their own sections say where they stand.

## Genesis extras (paused 2026-12-04, not started in code)

Four optional follow-ups to v0.2.0: shadow/highlight drawing, the six-button controller, save
states, and drawing the picture on the P4's second core for heavy games. The design below was
settled after reading the code. No code has been written yet and there is no branch. The host
tests (`tests/host/run.sh md`) passed 69 of 69 on `main` on 2026-12-04.

Suggested order: the second-core drawing first, because it changes the same files as
shadow/highlight. Then shadow/highlight, the six-button controller, save states, and the tests and
docs for each.

### Picture drawn on the second core

Today the main core runs the 68000, the Z80 and the video chip's line drawing (about 14 ms of the
16.7 ms frame: 68000 4.8, Z80 3.7, drawing 5.3). The other core already makes the sound and turns
the picture into RGB565.

- **Write log.** While a frame is emulated, `gwenesis_vdp_mem.c` records every change the drawing
  depends on as one 32-bit entry: a VRAM byte, a CRAM word, a VSRAM word, a register, plus a line
  marker whenever `scan_line` changes. The places to hook are `gwenesis_vdp_vram_write`, the CRAM
  and VSRAM stores (DMA fill and 68000 DMA too) and `gwenesis_vdp_register_w`. Use two logs, one
  filling and one being drawn, in PSRAM, about 256K entries each. If a log fills up, copy the whole
  video state at the end of that frame and draw that frame from the copy.
- **The drawing's own copy of the video state.** At the top of `gwenesis_vdp_gfx.c`, rename what
  the drawing reads with `#define`s (`VRAM`, `VSRAM`, `gwenesis_vdp_regs`, `SAT_CACHE`,
  `screen_width`, `screen_height`, `sprite_overflow`), so the drawing reads its copy while the
  main core changes the real state. Live VRAM can move to PSRAM. The drawing's copy goes in
  internal RAM. `mode_pal` is emulation state and must stay out of `gwenesis_vdp_render_config`.
- **Replay.** For each frame: `render_config`, then for each line N apply the entries marked up
  to line N and draw line N, then apply the rest (vertical blank). Turn each line into RGB565
  straight away with the palette as it is on that line. This also fixes what md.md lists as a
  limit (a colour change partway down the screen), and the two 8-bit picture buffers go away.
- **Who replays.** `post_frame()` replays a frame that is not drawn, and `frame()` replays and
  draws a drawn one. `run_frame()` first catches up any older log nobody took, because the host
  tests do not call `frame()` after every frame. Copy the whole state to the drawing's copy on
  open, on reset and after loading a state.
- **Sprite overflow flag.** The status register's overflow bit can come from the last frame the
  other core finished drawing. It is sticky today anyway.
- **Maybe.** In `play.c`, hand the picture to the PPA before `post_frame()`, so the PPA scales
  while the sound is made.

### Shadow/highlight

Rules from Charles MacDonald's VDP document (genvdp.txt) and the rasterscroll.com guide:

- A pixel is at normal brightness when the plane A or plane B tile there has the priority bit,
  even where that tile is transparent. Otherwise it is shadowed, the backdrop too.
- A low-priority sprite pixel takes that brightness. A high-priority sprite pixel is normal.
  Colours 0x0E, 0x1E and 0x2E of a sprite are always normal.
- Sprite colours 0x3E and 0x3F are not drawn. 0x3E raises the pixel under it one step (shadow to
  normal, normal to highlight); 0x3F shadows it. They act only where the sprite would win on
  priority. An operator pixel still hides the sprites behind it.

How to do it: the drawing writes the final pixel as brightness in bits 7-6 (0 normal, 1 shadow,
2 highlight) and the colour in bits 5-0. The palette has four quarters: normal, shadow
(normal >> 1), highlight ((normal >> 1) | 0x8410), normal. Without shadow/highlight the drawn
line must be masked with 0x3F, because the planes and sprites leave flags in bits 7-6. Mask
register 7 (backdrop) with 0x3F as well. To keep the priority of transparent tile pixels, set
bit 0x40 on plane pixels, only in shadow/highlight mode, where sprites go to their own buffer. A
low-priority plane A pixel must keep that bit when it is drawn over a marked pixel. Give
`draw_line_b` and `draw_line_aw` a constant flag, so the normal mode stays as fast as it is.

### Six-button controller

- `gwenesis_io.c`: count TH changes. Reset the count after about 1.5 ms without a change, and at
  the start of each frame. On the third TH low, return Start, A and four zeros. On the fourth TH
  high, return C, B, Mode, X, Y, Z. On the fourth TH low, return Start, A and four ones. Bits are
  0 when held.
- Keys: X, Y, Z on A, S, D (and U, I, O); Mode on Space (`PAD_SELECT`). New `PAD_X`, `PAD_Y`,
  `PAD_Z` bits in `plus_core.h`, the `plus pad` command and the touch controls (a row of X, Y, Z
  above A, B, C).
- A few games misbehave with a six-button pad. A pause-menu choice per game (six or three
  buttons, six by default) is the usual remedy.

### Save states

- gwenesis calls `saveGwenesisStateOpenForWrite/Read`, `Set`, `Get`, `SetBuffer` and `GetBuffer`.
  `core_md.c` only has empty versions today. Write a file of tagged records with a version and
  the ROM's CRC.
- The parts' own save and load functions already exist (Musashi glue, fm2612, z80inst, sn76489,
  bus, io, vdp_mem). Add the save RAM, the save RAM switch and the six-button count.
- Save only between frames, with no frame waiting for the other core (as in the pause menu).
  After loading: copy the video state to the drawing's copy, and drop any waiting sound or
  drawing work.
- One slot, `saves/<game>.state`. Pause menu: Save state (stay in the menu and say "State saved")
  and Load state (go back to the game). Refuse a state made by another game, or a damaged one.

### Tests to add

- `tools/testdata/md_testrom.py`:
  - `--shi` turns shadow/highlight on. The existing sprite 3 (palette 3, tile 11) then contains
    both operator colours. Add a low-priority operator sprite over plane B's priority checker,
    and a palette 1 sprite with colour 14.
  - `--six` reads the six-button protocol and shows X, Y, Z, Mode and "six-button found" as
    sprites.
  - `--raster` adds a line interrupt after line 120 (register 10 = 120) that sets plane B's
    horizontal scroll to hs + 64 and its vertical scroll to vs + 16, and changes CRAM entry 0. The
    frame interrupt puts them back. A second interrupt at line 241 never comes, because
    vertical blank reloads the counter.
- `tests/host/test_md.c`: the model for each, a save and load round trip (picture, sound, the save
  RAM counter going back), and the refusals.
- `tests/device/test_plus.sh`: the pause-menu items, the new keys, and the speed of the busy test
  program (main core time before and after).
