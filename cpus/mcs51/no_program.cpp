// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// No translated 8051 program (ops.h): programs that run any game (the headless runner) interpret it.
#include "../ops.h"

namespace mare {
constexpr Program<Mcs51> kNone{nullptr, nullptr, 0};
extern const Program<Mcs51> kMcs51Program = kNone;
} // namespace mare
