#!/usr/bin/env python3
# Retro Plus: original NES test ROM generator.
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Writes a small iNES file that exercises the NES core without any commercial game data. The 6502
# program is ours, hand-assembled by the tiny two-pass assembler below (stdlib only).
#
#   nes_testrom.py -o test.nes [--battery] [--listing]
#
# Cartridge: mapper 0 (NROM-256), 2 x 16 KB PRG, 1 x 8 KB CHR-ROM, HORIZONTAL mirroring (iNES
# flags 6 bit 0 = 0: $2000 and $2400 are one table "A", $2800 and $2C00 one table "B").
# --battery sets flags 6 bit 1 (battery-backed PRG-RAM at $6000-$7FFF) and adds the Start counter.
#
# THE PICTURE (what the PPU shows; frame row f = NES scanline - 8, an NTSC frame hides 8 lines
# top and bottom, so the player's frame is 256 x 224 and f = 0 is NES scanline 8)
#
#   Rendering: background + sprites on, the left 8 pixels shown for both. PPUCTRL = $80 (NMI on,
#   background and sprites both from the pattern table at $0000, 8x8 sprites, nametable 0).
#
#   CHR tiles (pattern table $0000), pixel (x, y) with x, y in 0..7:
#     tile 0..3: solid, every pixel has colour index n (n = tile number).
#     tile 4:    colour index (x & 1) | ((y & 1) << 1), a 2x2 mosaic with all four colours (index
#                0 at even x, even y); it looks different when flipped either way.
#
#   Background: tile column c = X / 8, tile row r = Y / 8 of the scrolled picture,
#     tile(r, c)    = (r + c) & 3                      diagonal stripes, colour index = tile
#     palette(r, c) = (r >> 1) & 3                     a band of two tile rows per palette
#   The attribute bytes of both tables are $50 for attribute rows 0, 2, 4, 6 (tile rows 0-3,
#   8-11, ...: 16x16 squares palette 0 on top, 1 below) and $FA for attribute rows 1, 3, 5, 7
#   (palette 2 on top, 3 below), 8 bytes per row. Rows 0..29 only; both physical tables (A at
#   $2000 and B at $2800) hold the same pattern, so a vertical scroll that runs into the next
#   table sees the same thing and the whole picture is periodic: X = (x + scroll_x) mod 256 and
#   Y = (NES scanline + scroll_y) mod 240. Every colour index of every palette is on screen (the
#   stripes cross the bands), 16 colours in all with the sprites.
#
#   Palettes ($3F00-$3F1F, NES colour numbers 0..63; colour index 0 of every palette is the
#   shared backdrop $3F00 and colour index 0 of a sprite is transparent):
#     backdrop           $21
#     background 0       $16 $2A $12     (colour indexes 1, 2, 3)
#     background 1       $28 $15 $31
#     background 2       $06 $1A $38
#     background 3       $30 $25 $0B
#     sprite palette 0   $24 $27 $1C     (also copied to sprite palettes 1-3)
#   While button A is held, $3F00-$3F03 become  backdrop $0F, background 0 = $3C $04 $17 (that
#   changes every background pixel of colour index 0 too, as they share the backdrop). Releasing
#   A writes the normal values back. Changes made in the NMI of frame n are visible from the
#   picture drawn in frame n + 1 (the NMI comes after the visible lines).
#
#   Sprites (8x8, sprite palette 0, the OAM shadow is at $0200 and is sent by DMA each NMI).
#   Position is the top-left pixel in NES scanline / X terms (OAM Y byte = line - 1); sprites do
#   not scroll and no scanline has more than 8 of them:
#     #  x    line  tile  attribute
#     0    4   32   1     $00   colour $24, partly in the left 8 pixels
#     1   40   48   2     $00   colour $27
#     2   64   64   3     $00   colour $1C
#     3   88   80   4     $00   mosaic
#     4  112   96   4     $40   mosaic, horizontal flip
#     5  136  112   4     $80   mosaic, vertical flip
#     6  160  128   4     $C0   mosaic, both flips
#     7  184  144   3     $20   colour $1C, behind the background: visible only where the
#                              background colour index is 0
#   With --battery eight more sprites (#8..#15, tile 3, attribute $00, x = 16 + 16 * i for
#   i = 0..7, line 208) show the byte at $6000 as 8 bits, most significant bit at the left: a
#   sprite is visible for a 1 bit and hidden (OAM Y $FF) for a 0 bit.
#
#   Controller 1 is read every NMI (A $80, B $40, Select $20, Start $10, Up $08, Down $04, Left
#   $02, Right $01 in the program's own copy). Right: scroll_x += 1 per frame (wraps at 256).
#   Down: scroll_y += 1 per frame, wrapping from 239 to 0. Left and Up do nothing. Scroll is
#   written to $2005 twice at the end of every NMI (after $2000, as $2006 use disturbs it).
#   With --battery: each press of Start (edge) increments the byte at $6000; no other code
#   touches $6000, which the emulator zeroes on a first power-on.
#
#   Sound: pulse 1 at reset, 50% duty, constant volume 15, period $0FD (about 440 Hz).

