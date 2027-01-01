// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The i960's program, translated (docs/RECOMPILER.md): each instruction is the interpreter's own (one.h) with its words as constants,
// and what comes after it a jump to the next. translators/i960/translate.py writes the pieces.
#pragma once

#include "i960.h"

namespace mare {

struct I960Piece {
    uint32_t first, last; // the addresses it has code for are in these
    void (*run)(I960 &c); // from `ip` on, until it has none for it or the time is up
    const uint32_t *words; // address, first word, second: what the program must be
    uint32_t count;
};
struct I960Program {
    const I960Piece *pieces;
    uint32_t count;
};
extern const I960Program kI960Program;

// Has the CPU run the translation, if there is one and it is of the program in memory
bool UseTranslation(I960 &c);

} // namespace mare
