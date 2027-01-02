// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The sound processors' programs, translated (docs/RECOMPILER.md): each of a program's instructions is the processor's own `One` with the
// instruction's bytes as constants, so that what it is and what it works on are settled when it is compiled and only its work is
// left; and what comes after it is a jump to the next. translators/ops/translate.py writes the list of them.
#pragma once

#include <cstddef>
#include <cstdint>
#ifdef R3000_WATCH
#include <cstdio>
#include <map>
#include <set>
#include <vector>
#endif

namespace mare {

// Where an instruction's bytes come from. In the interpreter: the memory
struct FromMemory {
    static constexpr bool kFixed = false;
    static constexpr uint16_t kWord = 0;
    static constexpr uint8_t Byte(size_t) { return 0; }
    template <class Cpu> static uint8_t Arg8(Cpu &c, uint32_t at) { return c.read_arg8(at); }
    template <class Cpu> static uint16_t Arg16(Cpu &c, uint32_t at) { return c.read_arg16(at); }
    template <class Cpu> static uint32_t Arg24(Cpu &c, uint32_t at) { return c.read_arg24(at); }
    template <class Cpu> static uint16_t High16(Cpu &c, uint32_t at) { return static_cast<uint16_t>(c.read_arg8(at) << 8 | c.read_arg8(at + 1)); }
};
// ... and in a translated program: its bytes B from PC on
template <uint32_t PC, uint8_t... B> struct FromProgram {
    static constexpr uint8_t kBytes[] = {B...};
    static constexpr bool kFixed = true;
    static constexpr uint8_t Byte(size_t n) { return n < sizeof kBytes ? kBytes[n] : 0; }
    static constexpr uint16_t kWord = static_cast<uint16_t>(Byte(0) << 8 | Byte(1));
    template <class Cpu> [[gnu::always_inline]] static uint8_t Arg8(Cpu &c, uint32_t at) { return at - PC < sizeof kBytes ? kBytes[at - PC] : c.read_arg8(at); }
    template <class Cpu> [[gnu::always_inline]] static uint16_t Arg16(Cpu &c, uint32_t at) { return static_cast<uint16_t>(Arg8(c, at) | Arg8(c, at + 1) << 8); }
    template <class Cpu> [[gnu::always_inline]] static uint32_t Arg24(Cpu &c, uint32_t at) { return Arg16(c, at) | static_cast<uint32_t>(Arg8(c, at + 2)) << 16; }
    template <class Cpu> [[gnu::always_inline]] static uint16_t High16(Cpu &c, uint32_t at) { return static_cast<uint16_t>(Arg8(c, at) << 8 | Arg8(c, at + 1)); }
};

// A translated program: `run` goes from the instruction at the program counter on until the processor `Stops`, or to one that is not in it
template <class Cpu> struct Program {
    struct Piece {
        uint32_t at, size;
        const uint8_t *bytes;
    };
    void (*run)(Cpu &c);
    const Piece *pieces;
    size_t count;
    // What `byte` gives is the program that was translated
    template <class Byte> bool For(Byte byte) const {
        for (size_t p = 0; p < count; p++) {
            for (uint32_t i = 0; i < pieces[p].size; i++) {
                if (byte(pieces[p].at + i) != pieces[p].bytes[i]) {
                    return false;
                }
            }
        }
        return count != 0;
    }
};

// What a translated program may do to a processor (its friend)
template <class Cpu> struct Translated {
    [[gnu::always_inline]] static bool Stops(const Cpu &c) { return c.Stops(); }
    [[gnu::always_inline]] static uint32_t At(const Cpu &c) { return c.Pc(); }
    template <uint32_t PC, uint8_t... B> static void Do(Cpu &c) {
        c.SetPc(PC);
        c.One(FromProgram<PC, B...>{});
    }
    // An instruction in RAM: whether it is there now (what is in ROM is looked at once, Program::For)
    template <uint32_t PC, uint8_t... B> [[gnu::always_inline]] static bool There(Cpu &c) {
        uint32_t at = PC;
        return ((c.Peek8(at++) == B) && ...);
    }
};

class Mn10200;
class H83002;
class M37702;
class M68K;
class Mcs51;
extern const Program<Mn10200> kMn10200Program;
extern const Program<H83002> kH83002Program;
extern const Program<M37702> kM37702Program;
extern const Program<M68K> kM68kProgram;
extern const Program<Mcs51> kMcs51Program;

#ifdef R3000_WATCH // (mare-zn-explore: what ran, and what came after it)
struct FoundOne {
    uint32_t pc;
    std::vector<uint8_t> bytes{};
};
template <class Cpu> struct Watched {
    static constexpr bool kFixed = false;
    static constexpr uint16_t kWord = 0;
    static constexpr uint8_t Byte(size_t) { return 0; }
    FoundOne *one;
    uint8_t Arg8(Cpu &c, uint32_t at) const {
        const uint8_t v = c.read_arg8(at);
        if (at - one->pc >= one->bytes.size()) {
            one->bytes.resize(at - one->pc + 1);
        }
        return one->bytes[at - one->pc] = v;
    }
    uint16_t Arg16(Cpu &c, uint32_t at) const {
        const uint8_t low = Arg8(c, at);
        return static_cast<uint16_t>(low | Arg8(c, at + 1) << 8);
    }
    uint16_t High16(Cpu &c, uint32_t at) const {
        const uint8_t high = Arg8(c, at);
        return static_cast<uint16_t>(high << 8 | Arg8(c, at + 1));
    }
    uint32_t Arg24(Cpu &c, uint32_t at) const {
        const uint32_t low = Arg16(c, at);
        return low | static_cast<uint32_t>(Arg8(c, at + 2)) << 16;
    }
};
struct FoundCode {
    struct Entry {
        std::vector<uint8_t> bytes;
        std::set<uint32_t> after;
    };
    std::map<uint32_t, Entry> at;
    template <class Cpu> void Add(Cpu &c, FoundOne &one, uint32_t next) {
        while (next - one.pc <= 8 && one.bytes.size() < next - one.pc) { // (bytes it had no use for this time: where a branch would have gone)
            one.bytes.push_back(c.read_arg8(one.pc + static_cast<uint32_t>(one.bytes.size())));
        }
        Entry &e = at[one.pc];
        if (one.bytes.size() > e.bytes.size()) { // (a branch not taken may not read where to)
            e.bytes = one.bytes;
        }
        if (e.after.size() < 9) {
            e.after.insert(next);
        }
    }
    // A line each: ADDRESS BYTES WHAT-CAME-AFTER...
    template <class In> bool Write(const char *path, const char *cpu, In in) const { // (`in`: whether an address is of a ROM)
        FILE *f = at.empty() ? nullptr : fopen(path, "w");
        if (!f) {
            return at.empty();
        }
        fprintf(f, "%s\n", cpu);
        for (const auto &[pc, e] : at) {
            if (!in(pc)) {
                continue;
            }
            fprintf(f, "%x ", pc);
            for (const uint8_t b : e.bytes) {
                fprintf(f, "%02x", b);
            }
            for (const uint32_t a : e.after) {
                fprintf(f, " %x", a);
            }
            fputc('\n', f);
        }
        return fclose(f) == 0;
    }
};
extern FoundCode mn10200Found, h83002Found, m37702Found, m68kFound;
#endif

} // namespace mare
