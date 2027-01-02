// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
#include "../boards/kaneko/romset.h"
#include "../boards/model2/romset.h"
#include "../boards/stv/romset.h"
#include "../boards/zn/romset.h"
#include "read_file.h"
#include "romset.h"

#include <sstream>

namespace mare {

const char *BuiltInGameConfig() {
    return
#include "game_cfg.inc"
        ;
}

const char *BuiltInGameConfigText() {
    return BuiltInGameConfig();
}

std::string GameConfigValueIn(const char *text, const char *key) {
    GameConfig config;
    ParseGameConfig(text, config);
    const auto it = config.find(key);
    return it == config.end() ? std::string() : it->second;
}

std::string GameConfigValue(const char *key) {
    return GameConfigValueIn(BuiltInGameConfig(), key);
}

bool CheckSetFor(const char *text, const std::string &path, std::string &message) {
    GameConfig config;
    ParseGameConfig(text, config);
    // (the collection's launcher checks every game's set, whatever its board)
    // (a game's program has its own board's; the launcher every one)
#if !defined(MARE_BOARD_ZN) && !defined(MARE_BOARD_STV) && !defined(MARE_BOARD_MODEL2) && !defined(MARE_BOARD_KANEKO)
#define MARE_ANY_BOARD 1
#else
#define MARE_ANY_BOARD 0
#endif
#if MARE_ANY_BOARD || defined(MARE_BOARD_KANEKO)
    if (config["board"] == "kaneko") {
        kaneko::Roms roms;
        return kaneko::LoadRoms(config, path, roms, message);
    }
#endif
#if MARE_ANY_BOARD || defined(MARE_BOARD_MODEL2)
    if (config["board"] == "model2a") {
        model2::Roms roms;
        return model2::LoadRoms(config, path, roms, message);
    }
#endif
#if MARE_ANY_BOARD || defined(MARE_BOARD_STV)
    if (config["board"] == "stv") {
        stv::Roms roms;
        return stv::LoadRoms(config, path, roms, message);
    }
#endif
#if MARE_ANY_BOARD || defined(MARE_BOARD_ZN)
    zn::Roms roms;
    return zn::LoadRoms(config, path, roms, message);
#else
    return false;
#endif
}

const std::vector<GameEntry> &AllGames() {
    static const std::vector<GameEntry> games = {
#include "all_games.inc"
    };
    return games;
}

} // namespace mare
