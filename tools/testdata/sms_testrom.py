#!/usr/bin/env python3
# Retro Plus: original Master System / Game Gear test ROM generator.
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Writes a 32 KB ROM that exercises the Master System / Game Gear core without any commercial game
# data. The Z80 program is ours, hand-assembled by the tiny two-pass assembler below (stdlib only).
#
#   sms_testrom.py -o test.sms [--gg] [--battery] [--listing]
#
# Cartridge: 32 KB, Sega mapper, "TMR SEGA" header at $7FF0 with the right checksum (the 16-bit sum
# of $0000-$7FEF) and size code $C (32 KB). Region nibble: 4 = SMS export (the default), 7 = GG
# international (--gg; save the file with the extension .gg). Product code 00000, version 0.
# --battery maps cartridge RAM at $8000 (Sega mapper control register $FFFC = $08) and adds a
# counter at $8000; without it the RAM is never mapped.
#
# THE PICTURE (the VDP's 256 x 192 picture, x = 0..255, y = 0..191; the Game Gear shows only
# x = 48..207, y = 24..167 of it, as a 160 x 144 frame, so frame pixel (fx, fy) is picture pixel
# (fx + 48, fy + 24))
#
#   VDP: mode 4, 192 lines, display on, frame interrupt on, 8x8 sprites, name table $3800, sprite
#   attribute table $3F00, tiles and sprite tiles from $0000 (reg 6 = $FB), left column blank
#   bit set (reg 0 = $26: the SMS blanks picture x = 0..7 with the backdrop colour; the Game Gear
#   VDP in this core ignores it, and x < 48 is outside its window anyway), horizontal scroll reg 8,
#   vertical scroll reg 9. Backdrop colour = CRAM entry 16 + (reg 7 & 15).
#
#   Colours: every colour below is (r, g, b) with each channel 0..3. On the SMS CRAM holds
#   --BBGGRR; on the GG each channel is multiplied by 5 into the 4-bit channel of the 12-bit
#   ----BBBBGGGGRRRR value (0, 5, 10, 15), written as two bytes per entry. CRAM, 32 entries
#   (the background palette is entries 0..15, the sprite palette 16..31; a background tile whose
#   name table entry has the palette bit uses 16..31):
#      0 (0,0,0)   1 (3,0,0)   2 (0,3,0)   3 (0,0,3)   4 (3,3,0)   5 (3,3,3)   6 (2,2,2)   7 (3,0,3)
#      8 (0,3,3)   9 (1,0,0)  10 (0,1,0)  11 (0,0,1)  12 (1,1,0)  13 (1,0,1)  14 (0,1,1)  15 (1,1,1)
#     16 (0,0,1)  17 (2,0,0)  18 (0,2,0)  19 (0,0,2)  20 (2,2,0)  21 (3,3,3)  22 (3,1,0)  23 (1,3,0)
#     24 (0,1,3)  25 (3,2,2)  26 (2,3,2)  27 (2,2,3)  28 (3,3,1)  29 (1,1,2)  30 (2,1,1)  31 (3,0,2)
#   While button 2 is held, entries 1..4 are (1,2,3) (3,2,1) (2,2,2) (2,3,3) instead of
#   (3,0,0) (0,3,0) (0,0,3) (3,3,0); releasing it writes the normal values back.
#
#   Tiles (4 bits per pixel, planar; a tile pixel is a colour index 0..15 of the palette; pixel
#   (x, y) with x, y in 0..7):
#      0..3   solid, colour index tile + 1 (1..4)
#      4      mosaic, colour index 5 + ((x & 1) | ((y & 1) << 1))  (5..8)
#      5      blank, colour index 0
#      6      checker, colour index 3 where (x ^ y) is odd, 0 where it is even
#      7..10  solid, colour index 9, 10, 11, 12
#
#   Background: name table of 32 x 28 entries, row r = Y / 8, column c = X / 8 of the scrolled
#   picture:
#     tile(r, c)    = (r + c) & 3            diagonal stripes, colour index tile + 1
#     palette(r, c) = (r >> 1) & 1           bands of two rows: palette bit (colour entry 16 + index)
#                                            on rows 2-3, 6-7, 10-11, ...
#   except the four entries r = 16, 17 and c = 23, 24: tile 6 (checker), palette 0, with the
#   priority bit: sprites show there only where the checker is colour index 0.
#   The scrolled picture position is X = (x - reg 8) mod 256 and Y = (y + reg 9) mod 224 (the
#   name table has 28 rows, the vertical scroll wraps at 224 in the 192-line mode).
#
#   Sprites (8x8, sprite palette, SAT Y byte = top line - 1; x = left pixel; the sprite at the
#   lowest number is drawn in front where two overlap; colour index 0 is transparent). No line
#   has more than 2 sprites. Sprites do not scroll.
#     #   x    top line  tile
#     0   56     32       7    solid, colour entry 25
#     1   80     48       8    solid, entry 26
#     2  104     64       9    solid, entry 27
#     3  128     80       4    mosaic, entries 21..24
#     4  152     96       4    mosaic
#     5  156    100       7    overlaps #4 by 4 x 4 pixels, hidden there by #4
#     6  176    112       8
#     7  188    132       9    over the four priority checker entries: shown only where the
#                              checker is colour index 0
#     8..15  (--battery counter bits) x = 56 + 16 * i, line 152, i = 0..7: tile 7 where bit
#            (7 - i) of the counter is 1, tile 5 (blank) where it is 0, most significant bit at the
#            left. Without --battery all eight are blank.
#     16     (marker) x = 192, line 40: tile 10 (solid, entry 28) while the toggle is on, blank
#            while it is off.
#   Sprite 17 is the list terminator (Y = $D0).
#
#   Controller 1 is read in every frame interrupt ($0038, IM 1), port $DC, bits 0 up, 1 down, 2
#   left, 3 right, 4 button 1, 5 button 2, 0 = pressed. Up/down/left/right:
#     right  reg 8 += 1 per frame (wraps at 256), the picture moves right
#     left   reg 8 -= 1
#     down   reg 9 += 1 per frame, wrapping from 223 to 0
#     up     reg 9 -= 1, wrapping from 0 to 223
#   Button 2 (the right-hand one): the colour set above while held. Button 1: with --battery,
#   each press (edge) increments the byte at $8000 in cartridge RAM (no other code touches it;
#   a first power-on has it 0 here, a real cartridge's RAM has no such guarantee); without
#   --battery it does nothing.
#   Toggle: the SMS Pause button (an NMI at $0066, once per press) or the GG Start button (port
#   $00 bit 7, 0 = pressed, on each press edge) flips a flag. The flag shows the marker sprite and
#   sets reg 7 to $0F instead of $00, so the backdrop colour (SMS: the blanked column x = 0..7)
#   is entry 31 instead of entry 16.
#   The frame interrupt writes the registers, colours and sprites for the next frame during
#   vertical blanking: what the pad or the toggle did in frame n shows in the picture of frame n + 1
#   (reg 9 is latched at the start of a frame).
#
#   Sound: PSG tone channel 0, period 254 (about 440 Hz), full volume (port $7F); the other
#   channels are muted.

