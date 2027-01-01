#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""The parts of a program that a game loads over one another (a character's own code, for either player), straight from its ROMs.

  modules.py GAME.CFG ROM_FOLDER OUT.txt        lines for translate.py

Playing finds only the parts that were loaded in that play: every character on both sides would have to be met. Where they are in the ROMs
as the memory gets them, game.cfg says so: `code_parts = REGION`. Where each is loaded to is not written down for us, but its own calls
tell: from the right place, all of them land on a routine's first instruction. `code_parts = REGION ADDRESS...` helps where parts stand
too close to each other to be told apart: the addresses they are loaded to."""
import bisect, collections, os, struct, sys, zipfile, zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from translate import Op

SIZE = 0x10000    # of what is loaded to one address at most
CALLS = 5         # that agree, at least
RETURN = 0x03E00008
GAP = 0x600       # words between two returns at most in one stretch of code
NEAR = 0x300      # words: as far as a jump goes inside a routine
CHANGE = 38       # what another address must have for it before it is believed
BESIDE = 0x800    # words before a part's first called routine and behind its last that may be its own


def region(cfg, folder, wanted):
    data, zips = bytearray(), {}
    for line in open(cfg):
        if not line.startswith('file ='):
            continue
        name, at, size, what = line[6:].split()
        name, _, side = name.partition('/')  # (REGION/2, /4, /4w: ROMs side by side, as boards/zn/romset.cpp has them)
        if name != wanted:
            continue
        crc = int(what.split(':')[1], 16)
        for f in sorted(os.listdir(folder)):
            if f.endswith('.zip') and (f not in zips):
                try:
                    zips[f] = {i.CRC: i.filename for i in zipfile.ZipFile(os.path.join(folder, f)).infolist()}
                except zipfile.BadZipFile:
                    zips[f] = {}
        f = next((f for f in zips if crc in zips[f]), None)
        if f is None:
            sys.exit('modules.py: %s is not there' % what)
        part = zipfile.ZipFile(os.path.join(folder, f)).read(zips[f][crc])
        at = int(at, 16)
        wide, step = (2, 4) if side == '4w' else (1, int(side or 1))
        end = at - at % step + len(part) // wide * step
        if len(data) < end:
            data.extend(bytes(end - len(data)))
        for k in range(wide):
            data[at + k:end:step] = part[k::wide]
    return data


def parts(words, slot):
    """What is loaded to `slot` or behind it: (where the slot's first byte is in the ROM, then the part's words: from there to behind the last
    one its calls reach)"""
    first = [i for i, w in enumerate(words) if w >> 16 == 0x27BD and w & 0x8000]  # addiu sp, sp, -n
    routine, low = set(first), slot & 0x0FFFFFFF
    calls = [(i, ((w & 0x3FFFFFF) << 2) - low) for i, w in enumerate(words) if w >> 26 == 3 and low <= (w & 0x3FFFFFF) << 2 < low + SIZE]
    where = [i for i, _ in calls]
    votes = collections.Counter()
    for i, to in calls:
        for k in range(bisect.bisect_left(first, i - SIZE // 4), bisect.bisect_right(first, i + SIZE // 4)):
            votes[first[k] * 4 - to] += 1
    kept = []  # (calls that agree, beginning, first, last)
    for at, n in votes.items():
        if n < CALLS or at < -SIZE:
            continue
        near = range(bisect.bisect_left(where, at // 4), bisect.bisect_left(where, (at + SIZE) // 4))
        # (the longest run of calls that nearly all land on a routine from this beginning: one that doesn't does not end it)
        run, best, wrong = [], [], 0
        for k in near:
            i, to = calls[k]
            if (at + to) // 4 in routine and at % 4 == 0:
                run += [i, (at + to) // 4]
                wrong = 0
            else:
                wrong += 1
                if wrong == 2:
                    best, run = max(best, run, key=len), []
        best = max(best, run, key=len)
        if len(best) >= 2 * CALLS:
            kept.append((len(best) // 2, at, max(at // 4, 0), max(best)))
    out = []
    for n, at, a, b in sorted(kept, reverse=True):
        if all(b < x or a > y for _, x, y in out):
            out.append((at, a, b))
    # (what lies between two parts, called by nobody here, may be either's)
    out.sort(key=lambda o: o[1])
    whole = []
    for k, (at, a, b) in enumerate(out):
        before = out[k - 1][2] + 1 if k else 0
        after = out[k + 1][1] if k + 1 < len(out) else len(words)
        whole.append((at, max(before, a - BESIDE, (at + 3) // 4, 0), min(after, b + BESIDE, (at + SIZE) // 4)))
    return whole


def starts(words, begin, end):
    """Where routines begin: at their first instruction (addiu sp, sp, -n), or behind another's return"""
    out = set()
    for i in range(begin, end):
        if words[i] >> 16 == 0x27BD and words[i] & 0x8000:
            out.add(i)
        elif words[i] == RETURN:
            j = i + 2
            while j < len(words) and words[j] == 0 and j < i + 6:
                j += 1
            out.add(j)
    return out


