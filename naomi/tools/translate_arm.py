#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
"""A game's sound driver, the ARM7 program it puts in sound RAM, translated to C++ (docs/SOUND.md section 8).

    translate_arm.py OUTDIR PROGRAM.bin [PROGRAM.bin...] [--stops] [--seeds FILE...]

PROGRAM.bin: sound RAM's first megabyte as the game let the ARM go, from the player's own set (naomi-headless with
NAOMICOMP_SOUND_PROGRAM=folder). FILE: "address word" lines, instructions seen to run (NAOMICOMP_ARM_RECORD); one that
is not in any program (code the driver was given later) becomes part of a program of its own. --stops: Sega's driver,
which the C++ driver runs in place of but for the rare work it hands back: the ARM stops where the C++ goes on.

The code is found by following it from the ARM's vectors: on past every instruction that can go on, to where each branch
goes, and to every address in the driver's own tables and literal pools that can be code. A word that is taken for code
and is not costs only its place: nothing goes there. Each instruction is the interpreter's (machine/arm7_ops.h) with its word as a
constant, and runs only while sound RAM holds that word."""
import os
import struct
import sys

PART = 0x1000  # (bytes of sound RAM in one function)
# Sega's driver's main loop, its calls of its tasks, 12 bytes each: where the C++ driver takes over from the ARM once a
# piece of work handed back to it is done (machine/aica.cpp SetHooks; the task counts differ, all are under this many)
STOPS = {0x5EC + 12 * n for n in range(32)}


def writes_pc(op):
    """can the instruction change r15 (other than a plain branch)?"""
    kind, rd, rn = op >> 25 & 7, op >> 12 & 15, op >> 16 & 15
    load, moves = bool(op & 1 << 20), not op & 1 << 24 or bool(op & 1 << 21)  # (moves: the base register is written)
    if kind == 0 and op & 0x90 == 0x90:
        if op & 0x60:  # halfwords and signed bytes
            return load and rd == 15 or moves and rn == 15
        return rd == 15 or rn == 15  # multiplies and swaps
    if kind in (0, 1):
        return rd == 15 and not 8 <= (op >> 21 & 15) <= 11
    if kind == 3 and op & 0x10:
        return True
    if kind in (2, 3):
        return load and rd == 15 or moves and rn == 15
    if kind == 4:
        return load and bool(op & 0x8000) or bool(op & 1 << 21) and rn == 15
    return kind == 7 and bool(op & 1 << 24)


def is_branch(op):
    return op >> 25 & 7 == 5


def target(at, op):
    offset = op & 0xFFFFFF
    if offset & 0x800000:
        offset -= 0x1000000
    return at + 8 + offset * 4


def plausible(op):
    """does the word look like an instruction a driver has? (for addresses that are only guessed to be code)"""
    return op >> 28 != 15 and op >> 25 & 7 != 6 and op not in (0, 0xFFFFFFFF)


def follow(words, seeds):
    """the addresses of the code reached from `seeds`"""
    size = len(words) * 4
    code, work = set(), list(seeds)
    while work:
        at = work.pop()
        while 0 <= at < size and at & 3 == 0 and at not in code:
            op = words[at >> 2]
            if not plausible(op):
                break
            code.add(at)
            if op & 0x0E108000 == 0x08008000:
                work.append(at + 12)  # (r15 stored: where the routine it then goes to comes back to)
            if op & 0x0FFF0000 in (0x028F0000, 0x024F0000):
                # add rN, pc, #n: a table; if of branches, or if a routine is there, code
                turn = (op >> 8 & 15) * 2
                n = ((op & 255) >> turn | (op & 255) << 32 - turn) & 0xFFFFFFFF
                n = at + 8 + (n if op & 0x00800000 else -n)
                if 0 <= n < size and n & 3 == 0 and routine(words, n, at + 0x8000):
                    work.append(n)
                while 0 <= n < size and n & 3 == 0 and is_branch(words[n >> 2]) and words[n >> 2] >> 28 == 14:
                    work.append(n)
                    n += 4
            if is_branch(op):
                work.append(target(at, op))
                if op >> 28 == 14 and not op & 1 << 24:
                    break
            elif writes_pc(op) and op >> 28 == 14:
                # (mov lr, pc before it: a call)
                if words[at - 4 >> 2] & 0x0FFFFFFF == 0x01A0E00F:
                    at += 4
                    continue
                break
            elif op & 0x0FFFF010 == 0x079FF000 or op & 0x0FFFF010 == 0x008FF000:
                # ldrcc pc, [pc, rN, lsl #2] / addcc pc, pc, rN: a table after the next instruction
                n = at + 8
                while n < size and n < at + 8 + 4 * 256:
                    word = words[n >> 2]
                    if op & 0x0F000000 == 0x07000000:
                        if word & 3 or not 0 < word < size:
                            break
                        work.append(word)
                    elif is_branch(word):
                        work.append(n)
                    else:
                        break
                    n += 4
            at += 4
    return code


def routine(words, at, top):
    """does what is at `at` read as code all the way to where it ends?"""
    for n in range(at >> 2, min(len(words), (at >> 2) + 1500)):
        op = words[n]
        if not plausible(op) or op >> 25 & 7 == 7 or is_branch(op) and not 0 <= target(n * 4, op) < top:
            return False
        if op >> 28 == 14 and (is_branch(op) and not op & 1 << 24 or writes_pc(op)):
            return True
    return False


