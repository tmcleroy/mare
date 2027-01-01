// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The TGP's program, translated as the i960's is (cpus/i960/native.h). The game sends the program when it starts, so it is compared
// each time the processor is let go. translators/mb86233/translate.py writes it.
#pragma once

#include "mb86233.h"

namespace mare {
struct Mb86233Program {
    void (*const *run)(Mb86233 &c); // one for each 64 words
    const uint32_t *words;
    uint32_t count; // (words of it)
};
extern const Mb86233Program kMb86233Program;
bool UseTranslation(Mb86233 &c);
} // namespace mare
