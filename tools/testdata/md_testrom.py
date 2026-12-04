#!/usr/bin/env python3
# Retro Plus: original Genesis test ROM generator.
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Writes a 64 KB cartridge that exercises the Genesis core without any commercial game data. The
# 68000 and Z80 programs are ours, put together by the small emitters below (stdlib only).
#
#   md_testrom.py -o test.md [--battery] [--pal] [--listing]
#
# Cartridge: 64 KB. Header at $100 ("SEGA GENESIS    ", product code GM 00000000-00) with the
# checksum at $18E (16-bit sum of the big-endian words from $200 to the end). Region "U" (USA,
# NTSC), or "E" (Europe, PAL) with --pal. --battery declares save RAM in the header ("RA" $F8 $20:
# odd bytes, battery backed, $200001-$203FFF) and keeps a counter at $200001; without it the
# program never touches $200000 and above.
#
# THE PICTURE (the VDP's 320 x 224 picture, x = 0..319, y = 0..223; 320 x 240 when the console
# says PAL, which only --pal does)
#
#   VDP: mode 5, 40 cells wide (reg 12 = $81), plane size 64 x 32 cells (reg 16 = $01), plane A
#   name table $C000, plane B name table $E000, sprite attribute table $F000, horizontal scroll
#   table $FC00, window off (regs 17, 18 = 0), full-screen horizontal and vertical scroll (reg 11 =
#   0), no shadow/highlight, no interlace. Display on with the frame interrupt (reg 1 = $64), or
#   $6C with --pal on a PAL console (bit 6 of $A10001 set): 30 cells high, 240 lines. The line
#   interrupt is off. Backdrop colour: reg 7.
#
#   Colours: CRAM entry n = 16p + i (palette p = 0..3, index i = 0..15) is (r, g, b), each 0..7:
#       r = i & 7      g = (i >> 3) + 2p      b = (3i + 5p + 2) & 7
#   (r and g alone tell all 64 entries apart, and so do the colours with any alternates below), written as the CRAM word (b << 9) | (g << 5) | (r << 1). While Genesis button A is held,
#   palette 0 entries 1..4 are (7 - r, 7 - g, 7 - b) of their normal colour instead; B does the same
#   to palette 1, C to palette 2. Releasing the button writes the normal colours back.
#
#   Tiles (4 bits per pixel, a pixel is a colour index 0..15 of the palette; 0 is transparent;
#   pixel (x, y) with x, y in 0..7):
#      0      blank, index 0
#      1..4   solid, index t
#      5      mosaic, index 5 + ((x & 1) | ((y & 1) << 1))  (5..8)
#      6      checker, index 3 where (x ^ y) is odd, 0 where it is even
#      7..10  solid, index t + 2 (9..12)
#      11     quadrants: index 13 where x < 4 and y < 4, 14 where x >= 4 and y < 4, 15 where x < 4
#             and y >= 4, 0 where x >= 4 and y >= 4
#      12..14 blank, index 0
#
#   Name table entry: priority << 15 | palette << 13 | vflip << 12 | hflip << 11 | tile.
#
#   Plane B (row r = 0..31, column c = 0..63 of the plane): tile [1, 2, 3, 4, 6, 2, 3, 0][(r + c) & 7]
#   (diagonal stripes, every eighth one blank so the backdrop shows, every eighth one a checker),
#   palette (r >> 1) & 3, no flip, low priority; except the four entries r = 20, 21 and c = 30, 31,
#   which have the priority bit (one of them, r = 21, c = 31, is a checker). Scrolled: the plane pixel at screen (x, y) is X = (x - hs) mod 512,
#   Y = (y + vs) mod 256, with hs the plane B word of the scroll table ($FC02) and vs the plane B
#   word of VSRAM (byte address 2). Both start at 0.
#
#   Plane A (never scrolled): tile 0 everywhere except
#      rows 4-5,  columns 4-11   tile 6 (checker), palette 1, low priority
#      rows 8-9,  columns 4-7    tile 11, palette 2, low priority: column 4 no flip, 5 hflip,
#                                6 vflip, 7 both
#      rows 12-13, columns 4-11  tile 5 (mosaic), palette 3, high priority
#
#   Sprites (x and y are the top left pixel on the screen, the table holds them + 128; size w x h
#   in cells; a sprite of several cells takes consecutive tiles from its first one, going down each
#   column first, then to the next column; a horizontally flipped sprite draws its columns right to
#   left, each one mirrored). The table is one list, 0 -> 1 -> ... -> 18:
#     #   x    y    size  tile  palette  other
#     0   40   40   1x1     7     0
#     1   64   40   2x2     1     1       tiles 1, 2 (left column), 3, 4 (right column)
#     2   100  40   4x1     7     2       tiles 7, 8, 9, 10 from the left
#     3   150  36   2x2    11     3       hflip: tile 11 mirrored at the top of the right column;
#                                         its other cells (tiles 12, 13, 14) are blank
#     4   36   140  2x1     5     0       tiles 5, 6
#     5   40   144  2x2     7     1       overlaps #4: the lower number is in front
#     6   236  156  2x2     6     1       low priority, over plane B's priority entries: hidden
#                                         where plane B has the priority bit and is not transparent
#     7   88   104  2x2     7     2       low priority, partly under plane A's priority mosaic
#     8   40   108  1x1     9     3       high priority, over plane A's priority mosaic
#     9..16  x = 40 + 16 * (i - 9), y = 180, 1x1, palette 0: tile 7 where bit (16 - i) of the
#            save RAM counter is 1, tile 0 where it is 0 (most significant bit on the left).
#            Without --battery all eight have tile 0.
#     17  280  40   1x1    10     1       marker: tile 10 while the toggle is on, 0 while off
#     18  280  60   1x1     9     2       Z80 heartbeat: tile 9 when the Z80's interrupt counter
#                                         changed since the last frame, 0 when it did not
#   Priority, front to back: high-priority sprites, high-priority plane A, high-priority plane B,
#   low-priority sprites, low-priority plane A, low-priority plane B, backdrop. Among sprites the
#   lower number is in front. No line has more than 8 sprites; no two sprites of different
#   priority overlap (the VDP and gwenesis would differ there).
#
#   Controller 1 (3-button protocol on $A10003, TH as output) is read in every frame interrupt:
#     right  hs += 1 per frame (plane B moves right)      left  hs -= 1
#     down   vs -= 1 per frame (plane B moves down)       up    vs += 1
#     A, B, C  the colours above while held
#     Start    each press (edge) flips the toggle: the marker sprite, and reg 7 = $3F (palette 3
#              entry 15) instead of $00 (palette 0 entry 0)
#     A        with --battery, each press (edge) also increments the byte at $200001 in save RAM
#              (no other code touches it)
#   The frame interrupt reads the pad and writes the scroll, colours, reg 7 and sprite tiles
#   during vertical blanking, so what the pad did in frame n shows in the picture of frame n + 1.
#   Between interrupts the 68000 counts in a busy loop (the long at $FF000E), as most games keep it
#   busy, so that it costs the emulator what a game would.
#
#   Sound: PSG tone channel 0, period 254 (about 440 Hz), full volume, the other channels muted.
#   The Z80 program sets the YM2612's channel 1 to algorithm 7 with only operator 4 audible (total
#   level 0, attack rate 31, sustain at full level, multiplier 1, both speakers) at block 5,
#   F-number 1083 (about 880 Hz), and keys it on. It then counts its frame interrupts at Z80 $1F00
#   (IM 1, one per frame) and loops incrementing $1F01.

