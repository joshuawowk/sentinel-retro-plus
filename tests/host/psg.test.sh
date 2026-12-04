#!/bin/sh
# Retro Plus: host test for the SN76489 PSG emulation.
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

gcc -std=gnu11 -O2 -Wall -Wextra -I"$ROOT/components/smsplus/sound" \
    "$ROOT/tests/host/test_psg.c" "$ROOT/components/smsplus/sound/sn76489.c" \
    -lm -o "$OUT/test_psg"
"$OUT/test_psg"
