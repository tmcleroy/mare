// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Strider 2: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    constexpr uint32_t kMode = 0xCFF78;                 // 1 choosing a mission, 2 and 3 on the way to it, 4 playing it; then its steps (1 and 0: the scene is running)
    constexpr uint32_t kStage = 0xCFF7C;                // the mission, then its scene, twice
    constexpr uint32_t kScore = 0xCFF8C;
    constexpr uint32_t kTime = 0xCFFA2;
    constexpr uint32_t kSafe = 0xA15D8, kSafeFrames = 0xA15DF;
    constexpr uint32_t kHealthMost = 0xA17D0, kHealth = 0xA17D2, kBoosts = 0xA18D8;

    bool Playing(const Board &b) {
        return Get(b, kMode, 3) == 0x000104;
    }
    // On the way to a new game's first mission: what was chosen is changed before it is loaded
    bool Beginning(const Board &b) {
        return (b.Ram()[kMode] == 2 || b.Ram()[kMode] == 3) && Get(b, kScore, 4) == 0;
    }
    void StartStage(Board &b, int stage) {
        static constexpr uint8_t kStages[] = {0, 0, 1, 2, 4, 5};
        if (stage > 0 && Beginning(b)) {
            b.Ram()[kStage] = kStages[stage];
        }
    }
    void StartScene(Board &b, int scene) {
        if (scene > 0 && Beginning(b)) {
            Put(b, kStage + 1, static_cast<uint32_t>(scene - 1) * 0x101, 2);
        }
    }
    void OutOfHarm(Board &b, int) {
        b.Ram()[kSafe] = 2;
        b.Ram()[kSafeFrames] = 15;
    }
    void FullHealth(Board &b, int) {
        if (b.Ram()[kHealth]) {
            b.Ram()[kHealth] = b.Ram()[kHealthMost];
        }
    }
    void EndlessBoosts(Board &b, int) {
        b.Ram()[kBoosts] = std::max<uint8_t>(b.Ram()[kBoosts], 1);
    }
    void HoldTime(Board &b, int) {
        Put(b, kTime, 0x6363, 2);
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at mission", "A new game begins at this mission, whichever is chosen. Off: the one chosen.", StartStage,
             {"Off", "Neo Hong Kong", "Fortress Wahnen", "Antarctica", "Balrog", "Third Moon"}, true},
            {"start_scene", "Start at scene", "New games start at this scene of the first mission. Bosses have their own scenes.",
             StartScene, {"Off", "Scene 1", "Scene 2", "Scene 3", "Scene 4", "Scene 5", "Scene 6"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt Hiryu.", OutOfHarm},
            {"full_health", "Health stays full", "Hits land, and take nothing away.", FullHealth},
            {"endless_bombs", "Boosts never run out", "There is always one left.", EndlessBoosts},
            {"hold_time", "Clock held", "The time does not run out.", HoldTime},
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
