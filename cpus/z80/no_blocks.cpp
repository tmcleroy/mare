// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// No translated Z80 program (native_z80.h): programs that run any game (the headless runner, the probe) interpret it.
#include "native_z80.h"

namespace mare {
void (*const kZ80Program)(Z80 &c) = nullptr;
} // namespace mare