import argparse
import re
import sys

# ----------------------------------------------------------------------------------------------
# A tiny two-pass Z80 assembler: only the instructions the program uses.

REG8 = {'B': 0, 'C': 1, 'D': 2, 'E': 3, 'H': 4, 'L': 5, 'A': 7}
REG16 = {'BC': 0, 'DE': 1, 'HL': 2, 'SP': 3}
COND = {'NZ': 0, 'Z': 1, 'NC': 2, 'C': 3}
ALU = {'ADD': 0, 'SUB': 2, 'AND': 4, 'XOR': 5, 'OR': 6, 'CP': 7}
NOARG = {
    'NOP': b'\x00', 'HALT': b'\x76', 'DI': b'\xF3', 'EI': b'\xFB', 'RET': b'\xC9', 'RETI': b'\xED\x4D',
    'RETN': b'\xED\x45', 'CPL': b'\x2F', 'OTIR': b'\xED\xB3',
}


class AsmError(Exception):
    pass


class Undefined(Exception):
    pass


def number(tok):
    if tok.startswith('$'):
        return int(tok[1:], 16)
    if tok.startswith('%'):
        return int(tok[1:], 2)
    return int(tok, 10)


def evaluate(expr, syms):
    """Terms joined by + and -; a leading < or > takes the low or high byte of the sum."""
    expr = expr.strip()
    part = None
    if expr[:1] in '<>':
        part, expr = expr[0], expr[1:]
    total = 0
    for sign, term in re.findall(r'([+-]?)\s*([^+-]+)', expr):
        term = term.strip()
        if re.match(r'^[A-Za-z_]\w*$', term):
            if term not in syms:
                raise Undefined(term)
            val = syms[term]
        else:
            val = number(term)
        total += -val if sign == '-' else val
    if part == '<':
        total &= 0xFF
    elif part == '>':
        total = (total >> 8) & 0xFF
    return total


