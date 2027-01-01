#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
"""The length and CRC-32 a rewrite checks its routine's bytes by (runtime/rewrite.h), from a RAM dump
(naomi-headless --dump-ram FRAME:FILE, main RAM from 0x0C000000).

    routine_crc.py RAM START END [START END ...]     (addresses in hex; END is past the last byte)
"""
import sys
import zlib


def main():
    if len(sys.argv) < 4 or len(sys.argv) % 2:
        print(__doc__)
        return 2
    ram = open(sys.argv[1], 'rb').read()
    for i in range(2, len(sys.argv), 2):
        start, end = int(sys.argv[i], 16), int(sys.argv[i + 1], 16)
        data = ram[(start & 0x1FFFFFF):(end & 0x1FFFFFF)]
        print(f"{start:08X} length 0x{end - start:X} crc 0x{zlib.crc32(data):08X}u")
    return 0


if __name__ == '__main__':
    sys.exit(main())
