#!/usr/bin/env bash
# Retro Plus: build the app and write its two images (an ESP-IDF environment must be active).
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
#   build/sentinel-retro-plus.bin         the app alone: install it from the Sentinel launcher
#   build/sentinel-retro-plus-merged.bin  bootloader, partition table and app: flash it at 0x0
#
#   tools/package.sh [APP_DIR]
set -euo pipefail
cd "${1:-$(dirname "$0")/..}"
idf.py build
NAME=sentinel-retro-plus
OFFSET=$(awk -F, '!/^#/ && $2 ~ /app/ {gsub(/ /, "", $4); print $4; exit}' partitions.csv)
# esptool 5 (ESP-IDF 6) names its command merge-bin; esptool 4 names it merge_bin.
if python -m esptool version 2>/dev/null | grep -qE '(^| |v)5\.'; then
    python -m esptool --chip esp32p4 merge-bin -o "build/$NAME-merged.bin" --flash-mode qio \
        --flash-freq 80m --flash-size 16MB 0x2000 build/bootloader/bootloader.bin \
        0x8000 build/partition_table/partition-table.bin "$OFFSET" "build/$NAME.bin" >/dev/null
else
    esptool.py --chip esp32p4 merge_bin -o "build/$NAME-merged.bin" --flash_mode qio \
        --flash_freq 80m --flash_size 16MB 0x2000 build/bootloader/bootloader.bin \
        0x8000 build/partition_table/partition-table.bin "$OFFSET" "build/$NAME.bin" >/dev/null
fi
ls -l "build/$NAME.bin" "build/$NAME-merged.bin"