def split_operands(text):
    """Split at commas outside parentheses."""
    ops, depth, cur = [], 0, ''
    for ch in text:
        if ch == '(':
            depth += 1
        elif ch == ')':
            depth -= 1
        if ch == ',' and depth == 0:
            ops.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        ops.append(cur.strip())
    return ops


def classify(op):
    """(kind, value): r8 register, hl for (HL), c for (C), ind for (BC)/(DE), rr 16-bit register
    name, mem for (expr), imm for an expression."""
    u = op.strip().upper()
    if u in REG8:
        return 'r8', REG8[u]
    if u == '(HL)':
        return 'hl', 6
    if u == '(C)':
        return 'c', None
    if u in ('(BC)', '(DE)'):
        return 'ind', u[1:3]
    if u in REG16 or u == 'AF':
        return 'rr', u
    if u.startswith('(') and u.endswith(')'):
        return 'mem', op.strip()[1:-1]
    return 'imm', op.strip()


def encode(mn, ops, pc, ev, raw, final):
    """The bytes of one instruction. ev(expr) evaluates (0 for a label not yet defined in pass 1,
    when final is false and branch ranges are not checked)."""
    ks = [classify(o) for o in ops]
    n = len(ops)

    def fail():
        raise AsmError('cannot encode: ' + raw)

    def byte(expr):
        v = ev(expr)
        if not -128 <= v <= 255:
            raise AsmError('operand does not fit a byte: ' + raw)
        return v & 0xFF

    def word(expr):
        v = ev(expr) & 0xFFFF
        return bytes([v & 0xFF, v >> 8])

    if mn in NOARG and n == 0:
        return NOARG[mn]
    if mn == 'IM' and n == 1:
        return bytes([0xED, {0: 0x46, 1: 0x56, 2: 0x5E}[ev(ops[0])]])
    if mn in ('PUSH', 'POP') and n == 1 and ks[0][0] == 'rr' and ks[0][1] != 'SP':
        code = {'BC': 0, 'DE': 1, 'HL': 2, 'AF': 3}[ks[0][1]]
        return bytes([(0xC5 if mn == 'PUSH' else 0xC1) | code << 4])
    if mn in ('INC', 'DEC') and n == 1:
        k, v = ks[0]
        if k in ('r8', 'hl'):
            return bytes([(0x04 if mn == 'INC' else 0x05) | v << 3])
        if k == 'rr' and v in REG16:
            return bytes([(0x03 if mn == 'INC' else 0x0B) | REG16[v] << 4])
        fail()
    if mn in ALU:
        if mn == 'ADD' and n == 2 and ks[0] == ('r8', 7):
            ops, ks, n = ops[1:], ks[1:], 1
        if n != 1:
            fail()
        k, v = ks[0]
        if k in ('r8', 'hl'):
            return bytes([0x80 | ALU[mn] << 3 | v])
        if k == 'imm':
            return bytes([0xC6 | ALU[mn] << 3, byte(ops[0])])
        fail()
    if mn == 'BIT' and n == 2 and ks[1][0] in ('r8', 'hl'):
        return bytes([0xCB, 0x40 | ev(ops[0]) << 3 | ks[1][1]])
    if mn == 'RLC' and n == 1 and ks[0][0] in ('r8', 'hl'):
        return bytes([0xCB, ks[0][1]])
    if mn == 'IN' and n == 2 and ks[0] == ('r8', 7) and ks[1][0] == 'mem':
        return bytes([0xDB, byte(ks[1][1])])
    if mn == 'OUT' and n == 2 and ks[0][0] == 'mem' and ks[1] == ('r8', 7):
        return bytes([0xD3, byte(ks[0][1])])
    if mn == 'LD' and n == 2:
        (dk, dv), (sk, sv) = ks
        if dk in ('r8', 'hl') and sk in ('r8', 'hl'):
            if dk == 'hl' and sk == 'hl':
                fail()
            return bytes([0x40 | dv << 3 | sv])
        if dk in ('r8', 'hl') and sk == 'imm':
            return bytes([0x06 | dv << 3, byte(ops[1])])
        if dk == 'rr' and dv in REG16 and sk == 'imm':
            return bytes([0x01 | REG16[dv] << 4]) + word(ops[1])
        if dk == 'r8' and dv == 7 and sk == 'mem':
            return bytes([0x3A]) + word(sv)
        if dk == 'mem' and sk == 'r8' and sv == 7:
            return bytes([0x32]) + word(dv)
        fail()
    if mn in ('JP', 'JR', 'CALL', 'RET', 'DJNZ'):
        cond = None
        if n == 2 and ops[0].upper() in COND and mn != 'RET':
            cond, ops, ks, n = COND[ops[0].upper()], ops[1:], ks[1:], 1
        elif mn == 'RET' and n == 1 and ops[0].upper() in COND:
            return bytes([0xC0 | COND[ops[0].upper()] << 3])
        if mn == 'RET' and n == 0:
            return b'\xC9'
        if n != 1:
            fail()
        if mn == 'JP':
            return bytes([0xC3 if cond is None else 0xC2 | cond << 3]) + word(ops[0])
        if mn == 'CALL':
            return bytes([0xCD if cond is None else 0xC4 | cond << 3]) + word(ops[0])
        # relative: JR e, JR cc,e, DJNZ e
        if mn == 'JR' and cond is not None and cond > 3:
            fail()
        op = 0x10 if mn == 'DJNZ' else 0x18 if cond is None else 0x20 | cond << 3
        target = ev(ops[0])
        off = target - (pc + 2)
        if final and not -128 <= off <= 127:
            raise AsmError('branch out of range: ' + raw)
        return bytes([op, off & 0xFF])
    fail()


