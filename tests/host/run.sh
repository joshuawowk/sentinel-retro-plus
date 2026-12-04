#!/usr/bin/env bash
# Retro Plus: build and run the host tests (plain C, no ESP-IDF).
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
#   tests/host/run.sh [test ...]       tests: nes sms z80shim psg (default: all four)
#
# nes and sms are functions below that build their own binary, plain and again under
# -fsanitize=address,undefined, and run both. Third-party code (components/nofrendo, smsplus apart
# from its Z80 adapter and PSG) is compiled without -Werror; main/*.c, tests/host/*.c and those two
# smsplus files are compiled with -Wall -Wextra -Werror. z80shim and psg run the stand-alone scripts next to this one
# (z80shim.test.sh takes about a minute with the ZEXDOC exerciser).
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
CC=${CC:-gcc}
BUILD=${BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/retroplus-host.XXXXXX")}
mkdir -p "$BUILD"
JOBS=$(nproc 2>/dev/null || echo 2)

STRICT="-Wall -Wextra -Werror"
LOOSE="-w"      # third-party code may warn

# compile_all FLAVOUR EXTRA_FLAGS... : objects for the files in $STRICT_SRC and $LOOSE_SRC go to
# $BUILD/FLAVOUR/, one per source, built in parallel
compile_all() {
    local flavour=$1; shift
    local extra=("$@")
    local objdir="$BUILD/$flavour"
    mkdir -p "$objdir"
    local pids=() src obj
    for src in "${STRICT_SRC[@]}" "${LOOSE_SRC[@]}"; do
        obj="$objdir/$(echo "${src#"$ROOT"/}" | tr '/' '_').o"
        local warn="$LOOSE ${LOOSE_EXTRA:-}"
        case " ${STRICT_SRC[*]} " in *" $src "*) warn=$STRICT ;; esac
        if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then
            while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do sleep 0.05; done
            "$CC" -std=gnu11 -O2 -g "${extra[@]}" $warn "${INCLUDES[@]}" -c "$src" -o "$obj" &
        fi
    done
    wait $(jobs -rp) 2>/dev/null || true
    # `wait` of background jobs does not report failures reliably: check every object exists
    for src in "${STRICT_SRC[@]}" "${LOOSE_SRC[@]}"; do
        obj="$objdir/$(echo "${src#"$ROOT"/}" | tr '/' '_').o"
        [ -f "$obj" ] || { echo "build failed: $src" >&2; return 1; }
    done
}

link_objs() {   # link_objs FLAVOUR OUT EXTRA_FLAGS...
    local flavour=$1 out=$2; shift 2
    "$CC" "$@" "$BUILD/$flavour"/*.o -o "$out" -lm
}

test_nes() {
    INCLUDES=(-I"$ROOT/main" -I"$ROOT/components/nofrendo" -I"$ROOT/components/plus_util")
    STRICT_SRC=("$ROOT/main/core_nes.c" "$ROOT/tests/host/test_nes.c")
    LOOSE_SRC=("$ROOT"/components/nofrendo/nes/*.c "$ROOT"/components/nofrendo/mappers/*.c
               "$ROOT"/components/nofrendo/*.c "$ROOT/components/plus_util/plus_util.c")
    local flavour rc=0
    local flags=()
    for flavour in plain asan; do
        LOOSE_EXTRA=
        flags=()
        if [ "$flavour" = asan ]; then
            flags=(-fsanitize=address,undefined -fno-omit-frame-pointer)
            # nofrendo's CPU reads 16-bit operands through a misaligned uint16 pointer (cpu.c,
            # PAGE_READWORD): harmless on x86, reported by UBSan on every operand fetch. Leave that
            # one check off for the third-party code so the rest stays visible.
            LOOSE_EXTRA=-fno-sanitize=alignment
        fi
        rm -rf "$BUILD/nes-$flavour"
        compile_all "nes-$flavour" "${flags[@]}" || return 1
        link_objs "nes-$flavour" "$BUILD/test_nes-$flavour" "${flags[@]}" || return 1
        echo "== nes ($flavour)"
        "$BUILD/test_nes-$flavour" "$ROOT" "$BUILD/nes-$flavour-data" || rc=1
    done
    return $rc
}

test_sms() {
    INCLUDES=(-I"$ROOT/main" -I"$ROOT/components/smsplus" -I"$ROOT/components/smsplus/cpu"
              -I"$ROOT/components/smsplus/sound" -I"$ROOT/components/plus_util")
    STRICT_SRC=("$ROOT/main/core_sms.c" "$ROOT/tests/host/test_sms.c")
    LOOSE_SRC=("$ROOT/components/plus_util/plus_util.c")
    # components/z80/z80.c is not listed: smsplus/cpu/z80.c includes it. The Z80 adapter and the
    # PSG are ours (strict); the rest of smsplus is retro-go's (loose).
    local f
    for f in "$ROOT"/components/smsplus/*.c "$ROOT"/components/smsplus/cpu/*.c "$ROOT"/components/smsplus/sound/*.c; do
        case "$f" in
            */smsplus/cpu/z80.c|*/smsplus/sound/sn76489.c) STRICT_SRC+=("$f") ;;
            *) LOOSE_SRC+=("$f") ;;
        esac
    done
    local flavour rc=0
    local flags=()
    for flavour in plain asan; do
        LOOSE_EXTRA=
        flags=()
        if [ "$flavour" = asan ]; then
            flags=(-fsanitize=address,undefined -fno-omit-frame-pointer)
            # smsplus's renderer reads and writes 16- and 32-bit values through pointers into byte
            # arrays (render.c: tile_get, render_bg_sms): harmless on x86 and on the ESP32-P4, reported
            # by UBSan on every tile. Leave that one check off for the third-party code.
            LOOSE_EXTRA=-fno-sanitize=alignment
        fi
        rm -rf "$BUILD/sms-$flavour"
        compile_all "sms-$flavour" "${flags[@]}" || return 1
        link_objs "sms-$flavour" "$BUILD/test_sms-$flavour" "${flags[@]}" || return 1
        echo "== sms ($flavour)"
        "$BUILD/test_sms-$flavour" "$ROOT" "$BUILD/sms-$flavour-data" || rc=1
    done
    return $rc
}

test_z80shim() {
    echo "== z80shim"
    sh "$ROOT/tests/host/z80shim.test.sh"
}

test_psg() {
    echo "== psg"
    sh "$ROOT/tests/host/psg.test.sh"
}

TESTS=("$@")
[ ${#TESTS[@]} -gt 0 ] || TESTS=(nes sms z80shim psg)
status=0
for t in "${TESTS[@]}"; do
    case "$t" in
        nes) mkdir -p "$BUILD/nes-plain-data" "$BUILD/nes-asan-data"; test_nes || status=1 ;;
        sms) mkdir -p "$BUILD/sms-plain-data" "$BUILD/sms-asan-data"; test_sms || status=1 ;;
        z80shim) test_z80shim || status=1 ;;
        psg) test_psg || status=1 ;;
        *) echo "unknown test: $t" >&2; status=2 ;;
    esac
done
echo "build dir: $BUILD"
exit $status
