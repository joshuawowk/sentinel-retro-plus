# LCD-Game-Emulator by bzhxx (GPL-3.0-or-later), retro-go's snapshot; the Sharp SM5xx CPUs are
# from MAME (BSD-3-Clause). See PROVENANCE.md for what was changed.
file(GLOB LCD_GAME_SRCS "${CMAKE_CURRENT_LIST_DIR}/src/cpus/*.c" "${CMAKE_CURRENT_LIST_DIR}/src/gw_sys/*.c")
idf_component_register(SRCS ${LCD_GAME_SRCS}
                       INCLUDE_DIRS "src/cpus" "src/gw_sys")
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-error -Wno-unused-variable
                       -Wno-unused-but-set-variable -Wno-unused-function)
