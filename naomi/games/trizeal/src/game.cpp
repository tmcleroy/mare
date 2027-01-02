// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Trizeal: the game's features (games/trizeal/PROGRESS.md)
#include "trizeal.h"
#include "../../../recomp-common/menu_turn.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/box_rows.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/soundtrack.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace naomicomp {

namespace {
    namespace tz = trizeal;

    enum Feature { kFreePlay, kStraightToTitle, kStartStage, kStraightToBoss, kInfiniteShips, kInfiniteBombs, kUnhittable, kHitBoxes, kInputDisplay, kScreen, kBoardDifficulty, kBoardShips, kBoardContinue };

    // (the input display's names for the board's buttons 1 to 6)
    const char *const kButtonNames[6] = {"S", "C", "B", "4", "5", "6"};
    std::array<training::InputHistory, 2> g_inputs;
    // (a setting the code's hook reads: nothing kept)
    bool g_unhittable = false;
    int g_startStage = 0;
    bool g_straightToTitle = false;
    // Straight to the boss: wanted, and running on to it now (from a game's start to a boss's music: AtAdxStart), its frames so far
    bool g_toBossWanted = false, g_toBoss = false;
    uint32_t g_toBossFrames = 0;
    constexpr uint32_t kToBossMost = 45000; // (the furthest, stage 5's, is 31,400 from its start with nothing shot)

