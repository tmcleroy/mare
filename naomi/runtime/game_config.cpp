// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The game.cfg of the game this program is built for (put in by the build from games/<id>/game.cfg)
#include "romset.h"

namespace naomicomp {

const char *BuiltInGameConfig() {
    return
#include "game_cfg.inc"
        ;
}

} // namespace naomicomp

#include "set_check.h"
#include "../machine/naomi.h"

#include <memory>

namespace naomicomp {

std::string GameConfigValue(const char *key) {
    static const GameConfig config = [] {
        GameConfig c;
        ParseGameConfig(BuiltInGameConfig(), c);
        return c;
    }();
    const auto it = config.find(key);
    return it == config.end() ? std::string() : it->second;
}

bool CheckNaomiSet(const std::string &path, std::string &message) {
    return CheckNaomiSetFor(BuiltInGameConfig(), path, message);
}

const char *BuiltInGameConfigText() {
    return BuiltInGameConfig();
}

const std::vector<GameEntry> &AllGames() {
    static const std::vector<GameEntry> games = {
#include "all_games.inc"
    };
    return games;
}

std::string GameConfigValueIn(const char *text, const char *key) {
    GameConfig config;
    ParseGameConfig(text, config);
    const auto it = config.find(key);
    return it == config.end() ? std::string() : it->second;
}

bool CheckNaomiSetFor(const char *text, const std::string &path, std::string &message) {
    GameConfig config;
    ParseGameConfig(text, config);
    auto board = std::make_unique<Naomi>();
    return LoadNaomiSet(path, config, *board, message);
}

} // namespace naomicomp
