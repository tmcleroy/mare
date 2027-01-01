#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#
# Fetch a game's names into work/symbols/<game>.txt (every name) and <game>.functions.tsv (each routine's address,
# size, name and source file), for tools/sym.py and tools/sh4dis.py.
#
#     tools/symbols.sh [GAME...]      (default: every game that has a map: cvs2 cvs2mf mvsc2)
#
# The names come from gibletto's byte-matching decompilations of the same discs, which are AGPL-3.0, so they are
# fetched (at a fixed commit, hash-checked) and kept in work/, never committed here. Our addresses are theirs:
#   cvs2   gibletto/cvs2-naomi-dc symbols_us.txt + functions_us.tsv, the US disc GDL-0008 (MAME cvs2), naomicomp's
#   cvs2mf gibletto/cvs2-naomi-dc symbols.txt + functions.tsv, the Japanese disc GDL-0007A (MAME cvs2mf)
#   mvsc2  gibletto/mvc2-naomi-dc symbols.txt + functions.tsv, the program ROM epr-23085a (MAME mvsc2)
# Each line is "ADDRESS name [file]". Use them for reading and naming; write our own code (docs/READABLE.md).
set -eu
cd "$(dirname "$0")/.."

fetch() { # output repo commit file sha256
    out=work/symbols/$1
    if [ -f "$out" ] && [ "$(shasum -a 256 "$out" | cut -d' ' -f1)" = "$5" ]; then
        echo "$out (already there)"
        return
    fi
    mkdir -p work/symbols
    curl -fsSL "https://raw.githubusercontent.com/gibletto/$2/$3/$4" -o "$out.part"
    got=$(shasum -a 256 "$out.part" | cut -d' ' -f1)
    if [ "$got" != "$5" ]; then
        rm -f "$out.part"
        echo "$1: $4 has sha256 $got, expected $5" >&2
        exit 1
    fi
    mv "$out.part" "$out"
    echo "$out ($(wc -l < "$out" | tr -d ' ') lines)"
}

[ $# -gt 0 ] || set -- cvs2 cvs2mf mvsc2
for game in "$@"; do
    case $game in
    cvs2)
        c=2d5a982ec239d76994951beda24831fbcc0e80cd
        fetch cvs2.txt cvs2-naomi-dc $c symbols_us.txt bfae07299b80b9362a747db01792f68e2c9bf9aa2b6263204b7cc175787d1f7e
        fetch cvs2.functions.tsv cvs2-naomi-dc $c functions_us.tsv 5b0810b7e373f50ceca766c2ba2a478e85ddf28a489a75da16d7783144167130
        ;;
    cvs2mf)
        c=2d5a982ec239d76994951beda24831fbcc0e80cd
        fetch cvs2mf.txt cvs2-naomi-dc $c symbols.txt 7cf2323481d3ee369d77557ccffb420270c0ba18e8c9b8753801076a91501164
        fetch cvs2mf.functions.tsv cvs2-naomi-dc $c functions.tsv 48674175bededd8912e2b67770c4beb98521c50616bf4fcc183627a924747985
        ;;
    mvsc2)
        c=a65752dcd4d1f18929a00c79a795a66242c405a3
        fetch mvsc2.txt mvc2-naomi-dc $c symbols.txt 152467e02050411d3a3c6e0793a11b2d16ba8b78d6e65da9e8b386e688fcd43f
        fetch mvsc2.functions.tsv mvc2-naomi-dc $c functions.tsv a97d7934670e2e4708186c0ca017acb51dbb0a47a2e4b1c82f6ddaa7cef17fe6
        ;;
    *) echo "$game: no symbol map (only cvs2, cvs2mf and mvsc2 have one)" >&2; exit 1 ;;
    esac
done
