// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once

#include "../../runtime/romset.h"
#include "zn.h"

namespace mare::zn {
// The set named in game.cfg, looked for in `where` (a folder of sets, or the set's own archive or folder). False with
// `error` saying what is missing.
bool LoadRoms(const GameConfig &game, const std::string &where, Roms &roms, std::string &error);
// A G-Net's flash chips with its card copied in: from `file` (empty: none), where they were kept by this before, or else by the
// board itself, a few seconds of work, and then kept there. Nothing to do for another board
bool FillFlashes(Roms &roms, const Config &config, const std::string &file, const std::function<bool(Board &)> &shown, std::string &error);
bool BoardConfig(const GameConfig &game, Config &config, std::string &error);
} // namespace mare::zn
