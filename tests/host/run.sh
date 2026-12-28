#!/usr/bin/env bash
# Retro Plus: build and run the host tests (plain C, no ESP-IDF).
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
#   tests/host/run.sh [test ...]   tests: nes sms md m68k z80shim psg fm2612 leave bus sdwrite (default: all ten)
#
# nes, sms, md and m68k are functions below that build their own binary, plain and again under
# -fsanitize=address,undefined, and run both. Third-party code (components/nofrendo, smsplus apart
# from its Z80 adapter, gwenesis, Musashi) is compiled without -Werror; main/*.c, tests/host/*.c
# and the code written for Retro Plus (the Z80 adapter, plus_psg, fm2612's port, the Musashi glue)
# are compiled with -Wall -Wextra -Werror. z80shim, psg and fm2612 run the stand-alone scripts next
# to this one (z80shim.test.sh takes about a minute with the ZEXDOC exerciser).
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
CC=${CC:-gcc}
BUILD=${BUILD_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/retroplus-host.XXXXXX")}
mkdir -p "$BUILD"
JOBS=$(nproc 2>/dev/null || echo 2)

STRICT="-Wall -Wextra -Werror"
# third-party code may warn; GCC 14 makes these three errors by default, older ones warn
LOOSE="-w -Wno-error=incompatible-pointer-types -Wno-error=int-conversion -Wno-error=implicit-function-declaration"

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
              -I"$ROOT/components/smsplus/sound" -I"$ROOT/components/plus_psg" -I"$ROOT/components/plus_util")
    STRICT_SRC=("$ROOT/main/core_sms.c" "$ROOT/tests/host/test_sms.c" "$ROOT/components/plus_psg/sn76489.c")
    LOOSE_SRC=("$ROOT/components/plus_util/plus_util.c")
    # components/z80/z80.c is not listed: smsplus/cpu/z80.c includes it. The Z80 adapter and the
    # PSG are ours (strict); the rest of smsplus is retro-go's (loose).
    local f
    for f in "$ROOT"/components/smsplus/*.c "$ROOT"/components/smsplus/cpu/*.c "$ROOT"/components/smsplus/sound/*.c; do
        case "$f" in
            */smsplus/cpu/z80.c) STRICT_SRC+=("$f") ;;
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

