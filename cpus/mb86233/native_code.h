// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// For the translated pieces alone (native.h)
#pragma once

#include "native.h"
#include "one.h"

namespace mare {
struct Mb86233Code { // (the processor's friend)
    template <uint16_t AT, uint32_t OP> [[gnu::always_inline]] static inline void Do(Mb86233 &c) {
        const uint64_t before = c.time;
        c.m_at = AT;
        c.pc = AT + 1;
        c.One(OP);
        if (c.waiting) [[unlikely]] {
            c.pc = AT;
            c.time = before;
        } else {
            c.native++;
        }
    }
    [[gnu::always_inline]] static bool Stops(const Mb86233 &c) { return c.waiting || c.Stops(); }
};
} // namespace mare
