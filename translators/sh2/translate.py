#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
"""An ST-V game's program as C++ (cpus/sh2/native.h says what it is written in terms of).

  translate.py OPCODES FOUND... OUT_FOLDER     OPCODES: the table of mare-stv-explore's --opcodes; FOUND: files of its --explore,
                                               any number of runs of one game

What was found together goes into one picture of the memory (an image) as long as it agrees with it; a program loaded over another
makes a second. An image's code is cut into units, a routine each, and every distinct unit is written once."""
import os, sys, zlib

PER_FILE = 2500   # instructions
MOST = 600        # in a unit

SLOT = {'BRA', 'BSR', 'BRAF', 'BSRF', 'JMP', 'JSR', 'RTS', 'RTE', 'BTS', 'BFS'}
JUMP = SLOT - {'BTS', 'BFS'}
CONDITION = {'BT': True, 'BTS': True, 'BF': False, 'BFS': False}
HAND = {'SLEEP', 'TRAPA', 'Illegal'}
# What a loop that waits for something is made of: it looks, and nothing in it counts or writes (SH2::Again finds out whether it does wait)
WAITS = {'NOP', 'MOV_R', 'MOV_I', 'MOVW_I', 'MOVL_I', 'MOVA', 'MOVT', 'CLRT', 'SETT', 'MOVB_L', 'MOVW_L', 'MOVL_L', 'MOVB_L0', 'MOVW_L0', 'MOVL_L0', 'MOVB_L4', 'MOVW_L4',
         'MOVL_L4', 'MOVB_LG', 'MOVW_LG', 'MOVL_LG', 'TST_R', 'TST_I', 'TST_M', 'AND_R', 'AND_I', 'OR_R', 'OR_I', 'XOR_R', 'XOR_I', 'NOT', 'EXTUB', 'EXTUW', 'EXTSB', 'EXTSW', 'SWAPB', 'SWAPW',
         'CMP_EQ_I', 'CMP_EQ_R', 'CMP_GE', 'CMP_GT', 'CMP_HI', 'CMP_HS', 'CMP_PL', 'CMP_PZ', 'JSR', 'BSR', 'BT', 'BF', 'BTS', 'BFS', 'BRA'}
KINDS = []


class Kind:
    def __init__(self, line):
        f = line.split()
        self.name = f[1]
        self.cycles, self.taken, self.product, flags, self.reads, self.load = (int(x) for x in f[2:8])
        self.waits, self.memory, self.loads = flags & 1, flags >> 1 & 1, flags >> 2 & 1
        self.holds = self.name[:4] in ('LDC_', 'LDS_', 'STC_', 'STS_')  # (no interrupt right behind it)


class Op:
    def __init__(self, pc, w):
        self.pc, self.w, self.k = pc, w, KINDS[w]
        name = self.name = self.k.name
        self.slot = name in SLOT          # an instruction follows that belongs to it
        self.leads = self.slot or name in CONDITION
        self.always = name in ('BRA', 'BRAF', 'JMP', 'RTS', 'RTE')
        self.target = None
        if name in CONDITION:
            self.target = pc + 4 + ((w & 0xFF) - (w << 1 & 0x100)) * 2 & 0xFFFFFFFF
        elif name in ('BRA', 'BSR'):
            self.target = pc + 4 + ((w & 0xFFF) - (w << 1 & 0x1000)) * 2 & 0xFFFFFFFF
        self.inside = None if name == 'BSR' else self.target


def h(v):
    return '0x%Xu' % v


