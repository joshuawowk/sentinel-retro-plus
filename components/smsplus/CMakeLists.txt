# SMS Plus, retro-go's version (GPL-2.0-or-later; see COPYING, CREDITS and PROVENANCE.md).
file(GLOB SMSPLUS_SRCS "${CMAKE_CURRENT_LIST_DIR}/*.c" "${CMAKE_CURRENT_LIST_DIR}/cpu/*.c"
                       "${CMAKE_CURRENT_LIST_DIR}/sound/*.c")
idf_component_register(SRCS ${SMSPLUS_SRCS} INCLUDE_DIRS "." "cpu" "sound" REQUIRES plus_psg PRIV_REQUIRES plus_util)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3 -fjump-tables -ftree-switch-conversion -Wno-error
                       -Wno-unused-variable -Wno-unused-but-set-variable)