def assemble(source):
    """Returns (image dict addr -> byte, list of (addr, bytes, source line))."""
    lines = source.split('\n')
    syms = {}
    result = None
    first_labels = {}
    for pass_no in (1, 2):
        pc = 0
        out = []          # (addr, bytes, text)

        def ev(expr):
            try:
                return evaluate(expr, syms)
            except Undefined:
                if pass_no == 2:
                    raise
                return 0

        for raw in lines:
            text = raw.split(';', 1)[0].strip()
            if not text:
                out.append((None, b'', raw.rstrip()))
                continue
            m = re.match(r'^([A-Za-z_]\w*)\s*=\s*(.+)$', text)
            if m:
                syms[m.group(1)] = evaluate(m.group(2), syms)
                out.append((None, b'', raw.rstrip()))
                continue
            m = re.match(r'^([A-Za-z_]\w*):\s*(.*)$', text)
            if m:
                if pass_no == 1 and m.group(1) in syms:
                    raise AsmError('duplicate label ' + m.group(1))
                syms[m.group(1)] = pc
                text = m.group(2).strip()
                if not text:
                    out.append((pc, b'', raw.rstrip()))
                    continue
            word = text.split(None, 1)
            head = word[0]
            rest = word[1].strip() if len(word) > 1 else ''
            if head == '.org':
                target = evaluate(rest, syms)
                if target < pc:
                    raise AsmError('.org goes backwards: ' + raw)
                data = b'\x00' * (target - pc)       # unused space: NOPs
                out.append((pc, data, raw.rstrip()))
                pc = target
                continue
            if head == '.byte' or head == '.word':
                data = b''
                for item in rest.split(','):
                    v = ev(item)
                    data += bytes([v & 0xFF]) if head == '.byte' else bytes([v & 0xFF, (v >> 8) & 0xFF])
            else:
                mn = head.upper()
                data = encode(mn, split_operands(rest), pc, ev, raw.strip(), pass_no == 2)
            out.append((pc, data, raw.rstrip()))
            pc += len(data)
        result = out
        if pass_no == 1:
            first_labels = dict(syms)
    if first_labels != syms:
        raise AsmError('a symbol changed value between passes (define equates before use)')
    image = {}
    for addr, data, _ in result:
        for i, b in enumerate(data):
            image[addr + i] = b
    return image, result