import argparse
import struct
import sys


class AsmError(Exception):
    pass


# ----------------------------------------------------------------------------------------------
# A small 68000 emitter: only the instructions and addressing modes the program uses. Operands:
#   ('d', n) Dn   ('a', n) An   ('ind', n) (An)   ('inc', n) (An)+   ('dec', n) -(An)
#   ('abs', addr) absolute long   ('imm', value)   ('lab', name) a label's address, absolute long
# Branches always take a 16-bit displacement, so every instruction has the same size in both
# passes.

SIZE_MOVE = {'b': 1, 'w': 3, 'l': 2}
SIZE_STD = {'b': 0, 'w': 1, 'l': 2}
COND = {'t': 0, 'f': 1, 'hi': 2, 'ls': 3, 'cc': 4, 'cs': 5, 'ne': 6, 'eq': 7, 'pl': 10, 'mi': 11}


class M68k:
    def __init__(self, base, labels):
        self.base = base
        self.code = bytearray()
        self.labels = labels            # from the first pass (empty in the first pass)
        self.defined = {}
        self.listing = []

    @property
    def pc(self):
        return self.base + len(self.code)

    def label(self, name):
        if name in self.defined:
            raise AsmError('label defined twice: ' + name)
        self.defined[name] = self.pc

    def addr(self, name):
        if self.labels and name not in self.labels:
            raise AsmError('undefined label: ' + name)
        return self.labels.get(name, 0)

    def w(self, *words):
        for v in words:
            self.code += struct.pack('>H', v & 0xFFFF)

    def l(self, *longs):
        for v in longs:
            self.code += struct.pack('>I', v & 0xFFFFFFFF)

    def note(self, text):
        self.listing.append((self.pc, text))

    def ea(self, op, size):
        """(mode, reg, extension bytes)"""
        kind = op[0]
        if kind == 'd':
            return 0, op[1], b''
        if kind == 'a':
            return 1, op[1], b''
        if kind == 'ind':
            return 2, op[1], b''
        if kind == 'inc':
            return 3, op[1], b''
        if kind == 'dec':
            return 4, op[1], b''
        if kind == 'abs':
            return 7, 1, struct.pack('>I', op[1] & 0xFFFFFFFF)
        if kind == 'lab':
            return 7, 1, struct.pack('>I', self.addr(op[1]))
        if kind == 'imm':
            v = op[1]
            if size == 'l':
                return 7, 4, struct.pack('>I', v & 0xFFFFFFFF)
            if size == 'w':
                return 7, 4, struct.pack('>H', v & 0xFFFF)
            return 7, 4, struct.pack('>H', v & 0xFF)
        raise AsmError('bad operand %r' % (op,))

    def move(self, size, src, dst):
        sm, sr, sx = self.ea(src, size)
        dm, dr, dx = self.ea(dst, size)
        if dst[0] == 'imm':
            raise AsmError('move to an immediate')
        self.w(SIZE_MOVE[size] << 12 | dr << 9 | dm << 6 | sm << 3 | sr)
        self.code += sx + dx

    def lea(self, src, an):
        m, r, x = self.ea(src, 'l')
        self.w(0x41C0 | an << 9 | m << 3 | r)
        self.code += x

    def moveq(self, value, dn):
        if not -128 <= value <= 127:
            raise AsmError('moveq value out of range')
        self.w(0x7000 | dn << 9 | (value & 0xFF))

    def addq(self, size, value, dst):
        self._quick(0, size, value, dst)

    def subq(self, size, value, dst):
        self._quick(1, size, value, dst)

    def _quick(self, sub, size, value, dst):
        if not 1 <= value <= 8:
            raise AsmError('quick value out of range')
        m, r, x = self.ea(dst, size)
        self.w(0x5000 | (value & 7) << 9 | sub << 8 | SIZE_STD[size] << 6 | m << 3 | r)
        self.code += x

    def _imm_op(self, base, size, value, dst):
        m, r, x = self.ea(dst, size)
        self.w(base | SIZE_STD[size] << 6 | m << 3 | r)
        self.code += self.ea(('imm', value), size)[2] + x

    def ori(self, size, value, dst):
        self._imm_op(0x0000, size, value, dst)

    def andi(self, size, value, dst):
        self._imm_op(0x0200, size, value, dst)

    def eori(self, size, value, dst):
        self._imm_op(0x0A00, size, value, dst)

    def cmpi(self, size, value, dst):
        self._imm_op(0x0C00, size, value, dst)

    def _dn_op(self, base, size, src, dn):
        """<ea> op Dn -> Dn (ADD, SUB, AND, OR, CMP)"""
        m, r, x = self.ea(src, size)
        self.w(base | dn << 9 | SIZE_STD[size] << 6 | m << 3 | r)
        self.code += x

    def add(self, size, src, dn):
        self._dn_op(0xD000, size, src, dn)

    def sub(self, size, src, dn):
        self._dn_op(0x9000, size, src, dn)

    def and_(self, size, src, dn):
        self._dn_op(0xC000, size, src, dn)

    def or_(self, size, src, dn):
        self._dn_op(0x8000, size, src, dn)

    def cmp(self, size, src, dn):
        self._dn_op(0xB000, size, src, dn)

    def _unary(self, base, size, dst):
        m, r, x = self.ea(dst, size)
        self.w(base | SIZE_STD[size] << 6 | m << 3 | r)
        self.code += x

    def clr(self, size, dst):
        self._unary(0x4200, size, dst)

    def not_(self, size, dst):
        self._unary(0x4600, size, dst)

    def tst(self, size, dst):
        self._unary(0x4A00, size, dst)

    def btst(self, bit, dst):
        """BTST #bit,<ea> (bit a number) or BTST Dn,<ea> (bit ('d', n))"""
        m, r, x = self.ea(dst, 'b')
        if isinstance(bit, tuple):
            self.w(0x0100 | bit[1] << 9 | m << 3 | r)
            self.code += x
        else:
            self.w(0x0800 | m << 3 | r, bit)
            self.code += x

    def lsl(self, size, count, dn):
        self._shift(1, size, count, dn)

    def lsr(self, size, count, dn):
        self._shift(0, size, count, dn)

    def _shift(self, left, size, count, dn):
        if not 1 <= count <= 8:
            raise AsmError('shift count out of range')
        self.w(0xE008 | (count & 7) << 9 | left << 8 | SIZE_STD[size] << 6 | dn)

    def bcc(self, cond, target):
        at = self.pc
        disp = self.addr(target) - (at + 2) if self.labels else 0
        if self.labels and not -32768 <= disp <= 32767:
            raise AsmError('branch out of range: ' + target)
        self.w(0x6000 | COND[cond] << 8, disp)

    def bra(self, target):
        self.bcc('t', target)

    def bsr(self, target):
        at = self.pc
        disp = self.addr(target) - (at + 2) if self.labels else 0
        self.w(0x6100, disp)

    def dbra(self, dn, target):
        at = self.pc
        disp = self.addr(target) - (at + 2) if self.labels else 0
        self.w(0x51C8 | dn, disp)

    def rts(self):
        self.w(0x4E75)

    def rte(self):
        self.w(0x4E73)

    def nop(self):
        self.w(0x4E71)

    def stop(self, sr):
        self.w(0x4E72, sr)

    def move_sr(self, value):
        self.w(0x46FC, value)

    def movem_save(self, mask):
        """MOVEM.L regs,-(A7); mask bit 0 = D0 .. bit 15 = A7, reversed in the opcode word"""
        rev = int('{:016b}'.format(mask)[::-1], 2)
        self.w(0x48E7, rev)

    def movem_load(self, mask):
        """MOVEM.L (A7)+,regs"""
        self.w(0x4CDF, mask)


