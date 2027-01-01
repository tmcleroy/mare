// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Tetris: The Grand Master: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // The players' records: bits of how it is played, the clock, the level, the section (hundreds of levels) and the next piece
    enum : uint32_t { kPlayer = 0x176938, kEach = 0x5A8, kHow = 0x30, kClock = 0x54, kLevel = 0x62, kSection = 0x66, kNext = 0x9A };
    constexpr uint32_t kInPlay = 0x172301;   // not 0 while a person plays
    constexpr uint32_t kCodes = 0x1C005E;    // the modes the title screen's codes have on: bit 0, 20G
    constexpr uint32_t k20G = 0x800000;      // (of kHow)

    bool Playing(const Board &b) {
        return b.Ram()[kInPlay] != 0;
    }
    template <typename Do>
    void EachPlayer(Do what) {
        what(kPlayer);
        what(kPlayer + kEach);
    }
    void StartLevel(Board &b, int section) {
        EachPlayer([&](uint32_t at) {
            if (!Get(b, at + kClock, 4) && !Get(b, at + kLevel, 2) && !Get(b, at + kSection, 2)) {
                Put(b, at + kLevel, static_cast<uint32_t>(section) * 100, 2);
                Put(b, at + kSection, static_cast<uint32_t>(section), 2);
            }
        });
    }
    void NextPiece(Board &b, int piece) {
        static constexpr uint8_t kPieces[] = {0, 2, 8, 6, 5, 4, 3, 7};
        EachPlayer([&](uint32_t at) { b.Ram()[at + kNext] = kPieces[piece]; });
    }
    void Drop20G(Board &b, int on) {
        if (!Playing(b) || (b.Ram()[kCodes] & 1)) {
            return;
        }
        EachPlayer([&](uint32_t at) {
            const uint32_t how = Get(b, at + kHow, 4);
            if (((how & k20G) != 0) != (on != 0)) {
                Put(b, at + kHow, how ^ k20G, 4);
            }
        });
    }

    Game Make() {
        Game game;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at level", "A new game begins at the level chosen, with its speed. Off: level 0, as the board.", StartLevel,
             {"Off", "Level 100", "Level 200", "Level 300", "Level 400", "Level 500", "Level 600", "Level 700", "Level 800", "Level 900"}},
            {"next_piece", "Next piece", "Always gives you this piece. Change it as you play to set up a stack.",
             NextPiece, {"Random", "I (red)", "T (light blue)", "L (orange)", "J (blue)", "S (purple)", "Z (green)", "O (yellow)"}},
            {"drop_20g", "20G at any level", "Pieces are on the stack as soon as they appear, as from level 500 on.", Drop20G, {}, true},
        };
        practice::AddPractice(game, d);
        game.drawsNext = true;
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