import argparse
import re
import sys

# ----------------------------------------------------------------------------------------------
# A tiny two-pass 6502 assembler: only the opcodes the program uses.

OPCODES = {
    # mnemonic: {mode: opcode}; modes: imp acc imm zp zpx abs abx aby indy rel
    'ADC': {'imm': 0x69, 'zp': 0x65, 'abs': 0x6D},
    'AND': {'imm': 0x29, 'zp': 0x25, 'abs': 0x2D},
    'ASL': {'acc': 0x0A, 'zp': 0x06},
    'BCC': {'rel': 0x90},
    'BCS': {'rel': 0xB0},
    'BEQ': {'rel': 0xF0},
    'BIT': {'zp': 0x24, 'abs': 0x2C},
    'BMI': {'rel': 0x30},
    'BNE': {'rel': 0xD0},
    'BPL': {'rel': 0x10},
    'CLC': {'imp': 0x18},
    'CLD': {'imp': 0xD8},
    'CMP': {'imm': 0xC9, 'zp': 0xC5, 'abs': 0xCD},
    'CPX': {'imm': 0xE0},
    'CPY': {'imm': 0xC0},
    'DEC': {'zp': 0xC6, 'abs': 0xCE},
    'DEX': {'imp': 0xCA},
    'DEY': {'imp': 0x88},
    'EOR': {'imm': 0x49},
    'INC': {'zp': 0xE6, 'abs': 0xEE},
    'INX': {'imp': 0xE8},
    'INY': {'imp': 0xC8},
    'JMP': {'abs': 0x4C},
    'JSR': {'abs': 0x20},
    'LDA': {'imm': 0xA9, 'zp': 0xA5, 'zpx': 0xB5, 'abs': 0xAD, 'abx': 0xBD, 'aby': 0xB9, 'indy': 0xB1},
    'LDX': {'imm': 0xA2, 'zp': 0xA6, 'abs': 0xAE},
    'LDY': {'imm': 0xA0, 'zp': 0xA4, 'abs': 0xAC},
    'LSR': {'acc': 0x4A},
    'NOP': {'imp': 0xEA},
    'ORA': {'imm': 0x09},
    'PHA': {'imp': 0x48},
    'PLA': {'imp': 0x68},
    'ROL': {'acc': 0x2A, 'zp': 0x26},
    'RTI': {'imp': 0x40},
    'RTS': {'imp': 0x60},
    'SEC': {'imp': 0x38},
    'SEI': {'imp': 0x78},
    'STA': {'zp': 0x85, 'zpx': 0x95, 'abs': 0x8D, 'abx': 0x9D, 'aby': 0x99, 'indy': 0x91},
    'STX': {'zp': 0x86, 'abs': 0x8E},
    'STY': {'zp': 0x84, 'abs': 0x8C},
    'TAX': {'imp': 0xAA},
    'TAY': {'imp': 0xA8},
    'TXA': {'imp': 0x8A},
    'TXS': {'imp': 0x9A},
    'TYA': {'imp': 0x98},
}
MODE_LEN = {'imp': 1, 'acc': 1, 'imm': 2, 'zp': 2, 'zpx': 2, 'abs': 3, 'abx': 3, 'aby': 3, 'indy': 2, 'rel': 2}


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