def assemble(emit, base, size=None):
    """Two passes over emit(asm): the first finds the labels, the second uses them."""
    first = M68k(base, {})
    emit(first)
    second = M68k(base, dict(first.defined))
    emit(second)
    if second.defined != first.defined:
        raise AsmError('labels moved between passes')
    return second


# ----------------------------------------------------------------------------------------------
# The Z80 program, assembled by hand (each line: bytes, then the instruction).

def z80_program():
    ym = [
        (0x22, 0x00),                                   # LFO off
        (0x27, 0x00),                                   # timers off, channel 3 normal
        (0x28, 0x00), (0x28, 0x01), (0x28, 0x02),       # key off, every channel
        (0x28, 0x04), (0x28, 0x05), (0x28, 0x06),
        (0x2B, 0x00),                                   # DAC off
        (0x30, 0x01), (0x34, 0x01), (0x38, 0x01), (0x3C, 0x01),     # DT 0, MUL 1
        (0x40, 0x7F), (0x44, 0x7F), (0x48, 0x7F), (0x4C, 0x00),     # TL: only operator 4
        (0x50, 0x1F), (0x54, 0x1F), (0x58, 0x1F), (0x5C, 0x1F),     # attack rate 31
        (0x60, 0x00), (0x64, 0x00), (0x68, 0x00), (0x6C, 0x00),     # decay 1 rate 0
        (0x70, 0x00), (0x74, 0x00), (0x78, 0x00), (0x7C, 0x00),     # decay 2 rate 0
        (0x80, 0x0F), (0x84, 0x0F), (0x88, 0x0F), (0x8C, 0x0F),     # sustain level 0, RR 15
        (0x90, 0x00), (0x94, 0x00), (0x98, 0x00), (0x9C, 0x00),     # SSG-EG off
        (0xB0, 0x07),                                   # feedback 0, algorithm 7
        (0xB4, 0xC0),                                   # both speakers
        (0xA4, 0x2C), (0xA0, 0x3B),                     # block 5, F-number $43B (1083)
        (0x28, 0xF0),                                   # key on, channel 1, all operators
    ]
    p = bytearray(0x100)
    code = bytearray()
    code += bytes([0xF3])                   # 0000 di
    code += bytes([0x31, 0x00, 0x20])       # 0001 ld sp,$2000
    code += bytes([0xED, 0x56])             # 0004 im 1
    code += bytes([0xC3, 0x80, 0x00])       # 0006 jp $0080
    p[0:len(code)] = code
    irq = bytes([
        0xF5,                               # 0038 push af
        0xC5,                               #      push bc
        0xE5,                               #      push hl
        0x21, 0x00, 0x1F,                   #      ld hl,$1F00
        0x34,                               #      inc (hl)
        0x06, 0x18,                         #      ld b,24   (wait out the interrupt line:
        0x10, 0xFE,                         #      djnz $     about 300 cycles, more than a line)
        0xE1,                               #      pop hl
        0xC1,                               #      pop bc
        0xF1,                               #      pop af
        0xFB,                               #      ei
        0xED, 0x4D,                         #      reti
    ])
    p[0x38:0x38 + len(irq)] = irq
    main = bytearray()
    for reg, val in ym:                     # 0080 ld a,reg; ld ($4000),a; ld a,val; ld ($4001),a
        main += bytes([0x3E, reg, 0x32, 0x00, 0x40, 0x3E, val, 0x32, 0x01, 0x40])
    main += bytes([0xFB])                   #      ei
    main += bytes([0x21, 0x01, 0x1F])       # loop: ld hl,$1F01
    main += bytes([0x34])                   #      inc (hl)
    main += bytes([0x18, 0xFA])             #      jr loop
    p += bytes(0x80 + len(main) - len(p)) if 0x80 + len(main) > len(p) else b''
    p[0x80:0x80 + len(main)] = main
    if len(p) > 0x1F00:
        raise AsmError('Z80 program too long')
    return bytes(p)


