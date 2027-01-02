// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Psyvariar 2: the game's features (games/psyvar2/PROGRESS.md)
#include "psyvar2.h"
#include "../../../recomp-common/menu_turn.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/box_rows.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/soundtrack.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace naomicomp {

namespace {
    namespace pv = psyvar2;

    enum Feature { kFreePlay, kStraightToTitle, kStartArea, kStartLetter, kStartLevel, kStraightToBoss, kInfiniteShips, kInfiniteBombs, kUnhittable,
                   kHitBoxes, kInputDisplay, kRollButton, kScreen,
                   kBoardDifficulty, kBoardShips, kBoardBombs, kBoardContinue, kMenuOrientation };

    // (the input display's names for the board's buttons 1 to 6)
    const char *const kButtonNames[6] = {"S", "B", "3", "4", "5", "6"};

    training::InputHistory g_inputs;
    // (the switches the code's hooks read: settings, nothing kept)
    bool g_unhittable = false, g_straightToTitle = false;
    // Straight to the boss: wanted (the switch), and under way (a game's first area run on unseen by the program, Game::runOn, until
    // a boss's music starts: AtAdxStart), with its frames so far
    bool g_toBossWanted = false, g_toBoss = false;
    uint32_t g_toBossFrames = 0;
    constexpr uint32_t kToBossMost = 20000; // (frames: the boss of the first area comes at about 6,600, the others' at 3,200 to 3,800)
    int g_startArea = 0, g_startLetter = 0, g_startLevel = 0, g_boxChoice = 0;
    constexpr uint16_t kStickLeft = 0x0800, kStickRight = 0x0400, kButton3 = 0x0080;
    // (Start at level's choices)
    constexpr uint32_t kStartLevels[] = {1, 10, 25, 50, 75, 100, 150, 200};

