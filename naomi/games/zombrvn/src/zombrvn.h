// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Zombie Revenge's RAM and code, as found (games/zombrvn/PROGRESS.md says how)
#pragma once

#include <cstdint>

namespace naomicomp::zombrvn {

// The credits shown (32 bits): found from dumps at 0, 1 and 3 coins in (24 words matched); set to 7, only this one made
// the attract's CREDIT(S) say 7
constexpr uint32_t kCredits = 0x0C7C4B58u;

} // namespace naomicomp::zombrvn