def unit(start, words):
    ops = [Op(start + 2 * i, w) for i, w in enumerate(words)]
    count, end = len(ops), start + 2 * len(words)
    name = 'u_%08X_%08X' % (start, zlib.crc32(b''.join(w.to_bytes(2, 'big') for w in words)))
    number = lambda pc: (pc - start) // 2 if start <= pc < end else None
    targets = {number(o.target) for o in ops if o.target is not None and number(o.target) is not None}
    slotted = {i + 1 for i, o in enumerate(ops) if o.slot and i + 1 < count and not (i and ops[i - 1].slot)}
    only = {i + 1 for i, o in enumerate(ops) if o.name in JUMP}  # (come to as a slot alone, unless jumped to)
    joins = targets | {i + 1 for i in slotted} | {0}
    code, entries = [], []

    def back(i, t):
        """Before the jump of the instruction `i` to `t`, whose slot is over: whether that may be a wait"""
        o = ops[i]
        last = i + o.slot
        return '    n.Again(%s);' % h(o.target) if t <= i and last - t < 16 and all(p.name in WAITS for p in ops[t:last + 1]) else ''

    def one(o, late, slot, following):
        """An instruction that leads nowhere. late: the registers the one before loaded (None: not known here); slot: None, or the
        place its jump leads to ('n.to': known only then). Its lines, and the registers it loads"""
        k, out = o.k, []
        if k.waits:
            out.append('    n.WaitProduct();')
        base = h(slot + 2) if isinstance(slot, int) else 'n.to + 2' if slot else h(o.pc + 4)
        if k.memory:
            out.append('    n.At(%s);' % h(o.pc))
        if o.name != 'NOP':
            out.append('    n.Do<Op::%s>(0x%04X, %s);' % (o.name, o.w, base))
        cycles, more = k.cycles, ''
        if late is None:
            more += ' + n.Late(0x%X)' % k.reads if k.reads else ''
        elif late & k.reads:
            cycles += 1
        if k.memory and o.pc & 2:
            if isinstance(slot, int):
                cycles += not slot & 2
            elif slot:
                more += ' + !(n.to & 2)'
            elif following is not None:
                cycles += following.name not in JUMP
            else:
                more += ' + n.Clash(%s)' % h(o.pc + 2)
        if k.product:
            out.append('    const uint32 cycles = %d%s;' % (cycles, more))
            out += ['    n.Product(cycles + %d);' % k.product, '    n.End(cycles);']
        else:
            out.append('    n.End(%d%s);' % (cycles, more))
        load = k.load if k.loads and not o.pc & 2 else 0
        if late is None or load != late:
            out.append('    n.Loaded(0x%X);' % load)
        return out, load

    late, simple = None, False   # what the instruction before loaded; whether only the time can stop the CPU behind it
    held = True                  # it may have held interrupts off
    for i, o in enumerate(ops):
        following = ops[i + 1] if i + 1 < count else None
        if i not in only or i in targets:
            join = i in joins
            if join:
                late = None
            code.append('L%d:' % i)
            if o.name in HAND or (o.slot and following is None):
                code.append('    x = %s; goto leave;' % h(o.pc))
                late, simple, held = None, False, True
                # (what is behind it is come to by the interpreter)
                joins.add(i + 1)
                continue
            fetches = join or not o.pc & 2
            kind, more = ('<Op::%s, %s>' % (o.name, str(fetches).lower()), ', 0x%04X, %s' % (o.w, h(o.pc + 4))) if fetches or o.k.memory or o.name in ('LDC_SR_R', 'RTE') else ('', '')
            code.append('    if (n.Over%s(%s%s)) { x = %s; goto leave; }' % (kind, h(o.pc), more, h(o.pc)))
            if fetches:
                code.append('    n.Fetch(%s);' % h(o.pc))
            if join or held:
                code.append('    n.Allow();')
            entries.append((2 * i, 'E%d' % i, late, None))
            code.append('E%d: { // %08X %04X' % (i, o.pc, o.w))
            if not o.leads:
                lines, late_after = one(o, late, None, following)
                code += lines
                code.append('}')
                # (behind one that had interrupts held off before it they are looked at again)
                simple = not (o.k.memory or o.k.holds or held or fetches)
                held = o.k.holds
                late = late_after
                if following is None:
                    code.append('    x = %s; goto leave;' % h(end))
                continue
            stall = ' + n.Late(0x%X)' % o.k.reads if late is None and o.k.reads else ' + 1' if late and late & o.k.reads else ''
            simple, held = False, False
            quiet = [] if late == 0 else ['    n.Loaded(0);']
            onto = []
            if o.name in ('BT', 'BF'):
                cost = o.k.cycles + (o.k.taken if o.target != o.pc + 2 else 0)
                t = number(o.target)
                here = t is not None and (t not in only or t in targets)
                go = back(i, t).strip() + ' ' + 'goto L%d;' % t if here else 'x = %s; goto leave;' % h(o.target)
                code += quiet + ['    if (%sn.T()) { n.End(%d%s); %s }' % ('' if CONDITION[o.name] else '!', cost, stall, go), '    n.End(%d%s);' % (o.k.cycles, stall), '}']
                if following is None:
                    code.append('    x = %s; goto leave;' % h(end))
                late = 0
                continue
            s = following
            cost = o.k.cycles
            if o.name in CONDITION:
                code += quiet + ['    if (%sn.T()) { n.End(%d%s); goto L%d; }' % ('!' if CONDITION[o.name] else '', cost, stall, i + 1)]
                cost += o.k.taken
                onto = [h(o.target)]
            elif o.name in ('BRA', 'BSR'):
                onto = [h(o.target)]
            else:
                where = 'n.R(%d)' % (o.w >> 8 & 15)
                onto = [{'BRAF': h(o.pc + 4) + ' + ' + where, 'BSRF': h(o.pc + 4) + ' + ' + where, 'JMP': where, 'JSR': where, 'RTS': 'n.PR()', 'RTE': 'n.Rte()'}[o.name]]
            if o.name == 'RTE' and o.pc & 2:
                cost += s.name not in JUMP
            code.append('    n.to = %s;' % onto[0])
            if o.name in ('BSR', 'BSRF', 'JSR'):
                code.append('    n.Return(%s);' % h(o.pc + 4))
            code += ['    n.End(%d%s);' % (cost, stall)] + (quiet if o.name not in CONDITION else [])
            code.append('    if (n.SlotStop<Op::%s, %s>(%s, 0x%04X, %s)) { return n.LeaveSlot(%s); }' % (s.name, str(not s.pc & 2).lower(), h(s.pc), s.w, h(o.target + 2) if o.target is not None else 'n.to + 2', h(s.pc)))
            if not s.pc & 2:
                code.append('    n.Fetch(%s);' % h(s.pc))
            code.append('}')
            code.append('D%d: { // %08X %04X' % (i + 1, s.pc, s.w))
            entries.append((2 * i + 3, 'D%d' % (i + 1), 0, o.target))
            if s.leads or s.name in HAND:
                code += ['    return n.LeaveSlot(%s);' % h(s.pc), '}']
            else:
                lines, _ = one(s, 0, o.target if o.target is not None else 'n.to', None)
                code += lines
                code.append('}')
                t = number(o.target) if o.target is not None and o.name != 'BSR' else None
                if t is not None and not s.k.holds and (t not in only or t in targets):
                    code += [l for l in [back(i, t)] if l] + ['    goto L%d;' % t]
                else:
                    code.append('    x = %s; goto leave;' % (h(o.target) if o.target is not None else 'n.to'))
            late = 0
        else:
            late, simple, held = None, False, True
    out = ['static bool %s(SH2 &c, uint32 entry) {' % name]
    known = {}
    for e, label, before, to in entries:
        test = []
        if before is not None:
            test.append('!NativeRun::Behind(c, 0x%X)' % before)
        if to is not None:
            test.append('c.m_delaySlotTarget != %s' % h(to))
        known.setdefault(e, (label, test))
    out.append('    const uint32 to = c.m_delaySlotTarget;')
    out.append('    switch (entry) { // (not to be come to there, or not like this)')
    for e, (label, test) in sorted(known.items()):
        if test:
            out.append('    case %d: if (%s) { return true; } break;' % (e, ' || '.join(test)))
    missing = [e for e in range(2 * count) if e not in known]
    if missing:
        out.append('    ' + ' '.join('case %d:' % e for e in missing))
        out.append('        return true;')
    out += ['    default: break;', '    }', '    NativeRun n(c);', '    n.to = to;', '    uint32 x = 0;', '    switch (entry) {']
    out += ['    case %d: goto %s;' % (e, label) for e, (label, _) in sorted(known.items())]
    out += ['    default: return true;', '    }'] + ['    ' + l for l in code] + ['leave:', '    return n.Leave(x);', '}']
    return name, out


