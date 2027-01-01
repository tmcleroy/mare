// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// No translated 68000 program (ops.h): programs that run any game (the headless runner, the probe) interpret it.
#include "../ops.h"

namespace mare {
constexpr Program<M68K> kNone{nullptr, nullptr, 0};
extern const Program<M68K> kM68kProgram = kNone;
} // namespace mare
