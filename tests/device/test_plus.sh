#!/usr/bin/env bash
# Retro Plus: end-to-end test on a Tab5 plugged into this Linux PC (USB-C), with an SD card.
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Installs and starts the build through the Sentinel launcher, copies this repository's own test
# games (tools/testdata/; no one else's game or BIOS) to the card, and checks each system: the
# picture, speed, sound, keys (two held together), touch controls, the pause menu, reset, quit,
# battery saves and the errors for bad files. Screenshots go to $OUT; the test files are deleted
# from the card at the end. The keyboard checks run only with the Tab5 Keyboard attached.
#
#   tests/device/test_plus.sh [build/sentinel-retro-plus.bin]
#
# Needs Sentinel KVM's development tools (devrun.py, sappctl.py) in $KVM_TOOLS (default
# ~/Repos/sentinel-kvm/tools). With more than one Espressif board on USB, set SENTINEL_PORT and
# SAPP_PORT to the Tab5's /dev/serial/by-id path; TAB5_LOCK names the lock file for that Tab5.
set -u
cd "$(dirname "$0")/../.."
KVM_TOOLS=${KVM_TOOLS:-$HOME/Repos/sentinel-kvm/tools}
BIN=${1:-build/sentinel-retro-plus.bin}
OUT=${OUT:-/tmp/retro-plus-test}
rm -rf "$OUT"; mkdir -p "$OUT/data"
python3 -I tools/testdata/nes_testrom.py -o "$OUT/data/plus_test.nes" >/dev/null || exit 1
python3 -I tools/testdata/nes_testrom.py --battery -o "$OUT/data/plus_batt.nes" >/dev/null || exit 1
python3 -I tools/testdata/sms_testrom.py -o "$OUT/data/plus_test.sms" >/dev/null || exit 1
python3 -I tools/testdata/sms_testrom.py --battery -o "$OUT/data/plus_batt.sms" >/dev/null || exit 1
python3 -I tools/testdata/sms_testrom.py --gg -o "$OUT/data/plus_test.gg" >/dev/null || exit 1
python3 -I tools/testdata/md_testrom.py -o "$OUT/data/plus_test.md" >/dev/null || exit 1
python3 -I tools/testdata/md_testrom.py --battery -o "$OUT/data/plus_batt.md" >/dev/null || exit 1
# Bad files: random bytes, and an iNES header naming a mapper the core does not have (255)
head -c 40976 /dev/urandom > "$OUT/data/plus_bad.nes"
python3 -I -c 'import sys; open(sys.argv[1], "wb").write(b"NES\x1a\x02\x01\xf0\xf0" + bytes(8) + bytes(40960))' \
    "$OUT/data/plus_mapper.nes"
export KVM_TOOLS OUT

exec python3 "$KVM_TOOLS/devrun.py" "$BIN" "Retro Plus" -- bash -c '
set -u
C="python3 $KVM_TOOLS/sappctl.py"
PUT="python3 tests/device/sdput.py"
D=/sdcard/retro
R=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; R=1; }
skip() { echo "SKIP $1"; }
field() { echo "$1" | tr " " "\n" | sed -n "s/^$2=//p" | head -1; }
ask() { # one console reply; asked again once if the console did not answer
    local o; o=$($C cmd plus "$1" 2>&1 | tail -1)
    case "$o" in err:*) sleep 0.5; o=$($C cmd plus "$1" 2>&1 | tail -1) ;; esac
    echo "$o"
}
status() { ask status; }
perf() { ask perf; }
pic() { $C cmd plus pic 2>&1 | tail -1 | sed -n "s/.*pic=//p"; }
shot() { $C shot "$OUT/$1.png" >/dev/null 2>&1 || echo "INFO screenshot $1 failed"; }
gt() { [ -n "$1" ] && [ -n "$2" ] && awk -v a="$1" -v b="$2" "BEGIN{exit !(a+0>b+0)}"; }
pct() { awk -v f="$(field "$1" frames)" -v p="$2" "BEGIN{print int(f*p/100)}"; }   # perf line, percent of its frames
wait_for() { # field, wanted value, seconds
    for _ in $(seq 1 $(( $3 * 4 ))); do [ "$(field "$(status)" "$1")" = "$2" ] && return 0; sleep 0.25; done
    return 1
}
check() { # label, pattern, command words...
    local label=$1 pat=$2; shift 2
    local out; out=$($C cmd -- "$@" 2>&1)
    if echo "$out" | grep -q -- "$pat"; then pass "$label"; else fail "$label"; echo "$out" | tail -2; fi
}
key() { $C cmd plus rawkey "$@" >/dev/null 2>&1; }    # row col down|up|ms
# Tab5 Keyboard matrix places
K_ESC="0 0"; K_X="4 3"; K_Z="4 2"; K_C="4 4"; K_UP="3 11"; K_RIGHT="4 12"; K_DOWN="4 11"; K_ENTER="3 13"

