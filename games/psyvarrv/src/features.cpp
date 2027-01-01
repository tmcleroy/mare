// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Psyvariar: Revision: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../psyvaria/src/circles.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Change;
    using practice::Get;
    using practice::Keep;
    using practice::Put;

    // The players' records: the ships left, bombs, and the level, which is the shot's strength
    enum : uint32_t { kPlayer1 = 0x224410, kPlayer2 = 0x2240C8, kBombs = 4, kLevel = 12 };
    constexpr uint32_t kShow = 0x16E850; // 0 while a person flies: 1 in the attract show
    constexpr uint32_t kPerson = 0x168320; // 1 from a person's Start to the end of their game
    constexpr uint32_t kArea = 0x16C208;    // the area loaded: 0 before the first

    bool Playing(const Board &b) {
        return Get(b, kPerson, 4) == 1 && Get(b, kShow, 2) == 0 && Get(b, kArea, 4);
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t at : {kPlayer1 + 0u, kPlayer2 + 0u}) {
            what(at);
        }
    }
    // The areas in the order the game's own names give them (its map shows 1, 2-A, 2-B...)
    constexpr uint32_t kAreas[] = {7, 3, 10, 2, 4, 12, 9, 5, 8, 15, 1, 11, 13, 6, 14, 16, 17, 18, 19};
    // A new game's first area is read from a word that is 0 for "the first": the reading is made the area's number
    void StartArea(Board &b, int choice) {
        const uint32_t area = choice ? kAreas[choice - 1] : 0;
        const practice::Patch first[] = {{0xA8AAC, 0x02002021, 0x24040000 | area, 0xFFFF0000}};
        Change(b, first, choice != 0 && Get(b, kPerson, 4) == 1); // (the show's areas are read the same way)
    }
    // The call that destroys the ship is left out
    void OutOfHarm(Board &b, int on) {
        const practice::Patch hit[] = {{0xB36E0, 0x0C02B9FF, 0}};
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
             {"Off", "1: Earth", "2-A: Desert", "2-B: Forest", "2-C: Valley", "2-D: Volcano", "3-A: Asteroid", "3-B: Cloudbank", "3-C: City", "4-A: Factory", "4-B: Zero-space", "4-C: Colony", "X-A: Photon", "X-B: Graviton", "X-C: Weakboson", "X-D: Gluon", "XX-A: Photon-X", "XX-B: Graviton-X", "XX-C: Weakboson-X", "XX-D: Gluon-X"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm,
             {}, true},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "There are always two left.", EndlessBombs},
            {"full_power", "Full power", "The level is always 60 or more, which gives the ship its strongest shot.", FullPower},
        };
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) { psyvariar::Circles(b, 0x167510, 32, out); };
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
