// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Typing of the Dead's word boxes, one line tall round a word with no Japanese line (word_box.cpp)
#pragma once

namespace naomicomp {
class Naomi;
namespace totd {
// On a board just made (Game::onBoard)
void HookWordBoxes(Naomi &naomi);
} // namespace totd
} // namespace naomicomp
