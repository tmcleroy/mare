// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// No translated programs for the TMS57002: what runs any game (the headless runner, the probe) interprets them.
#include "tms57002.h"

namespace mare {
constexpr EffectPrograms kNone{nullptr, 0};
extern const EffectPrograms kEffects = kNone;
} // namespace mare
