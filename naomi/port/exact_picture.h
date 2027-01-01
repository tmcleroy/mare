// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Who draws the picture at 1x (the "Accuracy at 1x" option): the processor, exactly as the board's graphics chip does it, or
// this computer's graphics card, which is close to it and leaves the processor to the game. Automatic begins with the exact
// one and measures (port/auto_picture.h), but on a Steam Deck, which begins with the card's. A Steam Deck has four cores and
// 15 watts for everything: with the exact picture DOA2M ran at 42 frames a second there and with the card's at 60, on less
// power (docs/STEAM_DECK.md). Only the picture: the board's time over a scene (machine/render_time.h) is the same with either,
// so the option is each player's own online.
#pragma once

#include "../recomp-common/settings.h"
#include "../runtime/game.h"

#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace port {

// Whether this is a Steam Deck (the names its two models' firmware has). NAOMICOMP_DECK=0 or 1 says so instead (checks)
inline bool OnSteamDeck() {
    static const bool deck = [] {
        if (const char *said = getenv("NAOMICOMP_DECK")) {
            return said[0] == '1';
        }
#ifdef __linux__
        std::string name;
        std::ifstream in("/sys/class/dmi/id/product_name");
        std::getline(in, name);
        return name == "Jupiter" || name == "Galileo";
#else
        return false;
#endif
    }();
    return deck;
}

inline int PictureChoice(const std::vector<int> &features) {
    const size_t at = naomicomp::FeatureIndex("picture_by");
    return at < features.size() ? features[at] : 0;
}
// (`tooSlow`: this computer was seen not to keep the board's speed with the exact one, port/auto_picture.h)
inline bool ExactPicture(const std::vector<int> &features, bool exactOnDeck, bool tooSlow) {
    const int choice = PictureChoice(features);
    return choice == 1 || (choice == 0 && !tooSlow && (exactOnDeck || !OnSteamDeck()));
}

// A settings file from before the option, with 1x in it: 1x was the exact picture then, so it stays that until the player
// says otherwise
inline void KeepOldPicture(const recomp::Ini &ini, std::vector<int> &features) {
    const size_t at = naomicomp::FeatureIndex("picture_by"), resolution = naomicomp::FeatureIndex(naomicomp::ToolkitFeature::Resolution);
    if (at < features.size() && !recomp::FeatureChosen(ini, naomicomp::AllFeatures()[at]) && recomp::FeatureChosen(ini, naomicomp::AllFeatures()[resolution]) &&
        features[resolution] == 0) {
        features[at] = 1;
    }
}

} // namespace port
