// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// games/<id>/game.cfg, and the player's files: a game's ROM set, in a folder or an archive, each file found by its checksum
// (whatever it is called). Only read, never changed. Each board loads its own: boards/<board>/romset.h.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace mare {

// game.cfg: key = value lines. A key given more than once (`file`) has its values one a line.
using GameConfig = std::map<std::string, std::string>;
bool ReadGameConfig(const std::string &path, GameConfig &config, std::string &error);
void ParseGameConfig(const std::string &text, GameConfig &config);
// The game.cfg the program was built for (the build puts it in)
const char *BuiltInGameConfig();
const char *BuiltInGameConfigText();
std::string GameConfigValue(const char *key);
std::string GameConfigValueIn(const char *text, const char *key);
// Every game's id and game.cfg (the collection's launcher)
struct GameEntry {
    const char *id;
    const char *config;
};
const std::vector<GameEntry> &AllGames();

// Whether the set at `path` is the one the game.cfg `text` asks for (read and checked as the game does)
bool CheckSetFor(const char *text, const std::string &path, std::string &message);

} // namespace mare
