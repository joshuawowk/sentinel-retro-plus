# Every .c in main/ is part of the app: the player and one core_<id> file per system.
file(GLOB PLUS_SRCS "${CMAKE_CURRENT_LIST_DIR}/*.c")

idf_component_register(SRCS ${PLUS_SRCS}
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES sapp_core tab5_board plus_util nofrendo smsplus gwenesis pce_fast esp_timer heap esp_mm
                                     esp_driver_ppa esp_driver_i2s espressif__esp_codec_dev esp_app_format mbedtls)

# The emulation loop and the picture path run every frame: speed over size here.
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation)