def labels(words, begin, end):
    """Where a jump inside a routine may go: what the branches go to, what follows a jump, and where ra is fetched to return"""
    out = set()
    for i in range(begin, end):
        w, g = words[i], words[i] >> 26
        if g in (1, 4, 5, 6, 7):
            out.add(i + 1 + (w & 0xFFFF) - ((w & 0x8000) << 1))
            if w >> 16 == 0x1000:
                out.add(i + 2)
        elif g == 2 or w == RETURN:
            out.add(i + 2)
        elif w >> 16 == 0x8FBF:
            out.add(i)
    return out


def path(words, begin, end):
    """A run of code as parts, each loaded to its own address: [(first word, last word that says so, loaded to less its place, how many say so)].
    A call goes to where a routine begins, a jump to a label not far off: each says which addresses it would fit. The same characters' code may
    lie there once for each player, one behind the other, so an address holds until there is more for another than the change costs"""
    routines, to_go = sorted(starts(words, begin, end)), labels(words, begin, end)
    said = []  # (word, the addresses it fits, whether it is a call, where it goes)
    for i in range(begin, end):
        g, to = words[i] >> 26, (words[i] & 0x3FFFFFF) << 2
        if g == 3:
            near = routines[bisect.bisect_left(routines, i - SIZE // 4):bisect.bisect_right(routines, i + SIZE // 4)]
            said.append((i, {to - 4 * r for r in near}, True, to))
        elif g == 2:
            said.append((i, {to - 4 * k for k in range(i - NEAR, i + NEAR) if k in to_go}, False, to))
    calls, jumps = collections.defaultdict(set), collections.Counter()
    for i, fits, call, to in said:
        for by in fits:
            if call:
                calls[by].add(to)
            else:
                jumps[by] += 1
    likely = collections.Counter({by: 3 * len(t) + min(jumps[by], 30) for by, t in calls.items() if len(t) >= 3})
    likely.update({by: n for by, n in jumps.items() if n >= 8 and by not in likely})
    states = [by for by, _ in likely.most_common(400)]
    if not states:
        return []
    best, back = [0] * len(states), []
    for i, fits, call, to in said:
        k = max(range(len(states)), key=best.__getitem__)
        change = best[k] - CHANGE
        come = []
        for n, by in enumerate(states):
            if best[n] < change:
                best[n] = change
                come.append((n, k))
            if by in fits:
                best[n] += 3 if call else 1
            elif call and abs(to - by - 4 * i) < SIZE // 4:
                best[n] -= 2  # (it would go there, and no routine begins there)
            elif not call and abs(to - by - 4 * i) >= 4 * NEAR:
                best[n] -= 1  # (no jump inside a routine goes that far)
        back.append(dict(come))
    n = max(range(len(states)), key=best.__getitem__)
    out = []
    last = first = None
    for (i, fits, call, to), come in zip(reversed(said), reversed(back)):
        if states[n] in fits:
            last = i if last is None else last
            first = i
            out.append((n, i, to if call else -i))
        n = come.get(n, n)
    parts = []
    for n, i, what in reversed(out):
        if not parts or parts[-1][0] != n:
            parts.append([n, i, i, set()])
        parts[-1][2] = i
        parts[-1][3].add(what)
    return [(a, z, states[n], len(t)) for n, a, z, t in parts if len(t) >= 3]


def areas(words):
    """The stretches of a ROM that are code: (first word, behind the last, loaded to less its place)"""
    returns = [i for i, w in enumerate(words) if w == RETURN]
    groups = []
    for i in returns:
        if groups and i - groups[-1][-1] < GAP:
            groups[-1].append(i)
        else:
            groups.append([i])
    out, unclear, last = [], 0, 0
    for g in groups:
        if len(g) < CALLS:
            continue
        begin, end = max(last, g[0] - 0x2000), min(len(words), g[-1] + 2)  # (Fighting Layer has routines of 9 KB before their first return)
        parts = path(words, begin, end)
        for n, (a, z, by, _) in enumerate(parts):
            # (apart where the least code is: behind a return, before the longest way to the next)
            if n + 1 < len(parts):
                between = [r for r in g if z <= r < parts[n + 1][1]] or [z]
                following = [r for r in g if r > between[0]][:len(between)] or [end]
                cut = max(zip(between, following), key=lambda x: x[1] - x[0] if x[0] <= parts[n + 1][0] else 0)[0] + 2
            else:
                cut = end
            out.append((begin, cut, by))
            begin = cut
        if not parts:
            unclear += len(g)
        last = end
    return out, unclear


def known(w):
    """Whether this could be an instruction of a program's"""
    op = Op(0, w)
    g = op.group
    if g == 0:
        return op.fn in (0, 2, 3, 4, 6, 7, 8, 9, 12, 13, 16, 17, 18, 19, 24, 25, 26, 27) or 32 <= op.fn <= 39 or op.fn in (42, 43)
    if g == 1:
        return op.rt in (0, 1, 16, 17)
    if g == 0x10:
        return op.rs in (0, 4, 16)
    if g == 0x12:
        return op.rs in (0, 2, 4, 6) or op.rs >= 16
    return g in (2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 32, 33, 34, 35, 36, 37, 38, 40, 41, 42, 43, 46, 50, 58)


def spans(words, begin, end, called):
    """The code in a stretch (of words): from a routine that is called, or begins as one does, for as long as it reads as instructions"""
    done, out = begin, []
    for i in sorted(called | {i for i in range(begin, end) if words[i] >> 16 == 0x27BD and words[i] & 0x8000}):
        if i < done or i >= end:
            continue
        j, last = i, None
        while j < len(words) and (j < end or last is None and j < end + 700) and known(words[j]):
            if words[j] == RETURN:
                last = j + 2
            j += 1
        if last is None:
            continue
        # (what follows the last return is data that happens to read as instructions)
        done = last
        out.append((i, done))
    return out


def main():
    cfg, folder, out = sys.argv[1:]
    said = [line.split('=', 1)[1].split() for line in open(cfg) if line.startswith('code_parts =')]
    if not said:
        return
    lines = set()
    for name, *slots in said:
        data = region(cfg, folder, name)
        for off in range(4):  # (Rival Schools has half its code two bytes off)
            if slots:
                break
            words = struct.unpack('<%dI' % ((len(data) - off) // 4), data[off:off + (len(data) - off) // 4 * 4])
            found, unclear = areas(words)
            for begin, end, by in found:
                called = {(((w & 0x3FFFFFF) << 2) - by) // 4 for w in words[begin:end] if w >> 26 == 3}
                for i, j in spans(words, begin, end, {i for i in called if begin <= i < end}):
                    lines.add('C %x:%s' % (0x80000000 + i * 4 + by, ','.join('%x' % w for w in words[i:j])))
            if found:
                print('%s+%d: %d stretches of code; where %d more routines belong is not clear' % (name, off, len(found), unclear))
        words = struct.unpack('<%dI' % (len(data) // 4), data[:len(data) & ~3])
        for slot in (int(s, 16) for s in slots):
            found = parts(words, slot)
            low = slot & 0x0FFFFFFF
            for at, begin, end in found:
                called = {(at + ((w & 0x3FFFFFF) << 2) - low) // 4 for w in words[begin:end] if w >> 26 == 3 and low <= (w & 0x3FFFFFF) << 2 < low + SIZE}
                for i, j in spans(words, begin, end, {i for i in called if i >= begin}):
                    lines.add('C %x:%s' % (slot + i * 4 - at, ','.join('%x' % w for w in words[i:j])))
            print('%s at %08X: %d parts' % (name, slot, len(found)))
    text = '\n'.join(sorted(lines)) + '\n'
    open(out, 'w').write(text)


if __name__ == '__main__':
    main()
