// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The launcher's check of the player's ROM set (kept to plain C++17 for the shared launcher's build)
#pragma once

#include <string>
#include <vector>

namespace naomicomp {

// This program's own game.cfg (the game it is built for)
const char *BuiltInGameConfigText();
// The built-in game.cfg's value for `key` ("" if none)
std::string GameConfigValue(const char *key);
// Whether the set at `path` (the game's .zip or .7z, with naomi.zip or .7z beside it) is the one this port needs: as the game loads
// it (every file by checksum, the M1 board's mask worked out). On failure, why.
bool CheckNaomiSet(const std::string &path, std::string &message);

// Every game's game.cfg, built in (games/<id>/game.cfg), for the collection's launcher
struct GameEntry {
    const char *id;
    const char *config;
};
const std::vector<GameEntry> &AllGames();
// A game.cfg's value for `key` ("" if none)
std::string GameConfigValueIn(const char *config, const char *key);
// CheckNaomiSet for the game of this game.cfg
bool CheckNaomiSetFor(const char *config, const std::string &path, std::string &message);

} // namespace naomicomp
