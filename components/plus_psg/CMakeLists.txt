# Retro Plus: the SN76489 PSG (GPL-2.0-or-later), shared by the Master System core (smsplus) and the
# Genesis core (gwenesis).
idf_component_register(SRCS "sn76489.c" INCLUDE_DIRS ".")
target_compile_options(${COMPONENT_LIB} PRIVATE -O3)
