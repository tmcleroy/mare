// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The House of the Dead 2: the game's features, and its cabinet's guns made from the mouse, a touch or a pad's sight
// (games/hotd2/PROGRESS.md)
#include "hotd2.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"
#include "../../../runtime/gun_cabinet.h"

#include <algorithm>
#include <cstring>

namespace naomicomp {

namespace {
    namespace h = hotd2;

    enum Feature { kFreePlay, kQuickStart, kStraightToTitle, kSight, kSightSize, kGunSensitivity, kGunGyro, kBoardDifficulty, kBoardLife, kBoardBlood, kInfiniteLives, kInfiniteBullets };

    uint32_t Read32(Naomi &naomi, uint32_t address) {
        uint32_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    void Write32(Naomi &naomi, uint32_t address, uint32_t v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }

    // Quick start: as the board starts the game resets its I/O board twice (JVS's F0) and gives it its address (F1),
    // waiting after each in busy loops counted down from 1,000,000 (the count in r14, from 0x0C0BE946: after the
    // second reset, ten rounds of ten of them; after each address, two more), a black screen. The
    // I/O board here is ready at once, so with Quick start the count is made 1 where the second reset's wait begins
    // (0x0C0BE960, reached by the return from sending it), and the rest of those waits take no time. Nothing kept
    // outside the board's memory (the switch is a setting)
    constexpr uint32_t kResetWait = h::kResetWait;
    bool g_quickStart = false;
    bool AtResetWait(SH4 &cpu, void *) {
        if (g_quickStart && cpu.Read16(kResetWait) == 0x1FEA && cpu.R[14] == 1000000) {
            cpu.R[14] = 1;
        }
        return false; // (the game's code goes on, with the shorter count)
    }

    // The test menu's memory tests: passed (as the board's own, which finds its memory good), with nothing written
    bool MemoryTest(SH4 &cpu, void *) {
        cpu.R[0] = 0;
        cpu.PC = cpu.PR;
        return true;
    }

    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(kResetWait, AtResetWait, nullptr);
        for (const uint32_t at : h::kMemoryTests) {
            naomi.cpu.SetNativeCall(at, MemoryTest, nullptr);
        }
    }

