// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// No translated M37702 program (ops.h): programs that run any game (the headless runner, the probe) interpret it.
#include "../ops.h"

namespace mare {
constexpr Program<M37702> kNone{nullptr, nullptr, 0};
extern const Program<M37702> kM37702Program = kNone;
} // namespace mare
