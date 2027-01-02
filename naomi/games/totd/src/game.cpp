// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Typing of the Dead: the game's features (games/totd/PROGRESS.md)
#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"
#include "../../../runtime/romset.h"
#include "word_box.h"

namespace naomicomp {

void TotdEnglish(std::vector<uint8_t> &rom, const std::string &folder); // (english.cpp)
// (set as the program starts, before the set is loaded: this file is always linked in, ThisGame being in it)
static const bool kEnglishHooked = (cartPatch = TotdEnglish, true);

namespace {
    // The credits (a byte; another at 0x8C439C32 the same): 0, 1, 2, 3 with each coin. Found from dumps with none to
    // three coins in. Held, it does not change the count shown: the game works it out again (from the coins counted)
    constexpr uint32_t kCredits = 0x8C40DB80u;

    enum Feature { kFreePlay };

    uint8_t &Byte(Naomi &naomi, uint32_t address) {
        return *naomi.RamWrite(address, 1);
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        // Free play: a coin through the JVS coin counter every half second while the credits are under three, so the
        // game counts it as its own (as Fist of the North Star's and Dolphin Blue's)
        if (on(kFreePlay) && Byte(naomi, kCredits) < 3 && naomi.frame % 30 == 0) {
            naomi.mie.inputs.coins[0]++;
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Arcade", "Free play", "Start with no coins: a coin goes in whenever the credits run low.",
             recomp::kFeatureEnhanced, {}},
        };
        g.beforeFrame = BeforeFrame;
        g.onBoard = totd::HookWordBoxes;
        g.pictureWaits = g.listsWait = true;
        return g;
    }();
    return game;
}

} // namespace naomicomp
