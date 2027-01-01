// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// In a build with R3000_WATCH: what of a game's programs ran, every processor's, written for the translators (tools/explore.sh).
// For one source file of a program.
#pragma once

#include "../../../chips/tms57002.h"
#include "../../../cpus/ops.h"
#include "../../../cpus/r3000/explore.h"
#include "../../../cpus/z80/z80.h"
#include "../zn.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace mare {
extern void (*r3000Watch)(char kind, uint32_t address, uint32_t value, int size, const R3000 &cpu);
}

namespace mare::found {

inline R3000Explorer explorer;

inline void Watch() {
    r3000Watch = [](char kind, uint32_t, uint32_t op, int, const R3000 &cpu) {
        if (kind == 'x') {
            explorer.Ran(cpu.pc, op, cpu);
        }
    };
}

// FILE, and FILE.mn10200, .tms, .m68k, .h8, .c76, .z80 and .z80.bin beside it, those the board has
inline void Write(const std::string &file, const zn::Config &config, const std::vector<uint8_t> &soundRom) {
    explorer.Write(file.c_str());
    printf("%zu instructions found\n", explorer.Found());
    mn10200Found.Write((file + ".mn10200").c_str(), "mn10200", [](uint32_t a) { return a >= 0x80000 && a < 0x100000; });
    if (!effectsFound.empty()) {
        if (FILE *f = fopen((file + ".tms").c_str(), "w")) {
            for (const auto &[words, ran] : effectsFound) {
                for (const uint32_t w : words) {
                    fprintf(f, "%06x", w);
                }
                fputc(' ', f);
                for (const uint8_t at : ran) {
                    fprintf(f, "%02x", at);
                }
                fputc('\n', f);
            }
            fclose(f);
        }
    }
    m68kFound.Write((file + ".m68k").c_str(), "m68k", [](uint32_t a) { return a < 0x80000; });
    h83002Found.Write((file + ".h8").c_str(), "h8", [](uint32_t a) { return a < 0x80000; });
    // (its RAM and its own ROM, and the game's ROM, which it has at two places: Soul Edge runs from both)
    m37702Found.Write((file + ".c76").c_str(), "c76", [](uint32_t a) { return (a >= 0x4000 && a < 0x10000) || (a >= 0x80000 && a < 0x100000) || (a >= 0x200000 && a < 0x300000); });
    if (!z80Ran.empty()) { // (the sound program's: FILE.z80, and the part of its ROM that is always in place)
        const size_t fixed = config.cart == zn::Cart::kTaitoFx1a ? 0x4000 : 0x8000;
        if (FILE *f = fopen((file + ".z80").c_str(), "w")) {
            for (size_t a = 0; a < fixed; a++) {
                if (z80Ran[a]) {
                    fprintf(f, "%zx\n", a);
                }
            }
            fclose(f);
        }
        if (FILE *f = fopen((file + ".z80.bin").c_str(), "wb")) {
            fwrite(soundRom.data(), 1, std::min(fixed, soundRom.size()), f);
            fclose(f);
        }
    }
}

} // namespace mare::found