def find(words, seeds):
    code = follow(words, [n * 4 for n in range(8)] + seeds)
    while True:
        # Addresses kept beside the code (tables of handlers, literal pools), and what lies between the routines found
        # (reached by an address worked out as the driver runs): those where a routine reads as one
        end = max(code, default=0)
        top = end + 0x1000
        more = {w for n, w in enumerate(words[:min(len(words), top // 4)])
                if w & 3 == 0 and 0x20 <= w < top and n * 4 not in code} | set(range(0x20, end, 4))
        grown = code | follow(words, [a for a in more - code if routine(words, a, top)])
        if grown == code:
            return code
        code = grown


def emit(n, words, code, stops):
    """program n's files: one for each part, and the list of them"""
    parts = {}
    for at in sorted(code):
        parts.setdefault(at // PART, []).append(at)
    head = "// Generated by tools/translate_arm.py from the player's game: never committed."
    files = {}
    for part, ats in sorted(parts.items()):
        here = set(ats)
        t = [head, '#include "arm7_ops.h"', "", "namespace naomicomp {", "", f"void Arm{n}Part{part:X}(Arm7 &c) {{", "again:", "    switch (c.r[15]) {"]
        t += [f"    case 0x{a:X}: goto L_{a:X};" for a in ats]
        t += ["    default: return;", "    }"]
        for a in ats:
            op = words[a >> 2]
            t += [f"L_{a:X}:"]
            if stops and a in STOPS:
                t += [f"    if (ArmCode::Stop(c, 0x{a:X}u)) {{", "        return;", "    }"]
            t += [f"    if (!ArmCode::Next(c, 0x{a:X}u, 0x{op:08X}u)) {{", "        return;", "    }"]
            always = op >> 28 == 14
            do = [f"ArmCode::Do(c, 0x{op:08X}u);"]
            ends = False
            if is_branch(op):
                to = target(a, op)
                do.append(f"goto L_{to:X};" if to in here else "return;")
                ends = always
            elif writes_pc(op):
                do.append("goto again;")
                ends = always
            if always:
                t += ["    " + d for d in do]
            else:
                t += [f"    if (ArmCode::If(c, {op >> 28})) {{"] + ["        " + d for d in do] + ["    }"]
            if not ends and a + 4 not in here:
                t.append("    return;")
        t += ["}", "", "} // namespace naomicomp", ""]
        files[f"arm_{n}_{part:X}.cpp"] = "\n".join(t)
    count = max(parts) + 1
    t = [head, '#include "arm7.h"', "", "namespace naomicomp {", ""]
    t += [f"void Arm{n}Part{p:X}(Arm7 &c);" for p in sorted(parts)]
    t += ["", "static void (*const kParts[])(Arm7 &) = {"]
    t += [f"    {f'Arm{n}Part{p:X}' if p in parts else 'nullptr'}," for p in range(count)]
    t += ["};", f"extern const ArmProgram kArmProgram{n} = {{kParts, {count}}};", "", "} // namespace naomicomp", ""]
    files[f"arm_{n}.cpp"] = "\n".join(t)
    return files


def write(path, text):
    if not os.path.exists(path) or open(path).read() != text:
        with open(path, "w") as f:
            f.write(text)


def main():
    args = sys.argv[1:]
    seeds = []
    stops = "--stops" in args
    if stops:
        args.remove("--stops")
    if "--seeds" in args:
        n = args.index("--seeds")
        for path in args[n + 1:]:
            seeds += [tuple(int(v, 16) for v in line.split()) for line in open(path) if line.strip()]
        args = args[:n]
    if len(args) < 2:
        print(__doc__)
        return 2
    out, programs = args[0], []
    left = set(seeds)
    for path in sorted(args[1:]):
        words = list(struct.unpack("<262144I", open(path, "rb").read(0x100000)))
        mine = {(a, w) for a, w in seeds if a >> 2 < len(words) and words[a >> 2] == w}
        left -= mine
        code = find(words, [a for a, _ in mine])
        if code:
            programs.append((os.path.splitext(os.path.basename(path))[0], words, code))
    # (code no program had when the ARM was let go)
    while left:
        words, code = [0] * 262144, set()
        for a, w in sorted(left):
            if a not in code:
                words[a >> 2] = w
                code.add(a)
        left -= {(a, words[a >> 2]) for a in code}
        programs.append((f"later{len(programs)}", words, code))
    os.makedirs(out, exist_ok=True)
    files = {"programs.cpp"}
    for n, (name, words, code) in enumerate(programs):
        for file, text in emit(n, words, code, stops).items():
            files.add(file)
            write(os.path.join(out, file), text)
        print(f"sound driver {name}: {len(code)} instructions translated")
    t = ["// Generated by tools/translate_arm.py: never committed.", '#include "arm7.h"', "", "namespace naomicomp {", ""]
    t += [f"extern const ArmProgram kArmProgram{n};" for n in range(len(programs))]
    t += ["", "const ArmProgram *ArmPrograms(size_t &count) {", "    static const ArmProgram all[] = {" + ", ".join(f"kArmProgram{n}" for n in range(len(programs))) + "};",
          f"    count = {len(programs)};", "    return all;", "}", "", "} // namespace naomicomp", ""]
    write(os.path.join(out, "programs.cpp"), "\n".join(t))
    for f in os.listdir(out):
        if f.endswith(".cpp") and f not in files:
            os.remove(os.path.join(out, f))
    return 0


if __name__ == "__main__":
    sys.exit(main())
