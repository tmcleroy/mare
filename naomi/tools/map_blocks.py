#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
"""Carry one version's block list to another version of the same program, by the routines' names.

    map_blocks.py FROM_GAME TO_GAME     e.g. map_blocks.py cvs2 cvs2mf

Each block of games/FROM_GAME/block_list in a routine (work/symbols/FROM_GAME's routine table: tools/symbols.sh) is put
at the same offset in the routine of the same name in TO_GAME's, with its length and hash as they were; blocks outside
any named routine, or in one the other version lacks, are left out (those below the program, the board's own code,
are kept where they are). The hash then decides: tools/translate.sh's
--block-code takes a block only where TO_GAME's code at the address has it, so a routine that changed between the
versions keeps only what is the same, and the rest is found by running the game (tools/translate.sh, explore.sh). The
result is merged into games/TO_GAME/block_list (tools/merge_blocks.py's format: one file per 256 KB).
"""
import os
import sys

import sym

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
HEADER = ("# naomicomp block list: address, length in instructions, the first 12 hex digits of the code's SHA-256 (found: "
          "not seen running, found by following the code). No code: tools/translate.sh reads it from your set\n")


def routines(game):
    table = sym.load(game)
    starts = table.routines
    names = {a: table.names[a][0] for a in starts}
    return table, starts, names


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    src, dst = sys.argv[1], sys.argv[2]
    s_table, _, _ = routines(src)
    d_table, d_starts, d_names = routines(dst)
    where = {}
    for a in d_starts:
        where.setdefault(d_names[a], a)
    folder = os.path.join(ROOT, "games", src, "block_list")
    lines = {}
    kept = dropped = 0
    for name in sorted(os.listdir(folder)):
        for line in open(os.path.join(folder, name)):
            if line.startswith("#") or not line.strip():
                continue
            parts = line.split()
            address = int(parts[0], 16)
            region = address & 0xE0000000
            if 0x0C000000 <= (address & 0x1FFFFFFF) < 0x0C021000:
                # (below the program: the board's own code the boot puts there, the same on every version)
                lines[address] = line.rstrip("\n")
                kept += 1
                continue
            label = s_table.lookup(address)
            if not label or (address & 0x1FFFFFFF) < 0x0C000000:
                dropped += 1
                continue
            base, _, offset = label.partition("+0x")
            start = [a for a in s_table.routines if s_table.names[a][0] == base]
            if not start or base not in where:
                dropped += 1
                continue
            to = (where[base] + (int(offset, 16) if offset else 0)) | region
            lines[to] = " ".join(["%08X" % to] + parts[1:])
            kept += 1
    out = os.path.join(ROOT, "games", dst, "block_list")
    os.makedirs(out, exist_ok=True)
    files = {}
    for a in sorted(lines):
        files.setdefault("%08X.txt" % (a & ~0x3FFFF), []).append(lines[a])
    for name, entries in files.items():
        path = os.path.join(out, name)
        have = {}
        if os.path.exists(path):
            for line in open(path):
                if not line.startswith("#") and line.strip():
                    have[int(line.split()[0], 16)] = line.rstrip("\n")
        for e in entries:
            have.setdefault(int(e.split()[0], 16), e)
        with open(path, "w") as f:
            f.write(HEADER)
            for a in sorted(have):
                f.write(have[a] + "\n")
    print("%s -> %s: %d blocks carried over, %d left out (outside a named routine, or one %s lacks)" % (src, dst, kept, dropped, dst))
    return 0


if __name__ == "__main__":
    sys.exit(main())
