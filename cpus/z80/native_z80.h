// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A game's sound program, translated (translators/z80/translate.py): one function that is entered at any of the program's instructions and
// left before the first one whose time is not to come yet (Z80::budget), when an interrupt comes, or where there is
// none translated (it returns at once: Step does that one). The instructions are calls of what the interpreter is made
// of (z80.h), so the two cannot differ in what one does.
#pragma once

#include "z80.h"

namespace mare {
extern void (*const kZ80Program)(Z80 &c); // (null: not translated)
} // namespace mare

#define Z80_AT(label, address)                                                                                         \
    label:                                                                                                             \
    if (c.cycles >= c.budget) {                                                                                        \
        c.pc = address;                                                                                                \
        return;                                                                                                        \
    }
