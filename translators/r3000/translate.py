#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""A PlayStation board's program as C++ (cpus/r3000/native.h says what it is written in terms of).

  translate.py FOUND... OUT_FOLDER     FOUND: files of mare-zn-explore's (--explore), any number of runs of one game, and
                                       of <id>-play's (--missed), and modules.py's

What was found together goes into one picture of the RAM (an image) as long as it agrees with it; a program loaded over another
makes a second. An image's code is cut into units, a routine each, and every distinct unit is written once."""
import os, re, sys, zlib

PER_FILE = 3000   # instructions
MOST = 700        # in a unit
NOPS = 24         # in a row at most, in a program
FORMS = 32        # of one routine at most (--missed): one that writes a word of itself over and over stays with the interpreter


def signed(v):
    return v - 0x10000 if v & 0x8000 else v


class Op:
    def __init__(self, pc, w):
        self.pc, self.w = pc, w
        self.group = w >> 26
        self.rs, self.rt, self.rd = w >> 21 & 31, w >> 16 & 31, w >> 11 & 31
        self.sh, self.fn, self.imm = w >> 6 & 31, w & 63, signed(w & 0xFFFF)
        g = self.group
        self.branch = g in (1, 2, 3, 4, 5, 6, 7) or (g == 0 and self.fn in (8, 9))
        if g == 1 and self.rt not in (0, 1, 16, 17):
            self.branch = False
        self.target = None
        if g in (1, 4, 5, 6, 7):
            self.target = (pc + 4 + (self.imm << 2)) & 0xFFFFFFFF
        elif g in (2, 3):
            self.target = (pc + 4 & 0xF0000000) | (w & 0x3FFFFFF) << 2
        self.always = g == 2 or (g == 0 and self.fn == 8) or (g == 4 and self.rs == self.rt)
        # (a call's target is another routine)
        self.inside = self.target if g in (1, 2, 4, 5, 6, 7) else None


READS = {0: 3, 1: 1, 2: 0, 3: 0, 4: 3, 5: 3, 0x0F: 0, 0x12: 0, 0x22: 3, 0x26: 3}


def reads(g):
    return READS.get(g, 3 if 0x28 <= g <= 0x2E else 1)


def reg(n):
    return 'r[%d]' % n if n else '0u'


def plus(rs, imm):
    if imm == 0:
        return reg(rs)
    if rs == 0:
        return '0x%Xu' % (imm & 0xFFFFFFFF)
    return 'r[%d] %s %du' % (rs, '-' if imm < 0 else '+', abs(imm))


def clear(line, r):  # NativeRun::Clear
    g = line >> 26
    if g in (2, 3):  # (j, jal: no register but the last)
        return g == 2 or r != 31
    if g in (0x32, 0x3A):  # (lwc2, swc2: the second is one of the GTE's)
        return line >> 21 & 31 != r
    return line == 0 or ((line >> 21 & 31) != r and (line >> 16 & 31) != r and (line >> 26 != 0 or (line >> 11 & 31) != r) and (g != 1 or r != 31))


def pair(line, r):
    return line >> 26 in (0x22, 0x26) and (line >> 16 & 31) == r and (line >> 21 & 31) != r


def again(line, r):  # NativeRun::Again
    return r != 0 and line >> 26 in (0x20, 0x21, 0x23, 0x24, 0x25) and (line >> 16 & 31) == r and (line >> 21 & 31) != r


def held(line, r):  # NativeRun::ForGte
    s = line >> 21 & 31
    return r != 0 and line >> 26 == 0x12 and not clear(line, r) and (s >= 16 or s in (0, 2, 4, 6))