test_md() {
    local G="$ROOT/components/gwenesis"
    INCLUDES=(-I"$ROOT/main" -I"$G" -I"$G/src/bus" -I"$G/src/io" -I"$G/src/savestate" -I"$G/src/sound"
              -I"$G/src/vdp" -I"$ROOT/components/musashi" -I"$ROOT/components/fm2612"
              -I"$ROOT/components/plus_psg" -I"$ROOT/components/plus_util")
    STRICT_SRC=("$ROOT/main/core_md.c" "$ROOT/tests/host/test_md.c" "$ROOT/components/fm2612/fm2612.c"
                "$ROOT/components/plus_psg/sn76489.c" "$ROOT/components/musashi/gwenesis_m68k.c")
    # components/z80/z80.c is not listed: gwenesis's src/sound/z80inst.c includes it
    LOOSE_SRC=("$G"/src/*/*.c "$ROOT/components/musashi/m68kcpu.c" "$ROOT/components/musashi/m68kops.c"
               "$ROOT/components/plus_util/plus_util.c")
    local flavour rc=0
    local flags=()
    for flavour in plain asan; do
        LOOSE_EXTRA=
        flags=(-DRETRO_GO=1)
        [ "$flavour" = asan ] && flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer)
        rm -rf "$BUILD/md-$flavour"
        compile_all "md-$flavour" "${flags[@]}" || return 1
        link_objs "md-$flavour" "$BUILD/test_md-$flavour" "${flags[@]}" || return 1
        echo "== md ($flavour)"
        "$BUILD/test_md-$flavour" "$ROOT" "$BUILD/md-$flavour-data" || rc=1
    done
    return $rc
}

test_m68k() {
    # Musashi itself (third party) is compiled without -Werror; its gwenesis glue and the test are
    # strict. The cores' generated sources are large: -O2 as for the other tests.
    INCLUDES=(-I"$ROOT/components/musashi" -I"$ROOT/components/gwenesis/src/savestate")
    STRICT_SRC=("$ROOT/components/musashi/gwenesis_m68k.c" "$ROOT/tests/host/test_m68k.c")
    LOOSE_SRC=("$ROOT/components/musashi/m68kcpu.c" "$ROOT/components/musashi/m68kops.c")
    local flavour rc=0
    local flags=()
    for flavour in plain asan; do
        LOOSE_EXTRA=
        flags=()
        [ "$flavour" = asan ] && flags=(-fsanitize=address,undefined -fno-omit-frame-pointer)
        rm -rf "$BUILD/m68k-$flavour"
        compile_all "m68k-$flavour" "${flags[@]}" || return 1
        link_objs "m68k-$flavour" "$BUILD/test_m68k-$flavour" "${flags[@]}" || return 1
        echo "== m68k ($flavour)"
        "$BUILD/test_m68k-$flavour" || rc=1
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

test_fm2612() {
    echo "== fm2612"
    sh "$ROOT/tests/host/fm2612.test.sh"
}

test_bus() {
    local flavour rc=0
    for flavour in "" "-fsanitize=address,undefined"; do
        "$CC" -std=gnu11 -O2 -g $STRICT $flavour -I"$ROOT/components/sapp_core/include" \
            "$ROOT/tests/host/test_sentinel_bus.c" -o "$BUILD/test_bus" && "$BUILD/test_bus" || rc=1
    done
    return $rc
}

test_sdwrite() {
    "$CC" -std=gnu11 -g $STRICT -fsanitize=address,undefined -I"$ROOT/tests/host/stub_sd" \
        "$ROOT/tests/host/test_sdwrite.c" "$ROOT/main/sd_write_check.c" -o "$BUILD/test_sdwrite" &&
        "$BUILD/test_sdwrite" || return 1
    "$CC" -std=gnu11 -g $STRICT -fsanitize=address,undefined -I"$ROOT/components/plus_util" \
        "$ROOT/tests/host/test_save.c" "$ROOT/components/plus_util/plus_util.c" -o "$BUILD/test_save" &&
        mkdir -p "$BUILD/save-data" && rm -f "$BUILD/save-data/"* && "$BUILD/test_save" "$BUILD/save-data"
}

test_leave() {
    local flavour rc=0
    for flavour in "" "-fsanitize=address,undefined"; do
        "$CC" -std=gnu11 -O2 -g $STRICT $flavour -I"$ROOT/components/sapp_core" -I"$ROOT/components/sapp_core/include" \
            "$ROOT/tests/host/test_sentinel_leave.c" -o "$BUILD/test_leave" && "$BUILD/test_leave" || rc=1
    done
    return $rc
}

TESTS=("$@")
[ ${#TESTS[@]} -gt 0 ] || TESTS=(nes sms md m68k z80shim psg fm2612 leave bus sdwrite)
status=0
for t in "${TESTS[@]}"; do
    case "$t" in
        nes) mkdir -p "$BUILD/nes-plain-data" "$BUILD/nes-asan-data"; test_nes || status=1 ;;
        sms) mkdir -p "$BUILD/sms-plain-data" "$BUILD/sms-asan-data"; test_sms || status=1 ;;
        z80shim) test_z80shim || status=1 ;;
        psg) test_psg || status=1 ;;
        md) mkdir -p "$BUILD/md-plain-data" "$BUILD/md-asan-data"; test_md || status=1 ;;
        m68k) test_m68k || status=1 ;;
        fm2612) test_fm2612 || status=1 ;;
        leave) test_leave || status=1 ;;
        bus) test_bus || status=1 ;;
        sdwrite) test_sdwrite || status=1 ;;
        *) echo "unknown test: $t" >&2; status=2 ;;
    esac
done
echo "build dir: $BUILD"
exit $status
