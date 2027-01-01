// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "native.h"

#include <cstring>

namespace mare {
namespace {
void Run(Mb86233 &c) {
    while (c.pc < kMb86233Program.count) {
        const uint64_t before = c.native;
        kMb86233Program.run[c.pc >> 6](c);
        if (c.waiting || c.Stops() || c.native == before) {
            return;
        }
    }
}
} // namespace

bool UseTranslation(Mb86233 &c) {
    const bool same = kMb86233Program.count && !memcmp(c.program, kMb86233Program.words, kMb86233Program.count * 4);
    c.translated = same ? Run : nullptr;
    return same;
}
} // namespace mare
