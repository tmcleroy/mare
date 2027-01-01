// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Capcom vs. SNK 2's features on its Japanese disc: the US disc's (games/cvs2/src/engine.h) with this disc's facts
#include "cvs2mf.h"

namespace naomicomp {
namespace cv = cvs2mf;
}

#include "../../cvs2/src/engine.h"

namespace naomicomp {
// (no routines written again on this disc yet: the game's code runs everywhere)
std::vector<rewrite::Rewrite> RoundRewrites() {
    return {};
}
std::vector<rewrite::Rewrite> GuardRewrites() {
    return {};
}
} // namespace naomicomp
