// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// For the translated pieces alone (native.h)
#pragma once

#include "native.h"
#include "one.h"

namespace mare {
struct I960Code { // (the CPU's friend)
    template <uint32_t AT, uint32_t OP, uint32_t EXTRA = 0> [[gnu::always_inline]] static inline void Do(I960 &c) {
        c.m_at = AT;
        c.ip = AT + 4;
        c.One(AT, OP, EXTRA);
        c.native++;
        if constexpr (OP >> 31) { // (it may have to wait for the TGP: done again then)
            if (c.stalled) [[unlikely]] {
                c.ip = AT;
            }
        }
    }
};
} // namespace mare
