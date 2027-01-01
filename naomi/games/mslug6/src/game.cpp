// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Metal Slug 6: the game's features (games/mslug6/PROGRESS.md)
#include "mslug6.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <cstring>

namespace naomicomp {

namespace {
    namespace ms = mslug6;

    enum Feature {
        kFreePlay, kStraightToTitle, kStartMission, kInfiniteLives, kInfiniteGrenades, kInfiniteAmmo, kUnhurt,
        kInfiniteTime, kInputDisplay, kBoardSoldiers, kBoardDifficulty, kBoardContinue
    };

    // (the input display's names for the board's buttons 1 to 6)
    const char *const kButtonNames[6] = {"S", "J", "G", "W", "5", "6"};

    training::InputHistory g_inputs;
    bool g_straightToTitle = false;
    int g_startMission = 0; // (the Start at mission choice, for the native call: 0 the game's own, Mission 1)

    uint8_t &Byte(Naomi &naomi, uint32_t address) {
        return *naomi.RamWrite(address, 1);
    }
    uint32_t Read32(Naomi &naomi, uint32_t address) {
        uint32_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }
    void Write32(Naomi &naomi, uint32_t address, uint32_t v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }
    uint32_t Player(int player) {
        return ms::kPlayers + ms::kPlayerSize * static_cast<uint32_t>(player);
    }

    // Straight to the title: the warning's loop finds its count at the end, so it ends this pass. Nothing kept outside
    // the board's memory (the switch is a setting)
    bool AtWarning(SH4 &cpu, void *context) {
        if (g_straightToTitle) {
            Naomi &naomi = *static_cast<Naomi *>(context);
            const uint32_t at = cpu.R[15] + ms::kWarningCount;
            if (Read32(naomi, at) < ms::kWarningEnd - 1) {
                Write32(naomi, at, ms::kWarningEnd - 1);
            }
        }
        return false;
    }

