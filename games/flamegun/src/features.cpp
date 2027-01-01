// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Flame Gunner: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // Each player's place in a list of who is there: their record (0: not in the game), and their health; in the record, the
    // bombs, and what puts them out of harm
    enum : uint32_t { kPlayer = 0x10D0E0, kEach = 0x4C, kHealth = 8, kBombs = 0xC4, kState = 0xDC, kSafe = 0xE0 };
    constexpr uint32_t kMode = 0x626D8; // 1 while a person plays (2: the attract show's game)

    bool Playing(const Board &b) {
        return b.Ram()[kMode] == 1 && (Get(b, kPlayer, 4) || Get(b, kPlayer + kEach, 4));
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t n = 0; n < 2; n++) {
            const uint32_t at = kPlayer + n * kEach, record = Get(b, at, 4);
            if (record >> 24 == 0x80 && (record & 0xFFFFFF) < 0x3FFF00) {
                what(at, record & 0xFFFFFF);
            }
        }
    }
    // The first mission is looked up by who is chosen: that load is made the mission wanted
    void StartMission(Board &b, int mission) {
        const practice::Patch patches[] = {
            {0x92168, 0x00431021, 0x00431021},
            {0x9216C, 0x90420000, 0x24020000u | static_cast<uint32_t>(mission), 0xFFFF0000}, // lbu v0: li v0
            {0x92174, 0xA0820003, 0xA0820003}};                                              // sb v0 (the mission)
        practice::Change(b, patches, mission > 0);
    }
    std::vector<std::string> Missions() {
        std::vector<std::string> names{"Off"};
        for (int n = 1; n <= 24; n++) {
            names.push_back("Mission " + std::to_string(n));
        }
        return names;
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t, uint32_t record) {
            b.Ram()[record + kState] |= 4;
            b.Ram()[record + kSafe] = 2;
        });
    }
    void FullHealth(Board &b, int) {
        EachPlayer(b, [&](uint32_t at, uint32_t) { b.Ram()[at + kHealth] = 128; });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t, uint32_t record) { Put(b, record + kBombs, 0x240, 2); });
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at mission", "New games start at this mission. A normal game plays only some of them.", StartMission, Missions(), true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the player.", OutOfHarm},
            {"full_health", "Health stays full", "Hits land, and take nothing away.", FullHealth},
            {"endless_bombs", "Bombs never run out", "The bombs are filled again as they are used.", EndlessBombs},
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