def cut(code, edges=()):
    """An image's code (address: word) as units: spans with no hole, cut behind a routine's end that nothing jumps over, and at
    `edges`: what is before those was only guessed, and may be data that changes, with which the unit would never be the right one"""
    units = []
    pcs = sorted(code)
    i = 0
    while i < len(pcs):
        j = i
        while j + 1 < len(pcs) and pcs[j + 1] == pcs[j] + 2:
            j += 1
        span = pcs[i:j + 1]
        i = j + 1
        ops = [Op(pc, code[pc]) for pc in span]
        crossed = [0] * (len(span) + 2)
        for k, o in enumerate(ops):
            if o.inside is not None and span[0] <= o.inside <= span[-1] and abs(o.inside - o.pc) < 2 * MOST:
                t = (o.inside - span[0]) // 2
                lo, hi = min(k, t), max(k, t)
                crossed[lo + 1] += 1
                crossed[hi + 1] -= 1
        first, over = 0, 0
        for k in range(1, len(span) + 1):
            over += crossed[k]
            inslot = k < len(span) and ops[k - 1].slot
            ends = k >= 2 and ops[k - 2].always and not (k >= 3 and ops[k - 3].slot)
            if k == len(span) or (not inslot and ((ends and over == 0) or k - first >= MOST or span[k] in edges)):
                units.append((span[first], tuple(o.w for o in ops[first:k])))
                first = k
    return units


