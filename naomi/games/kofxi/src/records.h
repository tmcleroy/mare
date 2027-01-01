// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The animation records of The King of Fighters XI's engine, which NeoGeo Battle Coliseum shares (games/ngbc): how long
// each is, for the model viewer to go from one to the next. A record is read by 0x8C082D78 (0x8C092C24 in NeoGeo Battle
// Coliseum), which this follows: twelve bytes (the time, the flags; +8 which of six boxes follow; +10 bits 0x10 and 0x20
// a second and third block), six bytes for each block, a word naming two handlers, six bytes a box, what each block's
// handler and the two named ones take, and lists whose words say when they end. The handlers' tables (0x8C12A850 and
// 0x8C12A7E0; 0x8C15B180 and 0x8C15B1E8) return the bytes they took, the same numbers in both games. Checked against
// Ash's file: from each of his table's actions, record after record, every other action's start met on the way is a
// record's start, all 581 of them
#pragma once

#include <cstdint>
#include <utility>

namespace naomicomp::snk {

// byte 1: the record after is an earlier one, or this one again
constexpr uint8_t kRecordEnds = 0xC0;

// How many bytes the record is (0: it is none); `word` gives the 16 bits at an offset into it
template <typename Word>
uint32_t RecordBytes(Word word) {
    constexpr uint8_t kBlockBytes[16] = {0, 0, 0, 0, 0, 2, 2, 4, 4, 4, 6, 6, 6, 0, 0, 0};
    constexpr uint8_t kWordBytes[16] = {0, 0, 2, 2, 4, 2, 4, 2, 2, 2, 4, 6, 0, 0, 2, 4};
    const uint8_t boxes = static_cast<uint8_t>(word(8)), has = static_cast<uint8_t>(word(10));
    uint32_t n = 12;
    unsigned types[3] = {};
    int blocks = 0;
    for (int b = 0; b < 3; b++) {
        if (b == 0 || (has & (b == 1 ? 0x10 : 0x20))) {
            types[blocks++] = static_cast<uint16_t>(word(n + 4)) >> 12;
            n += 6;
        }
    }
    const uint16_t after = word(n);
    n += 2;
    for (int box = 0; box < 6; box++) {
        if (boxes & (1 << box)) {
            n += 6;
        }
    }
    for (int b = 0; b < blocks; b++) {
        n += kBlockBytes[types[b]];
    }
    n += kWordBytes[(after >> 4) & 15] + kWordBytes[after & 15];
    // (two lists of pairs of words, each there when its bit is: the second word of a pair says whether another follows)
    for (const auto &[there, again] : {std::pair<uint16_t, uint16_t>{0x4000, 0x2000}, {0x8000, 0x8000}}) {
        if (after & there) {
            uint16_t second;
            do {
                second = word(n + 2);
                n += 4;
            } while ((second & again) && n < 0x400);
        }
    }
    return n < 0x400 ? n : 0;
}

} // namespace naomicomp::snk