def split_operand(mnem, text):
    """Returns (mode, expr or None)."""
    modes = OPCODES[mnem]
    if not text:
        if 'imp' not in modes:
            raise AsmError('%s needs an operand' % mnem)
        return 'imp', None
    if text == 'A' and 'acc' in modes:
        return 'acc', None
    if text.startswith('#'):
        return 'imm', text[1:]
    m = re.match(r'^\((.+)\),\s*Y$', text)
    if m:
        return 'indy', m.group(1)
    m = re.match(r'^(.+),\s*([XY])$', text)
    if m:
        return ('abx' if m.group(2) == 'X' else 'aby'), m.group(1)   # narrowed to zpx below
    if 'rel' in modes:
        return 'rel', text
    if mnem in ('JMP', 'JSR'):
        return 'abs', text
    return 'zp', text    # narrowed to abs below if it is not a known value < 256


def assemble(source):
    """Returns (image dict addr -> byte, list of (addr, bytes, source line))."""
    lines = source.split('\n')
    syms = {}
    # parsed items: ('org', addr) ('data', [exprs], width) ('ins', mnem, mode, expr)
    result = None
    first_labels = {}
    for pass_no in (1, 2):
        pc = 0x8000
        out = []          # (addr, bytes, text)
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
            data = b''
            if head == '.org':
                target = evaluate(rest, syms)
                if target < pc:
                    raise AsmError('.org goes backwards: ' + raw)
                data = b'\xff' * (target - pc)       # unused space reads $FF
                out.append((pc, data, raw.rstrip()))
                pc = target
                continue
            elif head == '.byte' or head == '.word':
                for item in rest.split(','):
                    try:
                        v = evaluate(item, syms)
                    except Undefined:
                        if pass_no == 2:
                            raise
                        v = 0
                    data += bytes([v & 0xFF]) if head == '.byte' else bytes([v & 0xFF, (v >> 8) & 0xFF])
            else:
                mnem = head.upper()
                if mnem not in OPCODES:
                    raise AsmError('unknown instruction: ' + raw)
                mode, expr = split_operand(mnem, rest)
                val = None
                if expr is not None:
                    try:
                        val = evaluate(expr, syms)
                    except Undefined:
                        if pass_no == 2:
                            raise
                if mode == 'abx' and 'zpx' in OPCODES[mnem] and val is not None and val < 256:
                    mode = 'zpx'
                elif mode == 'zp' and (val is None or val >= 256 or 'zp' not in OPCODES[mnem]):
                    mode = 'abs'
                if mode not in OPCODES[mnem]:
                    raise AsmError('%s has no %s mode: %s' % (mnem, mode, raw))
                op = OPCODES[mnem][mode]
                if mode in ('imp', 'acc'):
                    data = bytes([op])
                elif mode == 'rel':
                    if val is None:
                        val = pc + 2
                    off = val - (pc + 2)
                    if not -128 <= off <= 127:
                        raise AsmError('branch out of range: ' + raw)
                    data = bytes([op, off & 0xFF])
                elif MODE_LEN[mode] == 2:
                    v = 0 if val is None else val
                    if not -128 <= v <= 255:
                        raise AsmError('operand does not fit a byte: ' + raw)
                    data = bytes([op, v & 0xFF])
                else:
                    v = 0 if val is None else val
                    data = bytes([op, v & 0xFF, (v >> 8) & 0xFF])
            out.append((pc, data, raw.rstrip()))
            pc += len(data)
        result = out
        if pass_no == 1:
            first_labels = dict(syms)
    if first_labels != syms:
        raise AsmError('an operand changed size between passes (define equates before use)')
    image = {}
    for addr, data, _ in result:
        for i, b in enumerate(data):
            image[addr + i] = b
    return image, result


# ----------------------------------------------------------------------------------------------
# The program

# NES colour numbers, see the picture description above
BACKDROP = 0x21
BG_PALETTES = [(0x16, 0x2A, 0x12), (0x28, 0x15, 0x31), (0x06, 0x1A, 0x38), (0x30, 0x25, 0x0B)]
SPRITE_PALETTE = (0x24, 0x27, 0x1C)
ALT_PALETTE0 = (0x0F, 0x3C, 0x04, 0x17)        # backdrop, then colour indexes 1..3 of palette 0

# (x, scanline of the top row, tile, attribute); OAM Y is the scanline minus 1
SPRITES = [
    (4, 32, 1, 0x00), (40, 48, 2, 0x00), (64, 64, 3, 0x00), (88, 80, 4, 0x00),
    (112, 96, 4, 0x40), (136, 112, 4, 0x80), (160, 128, 4, 0xC0), (184, 144, 3, 0x20),
]
BIT_SPRITES = [(16 + 16 * i, 208, 3, 0x00) for i in range(8)]


