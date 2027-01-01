// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Space Invaders Anniversary: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

namespace mare {

namespace {
    using practice::Change;
    using practice::Get;
    using practice::Keep;

    constexpr uint32_t kShips = 0x1080C4;  // the ships left, a word a player (4 as a game begins)
    constexpr uint32_t kPerson = 0x8B334;  // 1 from a coin until the game is over; 0 in the attract show
    constexpr uint32_t kStep = 0x1080A4;   // 5 while the invaders march
    constexpr uint32_t kLanded = 0x39E8F0; // not 0 once an invader is all the way down: at the end of it the ships are set to 1, and the last is hit
    constexpr uint32_t kPlayer = 0x4A0;    // (from one player's to the other's)

    bool Playing(const Board &b) {
        return Get(b, kPerson, 4) == 1 && Get(b, kStep, 4) == 5 && Get(b, kShips, 4) < 10 && Get(b, kShips + 4, 4) < 10;
    }
    // A player's rounds begun (0 the first, up to 8, then 1 to 8 again) say how low the invaders start. A new game clears the word;
    // just before, the program copies a register only to store it twice, which leaves room to have another number at hand (in $at)
    void StartRound(Board &b, int round) {
        const bool on = round > 1 && Get(b, kPerson, 4) == 1; // (not the attract show's)
        const practice::Patch first[] = {
            {0x28320, 0x00401821, 0x34010000 | static_cast<uint32_t>(round > 1 ? round - 1 : 0), 0xFFFF0000},
            {0x28324, 0xAC830028, 0xAC820028},
            {0x2834C, 0xAC400464, 0xAC410464}};
        Change(b, first, on);
    }
    // The branch past the hit, taken always
    void OutOfHarm(Board &b, int on) {
        const practice::Patch hit[] = {{0x23FE4, 0x144002B7, 0x100002B7}};
        Change(b, hit, on && Playing(b));
    }
    void EndlessShips(Board &b, int) {
        for (uint32_t player = 0; player < 2; player++) {
            if (Get(b, kLanded + player * kPlayer, 4) == 0) { // (or the ship would be hit for ever)
                Keep(b.Ram()[kShips + player * 4], 2);
            }
        }
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at round", "New games start at this round, with the invaders lower.", StartRound,
             {"Off", "Round 1", "Round 2", "Round 3", "Round 4", "Round 5", "Round 6", "Round 7", "Round 8", "Round 9"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm,
             {}, true},
            {"endless_ships", "Ships never run out", "The last ship is never the last. The game still ends when an invader lands.", EndlessShips},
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
