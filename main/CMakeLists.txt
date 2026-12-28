# Every .c in main/ is part of the app: the player and one core_<id> file per system.
file(GLOB PLUS_SRCS "${CMAKE_CURRENT_LIST_DIR}/*.c")

idf_component_register(SRCS ${PLUS_SRCS}
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES sapp_core tab5_board plus_util nofrendo smsplus gwenesis esp_timer heap esp_mm
                                     esp_driver_ppa esp_driver_i2s sdmmc espressif__esp_codec_dev esp_app_format mbedtls)

# The emulation loop and the picture path run every frame: speed over size here.
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation)

# A failed card write is reported as failed (sd_write_check.c).
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=sdmmc_write_sectors" "-u __wrap_sdmmc_write_sectors")
