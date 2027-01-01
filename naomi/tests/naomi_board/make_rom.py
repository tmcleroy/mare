#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
# make_rom.py PROGRAM.bin OUT.bin: the program as a NAOMI cartridge or net DIMM image. The header is this project's own,
# laid out as the NAOMI BIOS reads one (MAME's naomi.cpp describes it): "NAOMI", the maker and the titles, the program's
# pieces to load (cart offset, RAM address, length) and where to start. The known pattern the program checks its reads
# against goes at 0x100000.
import struct
import sys

LOAD = 0x0C020000    # (main RAM, where board_test.ld puts the program)
ENTRY = 0x0C020000
PROGRAM_AT = 0x10000
PATTERN_AT = 0x100000
PATTERN_WORDS = 0x20000
SIZE = 0x200000


def text(s, n):
    return s.encode('ascii').ljust(n, b' ')[:n]


def main():
    program = open(sys.argv[1], 'rb').read()
    program += b'\0' * (-len(program) % 4)
    assert PROGRAM_AT + len(program) <= PATTERN_AT, 'the program is too large'
    rom = bytearray(b'\xff' * SIZE)
    h = bytearray(0x500)
    h[0x000:0x010] = text('NAOMI', 16)
    h[0x010:0x030] = text('NAOMICOMP', 32)
    for region in range(8):  # (Japan, USA, Export, Korea, Australia, three spare)
        h[0x030 + region * 32:0x050 + region * 32] = text('NAOMI BOARD TEST', 32)
    struct.pack_into('<HBB', h, 0x130, 2026, 12, 5)
    h[0x134:0x138] = b'BTST'
    for at in (0x360, 0x3C0):  # (the game's pieces, and the test mode's: the same program)
        struct.pack_into('<III', h, at, PROGRAM_AT, LOAD, len(program))
        struct.pack_into('<I', h, at + 12, 0xFFFFFFFF)
    struct.pack_into('<II', h, 0x420, ENTRY, ENTRY)
    h[0x428] = 0xFF  # every region
    h[0x429] = 0x0F  # one to four players
    h[0x42A] = 0x01  # 31 kHz
    h[0x42B] = 0x01  # a horizontal monitor
    # (the BIOS turns the image away, "ERROR 02 THIS GAME IS NOT ACCEPTABLE BY MAIN BOARD", while this word is 0: as
    # an erased ROM reads it is taken; found by trying in naomicomp, which runs the BIOS's own check)
    struct.pack_into('<I', h, 0x4FC, 0xFFFFFFFF)
    rom[0:len(h)] = h
    rom[PROGRAM_AT:PROGRAM_AT + len(program)] = program
    for i in range(PATTERN_WORDS):
        v = ((i * 0x9E3779B1) & 0xFFFFFFFF) ^ (i >> 3)
        struct.pack_into('<I', rom, PATTERN_AT + i * 4, v)
    open(sys.argv[2], 'wb').write(rom)


main()