def bytes_line(values):
    return '    .byte ' + ', '.join('$%02X' % v for v in values)


def program(battery):
    pal = []                                # the 32 bytes of $3F00-$3F1F
    for p in BG_PALETTES:
        pal += [BACKDROP, *p]
    for _ in range(4):
        pal += [BACKDROP, *SPRITE_PALETTE]
    oam = []
    for x, line, tile, attr in SPRITES:
        oam += [line - 1, tile, attr, x]
    if battery:                             # start hidden (Y $FF); the NMI shows the set bits
        for x, line, tile, attr in BIT_SPRITES:
            oam += [0xFF, tile, attr, x]
    pal_select = [BACKDROP, *BG_PALETTES[0]] + list(ALT_PALETTE0)

    if battery:
        start_code = '''
    LDA prev            ; Start pressed this frame, not held before: count it
    EOR #$FF
    AND pad
    AND #$10
    BEQ no_start
    INC $6000
no_start:
    LDA pad
    STA prev
    LDA $6000           ; show the counter: sprite 8 + i is visible when bit (7 - i) is set
    STA tmp
    LDX #0
show_bits:
    ASL tmp
    LDA #$FF
    BCC bit_clear
    LDA #207
bit_clear:
    STA $0220,X
    INX
    INX
    INX
    INX
    CPX #32
    BNE show_bits
'''
    else:
        start_code = ''

    src = '''
; Retro Plus NES test ROM (see the top of nes_testrom.py for what it shows)
sx = $00                ; scroll x
sy = $01                ; scroll y
pad = $02               ; controller 1, A $80 B $40 Select $20 Start $10 Up $08 Down $04 Left $02 Right $01
prev = $03              ; pad of the previous frame
tmp = $04
row = $05
PPUCTRL = $2000
PPUMASK = $2001
PPUSTATUS = $2002
OAMADDR = $2003
PPUSCROLL = $2005
PPUADDR = $2006
PPUDATA = $2007
OAMDMA = $4014
JOY1 = $4016

    .org $8000
reset:
    SEI
    CLD
    LDX #$40
    STX $4017           ; frame counter: no IRQ
    LDX #$FF
    TXS
    INX                 ; X = 0
    STX PPUCTRL         ; NMI and rendering off
    STX PPUMASK
    STX $4010           ; DMC IRQ off
    LDA #$01            ; pulse 1 tone: 50% duty, constant volume 15, period $0FD
    STA $4015
    LDA #$BF
    STA $4000
    LDA #$00
    STA $4001
    LDA #$FD
    STA $4002
    LDA #$00
    STA $4003
wait1:                  ; first vblank
    BIT PPUSTATUS
    BPL wait1
    LDX #0              ; clear the zero page, hide all sprites in the OAM shadow
clear:
    LDA #0
    STA $00,X
    LDA #$FF
    STA $0200,X
    INX
    BNE clear
wait2:                  ; second vblank: the PPU is warm
    BIT PPUSTATUS
    BPL wait2

    LDA #$3F            ; palettes
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDX #0
load_pal:
    LDA palette,X
    STA PPUDATA
    INX
    CPX #32
    BNE load_pal

    LDA #$20            ; nametable A
    JSR fill_nt
    LDA #$28            ; nametable B, the same
    JSR fill_nt

    LDX #0              ; sprites
load_oam:
    LDA oamdata,X
    STA $0200,X
    INX
    CPX #OAMLEN
    BNE load_oam

wait3:                  ; start in vblank
    BIT PPUSTATUS
    BPL wait3
    LDA #$80
    STA PPUCTRL         ; NMI on, nametable 0
    LDA #0
    STA PPUSCROLL
    STA PPUSCROLL
    LDA #$1E
    STA PPUMASK         ; background and sprites, left 8 pixels shown
idle:
    JMP idle            ; everything else happens in the NMI

; A = high byte of the nametable address: tile = (row + col) & 3, then 64 attribute bytes
fill_nt:
    STA PPUADDR
    LDA #0
    STA PPUADDR
    LDY #0
fill_row:
    STY row
    LDX #0
fill_col:
    TXA
    CLC
    ADC row
    AND #3
    STA PPUDATA
    INX
    CPX #32
    BNE fill_col
    INY
    CPY #30
    BNE fill_row
    LDX #0              ; attribute rows alternate $50 (palettes 0, 1) and $FA (2, 3)
fill_attr:
    TXA
    AND #8
    BEQ attr_even
    LDA #$FA
    BNE attr_write      ; always: $FA is not zero
attr_even:
    LDA #$50
attr_write:
    STA PPUDATA
    INX
    CPX #64
    BNE fill_attr
    RTS

nmi:
    PHA
    TXA
    PHA
    LDA #1              ; read controller 1
    STA JOY1
    LDA #0
    STA JOY1
    LDX #8
read_pad:
    LDA JOY1
    LSR A
    ROL pad
    DEX
    BNE read_pad

    LDA pad             ; right: scroll x
    AND #$01
    BEQ no_right
    INC sx
no_right:
    LDA pad             ; down: scroll y, 239 wraps to 0
    AND #$04
    BEQ no_down
    INC sy
    LDA sy
    CMP #240
    BNE no_down
    LDA #0
    STA sy
no_down:
''' + start_code + '''
    LDA #0              ; sprites
    STA OAMADDR
    LDA #2
    STA OAMDMA

    LDA #$3F            ; background palette 0: normal, or the other set while A is held
    STA PPUADDR
    LDA #$00
    STA PPUADDR
    LDX #0
    LDA pad
    AND #$80
    BEQ pal_normal
    LDX #4
pal_normal:
    LDA palsel,X
    STA PPUDATA
    LDA palsel+1,X
    STA PPUDATA
    LDA palsel+2,X
    STA PPUDATA
    LDA palsel+3,X
    STA PPUDATA

    LDA #$80            ; $2006 use scrambled the scroll bits: nametable, then x and y
    STA PPUCTRL
    LDA sx
    STA PPUSCROLL
    LDA sy
    STA PPUSCROLL
    PLA
    TAX
    PLA
    RTI

irq:
    RTI

palette:
''' + bytes_line(pal[:16]) + '\n' + bytes_line(pal[16:]) + '''
palsel:
''' + bytes_line(pal_select) + '''
oamdata:
''' + '\n'.join(bytes_line(oam[i:i + 4]) for i in range(0, len(oam), 4)) + '''
OAMLEN = ''' + str(len(oam)) + '''

    .org $FFFA
    .word nmi, reset, irq
'''
    return src


