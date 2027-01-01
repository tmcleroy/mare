// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// No translated MN10200 program (ops.h): programs that run any game (the headless runner, the probe) interpret it.
#include "../ops.h"

namespace mare {
constexpr Program<Mn10200> kNone{nullptr, nullptr, 0};
extern const Program<Mn10200> kMn10200Program = kNone;
} // namespace mare