def body(o, following, slot, hold=None):
    """The instruction's lines. `following`: the word behind it (None: not known). In a delay slot what is behind it is n.then. `hold`: the label of
    the instruction behind it as it is with this one's load on its way (in a delay slot: there is one somewhere)"""
    g, rs, rt, rd = o.group, o.rs, o.rt, o.rd
    a, b = reg(rs), reg(rt)
    hand = 'return n.LeaveSlot(0x%Xu, true);' % o.pc if slot else 'x = 0x%Xu; goto step;' % o.pc
    take = 'n.Take(%d, %d, %d);' % (rs, rt, reads(g))
    here = '0x%Xu, %s' % (o.pc, 'true' if slot else 'false')
    onward = 'goto jump;' if slot else 'x = 0x%Xu; goto leave;' % (o.pc + 4)
    out = []

    def put(r, value):
        if r:
            out.append('n.Set(%d, %s);' % (r, value))

    def land(r, value, second=False):
        if slot or following is None:
            line = 'n.Word(n.then)' if slot else 'n.Word(0x%Xu)' % (o.pc + 4)
            out.append('const uint32_t line = %s;' % line)
            c, p = 'n.Clear(line, %d)' % r, 'n.Pair(line, %d)' % r
            if slot and hold:
                out.append('if (n.ForGte(%d, line)) { if (!n.Hold(%d, %s)) { %s } } else' % (r, r, value, onward))
        elif hold and not second:
            out.append('if (!n.Hold(%d, %s)) { %s }' % (r, value, onward))
            out.append('goto %s;' % hold)
            return
        else:
            c, p = ('true' if clear(following, r) else 'false'), ('true' if pair(following, r) else 'false')
        out.append('if (!n.Land(%d, %s, %s, %s, %s)) { %s }' % (r, value, c, p, 'true' if second else 'false', onward))

    simple = None
    if g == 0:
        f = o.fn
        simple = {0x00: '%s << %d' % (b, o.sh) if o.sh else b, 0x02: '%s >> %d' % (b, o.sh) if o.sh else b, 0x03: 'uint32_t(n.S(%s) >> %d)' % (b, o.sh),
                  0x04: '%s << (%s & 31)' % (b, a), 0x06: '%s >> (%s & 31)' % (b, a), 0x07: 'uint32_t(n.S(%s) >> (%s & 31))' % (b, a),
                  0x10: 'n.Hi()', 0x12: 'n.Lo()', 0x20: '%s + %s' % (a, b), 0x21: '%s + %s' % (a, b), 0x22: '%s - %s' % (a, b), 0x23: '%s - %s' % (a, b),
                  0x24: '%s & %s' % (a, b), 0x25: '%s | %s' % (a, b), 0x26: '%s ^ %s' % (a, b), 0x27: '~(%s | %s)' % (a, b),
                  0x2A: 'n.S(%s) < n.S(%s)' % (a, b), 0x2B: '%s < %s' % (a, b)}.get(f)
        if simple is not None:
            if f in (0x20, 0x22):
                out.append('if (n.%s(%s, %s)) { %s }' % ('AddOver' if f == 0x20 else 'SubOver', a, b, hand))
            if o.w == 0:
                return ['n.Take(0, 0, 3);']
            out.append(take)
            if rd:
                put(rd, simple)
            elif f in (0x10, 0x12):
                out.append('(void)%s;' % simple)
            return out
        if f in (0x11, 0x13):
            return [take, 'n.c.%s = %s;' % ('hi' if f == 0x11 else 'lo', a)]
        if f in (0x18, 0x19, 0x1A, 0x1B):
            return [take, 'n.%s(%s, %s);' % ({0x18: 'Mult', 0x19: 'Multu', 0x1A: 'Div', 0x1B: 'Divu'}[f], a, b)]
        if f in (0x0C, 0x0D):
            return ['return n.Trap(%s, %s, %d, %d);' % (here, 'true' if f == 0x0C else 'false', rs, rt)]
        return [hand]
    if 8 <= g <= 15:
        u, s = '0x%Xu' % (o.w & 0xFFFF), o.imm
        value = {8: plus(rs, s), 9: plus(rs, s), 10: 'n.S(%s) < %d' % (a, s), 11: '%s < 0x%Xu' % (a, s & 0xFFFFFFFF), 12: '%s & %s' % (a, u),
                 13: '%s | %s' % (a, u) if rs else u, 14: '%s ^ %s' % (a, u), 15: '0x%Xu' % ((o.w & 0xFFFF) << 16)}[g]
        if g == 8:
            out.append('if (n.AddOver(%s, 0x%Xu)) { %s }' % (a, s & 0xFFFFFFFF, hand))
        out.append(take)
        put(rt, value)
        return out
    loads = {0x20: 'int8_t', 0x21: 'int16_t', 0x23: 'uint32_t', 0x24: 'uint8_t', 0x25: 'uint16_t'}
    sizes = {0x20: 1, 0x21: 2, 0x23: 4, 0x24: 1, 0x25: 2, 0x28: 1, 0x29: 2, 0x2B: 4}
    where = 'const uint32_t to = n.Physical(%s);' % plus(rs, o.imm)
    if g in loads:
        how = rs | rt << 5 | (1 << 12 if slot else 0)
        how |= 1 << 13 if slot or following is None else (1 << 10 if clear(following, rt) else 0) | (1 << 11 if pair(following, rt) else 0) | (1 << 15 if again(following, rt) else 0)
        get = ['if (!n.Get<%s>(%s, 0x%Xu, 0x%X)) { goto gone; }' % (loads[g], plus(rs, o.imm), o.pc, how | (1 << 14 if hold else 0))]
        return get + (['goto %s;' % hold] if hold and not slot else [])
    if g in (0x22, 0x26):
        out += [where, 'if (!n.Mine<4>(to & ~3u)) { %s }' % hand, 'const uint32_t old = %s, v = n.Load<uint32_t>(to & ~3u, %d, %d, 3);' % (b, rs, rt)]
        land(rt, 'n.%s(old, v, to)' % ('Left' if g == 0x22 else 'Right'), True)
        return out
    if g in (0x28, 0x29, 0x2B):
        kind = 'uint%d_t' % (sizes[g] * 8)
        return ['if (!n.Put<%s>(%s, %s, 0x%Xu, 0x%X)) { goto gone; }' % (kind, plus(rs, o.imm), b, o.pc, rs | rt << 5 | (1 << 12 if slot else 0))]
    if g in (0x2A, 0x2E):
        return ['if (!n.StorePart(%s, %s, %s, %s, %d, %d)) { return false; }' % (plus(rs, o.imm), b, 'true' if g == 0x2A else 'false', here, rs, rt),
                'if (!n.Same()) { %s }' % onward]
    if g == 0x10 and rs in (0, 4):
        out.append('n.Take(0, %d, %d);' % (rt, 2 if rs else 0))
        if rs:
            return out + ['n.ControlWrite(%d, %s);' % (rd, b), onward]
        out.append('const uint32_t v = n.ControlRead(%d);' % rd)
        land(rt, 'v')
        return out
    if g == 0x10 and rs & 16 and o.fn == 0x10:
        return ['n.Take(0, 0, 0);', 'n.ReturnFromException();', onward]
    if g in (0x32, 0x3A):
        name = 'GteLoad' if g == 0x32 else 'GteStore'
        return [where, 'if (to < n.window && !(to & 3)) { n.%s(to, %d, %d); }' % (name, rs, rt),
                'else if (!n.Chip%s(%s, %s, %d, %d)) { return false; }' % (name, plus(rs, o.imm), here, rs, rt), 'else if (!n.Same()) { %s }' % onward]
    if g == 0x12 and (rs & 16 or rs in (0, 2, 4, 6)):
        out.append('if (!n.GteOn()) { %s }' % hand)
        writes = rs & 0x1C == 4
        out.append('n.TakeGte(%d, %s);' % (rt, 'true' if writes else 'false'))
        if rs & 16:
            out.append('n.Gte(0x%08Xu);' % o.w)
        elif writes:
            out.append('n.GteWrite(%d, %s);' % (rd + (32 if rs == 6 else 0), b))
        else:
            out.append('const uint32_t v = n.GteRead(%d);' % (rd + (32 if rs == 2 else 0)))
            land(rt, 'v')
        return out
    return [hand]


