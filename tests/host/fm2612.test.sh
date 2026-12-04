#!/bin/sh
# Retro Plus: host test for the YM2612 FM sound chip, plain and under ASan/UBSan.
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

INC="-I$ROOT/components/fm2612 -I$ROOT/components/gwenesis/src/bus -I$ROOT/components/gwenesis/src/savestate"
for flavour in plain asan; do
    flags=""
    [ "$flavour" = asan ] && flags="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all"
    gcc -std=gnu11 -O2 -Wall -Wextra -Werror $flags $INC \
        "$ROOT/tests/host/test_fm2612.c" "$ROOT/components/fm2612/fm2612.c" -lm -o "$OUT/test_fm2612-$flavour"
    echo "-- $flavour"
    "$OUT/test_fm2612-$flavour"
done