# ----------------------------------------------------------------------------------------------
# The data: colours, tiles, name tables, sprites.

def colour(n):
    p, i = n >> 4, n & 15
    return i & 7, (i >> 3) + 2 * p, (3 * i + 5 * p + 2) & 7


def cram_word(rgb):
    r, g, b = rgb
    return b << 9 | g << 5 | r << 1


def tile_pixel(t, x, y):
    if t == 0:
        return 0
    if 1 <= t <= 4:
        return t
    if t == 5:
        return 5 + ((x & 1) | ((y & 1) << 1))
    if t == 6:
        return 3 if (x ^ y) & 1 else 0
    if 7 <= t <= 10:
        return t + 2
    if t == 11:
        if y < 4:
            return 13 if x < 4 else 14
        return 15 if x < 4 else 0
    return 0


NUM_TILES = 15          # 0..11 and the blank tiles 12..14 (sprite 3's other cells)


def tiles():
    out = bytearray()
    for t in range(NUM_TILES):
        for y in range(8):
            for x in range(0, 8, 2):
                out.append(tile_pixel(t, x, y) << 4 | tile_pixel(t, x + 1, y))
    return bytes(out)


PLANE_B_TILES = [1, 2, 3, 4, 6, 2, 3, 0]


def plane_b():
    out = bytearray()
    for r in range(32):
        for c in range(64):
            e = PLANE_B_TILES[(r + c) & 7] | (((r >> 1) & 3) << 13)
            if r in (20, 21) and c in (30, 31):
                e |= 0x8000
            out += struct.pack('>H', e)
    return bytes(out)


