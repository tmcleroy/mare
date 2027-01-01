// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Which translated piece has the instruction at `ip` (native.h).
#include "native.h"

#include <cstring>
#include <vector>

namespace mare {
namespace {
constexpr uint32_t kShift = 12, kSpan = 0x240000 >> kShift; // (a piece never crosses 4 KB)
struct Table {
    void (*run[kSpan])(I960 &) = {};
    Table() {
        for (uint32_t i = 0; i < kI960Program.count; i++) {
            run[kI960Program.pieces[i].first >> kShift] = kI960Program.pieces[i].run;
        }
    }
};
const Table &Pieces() {
    static const Table table;
    return table;
}
const Table *gTable;

void Run(I960 &c) {
    for (;;) {
        const uint32_t at = c.ip >> kShift;
        const auto run = at < kSpan ? gTable->run[at] : nullptr;
        if (!run) {
            return;
        }
        const uint64_t before = c.native;
        run(c);
        if (c.Stops() || c.native == before) {
            return;
        }
    }
}
} // namespace

bool UseTranslation(I960 &c) {
    for (uint32_t p = 0; p < kI960Program.count; p++) {
        const I960Piece &piece = kI960Program.pieces[p];
        const uint8_t *memory = c.readPage[piece.first >> 16];
        for (uint32_t i = 0; i < piece.count; i++) {
            const uint32_t *w = piece.words + i * 3;
            if (!memory || memcmp(memory + (w[0] & 0xFFFF), w + 1, 4) || (I960::HasExtra(w[1]) && c.Fetch(w[0] + 4) != w[2])) {
                return false;
            }
        }
    }
    if (kI960Program.count) {
        gTable = &Pieces();
        c.translated = Run;
    }
    return kI960Program.count;
}
} // namespace mare