    // Start at mission: as a new game's first mission is set up (from the game's start, not the attract show or the
    // next mission), the chosen one instead
    bool AtMissionBegins(SH4 &cpu, void *) {
        if (g_startMission > 0 && g_startMission < ms::kMissions && cpu.PR == ms::kNewGameReturn && cpu.R[4] == 0) {
            cpu.R[4] = static_cast<uint32_t>(g_startMission);
        }
        return false;
    }

    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(ms::kWarningPass, AtWarning, &naomi);
        naomi.cpu.SetNativeCall(ms::kMissionBegins, AtMissionBegins, &naomi);
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy while
    // it runs (mslug6.h); the board's saved settings and what its test menu shows are not changed, and the board's own
    // is put back when "As the board is set" is chosen again
    struct BoardSetting {
        uint32_t at;
        std::vector<uint8_t> values; // (the byte for each choice after the first)
    };
    const BoardSetting kBoardSettings[3] = {
        {ms::kSetSoldiers, {1, 2, 3, 4, 5, 6, 7, 8, 9}},
        {ms::kSetDifficulty, {0, 1, 2, 3, 4, 5, 6, 7}},
        {ms::kSetContinue, {1, 0}},
    };
    int16_t g_boardOwn[3] = {-1, -1, -1};
    void BoardFrame(Naomi &naomi, const std::vector<int> &values) {
        // (only once the game has its settings: a game begins with at least one soldier)
        if (Byte(naomi, ms::kSetSoldiers) == 0) {
            return;
        }
        for (int n = 0; n < 3; n++) {
            const size_t index = static_cast<size_t>(kBoardSoldiers + n);
            const int choice = index < values.size() ? values[index] : 0;
            uint8_t &now = Byte(naomi, kBoardSettings[n].at);
            if (choice > 0 && static_cast<size_t>(choice) <= kBoardSettings[n].values.size()) {
                if (g_boardOwn[n] < 0) {
                    g_boardOwn[n] = now;
                }
                now = kBoardSettings[n].values[static_cast<size_t>(choice) - 1];
            } else if (g_boardOwn[n] >= 0) {
                now = static_cast<uint8_t>(g_boardOwn[n]);
                g_boardOwn[n] = -1;
            }
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        auto value = [&](Feature f) { return static_cast<size_t>(f) < values.size() ? values[f] : 0; };
        auto on = [&](Feature f) { return value(f) != 0; };
        // Free play: a coin dropped in the first chute whenever the credits fall under three, through the board's coin
        // switch, so the game counts it as its own (as Dolphin Blue's). The first coin also takes the attract show
        // straight to the title. Not while the game loads (kRunning 0): it counts those coins only later, all at once
        if (on(kFreePlay) && Byte(naomi, ms::kRunning) != 0 && Byte(naomi, ms::kCredits) < 3 &&
            naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        g_straightToTitle = on(kStraightToTitle);
        g_startMission = value(kStartMission);
        BoardFrame(naomi, values);
        // Infinite lives: a player in the game (a record set up, its state 0) is kept at the soldiers in stock a game
        // begins with (the board's HERO less the one played), so a death never brings the continue screen. A player
        // not in is left alone, and more (a soldier won) is kept
        if (on(kInfiniteLives)) {
            const uint8_t keep = static_cast<uint8_t>(std::max(1, Byte(naomi, ms::kSetSoldiers) - 1));
            for (int player = 0; player < 2; player++) {
                const uint32_t record = Player(player);
                uint8_t &soldiers = Byte(naomi, record + ms::kPlayerSoldiers);
                const bool in = Read32(naomi, record + ms::kPlayerTable) != 0 &&
                                Byte(naomi, record + ms::kPlayerState) == ms::kStateIn;
                if (in && soldiers >= 1 && soldiers < keep) {
                    soldiers = keep;
                }
            }
        }
        // The cheats the developers left in (mslug6.h, kSwitches): their bits as the switches say, the rest of the word
        // as the game has it
        uint32_t want = 0;
        want |= on(kUnhurt) ? ms::kSwitchUnhurt : 0;
        want |= on(kInfiniteGrenades) ? ms::kSwitchGrenades : 0;
        want |= on(kInfiniteAmmo) ? ms::kSwitchAmmo : 0;
        want |= on(kInfiniteTime) ? ms::kSwitchClock : 0;
        constexpr uint32_t kOurs = ms::kSwitchUnhurt | ms::kSwitchGrenades | ms::kSwitchAmmo | ms::kSwitchClock;
        const uint32_t switches = Read32(naomi, ms::kSwitches);
        if ((switches & kOurs) != want) {
            Write32(naomi, ms::kSwitches, (switches & ~kOurs) | want);
        }
        std::vector<HudLine> lines;
        if (on(kInputDisplay)) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], false);
                g_inputs.Hud(player, kButtonNames, lines);
            }
        } else {
            g_inputs.Clear();
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Arcade", "Free play",
             "No coins needed: just press Start. Skips the attract show.",
             recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Arcade", "Straight to the title",
             "Skips the ten-second warning at start-up.",
             recomp::kFeatureEnhanced, {}},
            {"start_mission", session::kPage, "Start at mission", "A game begins at this mission.", 0,
             {"1", "2", "3", "4", "5"}},
            {"infinite_lives", "Cheats", "Infinite lives",
             "Each player in the game keeps the soldiers a game began with: a death never ends it.", 0, {}},
            {"infinite_bombs", "Cheats", "Infinite grenades",
             "Grenades and vehicle cannon shells never run out.",
             0, {}},
            {"infinite_ammo", "Cheats", "Infinite ammo",
             "A weapon picked up never runs out: no going back to the pistol (the developers' switch).", 0, {}},
            {"invincible", "Cheats", "Invincibility",
             "Bullets, blasts and enemies pass through the soldiers.",
             0, {}},
            {"infinite_time", "Cheats", "Infinite time",
             "The mission's clock stays where it is (the developers' switch).", 0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. S shot, J jump, G grenade, W weapon.",
             0, {}},
            {"board_soldiers", "Board", "Soldiers",
             "How many soldiers a game starts with, the one in play included. Default: 3.",
             0, {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8", "9"}},
            {"board_difficulty", "Board", "Difficulty",
             "LEVEL in the game's test menu: 1 the easiest, 8 the hardest. Default: 4.", 0,
             {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8"}},
            {"board_continue", "Board", "Continue", "CONTINUE: whether a game can be continued with another credit.", 0,
             {"As the board is set", "On", "Off"}},
        };
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.onBoard = OnBoard;
        return g;
    }();
    return game;
}

} // namespace naomicomp