def plane_a():
    out = bytearray()
    for r in range(32):
        for c in range(64):
            e = 0
            if r in (4, 5) and 4 <= c <= 11:
                e = 6 | 1 << 13
            elif r in (8, 9) and 4 <= c <= 7:
                flips = c - 4                       # 0 none, 1 h, 2 v, 3 both
                e = 11 | 2 << 13 | (flips & 1) << 11 | (flips >> 1) << 12
            elif r in (12, 13) and 4 <= c <= 11:
                e = 5 | 3 << 13 | 0x8000
            out += struct.pack('>H', e)
    return bytes(out)


# (x, y, width, height, tile, palette, priority, hflip, vflip)
SPRITES = [
    (40, 40, 1, 1, 7, 0, 0, 0, 0),
    (64, 40, 2, 2, 1, 1, 0, 0, 0),
    (100, 40, 4, 1, 7, 2, 0, 0, 0),
    (150, 36, 2, 2, 11, 3, 0, 1, 0),
    (36, 140, 2, 1, 5, 0, 0, 0, 0),
    (40, 144, 2, 2, 7, 1, 0, 0, 0),
    (236, 156, 2, 2, 6, 1, 0, 0, 0),
    (88, 104, 2, 2, 7, 2, 0, 0, 0),
    (40, 108, 1, 1, 9, 3, 1, 0, 0),
] + [(40 + 16 * i, 180, 1, 1, 0, 0, 0, 0, 0) for i in range(8)] + [
    (280, 40, 1, 1, 0, 1, 0, 0, 0),
    (280, 60, 1, 1, 0, 2, 0, 0, 0),
]
COUNTER_SPRITE = 9
MARKER_SPRITE = 17
HEART_SPRITE = 18


def sprite_name(tile, pal, pri=0, hf=0, vf=0):
    return pri << 15 | pal << 13 | vf << 12 | hf << 11 | tile


def sat():
    out = bytearray()
    for i, (x, y, w, h, tile, pal, pri, hf, vf) in enumerate(SPRITES):
        link = i + 1 if i + 1 < len(SPRITES) else 0
        out += struct.pack('>HBBHH', y + 128, (w - 1) << 2 | (h - 1), link,
                           sprite_name(tile, pal, pri, hf, vf), x + 128)
    return bytes(out)


def vdp_write(addr, target):
    """The control-port long that starts a write: target 'vram', 'cram' or 'vsram'."""
    code = {'vram': 1, 'cram': 3, 'vsram': 5}[target]
    return (code & 3) << 30 | (addr & 0x3FFF) << 16 | (code >> 2) << 4 | (addr >> 14)


# ----------------------------------------------------------------------------------------------
# The 68000 program

VDP_DATA, VDP_CTRL = 0xC00000, 0xC00004
PSG = 0xC00011
VERSION, PAD1, PAD1_CTRL = 0xA10001, 0xA10003, 0xA10009
Z80_BUSREQ, Z80_RESET, Z80_RAM = 0xA11100, 0xA11200, 0xA00000
TMSS = 0xA14000
SRAM_CTRL, COUNTER = 0xA130F1, 0x200001
RAM = 0xFF0000
V_PAD, V_PREV, V_HS, V_VS, V_FLAG, V_ZLAST, V_ALIVE = (RAM + 2 * i for i in range(7))
V_IDLE = RAM + 14                       # long: the main loop's count
NUM_VARS = 7

VDP_REGS = [
    0x8004,     # 0: line interrupt off, H/V counter on
    0x8104,     # 1: display off, mode 5 (display on comes after the set-up)
    0x8230,     # 2: plane A $C000
    0x832C,     # 3: window $B000 (unused)
    0x8407,     # 4: plane B $E000
    0x8578,     # 5: sprites $F000
    0x8600,
    0x8700,     # 7: backdrop palette 0 entry 0
    0x8800, 0x8900,
    0x8AFF,     # 10: line counter
    0x8B00,     # 11: full-screen scroll
    0x8C81,     # 12: 40 cells, no shadow/highlight, no interlace
    0x8D3F,     # 13: horizontal scroll table $FC00
    0x8E00,
    0x8F02,     # 15: auto-increment 2
    0x9001,     # 16: plane 64 x 32 cells
    0x9100,     # 17: window off
    0x9200,     # 18: window off
]


