// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Dolphin Blue: the game's features (games/dolphin/PROGRESS.md)
#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"

namespace naomicomp {

namespace {
    // The credits shown (a byte; a copy two bytes on): 0, 1, 2 with each coin. Found from dumps with none, one and
    // two coins in. (The byte 12 before it, the free-play byte of Sammy's coin library in Fist of the North Star, is
    // not this game's setting: held at 1, the title still asked for coins)
    constexpr uint32_t kCredits = 0x8C3AD754u;

    // Each player's lives (32 bits, player 2's four bytes on): 3 at the start, one off each death; at 0 the player is
    // out (the continue screen once both are). 0 too for a player not in. Found from dumps over deaths: player 1's
    // went 3, 2, 1, 0; player 2's (joined with Start) 3, 2, 1 the same
    constexpr uint32_t kLives = 0x8C2486C8u;
    constexpr uint32_t kLivesFull = 3;

    enum Feature { kFreePlay, kInfiniteLives };

    uint8_t &Byte(Naomi &naomi, uint32_t address) {
        return *naomi.RamWrite(address, 1);
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        // Free play: a coin dropped in the first chute whenever the credits fall under three, through the board's
        // coin switch, so the game counts it as its own (as Fist of the North Star's). The first coin also takes the
        // attract loop straight to the title: the opening is skipped
        if (on(kFreePlay) && Byte(naomi, kCredits) < 3 && naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        // Infinite lives: a player in the game (lives 1 or 2) is kept at 3, so a death never brings the continue
        // screen. A player not in (0) is left alone, and more than 3 (extends) is kept
        if (on(kInfiniteLives)) {
            for (uint32_t player = 0; player < 2; player++) {
                uint8_t &lives = Byte(naomi, kLives + 4 * player);
                if (lives >= 1 && lives < kLivesFull) {
                    lives = kLivesFull;
                }
            }
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Arcade", "Free play",
             "No coins needed: just press Start. Skips the opening.",
             recomp::kFeatureEnhanced, {}},
            {"infinite_lives", "Cheats", "Infinite lives",
             "Each player in the game keeps three lives: a death never ends it.", 0, {}},
        };
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.wideDescription = "16:9 while a stage is played: more of it seen ahead and behind. The title and continue screen stay "
                            "4:3 in the middle.";
        return g;
    }();
    return game;
}

} // namespace naomicomp