def plain(o):
    """What a register-only instruction sets, as C++ ('' for nothing), if nothing but registers and its one clock is in it"""
    if o.branch or not (o.group == 0 and o.fn in (0, 2, 3, 4, 6, 7, 0x21, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B) or 9 <= o.group <= 15):
        return None
    lines = body(o, 0, False)
    if len(lines) == 1:
        return ''
    m = re.fullmatch(r'n\.Set\((\d+), (.*)\);', lines[1])
    return 'r[%s] = %s;' % m.groups()


def behind(o, following, hold):
    """One of the GTE's as it is right behind a load that has to do with its register: that one lands after it"""
    writes = o.rs & 0x1D == 4
    out = ['n.Fetch(0x%Xu);' % o.pc, 'if (!n.GteOn()) { n.DropHeld(); x = 0x%Xu; goto leave; }' % o.pc, 'n.TakeGte(%d, %s);' % (o.rt, 'true' if writes else 'false')]
    if o.rs & 16:
        return out + ['n.Gte(0x%08Xu);' % o.w, 'n.LandHeld();']
    if writes:
        return out + ['n.GteWrite(%d, %s);' % (o.rd + (32 if o.rs == 6 else 0), reg(o.rt)), 'n.LandHeld();']
    out += ['const uint32_t v = n.GteRead(%d);' % (o.rd + (32 if o.rs == 2 else 0)), 'if (n.heldReg != %d) { n.LandHeld(); }' % o.rt, 'n.heldReg = 0;']
    if hold:
        return out + ['if (!n.Hold(%d, v)) { x = 0x%Xu; goto leave; }' % (o.rt, o.pc + 4), 'goto %s;' % hold]
    if following is None:
        out.append('const uint32_t line = n.Word(0x%Xu);' % (o.pc + 4))
        c, p = 'n.Clear(line, %d)' % o.rt, 'n.Pair(line, %d)' % o.rt
    else:
        c, p = ('true' if clear(following, o.rt) else 'false'), ('true' if pair(following, o.rt) else 'false')
    return out + ['if (!n.Land(%d, v, %s, %s, false)) { x = 0x%Xu; goto leave; }' % (o.rt, c, p, o.pc + 4)]