# ----------------------------------------------------------------------------------------------
# The program

# CRAM, 32 entries of (r, g, b), 0..3 per channel, see the picture description above
COLOURS = [
    (0, 0, 0), (3, 0, 0), (0, 3, 0), (0, 0, 3), (3, 3, 0), (3, 3, 3), (2, 2, 2), (3, 0, 3),
    (0, 3, 3), (1, 0, 0), (0, 1, 0), (0, 0, 1), (1, 1, 0), (1, 0, 1), (0, 1, 1), (1, 1, 1),
    (0, 0, 1), (2, 0, 0), (0, 2, 0), (0, 0, 2), (2, 2, 0), (3, 3, 3), (3, 1, 0), (1, 3, 0),
    (0, 1, 3), (3, 2, 2), (2, 3, 2), (2, 2, 3), (3, 3, 1), (1, 1, 2), (2, 1, 1), (3, 0, 2),
]
ALT_COLOURS = [(1, 2, 3), (3, 2, 1), (2, 2, 2), (2, 3, 3)]      # entries 1..4 while button 2 is held

# (x, top line, tile): 8 fixed sprites, then 8 counter bits, then the marker
SPRITES = [(56, 32, 7), (80, 48, 8), (104, 64, 9), (128, 80, 4), (152, 96, 4), (156, 100, 7),
           (176, 112, 8), (188, 132, 9)]
BIT_SPRITES = [(56 + 16 * i, 152, 5) for i in range(8)]
MARKER = (192, 40, 5)
PRIORITY_CELLS = [(16, 23), (16, 24), (17, 23), (17, 24)]       # (row, column)
NTILES = 11


def bytes_line(values):
    return '    .byte ' + ', '.join('$%02X' % v for v in values)


def cram_bytes(colours, gg):
    out = []
    for r, g, b in colours:
        if gg:
            out += [(r * 5) | (g * 5) << 4, b * 5]
        else:
            out.append(r | g << 2 | b << 4)
    return out


def tile_index(tile, x, y):
    if tile < 4:
        return tile + 1
    if tile == 4:
        return 5 + ((x & 1) | ((y & 1) << 1))
    if tile == 5:
        return 0
    if tile == 6:
        return 3 if (x ^ y) & 1 else 0
    return {7: 9, 8: 10, 9: 11, 10: 12}[tile]


def tile_bytes():
    out = []
    for t in range(NTILES):
        for y in range(8):
            for plane in range(4):
                v = 0
                for x in range(8):
                    if (tile_index(t, x, y) >> plane) & 1:
                        v |= 0x80 >> x
                out.append(v)
    return out