def program(battery, pal_alt):
    """pal_alt: the alternate colours (palette p, entries 1..4) as CRAM words, 3 x 4"""

    def emit(a):
        D0, D1, D2, D3 = ('d', 0), ('d', 1), ('d', 2), ('d', 3)
        A0, A1, A2, A3 = ('a', 0), ('a', 1), ('a', 2), ('a', 3)

        def copy_words(src_label, count, dst=('ind', 0)):
            """count words from the label to (A0), the VDP data port"""
            a.lea(('lab', src_label), 2)
            a.move('w', ('imm', count - 1), D0)
            loop = 'copy_%x' % a.pc
            a.label(loop)
            a.move('w', ('inc', 2), dst)
            a.dbra(0, loop)

        # vectors
        a.l(0x00FFFE00, a.addr('start'))
        for v in range(2, 64):
            a.l(a.addr({26: 'rte_only', 28: 'rte_only', 30: 'vint'}.get(v, 'hang')))
        a.code += bytes(0x200 - len(a.code))       # header goes in later

        a.note('start')
        a.label('start')
        a.move_sr(0x2700)
        # TMSS: write SEGA if the console has it
        a.move('b', ('abs', VERSION), D0)
        a.andi('b', 0x0F, D0)
        a.bcc('eq', 'no_tmss')
        a.move('l', ('imm', 0x53454741), ('abs', TMSS))
        a.label('no_tmss')
        a.lea(('abs', VDP_DATA), 0)
        a.lea(('abs', VDP_CTRL), 1)
        a.move('w', ('ind', 1), D0)             # clear a pending control-port write
        copy_words('vdp_regs', len(VDP_REGS), ('ind', 1))
        # controller 1: TH as output, high
        a.move('b', ('imm', 0x40), ('abs', PAD1_CTRL))
        a.move('b', ('imm', 0x40), ('abs', PAD1))
        if battery:
            a.move('b', ('imm', 1), ('abs', SRAM_CTRL))

        # the Z80: hold its bus, load its program, reset it, let it run
        a.note('z80 load')
        a.move('w', ('imm', 0x100), ('abs', Z80_BUSREQ))
        a.move('w', ('imm', 0x100), ('abs', Z80_RESET))
        a.label('z80_wait')
        a.btst(0, ('abs', Z80_BUSREQ))
        a.bcc('ne', 'z80_wait')
        a.lea(('lab', 'z80_prog'), 2)
        a.lea(('abs', Z80_RAM), 3)
        a.move('w', ('imm', len(Z80_PROG) - 1), D0)
        a.label('z80_copy')
        a.move('b', ('inc', 2), ('inc', 3))
        a.dbra(0, 'z80_copy')
        a.move('w', ('imm', 0), ('abs', Z80_RESET))
        a.moveq(15, 0)
        a.label('z80_rst')
        a.dbra(0, 'z80_rst')
        a.move('w', ('imm', 0), ('abs', Z80_BUSREQ))
        a.move('w', ('imm', 0x100), ('abs', Z80_RESET))

        # colours, scroll, tiles, planes, sprites
        a.note('vdp data')
        a.move('l', ('imm', vdp_write(0, 'cram')), ('ind', 1))
        copy_words('cram', 64)
        a.move('l', ('imm', vdp_write(0, 'vsram')), ('ind', 1))
        a.move('l', ('imm', 0), ('ind', 0))
        a.move('l', ('imm', vdp_write(0xFC00, 'vram')), ('ind', 1))
        a.move('l', ('imm', 0), ('ind', 0))
        a.move('l', ('imm', vdp_write(0, 'vram')), ('ind', 1))
        copy_words('tiles', NUM_TILES * 16)
        a.move('l', ('imm', vdp_write(0xC000, 'vram')), ('ind', 1))
        copy_words('plane_a', 64 * 32)
        a.move('l', ('imm', vdp_write(0xE000, 'vram')), ('ind', 1))
        copy_words('plane_b', 64 * 32)
        a.move('l', ('imm', vdp_write(0xF000, 'vram')), ('ind', 1))
        copy_words('sat', len(SPRITES) * 4)

        # sound: PSG tone 0 at period 254, full volume; the rest muted
        for b in (0x8E, 0x0F, 0x90, 0xBF, 0xDF, 0xFF):
            a.move('b', ('imm', b), ('abs', PSG))

        # variables
        a.lea(('abs', RAM), 2)
        a.moveq(NUM_VARS - 1, 0)
        a.label('clear_vars')
        a.clr('w', ('inc', 2))
        a.dbra(0, 'clear_vars')

        # display on with the frame interrupt; 240 lines on a PAL console
        a.move('w', ('imm', 0x8164), D1)
        a.btst(6, ('abs', VERSION))
        a.bcc('eq', 'ntsc')
        a.move('w', ('imm', 0x816C), D1)
        a.label('ntsc')
        a.move('w', D1, ('ind', 1))
        a.move_sr(0x2000)
        # a busy main loop, as most games have, rather than STOP: the 68000 runs every cycle
        a.label('idle')
        a.addq('l', 1, ('abs', V_IDLE))
        a.bra('idle')

        a.label('hang')
        a.bra('hang')
        a.label('rte_only')
        a.rte()

        # ---- the frame interrupt
        a.note('vint')
        a.label('vint')
        a.movem_save(0x7FFF)                    # d0-d7/a0-a6
        a.lea(('abs', VDP_DATA), 0)
        a.lea(('abs', VDP_CTRL), 1)
        a.move('w', ('ind', 1), D0)             # status (acknowledges nothing; harmless)

        # Z80 heartbeat first, so the bus is back before the Z80's interrupt line drops
        a.move('w', ('imm', 0x100), ('abs', Z80_BUSREQ))
        a.label('hb_wait')
        a.btst(0, ('abs', Z80_BUSREQ))
        a.bcc('ne', 'hb_wait')
        a.move('b', ('abs', Z80_RAM + 0x1F00), D0)
        a.move('w', ('imm', 0), ('abs', Z80_BUSREQ))
        a.andi('w', 0xFF, D0)
        a.moveq(0, 1)
        a.cmp('w', ('abs', V_ZLAST), 0)
        a.bcc('eq', 'hb_same')
        a.moveq(1, 1)
        a.label('hb_same')
        a.move('w', D0, ('abs', V_ZLAST))
        a.move('w', D1, ('abs', V_ALIVE))

        # controller: d0 = Start A C B R L D U, 1 = held
        a.move('b', ('imm', 0x40), ('abs', PAD1))
        a.nop()
        a.nop()
        a.move('b', ('abs', PAD1), D0)          # TH = 1: ? 1 C B R L D U (0 = held)
        a.move('b', ('imm', 0x00), ('abs', PAD1))
        a.nop()
        a.nop()
        a.move('b', ('abs', PAD1), D1)          # TH = 0: ? 0 Start A 0 0 D U
        a.move('b', ('imm', 0x40), ('abs', PAD1))
        a.not_('b', D0)
        a.andi('w', 0x3F, D0)
        a.not_('b', D1)
        a.andi('w', 0x30, D1)
        a.lsl('w', 2, 1)
        a.or_('w', D1, 0)
        a.move('w', ('abs', V_PAD), ('abs', V_PREV))
        a.move('w', D0, ('abs', V_PAD))
        # d2 = presses this frame
        a.move('w', ('abs', V_PREV), D2)
        a.not_('w', D2)
        a.and_('w', D0, 2)

        # scrolling
        a.move('w', ('abs', V_HS), D3)
        a.btst(3, D0)
        a.bcc('eq', 'no_right')
        a.addq('w', 1, D3)
        a.label('no_right')
        a.btst(2, D0)
        a.bcc('eq', 'no_left')
        a.subq('w', 1, D3)
        a.label('no_left')
        a.andi('w', 0x1FF, D3)
        a.move('w', D3, ('abs', V_HS))
        a.move('w', ('abs', V_VS), D3)
        a.btst(0, D0)
        a.bcc('eq', 'no_up')
        a.addq('w', 1, D3)
        a.label('no_up')
        a.btst(1, D0)
        a.bcc('eq', 'no_down')
        a.subq('w', 1, D3)
        a.label('no_down')
        a.andi('w', 0xFF, D3)
        a.move('w', D3, ('abs', V_VS))

        # Start: toggle; A with --battery: the save RAM counter
        a.btst(7, D2)
        a.bcc('eq', 'no_start')
        a.eori('w', 1, ('abs', V_FLAG))
        a.label('no_start')
        if battery:
            a.btst(6, D2)
            a.bcc('eq', 'no_count')
            a.addq('b', 1, ('abs', COUNTER))
            a.label('no_count')

        # write the scroll
        a.move('l', ('imm', vdp_write(0xFC02, 'vram')), ('ind', 1))
        a.move('w', ('abs', V_HS), ('ind', 0))
        a.move('l', ('imm', vdp_write(2, 'vsram')), ('ind', 1))
        a.move('w', ('abs', V_VS), ('ind', 0))

        # colours: A palette 0, B palette 1, C palette 2
        for p, bit in ((0, 6), (1, 4), (2, 5)):
            a.move('l', ('imm', vdp_write(2 * (16 * p + 1), 'cram')), ('ind', 1))
            a.lea(('lab', 'normal%d' % p), 2)
            a.btst(bit, D0)
            a.bcc('eq', 'col%d' % p)
            a.lea(('lab', 'alt%d' % p), 2)
            a.label('col%d' % p)
            for _ in range(4):
                a.move('w', ('inc', 2), ('ind', 0))

        # backdrop
        a.move('w', ('imm', 0x8700), D3)
        a.tst('w', ('abs', V_FLAG))
        a.bcc('eq', 'back')
        a.move('w', ('imm', 0x873F), D3)
        a.label('back')
        a.move('w', D3, ('ind', 1))

        # sprite tiles: counter 9..16, marker 17, heartbeat 18, one name word every 8 bytes
        a.move('w', ('imm', 0x8F08), ('ind', 1))
        a.move('l', ('imm', vdp_write(0xF000 + 8 * COUNTER_SPRITE + 4, 'vram')), ('ind', 1))
        if battery:
            a.move('b', ('abs', COUNTER), D2)
            a.moveq(7, 3)
            a.label('bits')
            a.move('w', ('imm', sprite_name(0, 0)), D1)
            a.btst(D3, D2)
            a.bcc('eq', 'bit0')
            a.move('w', ('imm', sprite_name(7, 0)), D1)
            a.label('bit0')
            a.move('w', D1, ('ind', 0))
            a.dbra(3, 'bits')
        else:
            for _ in range(8):
                a.move('w', ('imm', sprite_name(0, 0)), ('ind', 0))
        a.move('w', ('imm', sprite_name(0, 1)), D1)
        a.tst('w', ('abs', V_FLAG))
        a.bcc('eq', 'no_marker')
        a.move('w', ('imm', sprite_name(10, 1)), D1)
        a.label('no_marker')
        a.move('w', D1, ('ind', 0))
        a.move('w', ('imm', sprite_name(0, 2)), D1)
        a.tst('w', ('abs', V_ALIVE))
        a.bcc('eq', 'no_heart')
        a.move('w', ('imm', sprite_name(9, 2)), D1)
        a.label('no_heart')
        a.move('w', D1, ('ind', 0))
        a.move('w', ('imm', 0x8F02), ('ind', 1))

        a.movem_load(0x7FFF)
        a.rte()

        # ---- data
        def data(label, blob):
            if len(a.code) & 1:
                a.code.append(0)
            a.label(label)
            a.code += blob

        data('vdp_regs', b''.join(struct.pack('>H', v) for v in VDP_REGS))
        data('cram', b''.join(struct.pack('>H', cram_word(colour(n))) for n in range(64)))
        for p in range(3):
            data('normal%d' % p, b''.join(struct.pack('>H', cram_word(colour(16 * p + i)))
                                            for i in range(1, 5)))
            data('alt%d' % p, b''.join(struct.pack('>H', v) for v in pal_alt[p]))
        data('tiles', tiles())
        data('plane_a', plane_a())
        data('plane_b', plane_b())
        data('sat', sat())
        data('z80_prog', Z80_PROG)

    return emit