def loaded(o):
    """The register a load is on its way to behind this instruction, of the loads that can be held (0: none)"""
    return o.rt if o.group in (0x20, 0x21, 0x23, 0x24, 0x25) or (o.group == 0x12 and o.rs in (0, 2)) else 0


def guard(o):
    """What an instruction that may be Step's asks first, if that is all there is to it: C++, true for Step"""
    lines = body(o, 0, False) if not o.branch else []
    m = re.fullmatch(r'if \((.*)\) \{ x = 0x[0-9A-F]+u; goto step; \}', lines[0]) if lines else None
    return m.group(1) if m and not any('goto step' in l for l in lines[1:]) else None


def lent(o):
    """An instruction Step may be asked for: from ROM it must be before the bus has brought it, for Step brings it itself"""
    lines = body(o, 0, False) if not o.branch else []
    return any('goto step' in l for l in lines)


def unit(start, words):
    """A unit's function, and its name."""
    ops = [Op(start + 4 * i, w) for i, w in enumerate(words)]
    count, end = len(ops), start + 4 * len(words)
    name = 'u_%08X_%08X' % (start, zlib.crc32(b''.join(w.to_bytes(4, 'little') for w in words)))
    inside = lambda pc: pc is not None and start <= pc < end and not pc & 3
    targets = {(o.target - start) // 4 for o in ops if o.branch and inside(o.target)}
    slots = {i + 1 for i, o in enumerate(ops) if o.branch and not (i and ops[i - 1].branch)}
    rom = start & 0x1FFFFFFF >= 0x1F000000 or start >= 0xA0000000  # (or RAM past the cache: each instruction comes over the bus too)
    out = ['static bool %s(R3000 &cpu, uint32_t entry) {' % name, '    NativeRun n(cpu);', '    uint32_t *const r = cpu.r;', '    uint32_t x = 0;', '']
    entries, code, unready, asked = [], [], [], []
    # The instructions there are twice: as they are behind a load of their register too
    twice = set()
    if not rom:
        for i, o in enumerate(ops):
            r = loaded(o)
            if i in slots and ops[i - 1].branch:
                to = [ops[i - 1].target] + ([] if ops[i - 1].always or ops[i - 1].group == 3 else [start + 4 * (i + 1)])
                twice |= {(t - start) // 4 for t in to if inside(t) and held(words[(t - start) // 4], r)}
            if i + 1 < count and i + 1 not in slots and held(words[i + 1], r):
                twice.add(i + 1)
    i = 0
    timed = False
    skipped = set()
    single = []  # (what is seldom come to, behind the rest)
    while i < count:
        o = ops[i]
        if i in slots and i not in targets:
            i += 1  # (written with its jump)
            skipped.add(i - 1)
            continue
        prior = i >= 2 and ops[i - 2].branch  # (gone to from a jump's delay slot, also where jumps stand in a row: then it is no slot of slots)
        if rom and lent(o) and guard(o):
            asked.append((2 * i, guard(o)))
        elif rom and lent(o):
            unready.append(2 * i)
            code += ['L%d:' % i, '    N_NEXT(0x%Xu)' % o.pc, '    x = 0x%Xu; goto step;' % o.pc]
            i += 1
            continue
        entries.append((2 * i, 'E%d' % i))
        code.append('L%d:' % i)
        run = 0 # (instructions to be timed as one)
        while not rom and i + run < count and (i + run not in slots or i in slots) and plain(ops[i + run]) is not None and (not run or (ops[i + run].pc & 15 and i + run not in targets and not (i + run >= 2 and ops[i + run - 2].branch))):
            run += 1
        code.append('    N_ROM(0x%Xu);' % o.pc if rom else '    N_AT(0x%Xu);' % o.pc if i in targets or prior or o.pc & 15 == 0 or i == 0 else '    N_NEXT(0x%Xu)' % o.pc)
        if timed and not rom and not (i in targets or prior or i == 0):
            code.pop() # (the access before it has looked at the time)
            if o.pc & 15 == 0:
                code.append('    n.Fetch(0x%Xu);' % o.pc)
        timed = o.group in (0x20, 0x21, 0x23, 0x24, 0x25, 0x28, 0x29, 0x2B)
        if rom and guard(o):
            code.insert(len(code) - 1, '    if (n.now < n.stop && (%s)) { x = 0x%Xu; goto step; }' % (guard(o), o.pc))
        code.append('E%d: { // %08X' % (i, o.w))
        if run > 1:
            code.append('    if (!n.Plain(w_%s + %d, %d)) { goto S%d; }' % (name[2:], i, run, i))
            code += ['    ' + plain(p) for p in ops[i:i + run]] + ['}']
            # (one by one: where time runs out among them, and where it did the last time)
            for k in range(i, i + run):
                p = ops[k]
                single += ([] if k == i else ['    N_NEXT(0x%Xu)' % p.pc]) + ['S%d: {' % k] + ['    ' + l for l in body(p, 0, False)] + ['}']
                if k > i:
                    entries.append((2 * k, 'S%d' % k))
            single.append('    x = 0x%Xu; goto leave;' % end if i + run >= count else '    goto L%d;' % (i + run))
            i += run
            if i >= count:
                code.append('    x = 0x%Xu; goto leave;' % end)
            continue
        if not o.branch:
            hold = lambda k: 'P%d' % (k + 1) if k + 1 in twice and held(words[k + 1], loaded(ops[k])) else None
            code += ['    ' + l for l in body(o, words[i + 1] if i + 1 < count else None, False, hold(i))]
            code.append('}')
            if i in twice:
                single += ['P%d: {' % i] + ['    ' + l for l in behind(o, words[i + 1] if i + 1 < count else None, hold(i))] + ['}']
                single.append('    goto L%d;' % (i + 1) if i + 1 < count else '    x = 0x%Xu; goto leave;' % end)
            if i + 1 >= count:
                code.append('    x = 0x%Xu; goto leave;' % end)
            elif i + 1 in slots and i + 1 not in targets:
                raise AssertionError
            i += 1
            continue
        if i + 1 >= count or (i in slots):
            code += ['    x = 0x%Xu; goto step;' % o.pc, '}']
            i += 1
            continue
        s = ops[i + 1]
        a, b = reg(o.rs), reg(o.rt)
        code.append('    n.Take(%d, %d, %d);' % (o.rs, o.rt, reads(o.group)))
        after = o.pc + 8
        g = o.group
        always = o.always or g == 3 or g == 0
        if g == 0:
            to = a
            code.append('    const uint32_t to = %s;' % to)
            if o.fn == 9 and o.rd:
                code.append('    n.Set(%d, 0x%Xu);' % (o.rd, after))
            code.append('    if (to <= 0x%Xu ? n.Back(0x%Xu, to) : false) { return false; }' % (o.pc, o.pc))
            code.append('    n.then = to;')
        elif always:
            if g == 3:
                code.append('    n.Set(31, 0x%Xu);' % after)
            if o.target <= o.pc:
                code.append('    if (n.Back(0x%Xu, 0x%Xu)) { return false; }' % (o.pc, o.target))
            code.append('    n.then = 0x%Xu;' % o.target)
        else:
            cond = {1: 'n.S(%s) %s 0' % (a, '>=' if o.rt & 1 else '<'), 4: '%s == %s' % (a, b), 5: '%s != %s' % (a, b), 6: 'n.S(%s) <= 0' % a, 7: 'n.S(%s) > 0' % a}[g]
            code.append('    const bool taken = %s;' % cond)
            if g == 1 and o.rt & 16:
                code.append('    n.Set(31, 0x%Xu);' % after)
            if o.target <= o.pc:
                code.append('    if (taken && n.Back(0x%Xu, 0x%Xu)) { return false; }' % (o.pc, o.target))
            code.append('    n.then = taken ? 0x%Xu : 0x%Xu;' % (o.target, after))
        code.append('    if (n.now >= n.stop) { return n.LeaveSlot(0x%Xu, false); }' % s.pc)
        early = rom and (s.branch or (lent(s) and not guard(s)))
        if early:
            code.append('    return n.LeaveSlot(0x%Xu, true);' % s.pc)
            unready.append(2 * i + 3)
        elif rom or s.pc & 15 == 0:
            if rom and guard(s):
                asked.append((2 * i + 3, guard(s)))
                code.append('    if (%s) { return n.LeaveSlot(0x%Xu, true); }' % (guard(s), s.pc))
            code.append('    n.%s(0x%Xu);' % ('FetchRom' if rom else 'Fetch', s.pc))
        code.append('}')
        if early:
            i += 1
            continue
        entries.append((2 * i + 3, 'D%d' % (i + 1)))
        kept = [t for t in ([(o.target - start) // 4] if inside(o.target) else []) + ([] if always else [i + 2])
                if t in twice and t not in slots and not s.branch and held(words[t], loaded(s))]
        code.append('D%d: { // %08X' % (i + 1, s.w))
        code += ['    ' + l for l in (['return n.LeaveSlot(0x%Xu, true);' % s.pc] if s.branch else body(s, None, True, 'P' if kept else None))]
        code.append('}')
        for t in kept:
            code.append('    if (n.heldReg && n.then == 0x%Xu) { goto P%d; }' % (start + 4 * t, t))
        if kept:
            code.append('    if (n.DropHeld()) { goto jump; }')
        if inside(o.target) and (o.target - start) // 4 not in skipped:
            code.append('    if (n.then == 0x%Xu) { goto L%d; }' % (o.target, (o.target - start) // 4))
        if not always and after < end:
            if i + 2 in slots and i + 2 not in targets:
                raise AssertionError
            code.append('    if (n.then == 0x%Xu) { goto L%d; }' % (after, i + 2))
        code.append('    goto jump;')
        i += 1
    known = {e for e, _ in entries}
    missing = [e for e in range(2 * count) if e not in known]
    if missing:
        out.append('    switch (entry) { %sreturn true; default: break; }' % ''.join('case %d: ' % e for e in missing))
    if asked:
        out.append('    switch (entry) { %sdefault: break; }' % ''.join('case %d: if (%s) { return true; } break; ' % a for a in asked))
    out += ['    n.%s(0x%Xu + (entry >> 1) * 4);' % ('FetchRom' if rom else 'Fetch', start), '    switch (entry) {']
    out += ['    case %d: goto %s;' % e for e in entries]
    out += ['    default: return true;', '    }'] + ['    ' + c if not re.match(r'^[LEDSP ]', c) else '    ' + c for c in code + single] + ['leave:', '    return n.Leave(x, false);', 'step:', '    return n.Leave(x, true);', 'jump:', '    return n.Jump();', 'gone:', '    return false;', '}']
    return name, out


def cut(code):
    """An image's code (address: word) as units: spans with no hole, cut behind a routine's end that nothing jumps over"""
    units = []
    pcs = sorted(code)
    i = 0
    while i < len(pcs):
        j = i
        while j + 1 < len(pcs) and pcs[j + 1] == pcs[j] + 4:
            j += 1
        span = pcs[i:j + 1]
        i = j + 1
        ops = [Op(pc, code[pc]) for pc in span]
        crossed = [0] * (len(span) + 1)
        for k, o in enumerate(ops):
            if o.branch and o.inside is not None and o.group != 2 or (o.group == 2 and span[0] <= o.target <= span[-1] and abs(o.target - o.pc) < 4 * MOST):
                if span[0] <= o.inside <= span[-1]:
                    t = (o.inside - span[0]) // 4
                    lo, hi = min(k, t), max(k, t)
                    crossed[lo + 1] += 1
                    crossed[hi + 1 if hi + 1 <= len(span) else len(span)] -= 1
        first, over = 0, 0
        for k in range(1, len(span) + 1):
            over += crossed[k] if k < len(crossed) else 0
            inslot = k < len(span) and ops[k - 1].branch
            ends = k >= 2 and ops[k - 2].always and not (k >= 3 and ops[k - 3].branch)
            if k == len(span) or (not inslot and ((ends and over == 0) or k - first >= MOST)):
                units.append((span[first], tuple(o.w for o in ops[first:k])))
                first = k
    return units


blanks = set()


def blank(batch):
    """Takes out memory that was still empty when it was looked at: long runs of 0 (each a nop)"""
    pcs = sorted(pc for pc in batch if batch[pc] == 0)
    i = 0
    while i < len(pcs):
        j = i
        while j + 1 < len(pcs) and pcs[j + 1] == pcs[j] + 4:
            j += 1
        if j - i >= NOPS:
            for pc in pcs[i:j + 1]:
                del batch[pc]
                blanks.add(pc)
        i = j + 1


def main():
    files, out = sys.argv[1:-1], sys.argv[-1]
    batches, units, parts_of = [], {}, {}
    for f in files:
        for line in open(f):
            batch = {}
            if line[0] == 'M':  # (as the memory once was where a unit is, and no image has it so. Another program's routines may end elsewhere there,
                at, words = line[1:].strip().split(':')  # with its data behind them: cut anew, or each state of the data would be a form of all)
                for u in cut({int(at, 16) + 4 * n: int(w, 16) for n, w in enumerate(words.split(','))}):
                    units[u] = None
                continue
            if line[0] == 'C':  # (a part of the program as it is in the ROMs, loaded over others: modules.py. As many as there are)
                at, words = line[1:].strip().split(':')
                for u in cut({int(at, 16) + 4 * n: int(w, 16) for n, w in enumerate(words.split(','))}):
                    parts_of[u] = None
                continue
            for run in line[1:].split():
                at, words = run.split(':')
                at = int(at, 16)
                for n, w in enumerate(words.split(',')):
                    batch[at + 4 * n] = int(w, 16)
            blank(batch)
            batches.append((line[0] == 'R', batch))
    images = []
    for sure in (True, False):
        for s, batch in batches:
            if s != sure:
                continue
            best, most = None, -1
            for image in images:
                small, large = (batch, image) if len(batch) < len(image) else (image, batch)
                same = 0
                for pc in small:
                    if pc in large:
                        if small[pc] != large[pc]:
                            break
                        same += 1
                else:
                    # (beside what it joins on to: the image it was loaded with)
                    near = sum(1 for pc in batch if pc - 4 in image and pc not in image) + sum(1 for pc in batch if pc + 4 in image and pc not in image)
                    if same * 4 + near > most:
                        best, most = image, same * 4 + near
            if best is None:
                best = {}
                images.append(best)
            best.update(batch)
    # (what was taken out may have been a program's own nops: one behind a jump, a load or a coprocessor's instruction is)
    for image in images:
        for pc in blanks:
            if pc not in image and pc - 4 in image and pc + 4 in image:
                before = Op(pc - 4, image[pc - 4])
                if before.branch or before.group in (0x10, 0x12) or 0x20 <= before.group <= 0x26:
                    image[pc] = 0
    forms = {}
    for at, words in units:
        forms[at] = forms.get(at, 0) + 1
    for at, n in sorted(forms.items()):
        if n > FORMS:
            print('%08X: %d forms, left to the interpreter' % (at, n))
    units = {u: None for u in units if forms[u[0]] <= FORMS} | parts_of
    for image in images:
        for u in cut(image):
            units[u] = None
    os.makedirs(out, exist_ok=True)
    head = '// Written by translators/r3000/translate.py from the game\'s own program: not to be edited, nor shared\n#include "native.h"\nnamespace mare {\n'
    parts, part, size, names = [], [], 0, []
    for start, words in sorted(units):
        name, text = unit(start, words)
        w = 'w_' + name[2:]
        part += ['static const uint32_t %s[] = {%s};' % (w, ', '.join('0x%X' % x for x in words))] + text
        names.append((start, len(words), w, name, len(parts)))
        size += len(words)
        if size > PER_FILE:
            parts.append(part)
            part, size = [], 0
    if part:
        parts.append(part)
    wanted = set()

    def write(name, text):
        wanted.add(name)
        path = os.path.join(out, name)
        if not os.path.exists(path) or open(path).read() != text:
            open(path, 'w').write(text)

    for n, part in enumerate(parts):
        table = ['    {0x%Xu, %d, %s, %s},' % x[:4] for x in names if x[4] == n]
        write('code%03d.cpp' % n, head + '\n'.join(part) + '\nextern const NativeUnit kPart%d[] = {\n' % n + '\n'.join(table) + '\n};\n} // namespace mare\n')
    counts = [sum(1 for x in names if x[4] == n) for n in range(len(parts))]
    text = head + ''.join('extern const NativeUnit kPart%d[];\n' % n for n in range(len(parts)))
    text += 'namespace {\nstruct All {\n    NativeUnit units[%d];\n    All() {\n        NativeUnit *to = units;\n' % max(1, len(names))
    text += ''.join('        to = std::copy(kPart%d, kPart%d + %d, to);\n' % (n, n, c) for n, c in enumerate(counts))
    text += '    }\n} const all;\n}\nconst NativeUnit *const kNativeUnits = all.units;\nextern const size_t kNativeUnitCount = %d;\n} // namespace mare\n' % len(names)
    write('units.cpp', text)
    for f in os.listdir(out):
        if f.endswith('.cpp') and f not in wanted:
            os.remove(os.path.join(out, f))
    print('%d instructions in %d units, %d files, from %d images' % (sum(x[1] for x in names), len(names), len(parts) + 1, len(images)))


if __name__ == '__main__':
    main()