def holes(image, others):
    """What an image leads to and does not hold, where another image has it: the explorer notes a word it knows at that address only
    once, and two programs loaded at one place may share some. Units of their own, for whichever program is there"""
    out = {}
    for pc, w in image.items():
        o = Op(pc, w)
        slot = pc - 2 in image and Op(pc - 2, image[pc - 2]).slot
        ends = pc - 4 in image and slot and Op(pc - 4, image[pc - 4]).always
        for to in ([] if slot and ends else [pc + 2]) + ([o.target] if o.target is not None else []):
            if to in image:
                continue
            for other in others:
                words, at = [], to
                while at in other and at not in image and len(words) < 4: # (a real one is a word or two)
                    words.append(other[at])
                    at += 2
                    if len(words) >= 2 and Op(at - 4, words[-2]).always:
                        break
                if words:
                    out[to, tuple(words)] = None
    return out


def main():
    opcodes, files, out = sys.argv[1], sys.argv[2:-1], sys.argv[-1]
    KINDS.extend(Kind(line) for line in open(opcodes))
    batches, seen = [], set()
    for f in files:
        for line in open(f):
            if line in seen:
                continue
            seen.add(line)
            batch = {}
            for run in line[1:].split():
                at, words = run.split(':')
                at = int(at, 16)
                for n, w in enumerate(words.split(',')):
                    batch[at + 2 * n] = int(w, 16)
            batches.append((line[0] == 'R', batch))
    images, sources = [], [] # (`sources`: which batch each word of an image came with first)
    count = 0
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
                    near = sum(1 for pc in batch if pc - 2 in image and pc not in image) + sum(1 for pc in batch if pc + 2 in image and pc not in image)
                    if same * 4 + near > most:
                        best, most = image, same * 4 + near
            if best is None:
                best = {}
                images.append(best)
                sources.append({})
            source = next(x for x, image in zip(sources, images) if image is best)
            count += 1
            for pc in batch:
                source.setdefault(pc, (count, sure))
            best.update(batch)
    units = {}
    for image, source in zip(images, sources):
        edges = {pc for pc in image if pc - 2 in image and not source[pc - 2][1] and source[pc - 2][0] != source[pc][0]}
        for u in cut(image, edges):
            units[u] = None
    for image in images:
        units.update(holes(image, [other for other in images if other is not image]))
    os.makedirs(out, exist_ok=True)
    head = '// Written by translators/sh2/translate.py from the game\'s own program: not to be edited, nor shared\n#include "native.h"\nnamespace mare::stv::machine {\n'
    parts, part, size, names = [], [], 0, []
    for start, words in sorted(units):
        name, text = unit(start, words)
        w = 'w_' + name[2:]
        part += ['static const uint16 %s[] = {%s};' % (w, ', '.join('0x%X' % ((x & 0xFF) << 8 | x >> 8) for x in words))] + text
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
        write('sh2_%03d.cpp' % n, head + '\n'.join(part) + '\nextern const NativeUnit kPart%d[];\nconst NativeUnit kPart%d[] = {\n' % (n, n) + '\n'.join(table) + '\n};\n} // namespace mare::stv::machine\n')
    counts = [sum(1 for x in names if x[4] == n) for n in range(len(parts))]
    text = head.replace('#include "native.h"', '#include "native_code.h"\n#include <algorithm>') + ''.join('extern const NativeUnit kPart%d[];\n' % n for n in range(len(parts)))
    text += 'namespace {\nstruct All {\n    NativeUnit units[%d];\n    All() {\n        NativeUnit *to = units;\n' % max(1, len(names))
    text += ''.join('        to = std::copy(kPart%d, kPart%d + %d, to);\n' % (n, n, c) for n, c in enumerate(counts))
    text += '    }\n} const all;\n}\nconst NativeUnit *const kNativeUnits = all.units;\nconst size_t kNativeUnitCount = %d;\n} // namespace mare::stv::machine\n' % len(names)
    write('sh2_units.cpp', text)
    for f in os.listdir(out):
        if f.startswith('sh2_') and f.endswith('.cpp') and f not in wanted:
            os.remove(os.path.join(out, f))
    print('%d instructions in %d units, %d files, from %d images' % (sum(x[1] for x in names), len(names), len(parts) + 1, len(images)))


main()
