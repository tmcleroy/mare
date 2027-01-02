// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A game's three Z80 programs, translated (translators/z80/banked.py; the microcontroller's is cpus/ops.h's kMcs51Program). Null:
// not translated, interpreted
#pragma once

#include "../../cpus/z80/z80.h"

namespace mare::kaneko {
using Program = void (*)(Z80 &c);
extern const Program kMainProgram, kSubProgram, kSoundProgram;
} // namespace mare::kaneko
