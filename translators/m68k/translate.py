#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""An ST-V game's sound driver (68000) as C++ (boards/stv/sound_native.h says what it is written in terms of).

  translate.py FOUND... OUT_FILE     FOUND: the .sound files of mare-stv-explore's --explore, any number of runs of one game

What was found together goes into one picture of the sound RAM as long as it agrees with it; its code is cut into units."""
import os, sys, zlib

MOST = 400  # instructions in a unit


def ends(w):
    return w in (0x4E75, 0x4E73, 0x4E77) or w & 0xFF00 == 0x6000 or w & 0xFFC0 == 0x4EC0


def target(pc, words):
    w = words[0]
    if w >> 12 == 6 and w & 0xFF:
        return pc + 2 + ((w & 0xFF) ^ 0x80) - 0x80
    if w >> 12 == 6 or w & 0xF0F8 == 0x50C8:
        return pc + 2 + (words[1] ^ 0x8000) - 0x8000
    return None


def elsewhere(w):
    """Whether it may lead elsewhere than on or to its target"""
    return w & 0xFF80 == 0x4E80 or w & 0xFF00 == 0x6100 or 0x4E40 <= w < 0x4E50 or w == 0x4E76 or w == 0x4E72 or w & 0xF1C0 == 0x4180 or w & 0xF0C0 == 0x80C0


def cut(code, versions):
    """Stretches of instructions, one right behind the other, cut when long, and wherever other images begin or cease to differ: a driver
    may write over a few of its own (a branch, by NOPs, and back), and what is around them stays right"""
    out, now, at = [], [], None
    for pc in sorted(code):
        if now and (pc != at or len(now) >= MOST or versions[pc] != versions[now[-1]]):
            out.append(now)
            now = []
        if now or not out or pc >= at:
            now.append(pc)
            at = pc + 2 * len(code[pc])
        # (else: inside another instruction, as a wrong guess gives: left to the interpreter)
    if now:
        out.append(now)
    return out


def main():
    images = []  # (what is where: the instructions, and every word of them)
    lines = [line for f in sys.argv[1:-1] for line in open(f)]
    live = {(int(a, 16), int(w, 16)) for line in lines if line[0] == '?' for a, w in [line[2:].split(':')]}
    for line in lines:
        if line[0] != '?':
            batch = {}
            for x in line.split():
                at, words = x.split(':')
                batch[int(at, 16)] = tuple(int(w, 16) for w in words.split(','))
            held = {pc + 2 * n: w for pc, words in batch.items() for n, w in enumerate(words) if not n or (pc, words[0]) not in live}
            best, most = None, -1
            for image in images:
                if all(image[1].get(at, w) == w for at, w in held.items()):
                    # (the one it has most in common with, or joins on to)
                    near = sum(4 if at in image[1] else (at - 2 in image[1]) + (at + 2 in image[1]) for at in held)
                    if near > most:
                        best, most = image, near
            if best is None:
                best = ({}, {})
                images.append(best)
            best[0].update(batch)
            best[1].update(held)
    images = [image for image, _ in images]
    units, text = {}, []
    versions = {}
    held = [{pc + 2 * n: w for pc, words in image.items() for n, w in enumerate(words) if not n or (pc, words[0]) not in live} for image in images]
    for i, image in enumerate(images):  # (by image and instruction: which others have something else there)
        versions[i] = {pc: frozenset(j for j, other in enumerate(held) if any(other.get(pc + 2 * n, w) != w for n, w in enumerate(words)
                                     if not n or (pc, words[0]) not in live)) for pc, words in image.items()}
    for i, image in enumerate(images):
        for pcs in cut(image, versions[i]):
            words = [w for pc in pcs for w in image[pc]]
            name = '%05X_%08X' % (pcs[0], zlib.crc32(b''.join(w.to_bytes(2, 'big') for w in words)))
            if name in units:
                continue
            units[name] = (pcs[0], len(words), ''.join('i' + ('?' if (pc, image[pc][0]) in live else '-') * (len(image[pc]) - 1) for pc in pcs))
            index = {pc: i for i, pc in enumerate(pcs)}
            out = ['static const uint16_t w_%s[] = {%s};' % (name, ', '.join('0x%X' % ((w & 0xFF) << 8 | w >> 8) for w in words)),
                   'static void u_%s(M68K &c, uint32_t limit, uint32_t entry) {' % name, '    SoundRun n(c, limit);', '    switch (entry) {']
            out += ['    case %d: goto E%d;' % ((pc - pcs[0]) // 2, i) for pc, i in index.items()] + ['    default: return;', '    }']
            for i, pc in enumerate(pcs):
                words = image[pc]
                w = words[0]
                if i:
                    out += ['L%d:' % i, '    if (n.Stop()) { return; }']
                else:
                    out += ['L0:', '    if (n.Stop()) { return; }']
                out += ['E%d: // %05X' % (i, pc), '    n.Live<0x%X>();' % w if (pc, w) in live else '    n.Do<%s>();' % ', '.join('0x%X' % x for x in words)]
                to = target(pc, words)
                if to in index and w & 0xFF00 != 0x6100:
                    out.append('    if (c.pc == 0x%X) { goto L%d; }' % (to, index[to]))
                if ends(w) or i + 1 == len(pcs):
                    out.append('    return;')
                elif to is not None or elsewhere(w) or (pc, w) in live:
                    out.append('    if (c.pc != 0x%X) { return; }' % pcs[i + 1])
            text += out + ['}']
    text = ['// Written by translators/m68k/translate.py from the game\'s own sound driver: not to be edited, nor shared', '#include "sound_native.h"', 'namespace mare::stv::sound {'] + text
    text += ['static const SoundUnit kUnits[] = {'] + ['    {0x%X, %d, w_%s, "%s", u_%s},' % (at, count, name, begins, name) for name, (at, count, begins) in units.items()] + ['};' if units else '    {}};']
    text += ['const SoundUnit *const kSoundUnits = kUnits;', 'const size_t kSoundUnitCount = %d;' % len(units), '} // namespace mare::stv::sound', '']
    os.makedirs(os.path.dirname(sys.argv[-1]), exist_ok=True)
    text = '\n'.join(text)
    if not os.path.exists(sys.argv[-1]) or open(sys.argv[-1]).read() != text:
        open(sys.argv[-1], 'w').write(text)
    print('%d instructions of the sound driver in %d units, from %d images' % (sum(len(i) for i in images), len(units), len(images)))


main()
