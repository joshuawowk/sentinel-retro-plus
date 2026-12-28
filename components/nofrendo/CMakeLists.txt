# nofrendo, retro-go's version (GPL-3.0; see COPYING, CREDITS and PROVENANCE.md). Built as retro-go builds it.
file(GLOB NOFRENDO_SRCS "${CMAKE_CURRENT_LIST_DIR}/*.c" "${CMAKE_CURRENT_LIST_DIR}/nes/*.c"
                        "${CMAKE_CURRENT_LIST_DIR}/mappers/*.c")
idf_component_register(SRCS ${NOFRENDO_SRCS} INCLUDE_DIRS "." PRIV_REQUIRES plus_util)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -fjump-tables -ftree-switch-conversion -Wno-array-bounds
                       -Wno-format -Wno-error -Wno-unused-variable -Wno-unused-but-set-variable)
