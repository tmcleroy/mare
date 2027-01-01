#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
"""Folds block recordings (--record-blocks files: address and code bytes) into a game's block list.

    merge_blocks.py LIST [RECORDED.txt...]   (a RECORDED that is a folder is a list in LIST's form, as explore.sh
                                             leaves work/<id>/blocks-explore.txt)

LIST is games/<id>/block_list/, the tracked list: a block per line, its address, its length in instructions and the
first 12 hex digits of its code's SHA-256, never the code (the code is read from the player's own set when the game
is translated: naomi-headless --block-code). Each version of a block (an address and its code: code loaded over other
code has more than one) once; a block seen running anywhere is kept as run, one only found by following the code
(`found`) stays marked so. Written sorted, a file for each 256 KB of addresses (<first address>.txt), so that no file
is large.
"""
import glob
import hashlib
import os
import sys

DIGITS = 12
HEADER = ("# naomicomp block list: address, length in instructions, the first %d hex digits of the code's SHA-256"
          " (found: not seen running, found by following the code). No code: tools/translate.sh reads it from your"
          " set" % DIGITS)


SHARD = 0x40000


def read_list(folder, blocks):
    lines = []
    for path in sorted(glob.glob(os.path.join(folder, "*.txt"))):
        lines += open(path).read().split("\n")
    for line in lines:
        parts = line.split()
        if len(parts) < 3 or line.startswith("#"):
            continue
        key = (int(parts[0], 16), int(parts[1]), parts[2].upper())
        blocks[key] = blocks.get(key, False) or len(parts) == 3


def read_recorded(path, blocks):
    if os.path.isdir(path):
        read_list(path, blocks)  # (a list as tools/explore.sh leaves it: addresses and hashes, no code)
        return
    try:
        lines = open(path).read().split("\n")
    except FileNotFoundError:
        return
    for line in lines:
        parts = line.split()
        if len(parts) < 2 or line.startswith("#"):
            continue
        code = bytes.fromhex(parts[1])
        key = (int(parts[0], 16), len(code) // 2, hashlib.sha256(code).hexdigest()[:DIGITS].upper())
        blocks[key] = blocks.get(key, False) or len(parts) == 2


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    blocks = {}
    read_list(sys.argv[1], blocks)
    before = len(blocks)
    for path in sys.argv[2:]:
        read_recorded(path, blocks)
    shards = {}
    for (pc, length, digest), ran in sorted(blocks.items()):
        shards.setdefault(pc & ~(SHARD - 1), []).append("%08X %d %s%s\n" % (pc, length, digest, "" if ran else " found"))
    os.makedirs(sys.argv[1], exist_ok=True)
    for path in glob.glob(os.path.join(sys.argv[1], "*.txt")):
        os.remove(path)
    for start, lines in shards.items():
        with open(os.path.join(sys.argv[1], "%08X.txt" % start), "w") as out:
            out.write(HEADER + "\n" + "".join(lines))
    print("%s: %d blocks (%d new; %d run, %d found), %d addresses" % (
        sys.argv[1], len(blocks), len(blocks) - before, sum(blocks.values()), len(blocks) - sum(blocks.values()),
        len({pc for pc, _, _ in blocks})))
    return 0


if __name__ == "__main__":
    sys.exit(main())