$C wait 30 >/dev/null || { echo "FAIL the app does not answer"; exit 1; }
CL=$($C cmd crashlog 2>&1)
echo "$CL" | grep -q "no crash kept" || { echo "$CL" | tail -3 | sed "s/^/INFO earlier crash: /"; $C cmd crashlog clear >/dev/null; }
S=$(status); echo "INFO $S"
[ "$(field "$S" sd)" = 1 ] && pass "SD card mounted" || { fail "SD card mounted"; exit 1; }
[ "$(field "$S" audio)" = 1 ] && pass "sound chip ready" || fail "sound chip ready"
KBD=$(field "$S" kbd)
[ "$KBD" = 1 ] || skip "keyboard checks: no Tab5 Keyboard attached"
[ "$(field "$S" screen)" = home ] && pass "home screen" || fail "home screen ($S)"
shot 00-home

# ---- copy the test games
$PUT "$OUT/data/plus_test.nes" $D/nes/plus_test.nes "$OUT/data/plus_batt.nes" $D/nes/plus_batt.nes \
     "$OUT/data/plus_bad.nes" $D/nes/plus_bad.nes "$OUT/data/plus_mapper.nes" $D/nes/plus_mapper.nes \
     || fail "copy the NES test games"
$PUT --delete $D/nes/saves/plus_batt.sav

# ---- menus: into the NES list and back, with menu keys
$C cmd plus nav ok >/dev/null; sleep 1        # the first row is NES
S=$(status)
[ "$(field "$S" screen)" = list:nes ] && pass "NES game list opens" || fail "NES game list opens ($S)"
gt "$(field "$S" count)" 3 && pass "NES games listed ($(field "$S" count))" || fail "NES games listed ($S)"
shot 01-nes-list
$C cmd plus nav back >/dev/null; sleep 1
[ "$(field "$(status)" screen)" = home ] && pass "back to the home screen" || fail "back to the home screen"

# ---- NES
check "open a NES game" "^ok: opening" plus open $D/nes/plus_test.nes
wait_for state playing 10 && pass "NES playing" || { fail "NES playing"; status; }
sleep 3
S=$(status); P=$(perf); echo "INFO nes: $S"; echo "INFO nes: $P"
FPS=$(field "$S" fps); EU=$(field "$P" emu_us)
gt "$FPS" 59 && pass "NES at full speed ($FPS fps)" || fail "NES at full speed ($FPS fps)"
gt 14000 "$EU" && pass "a NES frame emulated in under 14 ms of 16.6 (emu_us=$EU)" || fail "NES frame time (emu_us=$EU)"
[ "$(field "$P" video_failed)" = 0 ] && pass "every picture through the accelerator" || fail "pictures failed ($P)"
gt "$(field "$P" shown)" "$(pct "$P" 90)" && pass "NES shows its frames" \
    || fail "NES shows its frames ($P)"
[ "$(field "$P" scale)" = 3.1875 ] && pass "picture scaled 3 3/16 to fill the height" || fail "picture scale ($P)"
gt "$(field "$P" audio_us)" 0 && pass "sound written to the speaker (paces the game)" || fail "sound written ($P)"
[ "$KBD" != 1 ] || { [ "$(field "$S" raw)" = 1 ] && pass "keyboard in raw mode in a game" || fail "keyboard raw mode ($S)"; }
shot 10-nes
P0=$(pic); sleep 0.5; P1=$(pic)
[ -n "$P0" ] && [ "$P0" = "$P1" ] && pass "picture steady without input" || fail "picture steady ($P0 $P1)"
# A (key X) changes the palette while held; with Right (scrolls) held too
key $K_X down; key $K_RIGHT down; sleep 0.4
P=$(perf); PA=$(pic)
[ "$(field "$P" keys)" = 0x18 ] && pass "two keys held together (A + Right)" || fail "two keys held together ($P)"
[ "$PA" != "$P0" ] && pass "keys change the picture" || fail "keys change the picture"
# Right scrolls one pixel a frame; the background repeats every 32 pixels, so look three times
S1=$(pic); sleep 0.15; S2=$(pic); sleep 0.15; S3=$(pic)
[ "$(printf "%s\n" "$S1" "$S2" "$S3" | sort -u | wc -l)" -ge 2 ] && pass "Right scrolls the picture" \
    || fail "Right scrolls the picture ($S1 $S2 $S3)"
