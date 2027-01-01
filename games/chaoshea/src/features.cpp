// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Chaos Heat: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // The players' records: life (300 or 250 when whole, as the character), the special weapon's energy and the gun's
    enum : uint32_t { kPlayer = 0x1B39D8, kEach = 0xB8, kLife = 0x2A, kSpecial = 0x60, kGun = 0x8A };
    constexpr uint32_t kIn = 0x142462;    // who is in the game: 4 player 1, 8 player 2; 0 in the attract show
    constexpr uint32_t kStage = 0x142084, kScene = 0x142086;
    constexpr uint32_t kClock = 0x14268C; // frames left

    bool In(const Board &b, uint32_t n) {
        return Get(b, kIn, 2) & (4u << n) && Get(b, kPlayer + n * kEach + kLife, 2);
    }
    bool Playing(const Board &b) {
        return In(b, 0) || In(b, 1);
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t n = 0; n < 2; n++) {
            if (In(b, n)) {
                what(kPlayer + n * kEach);
            }
        }
    }
    // (between Start and the first scene, which is when nobody has any life yet)
    void StartStage(Board &b, int stage) {
        if (stage > 1 && Get(b, kIn, 2) && !Playing(b) && !Get(b, kStage, 2) && !Get(b, kScene, 2)) {
            Put(b, kStage, static_cast<uint32_t>(stage - 1), 2);
        }
    }
    void EndlessLife(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Put(b, at + kLife, std::max(Get(b, at + kLife, 2), 250u), 2); });
    }
    void EndlessWeapons(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) {
            Put(b, at + kSpecial, std::max(Get(b, at + kSpecial, 4), 99u), 4);
            Put(b, at + kGun, 100, 2);
        });
    }
    void EndlessTime(Board &b, int) {
        Put(b, kClock, std::max(Get(b, kClock, 4), 1800u), 4);
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        game.drawLines = 300; // (it sends its picture slowly)
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game begins at the stage chosen. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7"}, true},
            {"endless_life", "Life never runs out", "Hits still land, but life is put back at once.", EndlessLife},
            {"endless_weapons", "Weapons never run out", "The gun and the special weapon always have all their energy.", EndlessWeapons},
            {"endless_time", "Time never runs out", "There is always half a minute left.", EndlessTime},
        };
        practice::AddPractice(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
