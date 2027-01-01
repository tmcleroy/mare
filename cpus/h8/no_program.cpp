// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// No translated H8/3002 program (ops.h): programs that run any game (the headless runner, the probe) interpret it.
#include "../ops.h"

namespace mare {
constexpr Program<H83002> kNone{nullptr, nullptr, 0};
extern const Program<H83002> kH83002Program = kNone;
} // namespace mare