    int Value(const std::vector<int> &values, Feature f) {
        return static_cast<size_t>(f) < values.size() ? values[f] : 0;
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy of the
    // board's memory; the board's own memory (what the test menu saves) is not changed, and the game's own value is put
    // back when "As the board is set" is chosen again. A value the game changes itself while a choice holds (its
    // settings read from the board as it starts, or changed in its test menu) is taken as its own
    struct BoardSetting {
        Feature feature;
        uint32_t at;
        int most; // (the highest value)
    };
    constexpr BoardSetting kBoard[3] = {{kBoardDifficulty, h::kDifficulty, 4}, {kBoardLife, h::kLifeSetting, 11}, {kBoardBlood, h::kBloodColour, 2}};
    int16_t g_boardOwn[3] = {-1, -1, -1}, g_boardPut[3] = {-1, -1, -1};
    void BoardFrame(Naomi &naomi, const std::vector<int> &values) {
        uint16_t mark = 0;
        std::memcpy(&mark, &naomi.ram[h::kBoardSettings & (SH4::kRamSize - 1)], 2);
        if (mark != h::kBoardSettingsMark) {
            return; // (not read from the board yet)
        }
        for (int n = 0; n < 3; n++) {
            const int choice = Value(values, kBoard[n].feature);
            uint8_t &now = *naomi.RamWrite(kBoard[n].at, 1);
            if (choice > 0 && choice <= kBoard[n].most + 1) {
                if (g_boardPut[n] < 0 || now != g_boardPut[n]) {
                    g_boardOwn[n] = now;
                }
                now = static_cast<uint8_t>(choice - 1);
                g_boardPut[n] = static_cast<int16_t>(choice - 1);
            } else if (g_boardPut[n] >= 0) {
                if (now == g_boardPut[n] && g_boardOwn[n] >= 0) {
                    now = static_cast<uint8_t>(g_boardOwn[n]);
                }
                g_boardOwn[n] = g_boardPut[n] = -1;
            }
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        g_quickStart = Value(values, kQuickStart) != 0;
        gun_cabinet::Guns(naomi.mie.inputs);
        BoardFrame(naomi, values);
        // Straight to the title: the story's opening, as the board starts (before frame 1200: the attract shows it
        // again later, from the start), cut short by asking the game for its title, as the opening's end does
        if (Value(values, kStraightToTitle) && naomi.frame < 1200 && Read32(naomi, h::kShowing) == h::kOpening &&
            Read32(naomi, h::kAsked) == 0xFFFFFFFFu) {
            Write32(naomi, h::kAsked, h::kTitle);
        }
        // Infinite lives: a player's lives kept at 3 once a game has given them some (0 is no game, or the continue
        // screen: left alone, so a player who is not in stays out)
        if (Value(values, kInfiniteLives)) {
            for (uint32_t p = 0; p < 2; p++) {
                const uint32_t lives = Read32(naomi, h::kLives + h::kPlayerSize * p);
                if (lives > 0 && lives < 3) {
                    Write32(naomi, h::kLives + h::kPlayerSize * p, 3);
                }
            }
        }
        // Infinite bullets: a playing player's gun kept loaded (no reloading needed; a reload still works)
        if (Value(values, kInfiniteBullets)) {
            for (uint32_t p = 0; p < 2; p++) {
                if (Read32(naomi, h::kLives + h::kPlayerSize * p) > 0 && Read32(naomi, h::kBullets + h::kPlayerSize * p) < 6) {
                    Write32(naomi, h::kBullets + h::kPlayerSize * p, 6);
                }
            }
        }
        // Free play: the credits kept up (two players can join)
        if (Value(values, kFreePlay) && Read32(naomi, h::kCredits) < 2) {
            Write32(naomi, h::kCredits, 9);
        }
    }

    void AfterFrame(Naomi &naomi, const std::vector<int> &values) {
        // (player 2 plays while they have lives)
        gun_cabinet::Sights(naomi, Value(values, kSight), Value(values, kSightSize), Read32(naomi, h::kLives + h::kPlayerSize) != 0);
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"quick_start", "Game", "Quick start",
             "The board starts a second and a half sooner. Off: as the board does.", recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the story's opening at start-up, straight to the title. Off: as the board does.", recomp::kFeatureEnhanced, {}},
            {"sight", "Game", "Crosshair",
             "Shows where each gun points. Red: player 1. Blue: player 2. Fades three seconds after you stop.",
             recomp::kFeatureEnhanced, {"Off", "Cross and ring", "Small cross"}},
            {"sight_size", "Game", "Crosshair size",
             "How large the crosshair is on the picture, the same at every resolution.", 0,
             {"Medium", "Large", "Extra large", "Small"}, {"medium", "large", "xlarge", "small"}},
            {"gun_sensitivity", "Game", "Aim sensitivity",
             "How fast the sticks, the D-pad and the gyro move the sight. 5: the usual speed.", recomp::kFeatureSlider | recomp::kFeatureMiddle,
             {"10", "9", "8", "7", "6", "5", "4", "3", "2", "1", "0"}},
            {"gun_gyro", "Game", "Aim with the gyro",
             "Turning a pad with a gyro (Steam Deck, DualSense, Switch Pro) moves its player's sight.", 0, {}},
            {"board_difficulty", "Board", "Game difficulty",
             "GAME DIFFICULTY in the game's test menu. Default: Normal.", 0,
             {"As the board is set", "Very easy", "Medium easy", "Normal", "Medium hard", "Very hard"}},
            {"board_life", "Board", "Lives",
             "The torches a game begins with, and the most a player can have. Default: 3, at most 5.", 0,
             {"As the board is set", "1, at most 3", "2, at most 3", "3, at most 3", "1, at most 4", "2, at most 4",
              "3, at most 4", "4, at most 4", "1, at most 5", "2, at most 5", "3, at most 5", "4, at most 5", "5, at most 5"}},
            {"board_blood", "Board", "Blood colour",
             "The colour of the blood. Default: green.", 0,
             {"As the board is set", "Red", "Green", "None"}},
            {"infinite_lives", "Cheats", "Infinite lives",
             "A player's lives (the torches) never run out: no continue screen, the whole game in one go.", 0, {}},
            {"infinite_bullets", "Cheats", "Infinite bullets",
             "The gun never runs dry: all six bullets after every shot, so there is no need to reload.", 0, {}},
        };
        g.wideDescription = "16:9 in play and its scenes: more of each place shown. The guns still shoot only within the board's "
                            "own picture, in the middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.lagPress = gun_cabinet::kTrigger;
        return g;
    }();
    return game;
}

} // namespace naomicomp
