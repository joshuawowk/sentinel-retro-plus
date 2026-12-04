# Vendored: Tab5 board support (MIT)

Copied from [sentinel-components](https://github.com/joshuawowk/sentinel-components) at commit
`6a4aaa5` (2026-12-02), the last commit of that repository under the MIT license; see
`../LICENSE-sentinel-components.txt`. This directory stays under the MIT license, changes included.

Changes here since the copy:

- `keyboard.c`: the keyboard is detected with register reads only (no `i2c_master_probe()`, which
  faults in the I2C interrupt right after a failed read on ESP-IDF 5.4 and 6.1), and the bus scan
  writes once before it probes.
- `keyboard.c`, `include/board.h`: raw mode (the keyboard's mode 0, register 0x20), so that keys
  held together all count in games: `board_kbd_set_raw()`, `board_kbd_get_key()`,
  `board_kbd_inject_key()`, `board_kbd_usage()`.
- `display.c`: builds on ESP-IDF 6.1 as well as 5.4.1 (`in_color_format` and
  `esp_lcd_dpi_panel_enable_dma2d()` on 6.x).