    template <typename T> T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], sizeof v);
        return v;
    }
    template <typename T> void Write(Naomi &naomi, uint32_t address, T v) {
        std::memcpy(naomi.RamWrite(address, sizeof v), &v, sizeof v);
    }
    bool InRam(uint32_t address) {
        const uint32_t a = address & 0x1FFFFFFFu;
        return a >= 0x0C000000u && a < 0x0E000000u;
    }
    uint32_t Player(int player) {
        return tz::kPlayers + tz::kPlayerSize * static_cast<uint32_t>(player);
    }
    // A player's ship's record, or 0 without one flying
    uint32_t Ship(Naomi &naomi, int player) {
        const uint32_t ship = Read<uint32_t>(naomi, tz::kShips + 4 * static_cast<uint32_t>(player));
        return Read<int32_t>(naomi, Player(player) + tz::kStock) >= 0 && InRam(ship) && Read<uint32_t>(naomi, ship + tz::kThere) ? ship : 0;
    }

    // Can't be hit: the ship's test says no
    bool AtHitTest(SH4 &cpu, void *) {
        if (!(g_unhittable || g_toBoss) || cpu.PR != tz::kShipTested) {
            return false;
        }
        cpu.R[0] = 0;
        cpu.PC = cpu.PR;
        return true;
    }
    // Straight to the title: the notice's time is up as it writes its first line
    bool AtWriteLine(SH4 &cpu, void *context) {
        if (g_straightToTitle && cpu.PR == tz::kNoticeLineBack && InRam(cpu.R[13])) {
            Write<uint32_t>(*static_cast<Naomi *>(context), cpu.R[13] + tz::kNoticeCount, tz::kNoticeEnd + 1);
        }
        return false;
    }
    // A scene begins. A new game: Start at stage, Straight to the boss. The logos: Straight to the title
    bool AtGoTo(SH4 &cpu, void *) {
        if (cpu.R[4] == tz::kLogosScene && g_straightToTitle) {
            cpu.R[4] = tz::kTitleScene;
        } else if (cpu.R[4] == tz::kStageScenes[0] && cpu.PR != tz::kAttractBack) {
            cpu.R[4] = tz::kStageScenes[std::min(static_cast<size_t>(g_startStage), std::size(tz::kStageScenes) - 1)];
            g_toBoss = g_toBossWanted;
            g_toBossFrames = 0;
        } else {
            g_toBoss = false;
        }
        return false;
    }

    // for another
    int MusicNumber(Naomi &naomi, uint32_t name) {
        char text[32] = {};
        size_t length = 0;
        for (uint32_t n = 0; n < 64 && length + 1 < sizeof text; n++) {
            const char c = static_cast<char>(Read<uint8_t>(naomi, name + n));
            if (c == 0) {
                break;
            }
            if (c == '\\' || c == '/') {
                length = 0;
                std::memset(text, 0, sizeof text);
            } else {
                text[length++] = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
        }
        for (int n = 0; n < static_cast<int>(std::size(tz::kMusicFiles)); n++) {
            if (std::strcmp(text, tz::kMusicFiles[n]) == 0) {
                return n;
            }
        }
        return -1;
    }
    bool AtAdxStart(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (const int song = InRam(cpu.R[5]) ? MusicNumber(naomi, cpu.R[5]) : -1; song >= 0) {
            TheSoundtrack().Asked(song, naomi.frame);
            if (song >= tz::kFirstBossSong && song <= tz::kLastBossSong) {
                g_toBoss = false; // (Straight to the boss: there)
            }
        }
        return false;
    }
    // A stream stopped: the music stopped, if the stream was playing the song asked for last (a stream started stops itself first)
    bool AtAdxStop(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (cpu.PR == tz::kAdxStopInStart) {
            return false;
        }
        const uint32_t file = InRam(cpu.R[4]) ? Read<uint32_t>(naomi, cpu.R[4] + tz::kStreamFile) : 0;
        const int song = InRam(file) ? MusicNumber(naomi, file + tz::kFileName) : -1;
        if (song >= 0 && song == TheSoundtrack().state.board) {
            TheSoundtrack().Asked(-1, naomi.frame);
        }
        return false;
    }

    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(tz::kGoTo, AtGoTo, &naomi);
        naomi.cpu.SetNativeCall(tz::kAdxStart, AtAdxStart, &naomi);
        naomi.cpu.SetNativeCall(tz::kAdxStop, AtAdxStop, &naomi);
        naomi.cpu.SetNativeCall(tz::kWriteLine, AtWriteLine, &naomi);
        naomi.cpu.SetNativeCall(tz::kHitTest, AtHitTest, &naomi);
    }

    // The kinds of box, and the Hit boxes page's row for each (its first choice the color it has here)
    enum BoxKind : size_t { kBoxShip, kBoxBullet, kBoxBody };
    constexpr boxes::Kind kBoxKinds[] = {
        {"hit_box_ship", "Player", "The only part of your ship that can be hit.", boxes::kYellow, 255, 255, 0},
        {"hit_box_bullet", "Enemy bullets", "What each bullet hits with.", boxes::kRed, 255, 70, 70},
        {"hit_box_body", "Enemies", "What the enemies hit you with.", boxes::kRed, 255, 70, 70},
    };
    boxes::Colors g_boxColors(kBoxKinds);

    // A circle of the board's 640 x 480 picture (across, down), into the picture stood up
    void Circle(float across, float down, float radius, BoxKind kind, uint8_t fill, std::vector<HudBox> &boxes) {
        if (!(radius > 0) || !(radius < 640) || !(across > -radius && across < 640 + radius && down > -radius && down < 480 + radius)) {
            return;
        }
        HudBox box;
        if (!g_boxColors.Put(kind, box)) {
            return;
        }
        box.fill = fill;
        box.round = true;
        box.left = (down - radius) / 480;
        box.right = (down + radius) / 480;
        box.top = 1 - (across + radius) / 640;
        box.bottom = 1 - (across - radius) / 640;
        boxes.push_back(box);
    }
    // What the game tests the ships against, as big as each is where the ships fly (a sphere is cut there)
    void HitBoxes(Naomi &naomi, std::vector<HudBox> &boxes) {
        float height = 0;
        bool flying = false;
        for (int player = 0; player < 2; player++) {
            if (const uint32_t ship = Ship(naomi, player)) {
                height = Read<float>(naomi, ship + tz::kPlace + 4);
                flying = true;
            }
        }
        for (int n = 0; flying && n < tz::kDangersMost; n++) {
            const uint32_t number = Read<uint32_t>(naomi, tz::kDangers + 4 * static_cast<uint32_t>(n));
            if (number > 0x1000) {
                break;
            }
            const uint32_t at = tz::kPool + tz::kThingSize * number;
            const uint32_t kind = Read<uint32_t>(naomi, at + tz::kKind);
            if (!Read<uint32_t>(naomi, at + tz::kThere)) {
                continue;
            }
            const float across = Read<float>(naomi, at + tz::kShown), down = Read<float>(naomi, at + tz::kShown + 4);
            const float x = Read<float>(naomi, at + tz::kPlace), z = Read<float>(naomi, at + tz::kPlace + 8);
            const auto sphere = [&](float radius, float sx, float sy, float sz) {
                const float cut = radius * radius - (sy - height) * (sy - height);
                if (cut > 0) {
                    Circle(across - (sz - z) * tz::kWorldScale, down + (sx - x) * tz::kWorldScale, std::sqrt(cut) * tz::kWorldScale, kBoxBody, 0, boxes);
                }
            };
            if ((kind & tz::kIsSpheres) == tz::kIsSpheres) {
                const uint32_t list = Read<uint32_t>(naomi, at + tz::kSpheres);
                const uint32_t count = InRam(list) ? std::min(Read<uint32_t>(naomi, list), 64u) : 0;
                for (uint32_t i = 0; i < count; i++) {
                    const uint32_t one = list + 4 + 16 * i;
                    sphere(Read<float>(naomi, one), Read<float>(naomi, one + 4), Read<float>(naomi, one + 8), Read<float>(naomi, one + 12));
                }
            } else if ((kind & tz::kIsBullet) == tz::kIsBullet) {
                Circle(across, down, Read<float>(naomi, at + tz::kRadius) * tz::kBulletScale, kBoxBullet, 255, boxes);
            } else if ((kind & tz::kIsSphere) == tz::kIsSphere) {
                sphere(Read<float>(naomi, at + tz::kRadius), x, Read<float>(naomi, at + tz::kPlace + 4), z);
            }
        }
        for (int player = 0; player < 2; player++) {
            if (const uint32_t ship = Ship(naomi, player)) {
                Circle(Read<float>(naomi, ship + tz::kShown), Read<float>(naomi, ship + tz::kShown + 4), 2.5f, kBoxShip, 255, boxes);
            }
        }
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's own copy while it is
    // chosen, what the board had kept to be put back after. The board's memory is not changed
    constexpr uint32_t kBoardSettings[3] = {tz::kSetDifficulty, tz::kSetShips, tz::kSetNoContinue}; // (the first choice 0, each one more)
    struct Held {
        bool on = false;
        uint32_t chosen = 0, was = 0;
    };
    Held g_held[3];
    void BoardFrame(Naomi &naomi, const std::vector<int> &values) {
        if (Read<uint32_t>(naomi, tz::kSettingsRead) == 0) {
            return; // (the game has not read them yet)
        }
        for (size_t n = 0; n < std::size(kBoardSettings); n++) {
            const size_t index = static_cast<size_t>(kBoardDifficulty) + n;
            const int choice = index < values.size() ? values[index] : 0;
            const uint32_t chosen = static_cast<uint32_t>(choice - 1); // (used only with one chosen)
            Held &held = g_held[n];
            uint32_t now = Read<uint32_t>(naomi, kBoardSettings[n]);
            const bool ours = held.on && now == held.chosen; // (else the board's: just switched on, or read again by the game)
            if (ours && choice > 0 && held.chosen == chosen) {
                continue;
            }
            if (ours) {
                now = held.was;
            }
            if (ours || choice > 0) {
                Write<uint32_t>(naomi, kBoardSettings[n], choice > 0 ? chosen : now);
            }
            held = {choice > 0, chosen, now};
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        const auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        // Free play: the credits kept up
        if (on(kFreePlay) && Read<uint32_t>(naomi, tz::kCredits) < 2) {
            Write<uint32_t>(naomi, tz::kCredits, 9);
        }
        g_unhittable = on(kUnhittable);
        g_straightToTitle = on(kStraightToTitle);
        g_toBossWanted = on(kStraightToBoss);
        if (g_toBoss && (++g_toBossFrames > kToBossMost || !g_toBossWanted)) {
            g_toBoss = false;
        }
        BoardFrame(naomi, values);
        g_startStage = kStartStage < values.size() ? values[kStartStage] : 0;
        for (int player = 0; player < 2; player++) {
            const int32_t stock = Read<int32_t>(naomi, Player(player) + tz::kStock);
            if (!Ship(naomi, player)) {
                continue;
            }
            if (on(kInfiniteShips) && stock < tz::kStockStart) {
                Write<int32_t>(naomi, Player(player) + tz::kStock, tz::kStockStart);
            }
            if (on(kInfiniteBombs) && Read<int32_t>(naomi, Player(player) + tz::kBombs) < tz::kBombsStart) {
                Write<int32_t>(naomi, Player(player) + tz::kBombs, tz::kBombsStart);
            }
        }
        std::vector<HudLine> lines;
        for (int player = 0; player < 2; player++) {
            if (on(kInputDisplay) && (player == 0 || Ship(naomi, player))) {
                g_inputs[static_cast<size_t>(player)].Push(player, naomi.mie.inputs.player[static_cast<size_t>(player)], false);
                g_inputs[static_cast<size_t>(player)].Hud(player, kButtonNames, lines);
            } else {
                g_inputs[static_cast<size_t>(player)].Clear();
            }
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }
    // The hit boxes of the game's last steps, by the number of the board's render that draws each (Pvr::renders), and which render
    // each frame buffer holds: the picture on the screen is a frame or more behind the game, and its boxes are shown with it. Only
    // for the readout: the game reads none of it
    struct StepBoxes {
        uint64_t render = 0;
        std::vector<HudBox> boxes;
    };
    std::vector<StepBoxes> g_steps;
    std::vector<std::pair<uint32_t, uint64_t>> g_buffers;
    uint64_t g_lastRender = 0;
    void AfterFrame(Naomi &naomi, const std::vector<int> &values) {
        if (kHitBoxes >= values.size() || !values[kHitBoxes] || g_toBoss) { // (on to the boss most pictures are not drawn)
            g_steps.clear();
            if (!Boxes().empty()) {
                SetBoxes({});
            }
            return;
        }
        const uint64_t renders = naomi.Video().renders, render = renders + tz::kDrawnBy;
        // (the board put back, by rewind or run-ahead: what was drawn after is drawn again)
        g_steps.erase(std::remove_if(g_steps.begin(), g_steps.end(), [&](const StepBoxes &s) { return s.render >= render; }), g_steps.end());
        if (g_steps.size() >= 8) {
            g_steps.erase(g_steps.begin());
        }
        g_steps.push_back({render, {}});
        g_boxColors.Read(values);
        HitBoxes(naomi, g_steps.back().boxes);
        const uint32_t drawn = naomi.PvrRegisters()[tz::kDrawnBuffer] & (Pvr::kVramSize - 1);
        const uint32_t shown = naomi.PvrRegisters()[tz::kShownBuffer] & (Pvr::kVramSize - 1);
        const auto holds = [](uint32_t buffer) {
            return std::find_if(g_buffers.begin(), g_buffers.end(), [&](const auto &b) { return b.first == buffer; });
        };
        if (renders != g_lastRender) {
            g_lastRender = renders;
            if (const auto at = holds(drawn); at != g_buffers.end()) {
                g_buffers.erase(at);
            }
            if (g_buffers.size() >= 8) {
                g_buffers.erase(g_buffers.begin());
            }
            g_buffers.push_back({drawn, renders});
        }
        const auto at = holds(shown);
        const StepBoxes *step = nullptr;
        for (const StepBoxes &s : g_steps) {
            step = at != g_buffers.end() && s.render <= at->second ? &s : step;
        }
        SetBoxes(step ? step->boxes : std::vector<HudBox>{});
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Game", "Straight to the title", "Skips the notice and the company's logo at power-on.", 0, {}},
            {"start_stage", session::kPage, "Start at stage",
             "New games start at this stage. The unused one is a stage 2 the arcade game never shows.", 0,
             {"1", "2", "3", "4", "5", "6", "2, the unused one"}},
            {"straight_to_boss", session::kPage, "Straight to the boss",
             "A game begins at its first stage's boss, the stage run through fast, out of harm.", 0, {}},
            {"infinite_ships", session::kPage, "Infinite ships", "You always have two ships left, so the game never ends.", 0, {}},
            {"infinite_bombs", session::kPage, "Infinite bombs", "Two bombs stay in stock.", 0, {}},
            {"unhittable", session::kPage, "Can't be hit",
             "Bullets and enemies pass through your ship. Practise a stage's patterns without dying.", 0, {}},
            {"hit_boxes", session::kBoxPage, "Show hit boxes",
             "Where your ship can be hit, and what hits it.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. S shot, C change, B bomb.",
             0, {}},
            // (read by the program, port/main.cpp: the picture's turn; the shader's lines are the toolkit's Scanline direction)
            {"screen", "Display", "Rotate screen",
             "Turns the game and its menu, for a screen on its side. With CRT output on, the game is always on its side.",
             recomp::kFeatureLauncher, {"Upright", "Turned right", "Turned left"}},
            {"board_difficulty", "Board", "Difficulty", "DIFFICULTY in the game's test menu, for the games begun from now on.", 0,
             {"As the board is set", "1, easiest", "2", "3", "4", "5, hardest"}},
            {"board_ships", "Board", "Ships in stock", "PLAYER STOCK in the test menu: the ships a game starts with. Default: 3.", 0,
             {"As the board is set", "1", "2", "3", "4", "5"}},
            {"board_continue", "Board", "Continue", "CONTINUE PLAY in the test menu: whether a game that is over can be continued.", 0,
             {"As the board is set", "On", "Off"}},
            // (read by the program: the menu and the readouts turned with the picture)
            {"menu_orientation", "Display", recomp::turn::kTitle, recomp::turn::kDescription, 0, recomp::turn::Choices(),
             {"off", "upright", "right", "upside_down", "left"}, {"off"}},
        };
        boxes::AddRows(g.features, kBoxKinds);
        g.beforeFrame = BeforeFrame;
        g.afterFrame = AfterFrame;
        g.runOn = [](Naomi &) { return g_toBoss; };
        g.onBoard = OnBoard;
        // (the input lag readout: a ship flying, the stick to the right moving it)
        g.playing = [](Naomi &naomi) { return Ship(naomi, 0) != 0; };
        g.lagPress = 0x0400;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        // (the custom soundtrack: the songs as the game numbers them, src/trizeal.h)
        g.songs = {
            {0, "stage_1", "Stage 1 (STAGE1.ADX)"},          {1, "stage_2", "Stage 2 (STAGE2.ADX)"},       {2, "stage_3", "Stage 3 (STAGE3.ADX)"},
            {3, "stage_4", "Stage 4 (STAGE4.ADX)"},          {4, "stage_5", "Stage 5 (STAGE5.ADX)"},       {5, "stage_6", "Stage 6 (STAGE6.ADX)"},
            {6, "stage_1_2", "STAGE12.ADX"},                 {7, "clear", "A stage cleared (CLEAR.ADX)"},  {8, "boss", "The bosses (BOSS.ADX)"},
            {9, "last_boss", "The last boss (L_BOSS.ADX)"},  {10, "s_demo", "S_DEMO.ADX"},                 {11, "ending", "The ending (ENDING.ADX)"},
            {12, "name", "The ranking's name (NAME.ADX)"},   {13, "game_over", "Game over (OVER.ADX)"},    {14, "result", "The result (RESULT.ADX)"},
            {15, "demo", "DEMO.ADX"},
        };
        g.musicVoices = tz::kMusicVoices;
        // (attract mode: the credits the board kept emptied)
        g.attractFrame = [](Naomi &naomi) { Write<uint32_t>(naomi, tz::kCredits, 0); };
        return g;
    }();
    return game;
}

} // namespace naomicomp
