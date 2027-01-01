// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Virtua Tennis 2: the game's features (games/vtennis2/PROGRESS.md)
#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"

namespace naomicomp {

namespace {
    // The credits (a byte): 0, 1, 2 with no, one and two coins in (14 bytes matched in dumps at those counts); set to 7
    // from the attract, only this one made INSERT COIN(S) turn to PRESS START BUTTON
    constexpr uint32_t kCredits = 0x0C2DBE70u;

    enum Feature { kFreePlay };

    uint8_t &Byte(Naomi &naomi, uint32_t address) { return *naomi.RamWrite(address, 1); }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        // Free play: the credits kept up (two players can join)
        if (on(kFreePlay) && Byte(naomi, kCredits) < 2) {
            Byte(naomi, kCredits) = 9;
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
        };
        g.wideDescription = "16:9 on the court and in replays: more of the court and stands, nothing stretched. Menus stay 4:3 in "
                            "the middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        return g;
    }();
    return game;
}

} // namespace naomicomp