    template <typename T> T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], sizeof v);
        return v;
    }
    template <typename T> void Write(Naomi &naomi, uint32_t address, T v) {
        std::memcpy(naomi.RamWrite(address, sizeof v), &v, sizeof v);
    }

    // The player is in a game (its object is there from the program's start, its state 0)
    bool InGame(Naomi &naomi) {
        const uint32_t state = Read<uint32_t>(naomi, pv::kPlayer + pv::kState);
        return state >= pv::kStarting && state <= pv::kHit;
    }

    // Can't be hit: what the player is told is made nothing. Nothing kept outside the board's memory (the switch is a setting)
    bool AtPlayerHit(SH4 &cpu, void *) {
        if ((g_unhittable || g_toBoss) && cpu.R[5] == pv::kHitSaid) {
            cpu.R[5] = 0;
        }
        return false;
    }

    // Straight to the title: the notice finds its count at the end, and the logos are left as a button pressed leaves them
    bool AtNotice(SH4 &cpu, void *context) {
        if (g_straightToTitle) {
            Write<uint32_t>(*static_cast<Naomi *>(context), cpu.R[13] + pv::kNoticeCount, pv::kNoticeEnd);
        }
        return false;
    }
    bool AtLogos(SH4 &cpu, void *context) {
        if (!g_straightToTitle) {
            return false;
        }
        Write<uint32_t>(*static_cast<Naomi *>(context), cpu.R[11] + pv::kLogosPassed, 1);
        cpu.PC = pv::kLogosOut;
        return true;
    }

    // Start at area: as the character's choice sends the game to its first area, the area is the one chosen
    bool AtGoTo(SH4 &cpu, void *context) {
        if (g_startArea > 0 && cpu.R[5] == pv::kSceneArea && cpu.PR == pv::kFromSelect) {
            const uint32_t area = static_cast<uint32_t>(std::min(g_startArea, pv::kAreas - 1));
            Write<uint32_t>(*static_cast<Naomi *>(context), pv::kGame + pv::kGameArea, area);
            cpu.R[6] = area;
        }
        return false;
    }
    // A game's first area begins (no score yet, and the area the one a game starts at)
    bool FirstArea(Naomi &naomi) {
        return Read<uint32_t>(naomi, pv::kPlayer + pv::kScore) == 0 && Read<uint32_t>(naomi, pv::kGame + pv::kGameArea) == static_cast<uint32_t>(g_startArea);
    }
    // Start at level: before the game picks the area's course by it
    bool AtAreaBegins(SH4 &, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (g_startLevel > 0 && FirstArea(naomi) && Read<uint32_t>(naomi, pv::kPlayer + pv::kLevel) <= 1) {
            Write<uint32_t>(naomi, pv::kPlayer + pv::kLevel, kStartLevels[std::min(static_cast<size_t>(g_startLevel), std::size(kStartLevels) - 1)]);
        }
        return false;
    }
    // Straight to the boss: from here on in a game's first area (area 6 begins at its boss, the last)
    void ToBoss(Naomi &naomi) {
        g_toBoss = g_toBossWanted && Read<uint32_t>(naomi, pv::kPlayer + pv::kScore) == 0 && Read<uint32_t>(naomi, pv::kGame + pv::kGameArea) < pv::kAreas - 1;
        g_toBossFrames = 0;
    }
    // The course chosen, in the place of the one the game picked
    bool AtAreaBegun(SH4 &, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        ToBoss(naomi);
        if (g_startLetter > 0 && g_startArea >= 1 && g_startArea <= pv::kLastWithCourses && FirstArea(naomi)) {
            Write<uint32_t>(naomi, pv::kGame + pv::kGameLetter, static_cast<uint32_t>(g_startLetter - 1));
        }
        return false;
    }

    // The custom soundtrack: a music file's number (kMusicFiles; the game writes some names in small letters, with the folder), or -1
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
        for (int n = 0; n < static_cast<int>(std::size(pv::kMusicFiles)); n++) {
            if (std::strcmp(text, pv::kMusicFiles[n]) == 0) {
                return n;
            }
        }
        return -1;
    }
    bool InRam(uint32_t address) {
        const uint32_t a = address & 0x1FFFFFFFu;
        return a >= 0x0C000000u && a < 0x0E000000u;
    }
    bool AtAdxStart(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (const int song = InRam(cpu.R[5]) ? MusicNumber(naomi, cpu.R[5]) : -1; song >= 0) {
            TheSoundtrack().Asked(song, naomi.frame);
            if (song >= pv::kFirstBossSong && song <= pv::kLastBossSong) {
                g_toBoss = false; // (Straight to the boss: there)
            }
        }
        return false;
    }
    // A stream stopped: the music stopped, if the stream was playing the song asked for last (a stream started stops itself first)
    bool AtAdxStop(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (cpu.PR == pv::kAdxStopInStart) {
            return false;
        }
        const uint32_t file = InRam(cpu.R[4]) ? Read<uint32_t>(naomi, cpu.R[4] + pv::kStreamFile) : 0;
        const int song = InRam(file) ? MusicNumber(naomi, file + pv::kFileName) : -1;
        if (song >= 0 && song == TheSoundtrack().state.board) {
            TheSoundtrack().Asked(-1, naomi.frame);
        }
        return false;
    }

    // The hit boxes of the game's last steps, by the number of the board's render that drew each (Pvr::renders), and which render
    // each frame buffer holds: the picture on the screen is a frame or more behind the game, and its boxes are shown with it. Only for
    // the readout: the game reads none of it
    struct StepBoxes {
        uint64_t render = 0;
        std::vector<HudBox> boxes;
    };
    std::vector<StepBoxes> g_steps;
    std::vector<std::pair<uint32_t, uint64_t>> g_buffers;
    uint64_t g_lastRender = 0;

    // The kinds of box, and the Hit boxes page's row for each (its first choice the color it has here)
    enum BoxKind : size_t { kBoxShip, kBoxField, kBoxBullet, kBoxBody, kBoxShot };
    constexpr boxes::Kind kBoxKinds[] = {
        {"hit_box_ship", "Player", "The only part of you that can be hit.", boxes::kYellow, 255, 255, 0},
        {"hit_box_field", "Buzz range", "Bullets that touch this circle are buzzed.", boxes::kBlue, 60, 160, 255},
        {"hit_box_bullet", "Enemy bullets", "What each bullet hits with.", boxes::kRed, 255, 70, 70},
        {"hit_box_body", "Enemies", "What the enemies hit you with.", boxes::kRed, 255, 70, 70},
        {"hit_box_shot", "Player shots", "What your shots and your roll hit with. Shown with Everything.", boxes::kYellow, 255, 230, 0},
    };
    boxes::Colors g_boxColors(kBoxKinds);
    // (`radius`: 0 the collider's own, else a dot of that size at its middle)
    void Circles(Naomi &naomi, pv::ColliderList list, BoxKind kind, uint8_t fill, float dot, std::vector<HudBox> &boxes) {
        HudBox look;
        if (!g_boxColors.Put(kind, look)) {
            return;
        }
        look.fill = fill;
        const uint32_t at = pv::kColliders + pv::kColliderListSize * list;
        uint32_t collider = Read<uint32_t>(naomi, at + pv::kListFirst);
        const uint32_t count = std::min(Read<uint32_t>(naomi, at + pv::kListCount), 1024u);
        for (uint32_t n = 0; n < count && InRam(collider); n++, collider = Read<uint32_t>(naomi, collider + pv::kColliderNext)) {
            const uint32_t place = Read<uint32_t>(naomi, collider + pv::kColliderPlace);
            if (Read<uint8_t>(naomi, collider + pv::kColliderGone) != 0 || !InRam(place)) {
                continue;
            }
            const float z = Read<float>(naomi, place + 8);
            const float scale = z > -pv::kDepth + 1.0f ? pv::kDepth / (pv::kDepth + z) : 0.0f;
            const float x = pv::kShownWidth / 2 + scale * Read<float>(naomi, place), y = pv::kShownHeight / 2 + scale * Read<float>(naomi, place + 4);
            const float radius = dot > 0 ? dot : scale * Read<float>(naomi, collider + pv::kColliderRadius);
            if (!(radius > 0) || !(radius < 1000) || !(x + radius > 0 && x - radius < pv::kShownWidth && y + radius > 0 && y - radius < pv::kShownHeight)) {
                continue;
            }
            HudBox box = look;
            box.round = true;
            box.left = (x - radius) / pv::kShownWidth;
            box.right = (x + radius) / pv::kShownWidth;
            box.top = (y - radius) / pv::kShownHeight;
            box.bottom = (y + radius) / pv::kShownHeight;
            boxes.push_back(box);
        }
    }
    // As a step's hit tests start: the boxes of the picture being drawn
    bool AtHitTests(SH4 &, void *context) {
        if (g_boxChoice == 0) {
            return false;
        }
        Naomi &naomi = *static_cast<Naomi *>(context);
        std::vector<HudBox> boxes;
        if (g_boxChoice == 2) {
            Circles(naomi, pv::kIsShot, kBoxShot, 0, 0, boxes);
            Circles(naomi, pv::kIsRoll, kBoxShot, 0, 0, boxes);
        }
        Circles(naomi, pv::kIsEnemy, kBoxBody, 0, 0, boxes);
        Circles(naomi, pv::kIsEnemyToo, kBoxBody, 0, 0, boxes);
        Circles(naomi, pv::kIsBullet, kBoxBullet, 255, 0, boxes);
        Circles(naomi, pv::kIsBulletToo, kBoxBullet, 255, 0, boxes);
        Circles(naomi, pv::kIsMachine, kBoxField, 0, 0, boxes);
        Circles(naomi, pv::kIsMachine, kBoxShip, 255, 2.0f, boxes);
        const uint64_t render = naomi.Video().renders + 2; // (the step's things are drawn by the render after the next one: seen on slow bullets and enemies, one sooner led them)
        // (the board put back, by rewind or run-ahead: what was drawn after is drawn again)
        g_steps.erase(std::remove_if(g_steps.begin(), g_steps.end(), [&](const StepBoxes &s) { return s.render >= render; }), g_steps.end());
        if (g_steps.size() >= 8) {
            g_steps.erase(g_steps.begin());
        }
        g_steps.push_back({render, std::move(boxes)});
        return false;
    }

    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(pv::kNotice, AtNotice, &naomi);
        naomi.cpu.SetNativeCall(pv::kLogos, AtLogos, &naomi);
        naomi.cpu.SetNativeCall(pv::kGoTo, AtGoTo, &naomi);
        naomi.cpu.SetNativeCall(pv::kAreaBegins, AtAreaBegins, &naomi);
        naomi.cpu.SetNativeCall(pv::kAreaBegun, AtAreaBegun, &naomi);
        naomi.cpu.SetNativeCall(pv::kHitTests, AtHitTests, &naomi);
        naomi.cpu.SetNativeCall(pv::kAdxStart, AtAdxStart, &naomi);
        naomi.cpu.SetNativeCall(pv::kAdxStop, AtAdxStop, &naomi);
        naomi.cpu.SetNativeCall(pv::kPlayerHit, AtPlayerHit, &naomi);
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's own copies, for the games
    // begun from now on (psyvar2.h, kSettingsStampAt); the board's memory and what its test menu shows are not changed
    struct BoardSetting {
        uint32_t at, copy; // (the board's, and the game's copy in its object)
        int first, less;   // (the first choice's value, each choice one more; how much less the game's copy is)
    };
    constexpr BoardSetting kBoardSettings[4] = {
        {pv::kSetDifficulty, pv::kGameDifficulty, 0, 0},
        {pv::kSetShips, pv::kGameShips, 3, 1},
        {pv::kSetBombs, pv::kGameBombs, 3, 0},
        {pv::kSetContinue, pv::kGameContinue, 0, 0},
    };
    bool g_boardHeld[4] = {};
    void BoardFrame(Naomi &naomi, const std::vector<int> &values) {
        if (Read<uint32_t>(naomi, pv::kSettingsStampAt) != pv::kSettingsStamp) {
            return; // (the game has not read them yet)
        }
        for (int n = 0; n < 4; n++) {
            const BoardSetting &setting = kBoardSettings[n];
            const size_t index = static_cast<size_t>(kBoardDifficulty + n);
            const int choice = index < values.size() ? values[index] : 0;
            if (choice > 0 || g_boardHeld[n]) {
                const uint32_t value = choice > 0 ? static_cast<uint32_t>(setting.first + choice - 1) : Read<uint32_t>(naomi, setting.at);
                Write<uint32_t>(naomi, pv::kGame + setting.copy, value - static_cast<uint32_t>(setting.less));
            }
            g_boardHeld[n] = choice > 0;
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto value = [&](Feature f) { return static_cast<size_t>(f) < values.size() ? values[f] : 0; };
        auto on = [&](Feature f) { return value(f) != 0; };
        // Free play: the credits kept up
        if (on(kFreePlay) && Read<uint32_t>(naomi, pv::kCredits) < 2) {
            Write<uint32_t>(naomi, pv::kCredits, 9);
        }
        BoardFrame(naomi, values);
        g_unhittable = on(kUnhittable);
        g_straightToTitle = on(kStraightToTitle);
        g_startArea = value(kStartArea);
        g_startLetter = value(kStartLetter);
        g_startLevel = value(kStartLevel);
        g_boxChoice = value(kHitBoxes);
        g_boxColors.Read(values);
        // Straight to the boss: until its music (or not found in time, the area left, or the switch off)
        g_toBossWanted = on(kStraightToBoss);
        if (g_toBoss && (++g_toBossFrames > kToBossMost || !g_toBossWanted || Read<uint32_t>(naomi, pv::kGame + pv::kGameScene) != pv::kSceneArea)) {
            g_toBoss = false;
        }
        if (InGame(naomi)) {
            if (on(kInfiniteShips) && Read<int32_t>(naomi, pv::kPlayer + pv::kStock) < static_cast<int32_t>(pv::kStockStart)) {
                Write<uint32_t>(naomi, pv::kPlayer + pv::kStock, pv::kStockStart);
            }
            if (on(kInfiniteBombs) && Read<uint32_t>(naomi, pv::kPlayer + pv::kBombs) < pv::kBombsStart) {
                Write<uint32_t>(naomi, pv::kPlayer + pv::kBombs, pv::kBombsStart);
            }
        }
        // Roll with one button: between rolls the stick goes left and right, whatever way it is held; rolling, it is the player's
        if (on(kRollButton) && Read<uint32_t>(naomi, pv::kPlayer + pv::kState) >= pv::kPlaying && Read<uint32_t>(naomi, pv::kPlayer + pv::kRolling) == 0) {
            for (uint16_t &bits : naomi.mie.inputs.player) {
                if (bits & kButton3) {
                    bits = static_cast<uint16_t>((bits & ~(kStickLeft | kStickRight)) | (naomi.frame / pv::kFlick % 2 ? kStickLeft : kStickRight));
                }
            }
        }
        std::vector<HudLine> lines;
        if (on(kInputDisplay)) {
            g_inputs.Push(0, naomi.mie.inputs.player[0], false); // (one player only)
            g_inputs.Hud(0, kButtonNames, lines);
        } else {
            g_inputs.Clear();
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }
    // Hit boxes: the picture on the screen is the frame buffer the display reads, and its boxes those of the step whose render is in
    // it (or of the last before it that tested hits)
    void AfterFrame(Naomi &naomi, const std::vector<int> &) {
        if (g_boxChoice == 0 || !InGame(naomi) || g_toBoss) { // (on to the boss most pictures are not drawn)
            g_steps.clear();
            if (!Boxes().empty()) {
                SetBoxes({});
            }
            return;
        }
        const uint32_t drawn = naomi.PvrRegisters()[pv::kDrawnBuffer] & (Pvr::kVramSize - 1);
        const uint32_t shown = naomi.PvrRegisters()[pv::kShownBuffer] & (Pvr::kVramSize - 1);
        const auto holds = [](uint32_t buffer) {
            return std::find_if(g_buffers.begin(), g_buffers.end(), [&](const auto &b) { return b.first == buffer; });
        };
        if (naomi.Video().renders != g_lastRender) {
            g_lastRender = naomi.Video().renders;
            if (const auto at = holds(drawn); at != g_buffers.end()) {
                g_buffers.erase(at);
            }
            if (g_buffers.size() >= 8) {
                g_buffers.erase(g_buffers.begin());
            }
            g_buffers.push_back({drawn, g_lastRender});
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
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the start-up notice and logos. Off: as the board does.",
             recomp::kFeatureEnhanced, {}},
            {"start_area", session::kPage, "Start at area", "A game begins at this area.", 0, {"0", "1", "2", "3", "4", "5", "6"}},
            {"start_letter", session::kPage, "The area's course",
             "The course a game begins on: as the game picks by your level, or chosen here.",
             0, {"By the level", "A (easy)", "B (normal)", "C (hard)"}},
            {"start_level", session::kPage, "Start at level", "Your machine begins a game at this level, as it would be by a later area.", 0,
             {"1", "10", "25", "50", "75", "100", "150", "200"}},
            {"straight_to_boss", session::kPage, "Straight to the boss",
             "New games skip to the boss. Practice point is set there if it's on.",
             0, {}},
            {"infinite_ships", session::kPage, "Infinite ships", "You always have two ships left, so the game never ends.", 0, {}},
            {"infinite_bombs", session::kPage, "Infinite bombs", "Three bombs stay in stock.", 0, {}},
            {"unhittable", session::kPage, "Can't be hit",
             "Nothing hurts you: bullets, enemies and walls pass through, and bullets can still be buzzed.",
             0, {}},
            {"hit_boxes", session::kBoxPage, "Show hit boxes",
             "Everything adds your shots.",
             0, {"Off", "Machine and bullets", "Everything"}},
            {"input_display", session::kPage, "Input display",
             "Your presses and how long they're held; the stick as a keypad number; S shot, B bomb.",
             0, {}},
            {"roll_button", "Game", "Roll with one button",
             "Hold button 3 to roll. Same as flicking the stick left and right.", 0, {}},
            // (read by the program, port/main.cpp: the picture's turn; the shader's lines are the toolkit's Scanline direction)
            {"screen", "Display", "Rotate screen",
             "Turns the game and its menu, for a screen on its side. With CRT output on, the game is always on its side.",
             recomp::kFeatureLauncher, {"Upright", "Turned right", "Turned left"}},
            {"board_difficulty", "Board", "Difficulty", "DIFFICULTY in the game's test menu, for the games begun from now on.", 0,
             {"As the board is set", "Very easy", "Easy", "Normal", "Hard", "Very hard"}},
            {"board_ships", "Board", "Ships", "PLAYER in the test menu: the ships a game starts with. Default: 3.", 0,
             {"As the board is set", "3", "4", "5"}},
            {"board_bombs", "Board", "Bombs", "BOMB in the test menu: the bombs a ship starts with. Default: 3.", 0,
             {"As the board is set", "3", "4", "5"}},
            {"board_continue", "Board", "Continue", "CONTINUE in the test menu: whether a game that is over can be continued.", 0,
             {"As the board is set", "Off", "On"}},
            // (read by the program: the menu and the readouts turned with the picture)
            {"menu_orientation", "Display", recomp::turn::kTitle, recomp::turn::kDescription, 0, recomp::turn::Choices(),
             {"off", "upright", "right", "upside_down", "left"}, {"off"}},
        };
        boxes::AddRows(g.features, kBoxKinds);
        g.beforeFrame = BeforeFrame;
        g.afterFrame = AfterFrame;
        g.runOn = [](Naomi &) { return g_toBoss; };
        g.onBoard = OnBoard;
        // (the input lag readout: the machine playing, the stick to the right moving it)
        g.playing = [](Naomi &naomi) { return Read<uint32_t>(naomi, pv::kPlayer + pv::kState) == pv::kPlaying; };
        g.lagPress = 0x0400;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        // (the custom soundtrack: the songs as the music's files, src/psyvar2.h)
        g.songs = {
            {0, "opening", "The story (OPNING.ADX)"},
            {1, "select", "The character select (SELECT.ADX)"},
            {2, "stage_1", "Areas 0 and 1 (STAGE1.ADX)"},
            {3, "stage_2", "Area 2 (STAGE2.ADX)"},
            {4, "stage_3", "Area 3 (STAGE3.ADX)"},
            {5, "stage_4", "Area 4 (STAGE4.ADX)"},
            {6, "stage_5", "Area 5 (STAGE5.ADX)"},
            {7, "boss_stage_1", "The bosses of areas 0 and 1 (ST1BOSS.ADX)"},
            {8, "boss_1", "The bosses of areas 2 and 3 (BOSS01.ADX)"},
            {9, "boss_2", "The bosses of areas 4 and 5 (BOSS02.ADX)"},
            {10, "last_boss", "The last boss (LASTBOSS.ADX)"},
            {11, "clear", "An area cleared (CLEAR.ADX)"},
            {12, "game_over", "Game over (GAMEOVER.ADX)"},
            {13, "name", "The ranking's name (NAME.ADX)"},
            {14, "ending", "The ending (ENDING.ADX)"},
            {15, "staff", "The staff roll (STAFF.ADX)"},
        };
        g.musicVoices = pv::kMusicVoices;
        // (attract mode: the credits the board kept emptied)
        g.attractFrame = [](Naomi &naomi) { Write<uint32_t>(naomi, pv::kCredits, 0); };
        return g;
    }();
    return game;
}

} // namespace naomicomp
