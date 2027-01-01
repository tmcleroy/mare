// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The player's files: the NAOMI BIOS and the game's ROM set, found in zips by checksum (whatever the files are called).
// Only read, never changed.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace naomicomp {

class Naomi;

// game.cfg: key = value lines
using GameConfig = std::map<std::string, std::string>;
bool ReadGameConfig(const std::string &path, GameConfig &config, std::string &error);
void ParseGameConfig(const std::string &text, GameConfig &config);
// The game.cfg the program was built for (the build puts it in: work/<game>/game_cfg.inc)
const char *BuiltInGameConfig();

// Loads the BIOS, the MIE's firmware and the cartridge from the .zip or .7z sets in `folder` (the game's set, and naomi)
bool LoadNaomiSet(const std::string &folder, const GameConfig &config, Naomi &naomi, std::string &error);

// A game's change to its cartridge once loaded (the cart's whole image and the folder the set is in): The Typing of the
// Dead's English words, from the player's own PC release beside the set (games/totd/src/english.cpp). Set by the game's
// code as the program starts; none: the cartridge as the set has it
using CartPatch = void (*)(std::vector<uint8_t> &rom, const std::string &folder);
extern CartPatch cartPatch;
// The game's own folder (--player-files: its settings and the files the launcher keeps for it), for a CartPatch that reads
// one of them; empty: none given
extern std::string playerFiles;

} // namespace naomicomp
