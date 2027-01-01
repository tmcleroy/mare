// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The Game page's SOCD cleaner (socd) for the ZN, ST-V and Model 2 games: naomi/port/socd.h's cleaner, the same choices
// (Off, Neutral, Hit box, 4-way), on this front end's stick bits (frontend/bindings.h: up 0x01, down 0x02, left 0x04,
// right 0x08). Only the host's own controls are cleaned, before they are the board's; a replay's are as they were.
#pragma once

#include "../naomi/port/socd.h"

#include <algorithm>
#include <cstdint>

namespace port {

inline uint32_t CleanSocd(SocdCleaner &cleaner, int mode, uint32_t bits) {
    const uint16_t sticks = static_cast<uint16_t>(((bits & 0x01) ? kSocdUp : 0) | ((bits & 0x02) ? kSocdDown : 0) |
                                                  ((bits & 0x04) ? kSocdLeft : 0) | ((bits & 0x08) ? kSocdRight : 0));
    const uint16_t clean = cleaner.Clean(static_cast<Socd>(std::clamp(mode, 0, 3)), sticks);
    return (bits & ~0x0Fu) | ((clean & kSocdUp) ? 0x01u : 0) | ((clean & kSocdDown) ? 0x02u : 0) | ((clean & kSocdLeft) ? 0x04u : 0) |
           ((clean & kSocdRight) ? 0x08u : 0);
}

} // namespace port