Z80_PROG = z80_program()
ROM_SIZE = 0x10000


def header(battery, pal):
    h = bytearray(b' ' * 0x100)

    def put(off, text):
        h[off:off + len(text)] = text

    put(0x00, b'SEGA GENESIS    ')
    put(0x10, b'(C)RPLS 2026.DEC')
    put(0x20, b'RETRO PLUS TEST'.ljust(48))
    put(0x50, b'RETRO PLUS TEST'.ljust(48))
    put(0x80, b'GM 00000000-00')
    put(0x8E, b'\0\0')                                     # checksum, filled in later
    put(0x90, b'J'.ljust(16))
    put(0xA0, struct.pack('>II', 0, ROM_SIZE - 1))
    put(0xA8, struct.pack('>II', 0xFF0000, 0xFFFFFF))
    if battery:
        put(0xB0, b'RA\xF8\x20' + struct.pack('>II', 0x200001, 0x203FFF))
    put(0xF0, (b'E' if pal else b'U').ljust(16))
    return bytes(h)


def build(battery, pal):
    alt = []
    for p in range(3):
        alt.append([cram_word(tuple(7 - c for c in colour(16 * p + i))) for i in range(1, 5)])
    asm = assemble(program(battery, alt), 0)
    rom = bytearray(asm.code)
    if len(rom) > ROM_SIZE:
        raise AsmError('program too big: %d bytes' % len(rom))
    rom += bytes(ROM_SIZE - len(rom))
    rom[0x100:0x200] = header(battery, pal)
    checksum = sum(struct.unpack('>%dH' % ((ROM_SIZE - 0x200) // 2), bytes(rom[0x200:]))) & 0xFFFF
    rom[0x18E:0x190] = struct.pack('>H', checksum)
    return bytes(rom), asm


def main():
    ap = argparse.ArgumentParser(description='Write the Retro Plus Genesis test ROM.')
    ap.add_argument('-o', metavar='FILE', help='ROM file to write (.md)')
    ap.add_argument('--battery', action='store_true', help='save RAM at $200001 with an A-button counter')
    ap.add_argument('--pal', action='store_true', help='region E (Europe): the program picks 240 lines')
    ap.add_argument('--listing', action='store_true', help='print the labels and notes with addresses')
    args = ap.parse_args()
    if not args.o and not args.listing:
        ap.error('give -o FILE and/or --listing')
    rom, asm = build(args.battery, args.pal)
    if args.listing:
        for name, addr in sorted(asm.defined.items(), key=lambda kv: kv[1]):
            print('$%06X  %s' % (addr, name))
        print('size: %d bytes of program and data' % len(asm.code))
    if args.o:
        with open(args.o, 'wb') as f:
            f.write(rom)
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except AsmError as e:
        sys.exit('md_testrom.py: ' + str(e))
