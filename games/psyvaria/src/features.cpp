// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Psyvariar: Medium Unit: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "circles.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Change;
    using practice::Get;
    using practice::Keep;
    using practice::Put;

    // The players' records: the ships left, bombs, and the level, which is the shot's strength
    enum : uint32_t { kPlayer1 = 0x20DDB0, kPlayer2 = 0x20DBD8, kBombs = 4, kLevel = 12 };
    constexpr uint32_t kPerson = 0x13D900; // 1 from a person's Start to the end of their game
    constexpr uint32_t kArea = 0x13FC50;    // the area loaded: 0 before the first

    bool Playing(const Board &b) {
        return Get(b, kPerson, 4) == 1 && Get(b, kArea, 4);
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t at : {kPlayer1 + 0u, kPlayer2 + 0u}) {
            what(at);
        }
    }
    // The areas in the order the game's own names give them (its map shows 1, 2-A, 2-B...)
    constexpr uint32_t kAreas[] = {7, 3, 10, 2, 5, 9, 4, 15, 12, 1, 8, 11, 13, 6, 14};
    // A new game's first area is read from a word that is 0 for "the first": the reading is made the area's number
    void StartArea(Board &b, int choice) {
        const uint32_t area = choice ? kAreas[choice - 1] : 0;
        const practice::Patch first[] = {{0xA609C, 0x02002021, 0x24040000 | area, 0xFFFF0000}};
        Change(b, first, choice != 0 && Get(b, kPerson, 4) == 1); // (the show's areas are read the same way)
    }
    // The call that destroys the ship is left out
    void OutOfHarm(Board &b, int on) {
        const practice::Patch hit[] = {{0xAEE04, 0x0C02ABF6, 0}};
        Change(b, hit, on && Playing(b));
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Keep(b.Ram()[at], 2); });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Put(b, at + kBombs, std::max(Get(b, at + kBombs, 4), 2u), 4); });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Put(b, at + kLevel, std::max(Get(b, at + kLevel, 4), 60u), 4); });
    }

    Game Make() {
        Game game;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at area", "A new game begins at the area chosen. Off: the first, as the board.", StartArea,
             {"Off", "1: Earth", "2-A: Desert", "2-B: Forest", "2-C: Valley", "3-A: City", "3-B: Cloudbank", "4-A: Volcano", "4-B: Zero-space", "4-C: Asteroid", "4-D: Colony", "5-A: Factory", "5-B: Photon", "5-C: Graviton", "6-A: Weakboson", "6-B: Gluon"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm,
             {}, true},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "There are always two left.", EndlessBombs},
            {"full_power", "Full power", "The level is always 60 or more, which gives the ship its strongest shot.", FullPower},
        };
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) { psyvariar::Circles(b, 0x13CDA0, 28, out); };
        d.hitKinds = psyvariar::kKinds;
        d.pictureLag = psyvariar::kPictureLag;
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