key $K_RIGHT up; key $K_X up; sleep 0.3
[ "$(field "$(perf)" keys)" = 0x00 ] && pass "keys released" || fail "keys released"
shot 11-nes-scrolled
# touch: the A button
CT=$($C cmd plus controls 2>&1 | tail -1); echo "INFO $CT"
A=$(field "$CT" a)
$C cmd plus tap ${A%,*} ${A#*,} 1500 >/dev/null; sleep 0.5
P=$(perf)
[ "$(field "$P" pad)" = 0x10 ] && [ "$(field "$P" src)" = touch ] && pass "touch A button" || fail "touch A button ($P)"
sleep 1.2
# the pause menu, from Esc on the keyboard or the console
if [ "$KBD" = 1 ]; then key $K_ESC 100; else $C cmd plus menu >/dev/null; fi
wait_for state paused 5 && pass "pause menu opens" || fail "pause menu opens"
S=$(status)
[ "$(field "$S" screen)" = pause ] && pass "pause menu shown" || fail "pause menu shown ($S)"
[ "$KBD" != 1 ] || { [ "$(field "$S" raw)" = 0 ] && pass "keyboard back in menu mode" || fail "keyboard menu mode ($S)"; }
shot 12-nes-pause
$C cmd plus nav ok >/dev/null       # Resume is first
wait_for state playing 5 && pass "resume" || fail "resume"
$C cmd plus menu >/dev/null; wait_for state paused 5
$C cmd plus nav down >/dev/null; sleep 0.3; $C cmd plus nav ok >/dev/null   # Reset
wait_for state playing 5 && pass "reset from the pause menu" || fail "reset from the pause menu"
sleep 1; PR=$(pic)
[ "$PR" = "$P0" ] && pass "reset shows the first picture again" || fail "reset shows the first picture ($PR $P0)"
check "quit" "^ok: quit" plus quit
wait_for state menu 5 && pass "back to the menus" || fail "back to the menus"

# battery save: Start twice raises the byte at $6000, kept on the card
check "open the battery game" "^ok: opening" plus open $D/nes/plus_batt.nes
wait_for state playing 10; sleep 1
B0=$(pic)
$C cmd plus pad start 200 >/dev/null; sleep 0.5; $C cmd plus pad start 200 >/dev/null; sleep 0.5
B2=$(pic)
[ "$B2" != "$B0" ] && pass "Start changes the saved byte" || fail "Start changes the saved byte"
$C cmd plus quit >/dev/null; wait_for state menu 5
check "battery save written" "size=8192" plus file $D/nes/saves/plus_batt.sav sum
$C cmd plus open $D/nes/plus_batt.nes >/dev/null; wait_for state playing 10; sleep 1
[ "$(pic)" = "$B2" ] && pass "battery save loaded again" || fail "battery save loaded again"
shot 13-nes-battery
$C cmd plus quit >/dev/null; wait_for state menu 5

# errors
$C cmd plus open $D/nes/plus_bad.nes >/dev/null; sleep 1.5; S=$(status)
[ "$(field "$S" screen)" = message ] && echo "$S" | grep -q "Not a NES game" && pass "bad file: clear message" \
    || fail "bad file: clear message ($S)"
shot 14-nes-bad
$C cmd plus nav ok >/dev/null; sleep 0.5
$C cmd plus open $D/nes/plus_mapper.nes >/dev/null; sleep 1.5; S=$(status)
[ "$(field "$S" screen)" = message ] && echo "$S" | grep -qi "mapper" && pass "unsupported mapper: clear message" \
    || fail "unsupported mapper: clear message ($S)"
$C cmd plus nav ok >/dev/null; sleep 0.5

# ---- Master System and Game Gear
for t in sms gg; do
    $PUT "$OUT/data/plus_test.$t" $D/$t/plus_test.$t || { fail "copy the $t test ROM"; continue; }
    check "open the $t test ROM" "^ok: opening" plus open $D/$t/plus_test.$t
    wait_for state playing 10 && pass "$t playing" || { fail "$t playing"; status; continue; }
    sleep 3; S=$(status); P=$(perf); echo "INFO $t: $S"; echo "INFO $t: $P"
    FPS=$(field "$S" fps); EU=$(field "$P" emu_us)
    gt "$FPS" 59 && pass "$t at full speed ($FPS fps)" || fail "$t at full speed ($FPS fps)"
    gt 14000 "$EU" && pass "$t frame emulated in under 14 ms of 16.7 (emu_us=$EU)" || fail "$t frame time (emu_us=$EU)"
    [ "$(field "$P" video_failed)" = 0 ] && pass "$t pictures through the accelerator" || fail "$t pictures ($P)"
    gt "$(field "$P" shown)" "$(pct "$P" 90)" && pass "$t shows its frames" \
        || fail "$t shows its frames ($P)"
    shot 20-$t
    Q0=$(pic); key $K_X down; sleep 0.4; Q1=$(pic); key $K_X up; sleep 0.4; Q2=$(pic)
    [ -n "$Q0" ] && [ "$Q1" != "$Q0" ] && pass "$t: button 2 (key X) changes the picture" || fail "$t: button 2 ($Q0 $Q1)"
    [ "$Q2" = "$Q0" ] && pass "$t: releasing it restores the picture" || fail "$t: release ($Q0 $Q2)"
    # Start: the Pause button of the Master System (an interrupt), or the Start button of the Game Gear
    $C cmd plus pad start 150 >/dev/null; sleep 0.5; Q3=$(pic)
    [ "$Q3" != "$Q0" ] && pass "$t: Start reaches the game" || fail "$t: Start reaches the game"
    shot 21-$t-start
    $C cmd plus pad start 150 >/dev/null; sleep 0.5
    [ "$(pic)" = "$Q0" ] && pass "$t: Start again turns it back" || fail "$t: Start again"
    $C cmd plus pad right 250 >/dev/null; sleep 0.6; Q4=$(pic)   # 15 frames: not a multiple of 32
    [ "$Q4" != "$Q0" ] && pass "$t: the d-pad scrolls the picture" || fail "$t: d-pad"
    $C cmd plus reset >/dev/null; sleep 1
    [ "$(pic)" = "$Q0" ] && pass "$t: reset" || fail "$t: reset"
    $C cmd plus quit >/dev/null; wait_for state menu 5 && pass "quit $t" || fail "quit $t"
done
# cartridge RAM: button 1 counts at $8000
$PUT "$OUT/data/plus_batt.sms" $D/sms/plus_batt.sms && $PUT --delete $D/sms/saves/plus_batt.sav
$C cmd plus open $D/sms/plus_batt.sms >/dev/null; wait_for state playing 10; sleep 1
M0=$(pic)
$C cmd plus pad b 200 >/dev/null; sleep 0.5; $C cmd plus pad b 200 >/dev/null; sleep 0.5
M2=$(pic)
[ "$M2" != "$M0" ] && pass "sms: button 1 changes the cartridge RAM" || fail "sms: button 1 changes the cartridge RAM"
$C cmd plus quit >/dev/null; wait_for state menu 5
check "sms cartridge RAM saved" "size=32768" plus file $D/sms/saves/plus_batt.sav sum
$C cmd plus open $D/sms/plus_batt.sms >/dev/null; wait_for state playing 10; sleep 1
[ "$(pic)" = "$M2" ] && pass "sms cartridge RAM loaded again" || fail "sms cartridge RAM loaded again"
$C cmd plus quit >/dev/null; wait_for state menu 5
head -c 100 /dev/zero > "$OUT/data/tiny.sms"
$PUT "$OUT/data/tiny.sms" $D/sms/plus_tiny.sms
$C cmd plus open $D/sms/plus_tiny.sms >/dev/null; sleep 1.5; S=$(status)
[ "$(field "$S" screen)" = message ] && echo "$S" | grep -q "Not a Master System" && pass "sms: a bad file gets a clear message" \
    || fail "sms: a bad file gets a clear message ($S)"
$C cmd plus nav ok >/dev/null; sleep 0.5

# ---- Genesis (our own 68000 + Z80 test cartridge, tools/testdata/md_testrom.py)
$PUT "$OUT/data/plus_test.md" $D/md/plus_test.md "$OUT/data/plus_batt.md" $D/md/plus_batt.md \
    || fail "copy the Genesis test games"
$PUT --delete $D/md/saves/plus_batt.sav
check "open the Genesis test game" "^ok: opening" plus open $D/md/plus_test.md
if wait_for state playing 10; then
    pass "Genesis playing"
    sleep 4; S=$(status); P=$(perf); echo "INFO md: $S"; echo "INFO md: $P"
    FPS=$(field "$S" fps); EU=$(field "$P" emu_us)
    gt "$FPS" 59 && pass "Genesis at full speed ($FPS fps)" || fail "Genesis at full speed ($FPS fps)"
    [ "$(field "$P" video_failed)" = 0 ] && pass "Genesis pictures through the accelerator" || fail "Genesis pictures ($P)"
    # The test game keeps the 68000 and the Z80 busy, as games do: about 14 ms of the 16.7 on the
    # main core (2026-12-04); the sound and the colour conversion run on the other core
    gt 16000 "$EU" && pass "a Genesis frame emulated in under 16 ms (emu_us=$EU)" || fail "Genesis frame time ($P)"
    gt "$(field "$P" shown)" "$(pct "$P" 85)" && pass "Genesis shows nearly every frame" \
        || fail "Genesis shows nearly every frame ($P)"
    gt "$(field "$P" audio_us)" 0 && pass "Genesis sound written to the speaker" || fail "Genesis sound ($P)"
    [ "$(field "$S" lost)" = 0 ] && pass "no sound chip write dropped" || fail "sound chip writes dropped ($S)"
    echo "$S" | grep -q "h40=1" && pass "Genesis 40-cell mode (320 wide)" || fail "Genesis 40-cell mode ($S)"
    shot 30-md
    G0=$(pic); sleep 0.5; G1=$(pic)
    [ -n "$G0" ] && [ "$G0" = "$G1" ] && pass "md: picture steady without input" || fail "md: picture steady ($G0 $G1)"
    # Genesis A, B and C each recolour their own palette: three different pictures
    $C cmd plus pad b 400 >/dev/null & sleep 0.25; GA=$(pic); wait
    $C cmd plus pad a 400 >/dev/null & sleep 0.25; GB=$(pic); wait
    $C cmd plus pad c 400 >/dev/null & sleep 0.25; GC=$(pic); wait
    sleep 0.3; G2=$(pic)
    [ "$GA" != "$G0" ] && [ "$GB" != "$G0" ] && [ "$GC" != "$G0" ] && [ "$GA" != "$GB" ] && [ "$GB" != "$GC" ] \
        && [ "$GA" != "$GC" ] && pass "md: A, B and C each change the picture their own way" \
        || fail "md: A, B, C ($G0 $GA $GB $GC)"
    [ "$G2" = "$G0" ] && pass "md: releasing them restores the picture" || fail "md: release ($G0 $G2)"
    if [ "$KBD" = 1 ]; then
        U=$($C cmd plus rawkey $K_C 300 2>&1 | tail -1)
        echo "$U" | grep -q "usage 0x06" && pass "md: keyboard C is usage 0x06" || fail "md: C key ($U)"
        key $K_C down; sleep 0.3; KC=$(pic); P=$(perf); key $K_C up; sleep 0.3
        [ "$KC" = "$GC" ] && pass "md: keyboard C is Genesis C" || fail "md: keyboard C ($KC $GC)"
        [ "$(field "$P" keys)" = 0x100 ] && pass "md: keyboard C held (keys=0x100)" || fail "md: keyboard C keys ($P)"
        key $K_Z down; sleep 0.3; KZ=$(pic); key $K_Z up; sleep 0.3
        [ "$KZ" = "$GA" ] && pass "md: keyboard Z is Genesis A" || fail "md: keyboard Z ($KZ $GA)"
    fi
    CT=$($C cmd plus controls 2>&1 | tail -1); echo "INFO $CT"
    TC=$(field "$CT" c)
    if [ -n "$TC" ]; then
        $C cmd plus tap ${TC%,*} ${TC#*,} 1200 >/dev/null & sleep 0.5; P=$(perf); TP=$(pic); wait
        [ "$(field "$P" pad)" = 0x100 ] && [ "$(field "$P" src)" = touch ] && pass "md: touch C button" \
            || fail "md: touch C button ($P)"
        [ "$TP" = "$GC" ] && pass "md: touch C is Genesis C" || fail "md: touch C picture ($TP $GC)"
        sleep 0.5
    else
        fail "md: a third touch button ($CT)"
    fi
    $C cmd plus pad start 150 >/dev/null; sleep 0.5; G3=$(pic)
    [ "$G3" != "$G0" ] && pass "md: Start reaches the game" || fail "md: Start reaches the game"
    shot 31-md-start
    $C cmd plus pad start 150 >/dev/null; sleep 0.5
    [ "$(pic)" = "$G0" ] && pass "md: Start again turns it back" || fail "md: Start again"
    $C cmd plus pad right 250 >/dev/null; sleep 0.6; G4=$(pic)
    [ "$G4" != "$G0" ] && pass "md: the d-pad scrolls the picture" || fail "md: d-pad"
    shot 32-md-scrolled
    $C cmd plus reset >/dev/null; sleep 1.5
    [ "$(pic)" = "$G0" ] && pass "md: reset" || fail "md: reset"
    $C cmd plus quit >/dev/null; wait_for state menu 5 && pass "quit md" || fail "quit md"
else
    fail "Genesis playing"; status
fi
# save RAM: Genesis A counts at $200001
$C cmd plus open $D/md/plus_batt.md >/dev/null; wait_for state playing 10; sleep 1
N0=$(pic)
$C cmd plus pad b 200 >/dev/null; sleep 0.5; $C cmd plus pad b 200 >/dev/null; sleep 0.5
N2=$(pic)
[ "$N2" != "$N0" ] && pass "md: Genesis A changes the save RAM" || fail "md: Genesis A changes the save RAM"
$C cmd plus quit >/dev/null; wait_for state menu 5
check "md save RAM saved" "size=16384" plus file $D/md/saves/plus_batt.sav sum
$C cmd plus open $D/md/plus_batt.md >/dev/null; wait_for state playing 10; sleep 1
[ "$(pic)" = "$N2" ] && pass "md save RAM loaded again" || fail "md save RAM loaded again"
$C cmd plus quit >/dev/null; wait_for state menu 5
head -c 4096 /dev/zero > "$OUT/data/tiny.md"
$PUT "$OUT/data/tiny.md" $D/md/plus_tiny.md
$C cmd plus open $D/md/plus_tiny.md >/dev/null; sleep 1.5; S=$(status)
[ "$(field "$S" screen)" = message ] && echo "$S" | grep -q "Not a Genesis game" && pass "md: a bad file gets a clear message" \
    || fail "md: a bad file gets a clear message ($S)"
$C cmd plus nav ok >/dev/null; sleep 0.5

# ---- end
$C cmd plus home >/dev/null; sleep 1
CL=$($C cmd crashlog 2>&1)
echo "$CL" | grep -q "no crash kept" && pass "no crash during the test" || { fail "no crash during the test"; echo "$CL" | tail -12; }
$PUT --delete $D/nes/plus_test.nes $D/nes/plus_batt.nes $D/nes/plus_bad.nes $D/nes/plus_mapper.nes \
     $D/nes/saves/plus_batt.sav $D/nes/saves/plus_test.sav $D/sms/plus_test.sms $D/sms/plus_batt.sms \
     $D/sms/plus_tiny.sms $D/sms/saves/plus_batt.sav $D/sms/saves/plus_test.sav $D/gg/plus_test.gg \
     $D/gg/saves/plus_test.sav $D/md/plus_test.md $D/md/plus_batt.md $D/md/plus_tiny.md \
     $D/md/saves/plus_batt.sav $D/md/saves/plus_test.sav
$C launcher >/dev/null 2>&1
[ $R = 0 ] && echo "ALL PASSED" || echo "SOME FAILED"
exit $R
'
