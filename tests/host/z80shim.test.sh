#!/bin/sh
# Retro Plus: host test for the smsplus Z80 adapter, including ZEXDOC.
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The exerciser binaries are third-party and not committed; they are read
# from the local superzazu/z80 checkout below.
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
ROMS=/home/claude/ext/superzazu_z80/roms
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

gcc -std=gnu11 -O2 -Wall -Wextra -I"$ROOT/components/smsplus/cpu" \
    "$ROOT/tests/host/test_z80shim.c" "$ROOT/components/smsplus/cpu/z80.c" \
    -o "$OUT/test_z80shim"

if [ ! -f "$ROMS/zexdoc.cim" ] || [ ! -f "$ROMS/prelim.com" ]; then
  "$OUT/test_z80shim"
  echo "SKIP: ZEXDOC not run, $ROMS not found"
  exit 0
fi
"$OUT/test_z80shim" "$ROMS"
