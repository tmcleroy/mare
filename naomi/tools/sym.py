#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
"""Names for a game's addresses, from work/symbols/<game>.txt and <game>.functions.tsv (tools/symbols.sh).

    sym.py GAME ADDRESS...       the routine each address is in: 0C0559D0  game_body+0x8  (s_play)
    sym.py GAME PATTERN          the names matching a regular expression, with their addresses
    sym.py GAME --annotate       copy standard input to standard output, naming every main-RAM address in it,
                                 e.g. NAOMICOMP_WATCH=... build/cvs2/cvs2 ... 2>&1 | tools/sym.py cvs2 --annotate

GAME is a game id (cvs2, mvsc2). An address in a routine is named from the routine's start and size; any other is
named only when a data name starts at most 0x100 bytes before it (names carry no sizes), else left unnamed.
"""
import bisect
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
NEAR = 0x100
ADDRESS = re.compile(r"\b(?:0x)?([0-9A-Fa-f]{8})\b")


class Symbols:
    def __init__(self, path):
        self.names = {}  # address -> (name, file)
        self.sizes = {}  # routine address -> size in bytes
        for line in open(path):
            parts = line.split()
            if len(parts) >= 2:
                a = int(parts[0], 16) & 0x1FFFFFFF
                self.names.setdefault(a, (parts[1], parts[2] if len(parts) > 2 else ""))
        functions = path[:-4] + ".functions.tsv" if path.endswith(".txt") else None
        if functions and os.path.isfile(functions):
            for line in open(functions):
                parts = line.rstrip("\n").split("\t")
                if len(parts) >= 3 and not line.startswith("#"):
                    a = int(parts[0], 16) & 0x1FFFFFFF
                    self.sizes[a] = int(parts[1])
                    self.names.setdefault(a, (parts[2], os.path.basename(parts[3]) if len(parts) > 3 else ""))
        self.starts = sorted(self.names)
        self.routines = sorted(self.sizes)

    def lookup(self, address):
        """'name' or 'name+0xN', or None when no name is near enough before it"""
        a = address & 0x1FFFFFFF
        i = bisect.bisect_right(self.routines, a) - 1
        if i >= 0 and a < self.routines[i] + self.sizes[self.routines[i]]:
            start = self.routines[i]
        else:
            i = bisect.bisect_right(self.starts, a) - 1
            if i < 0 or a - self.starts[i] > NEAR or self.starts[i] in self.sizes:
                return None
            start = self.starts[i]
        name = self.names[start][0]
        return name if a == start else "%s+0x%X" % (name, a - start)

    def where(self, address):
        """the source file of the name lookup() gives, or ''"""
        name = self.lookup(address)
        if not name:
            return ""
        start = [s for s in self.starts if self.names[s][0] == name.split("+")[0]]
        return self.names[start[0]][1] if start else ""

    def at(self, address):
        """the name starting exactly at address, or None"""
        hit = self.names.get(address & 0x1FFFFFFF)
        return hit[0] if hit else None


def path_for(game):
    if os.path.isfile(game):
        return game
    path = os.path.join(ROOT, "work", "symbols", game + ".txt")
    if not os.path.isfile(path):
        sys.exit("%s: no symbols; run tools/symbols.sh %s first" % (path, game))
    return path


def load(game):
    return Symbols(path_for(game))


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    syms = load(sys.argv[1])
    args = sys.argv[2:]
    if args == ["--annotate"]:
        for line in sys.stdin:
            found = []
            for m in ADDRESS.finditer(line):
                a = int(m.group(1), 16)
                if 0x0C000000 <= (a & 0x1FFFFFFF) < 0x10000000:
                    name = syms.lookup(a)
                    if name and name not in found:
                        found.append(name)
            line = line.rstrip("\n")
            print(line + ("   ; " + " ".join(found) if found else ""))
        return 0
    if all(re.fullmatch(r"(0x)?[0-9A-Fa-f]{8}", a) for a in args):
        for a in args:
            address = int(a, 16)
            name = syms.lookup(address)
            where = syms.where(address)
            print("%08X  %s%s" % (address, name or "?", "  (%s)" % where if where else ""))
        return 0
    pattern = re.compile(args[0])
    for a in syms.starts:
        name, where = syms.names[a]
        if pattern.search(name):
            print("%08X  %s%s" % (a, name, "  (%s)" % where if where else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
