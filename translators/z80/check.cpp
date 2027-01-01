// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A translated sound program (translate.py) against the interpreter: from each address of ENTRIES, one instruction or up to 127 clocks of them,
// from many made-up states of the processor and its memory, some with an interrupt waiting; the registers, accesses and time compared after. Built with the program:
//   c++ -std=c++20 -O1 -I cpus/z80 translators/z80/check.cpp cpus/z80/z80.cpp work/GAME/sound/z80.cpp -o check && ./check PROGRAM ENTRIES
#include "native_z80.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <vector>

namespace {
struct Bus final : mare::Z80Bus {
    const std::vector<uint8_t> &rom;
    uint32_t seed = 0;
    std::map<uint16_t, uint8_t> written;
    std::vector<uint32_t> log; // (the accesses of what is not the ROM's, in their order)
    explicit Bus(const std::vector<uint8_t> &r)
        : rom(r) {}
    uint8_t Read(uint16_t a) override {
        if (a < rom.size()) {
            return rom[a];
        }
        log.push_back(a);
        const auto w = written.find(a);
        return w != written.end() ? w->second : static_cast<uint8_t>((a * 2654435761u ^ seed) * 2246822519u >> 24);
    }
    void Write(uint16_t a, uint8_t v) override {
        log.push_back(0x1000000u | static_cast<uint32_t>(a) << 8 | v);
        if (a >= rom.size()) {
            written[a] = v;
        }
    }
};
std::vector<uint32_t> State(const mare::Z80 &c) {
    std::vector<uint32_t> s(c.r, c.r + 8);
    s.erase(s.begin() + 6);
    s.insert(s.end(), c.r2, c.r2 + 8);
    s.insert(s.end(), {c.f, c.f2, c.ix, c.iy, c.sp, c.pc, c.i, c.refresh, c.iff1, c.iff2, c.halted, c.mode, static_cast<uint32_t>(c.cycles)});
    return s;
}
const char *const kNames[] = {"b", "c", "d", "e", "h", "l", "a", "b'", "c'", "d'", "e'", "h'", "l'", "-", "a'", "f", "f'", "ix", "iy", "sp", "pc", "i", "r", "iff1", "iff2", "halted", "mode", "cycles"};
} // namespace

int main(int argc, char **argv) {
    std::ifstream p(argv[1], std::ios::binary), e(argv[2]);
    const std::vector<uint8_t> rom{std::istreambuf_iterator<char>(p), {}};
    std::mt19937 random(1);
    int wrong = 0, count = 0;
    for (unsigned at; e >> std::hex >> at;) {
        count++;
        for (int n = 0; n < 300; n++) {
            Bus one(rom), two(rom);
            one.seed = two.seed = random();
            mare::Z80 a(one), b(two);
            uint8_t values[30];
            for (uint8_t &v : values) {
                v = static_cast<uint8_t>(random() % 4 ? random() : random() % 3 - 1);
            }
            for (mare::Z80 *c : {&a, &b}) {
                memcpy(c->r, values, 8);
                memcpy(c->r2, values + 8, 8);
                c->f = values[16];
                c->f2 = values[17];
                c->ix = static_cast<uint16_t>(values[18] << 8 | values[19]);
                c->iy = static_cast<uint16_t>(values[20] << 8 | values[21]);
                c->sp = static_cast<uint16_t>(0xF000 | values[22] << 8 | values[23]);
                c->i = values[24];
                c->refresh = values[25];
                c->iff1 = values[26] & 1;
                c->iff2 = values[27] & 1;
                c->pc = static_cast<uint16_t>(at);
            }
            if (!values[28]) {
                a.RaiseInterrupt();
                b.RaiseInterrupt();
            }
            const uint64_t until = 1 + (n & 1 ? values[29] & 0x7F : 0);
            do {
                a.cycles += a.Step();
            } while (a.cycles < until);
            b.Run(until);
            const std::vector<uint32_t> x = State(a), y = State(b);
            if (x != y || one.log != two.log) {
                printf("%04x (%02x %02x %02x %02x):", at, rom[at], rom[at + 1], rom[at + 2], rom[at + 3]);
                for (size_t i = 0; i < x.size(); i++) {
                    if (x[i] != y[i]) {
                        printf(" %s %x, translated %x;", kNames[i], x[i], y[i]);
                    }
                }
                printf("%s\n", one.log != two.log ? " its accesses" : "");
                wrong++;
                break;
            }
        }
    }
    printf("%d of %d instructions differ\n", wrong, count);
    return wrong != 0;
}