def program(gg, battery):
    entry = 2 if gg else 1                  # CRAM bytes per entry
    palette = cram_bytes(COLOURS, gg)
    alt = cram_bytes(ALT_COLOURS, gg)
    sprites = SPRITES + BIT_SPRITES + [MARKER]
    sat_y = [top - 1 for _, top, _ in sprites] + [0xD0]
    sat_xn = []
    for x, _, tile in sprites:
        sat_xn += [x, tile]
    tiles = tile_bytes()
    psg = [0x8E, 0x0F, 0x90, 0xBF, 0xDF, 0xFF]  # ch 0 period $0FE, volume 0; ch 1, 2 and noise off
    vdp_init = []
    for reg, val in enumerate([0x26, 0x80, 0xFF, 0xFF, 0xFF, 0xFF, 0xFB, 0x00, 0x00, 0x00, 0xFF]):
        vdp_init += [val, 0x80 | reg]       # reg 1: display and frame interrupt stay off for now
    marker_x = MARKER[0]

    equ = '''
; Retro Plus %s test ROM (see the top of sms_testrom.py for what it shows)
VDPDATA = $BE
VDPCTRL = $BF
JOY = $DC
PSG = $7F
MAPPER = $FFFC
CARTRAM = $8000
sx = $C000              ; reg 8 value
sy = $C001              ; reg 9 value
pad = $C002             ; port $DC inverted: 1 = pressed
prev = $C003            ; pad of the previous frame
flag = $C004            ; the toggle
pstart = $C005          ; GG: Start of the previous frame, bit 7
ENTRY = %d              ; CRAM bytes per entry
ALTBYTES = %d           ; entries 1..4
PALBYTES = %d
VDPINITLEN = %d
TILEREST = %d
SATYLEN = %d
SATXNLEN = %d
PSGLEN = %d
''' % ('Game Gear' if gg else 'Master System', entry, 4 * entry, len(palette), len(vdp_init), len(tiles) - 256,
       len(sat_y), len(sat_xn), len(psg))

    if gg:
        nmi_code = '''
    RETN                ; the Game Gear has no Pause button
'''
        start_code = '''
    IN A,($00)          ; Start: bit 7 is 0 while pressed; toggle on the press edge
    CPL
    AND $80
    LD C,A
    LD A,(pstart)
    CPL
    AND C
    JR Z,no_start
    LD A,(flag)
    XOR 1
    LD (flag),A
no_start:
    LD A,C
    LD (pstart),A
'''
    else:
        nmi_code = '''
    PUSH AF             ; Pause: toggle
    LD A,(flag)
    XOR 1
    LD (flag),A
    POP AF
    RETN
'''
        start_code = ''

    if battery:
        map_code = '''
    LD A,$08            ; cartridge RAM at $8000-$BFFF (lower 16 KB of it)
    LD (MAPPER),A
'''
        count_code = '''
    LD A,(pad)          ; button 1 (bit 4) pressed this frame and not before: count it
    LD B,A
    LD A,(prev)
    CPL
    AND B
    AND $10
    JR Z,no_count
    LD HL,CARTRAM
    INC (HL)
no_count:
    LD A,B
    LD (prev),A
    LD A,(CARTRAM)      ; show the counter: sprite 8 + i is solid when bit (7 - i) is set
    LD C,A
    LD HL,$7F90         ; VRAM write address of sprite 8 in the SAT's x/tile table ($3F90)
    LD D,56
    LD B,8
show_bit:
    LD A,L
    OUT (VDPCTRL),A
    LD A,H
    OUT (VDPCTRL),A
    LD A,D
    OUT (VDPDATA),A
    LD A,5              ; blank tile
    RLC C
    JR NC,bit_clear
    LD A,7              ; solid tile
bit_clear:
    OUT (VDPDATA),A
    INC HL
    INC HL
    LD A,D
    ADD A,16
    LD D,A
    DJNZ show_bit
'''
    else:
        map_code = ''
        count_code = ''

    patch = ''
    for row, col in PRIORITY_CELLS:         # name table entry: tile 6, priority bit
        addr = 0x3800 + row * 64 + col * 2
        patch += '''
    LD A,$%02X
    OUT (VDPCTRL),A
    LD A,$%02X
    OUT (VDPCTRL),A
    LD A,6
    OUT (VDPDATA),A
    LD A,$10
    OUT (VDPDATA),A
''' % (addr & 0xFF, 0x40 | addr >> 8)

    src = equ + '''
    .org $0000
reset:
    DI
    IM 1
    LD SP,$DFF0
    JP start

    .org $0038
    JP frame_irq

    .org $0066
nmi:''' + nmi_code + '''
start:
    LD HL,vdp_init      ; VDP registers: display off until everything is loaded
    LD B,VDPINITLEN
    LD C,VDPCTRL
    OTIR
    XOR A
    LD (sx),A
    LD (sy),A
    LD (prev),A
    LD (flag),A
    LD (pstart),A

    XOR A               ; colours: CRAM address 0
    OUT (VDPCTRL),A
    LD A,$C0
    OUT (VDPCTRL),A
    LD HL,palette
    LD B,PALBYTES
    LD C,VDPDATA
    OTIR

    XOR A               ; tiles: VRAM address $0000
    OUT (VDPCTRL),A
    LD A,$40
    OUT (VDPCTRL),A
    LD HL,tiles
    LD C,VDPDATA
    LD B,0
    OTIR
    LD B,TILEREST
    OTIR

    XOR A               ; name table at $3800: tile (row + col) & 3, palette bit on every other row pair
    OUT (VDPCTRL),A
    LD A,$78
    OUT (VDPCTRL),A
    LD D,0
fill_row:
    LD E,0
fill_col:
    LD A,D
    ADD A,E
    AND 3
    OUT (VDPDATA),A
    LD A,D
    AND 2
    ADD A,A
    ADD A,A             ; 8 (the palette bit of the high byte) on rows 2, 3, 6, 7, ...
    OUT (VDPDATA),A
    INC E
    LD A,E
    CP 32
    JR NZ,fill_col
    INC D
    LD A,D
    CP 28
    JR NZ,fill_row
''' + patch + '''
    XOR A               ; sprite attribute table: Y bytes at $3F00, then x and tile at $3F80
    OUT (VDPCTRL),A
    LD A,$7F
    OUT (VDPCTRL),A
    LD HL,sat_y
    LD B,SATYLEN
    LD C,VDPDATA
    OTIR
    LD A,$80
    OUT (VDPCTRL),A
    LD A,$7F
    OUT (VDPCTRL),A
    LD HL,sat_xn
    LD B,SATXNLEN
    OTIR

    LD HL,psg_init      ; sound
    LD B,PSGLEN
    LD C,PSG
    OTIR
''' + map_code + '''
    IN A,(VDPCTRL)      ; no frame interrupt pending
    LD A,$E0            ; display on, frame interrupt on, 8x8 sprites
    OUT (VDPCTRL),A
    LD A,$81
    OUT (VDPCTRL),A
    EI
idle:
    HALT                ; everything else happens in the frame interrupt
    JR idle

frame_irq:
    PUSH AF
    PUSH BC
    PUSH DE
    PUSH HL
    IN A,(VDPCTRL)      ; acknowledge
    IN A,(JOY)
    CPL                 ; 1 = pressed
    LD (pad),A
    LD B,A
''' + start_code + '''
    LD A,(sx)           ; right: reg 8 + 1, left: reg 8 - 1
    BIT 3,B
    JR Z,no_right
    INC A
no_right:
    BIT 2,B
    JR Z,no_left
    DEC A
no_left:
    LD (sx),A

    LD A,(sy)           ; down: reg 9 + 1 (223 wraps to 0), up: reg 9 - 1 (0 wraps to 223)
    BIT 1,B
    JR Z,no_down
    INC A
    CP 224
    JR NZ,no_down
    XOR A
no_down:
    BIT 0,B
    JR Z,no_up
    OR A
    JR NZ,up_dec
    LD A,224
up_dec:
    DEC A
no_up:
    LD (sy),A

    LD HL,palette+ENTRY ; colours 1..4: normal, or the other set while button 2 (bit 5) is held
    BIT 5,B
    JR Z,pal_set
    LD HL,pal_alt
pal_set:
    LD A,ENTRY          ; CRAM address of entry 1
    OUT (VDPCTRL),A
    LD A,$C0
    OUT (VDPCTRL),A
    LD C,VDPDATA
    LD B,ALTBYTES
    OTIR
''' + count_code + '''
    LD A,(flag)         ; the toggle: marker sprite (x/tile of sprite 16 at $3FA0) and backdrop
    LD E,A
    LD A,$A0
    OUT (VDPCTRL),A
    LD A,$7F
    OUT (VDPCTRL),A
    LD A,%d
    OUT (VDPDATA),A
    LD A,5              ; blank
    BIT 0,E
    JR Z,marker_set
    LD A,10             ; solid
marker_set:
    OUT (VDPDATA),A
    LD A,0              ; reg 7: backdrop is sprite palette entry 0, or 15 with the toggle
    BIT 0,E
    JR Z,bd_set
    LD A,$0F
bd_set:
    OUT (VDPCTRL),A
    LD A,$87
    OUT (VDPCTRL),A

    LD A,(sx)           ; scroll registers 8 and 9
    OUT (VDPCTRL),A
    LD A,$88
    OUT (VDPCTRL),A
    LD A,(sy)
    OUT (VDPCTRL),A
    LD A,$89
    OUT (VDPCTRL),A

    POP HL
    POP DE
    POP BC
    POP AF
    EI
    RETI

vdp_init:
''' % marker_x + '\n'.join(bytes_line(vdp_init[i:i + 2]) for i in range(0, len(vdp_init), 2)) + '''
psg_init:
''' + bytes_line(psg) + '''
palette:
''' + '\n'.join(bytes_line(palette[i:i + 16]) for i in range(0, len(palette), 16)) + '''
pal_alt:
''' + bytes_line(alt) + '''
sat_y:
''' + '\n'.join(bytes_line(sat_y[i:i + 9]) for i in range(0, len(sat_y), 9)) + '''
sat_xn:
''' + '\n'.join(bytes_line(sat_xn[i:i + 16]) for i in range(0, len(sat_xn), 16)) + '''
tiles:
''' + '\n'.join(bytes_line(tiles[i:i + 32]) for i in range(0, len(tiles), 32)) + '\n'
    return src