def chr_rom():
    data = bytearray(8192)
    for n in range(4):                      # solid colour n
        data[n * 16:n * 16 + 8] = bytes([0xFF if n & 1 else 0] * 8)
        data[n * 16 + 8:n * 16 + 16] = bytes([0xFF if n & 2 else 0] * 8)
    t = 4 * 16                              # mosaic: colour (x & 1) | ((y & 1) << 1)
    for y in range(8):
        data[t + y] = 0x55
        data[t + 8 + y] = 0xFF if y & 1 else 0x00
    return bytes(data)


def build(battery):
    image, listing = assemble(program(battery))
    prg = bytearray([0xFF] * 0x8000)
    for addr, b in image.items():
        if addr < 0x8000 or addr > 0xFFFF:
            raise AsmError('address out of PRG: $%04X' % addr)
        prg[addr - 0x8000] = b
    header = bytearray(16)
    header[0:4] = b'NES\x1a'
    header[4] = 2                           # 2 x 16 KB PRG
    header[5] = 1                           # 1 x 8 KB CHR
    header[6] = 0x02 if battery else 0x00   # horizontal mirroring, battery bit
    return bytes(header) + bytes(prg) + chr_rom(), listing


def main():
    ap = argparse.ArgumentParser(description='Write the Retro Plus NES test ROM (mapper 0, horizontal mirroring).')
    ap.add_argument('-o', metavar='FILE', help='iNES file to write')
    ap.add_argument('--battery', action='store_true', help='battery bit, Start counter at $6000')
    ap.add_argument('--listing', action='store_true', help='print the assembly with addresses')
    args = ap.parse_args()
    if not args.o and not args.listing:
        ap.error('give -o FILE and/or --listing')
    rom, listing = build(args.battery)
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
        sys.exit('nes_testrom.py: ' + str(e))