def build(gg, battery):
    image, listing = assemble(program(gg, battery))
    rom = bytearray(0x8000)
    for addr, b in image.items():
        if addr >= 0x7FF0:
            raise AsmError('program runs into the header: $%04X' % addr)
        rom[addr] = b
    rom[0x7FF0:0x7FF8] = b'TMR SEGA'
    checksum = sum(rom[0:0x7FF0]) & 0xFFFF
    rom[0x7FFA] = checksum & 0xFF
    rom[0x7FFB] = checksum >> 8
    rom[0x7FFF] = ((7 if gg else 4) << 4) | 0x0C           # region, size code $C = 32 KB
    return bytes(rom), listing


def main():
    ap = argparse.ArgumentParser(description='Write the Retro Plus Master System / Game Gear test ROM.')
    ap.add_argument('-o', metavar='FILE', help='ROM file to write (.sms, or .gg with --gg)')
    ap.add_argument('--gg', action='store_true', help='Game Gear: region 7, 12-bit colours, Start button')
    ap.add_argument('--battery', action='store_true', help='cartridge RAM at $8000 with a button 1 counter')
    ap.add_argument('--listing', action='store_true', help='print the assembly with addresses')
    args = ap.parse_args()
    if not args.o and not args.listing:
        ap.error('give -o FILE and/or --listing')
    rom, listing = build(args.gg, args.battery)
    if args.listing:
        for addr, data, text in listing:
            if addr is None:
                print('%-6s %-12s %s' % ('', '', text))
            else:
                shown = ' '.join('%02X' % b for b in data[:3]) + (' ..' if len(data) > 3 else '')
                print('$%04X  %-12s %s' % (addr, shown, text))
    if args.o:
        with open(args.o, 'wb') as f:
            f.write(rom)
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except AsmError as e:
        sys.exit('sms_testrom.py: ' + str(e))
