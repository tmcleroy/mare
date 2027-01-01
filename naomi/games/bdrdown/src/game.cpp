// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Border Down: the game's features (games/bdrdown/PROGRESS.md)
#include "bdrdown.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/box_rows.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/soundtrack.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <utility>

namespace naomicomp {

namespace {
    namespace bd = bdrdown;

    enum Feature { kFreePlay, kStraightToTitle, kStartStage, kStartBorder, kStraightToBoss, kKeepBorder, kLaserFull, kUnhittable, kHitBoxes,
                   kScoreReadout, kInputDisplay, kBoardDifficulty };

    // (the input display's names for the board's buttons 1 to 6)
    const char *const kButtonNames[6] = {"S", "L", "V", "4", "5", "6"};

    training::InputHistory g_inputs;
    // The switches as the menu has them, for the native calls
    bool g_straightToTitle = false, g_keepBorder = false;
    int g_startStage = 0, g_startBorder = 0, g_difficulty = 0; // (0: as the board has them)
    // Straight to the boss: wanted (the switch), a game begun and its first stage not yet (g_newGame), and under way (the
    // stage run on unseen by the program, Game::runOn, until a boss's music starts: AtAdxStart), with its frames so far
    bool g_toBossWanted = false, g_newGame = false, g_toBoss = false;
    uint32_t g_toBossFrames = 0;
    constexpr uint32_t kToBossMost = 30000; // (frames: stage 1's boss comes at about 3,500)
    constexpr int kFirstBossSong = 11, kLastBossSong = 20; // (BOSS_A.ADX to LASTBOSS.ADX in kMusicFiles)
    constexpr float kLaserMost = 599.0f;

    uint32_t Read32(Naomi &naomi, uint32_t address) {
        uint32_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    void Write32(Naomi &naomi, uint32_t address, uint32_t v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }

    uint16_t Read16(Naomi &naomi, uint32_t address) {
        uint16_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 2);
        return v;
    }
    void Write16(Naomi &naomi, uint32_t address, uint16_t v) {
        std::memcpy(naomi.RamWrite(address, 2), &v, 2);
    }
    float ReadFloat(Naomi &naomi, uint32_t address) {
        const uint32_t v = Read32(naomi, address);
        float f = 0;
        std::memcpy(&f, &v, 4);
        return f;
    }
    bool InRam(uint32_t address) {
        const uint32_t a = address & 0x1FFFFFFFu;
        return a >= 0x0C000000u && a < 0x0E000000u;
    }
    bool Loaded(Naomi &naomi) {
        return Read32(naomi, bd::kAdxStart) == bd::kLoaded;
    }
    // A player's game is on (not the attract's demo, which plays the same way)
    bool InGame(uint32_t flags) {
        return (flags & bd::kGameBegun) != 0 && (flags & bd::kDemo) == 0;
    }

    // Straight to the title: the warning's task finds one frame left, so it ends this frame. Nothing kept outside the
    // board's memory (the switch is a setting)
    bool AtWarning(SH4 &cpu, void *) {
        if (g_straightToTitle) {
            cpu.R[14] = 1;
        }
        return false;
    }

    // A game begun: its stage and its difficulty as chosen, where the board has just put its own. Nothing kept outside the
    // board's memory but Straight to the boss, a training feature (off online)
    bool AtNewGame(SH4 &, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (!InGame(Read32(naomi, bd::kFlags))) {
            return false;
        }
        if (g_startStage > 0) {
            Write16(naomi, bd::kStage, static_cast<uint16_t>(std::min(g_startStage, bd::kStages - 1)));
        }
        if (g_difficulty > 0) {
            Write16(naomi, bd::kDifficulty, static_cast<uint16_t>(g_difficulty - 1));
        }
        g_newGame = true;
        return false;
    }
    // Start on border: as the border select of a game's first stage is left (the last stage has none, and no borders)
    void StartBorder(Naomi &naomi) {
        if (g_startBorder > 0 && g_newGame && InGame(Read32(naomi, bd::kFlags)) && Read16(naomi, bd::kStage) < bd::kStages - 1) {
            Write16(naomi, bd::kBorder, static_cast<uint16_t>(g_startBorder - 1));
        }
    }
    bool AtStartValues(SH4 &cpu, void *context) {
        if (cpu.PR == bd::kStartValuesFrom) {
            StartBorder(*static_cast<Naomi *>(context));
        }
        return false;
    }
    bool AtBorderChosen(SH4 &, void *context) {
        StartBorder(*static_cast<Naomi *>(context));
        return false;
    }
    // Stay on the border: a ship lost on red is taken as one lost on yellow, so the game goes on; and the border it goes on at
    // is the one the record has the stage played on
    bool AtShipLost(SH4 &, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (g_keepBorder && InGame(Read32(naomi, bd::kFlags)) && Read16(naomi, bd::kBorder) == 2) {
            Write16(naomi, bd::kBorder, 1);
        }
        return false;
    }
    bool AtMiss(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        const uint32_t record = InRam(cpu.R[4]) ? Read32(naomi, cpu.R[4] + bd::kPlayRecord) : 0;
        if (g_keepBorder && InGame(Read32(naomi, bd::kFlags)) && InRam(record)) {
            cpu.R[5] = std::min<uint32_t>(naomi.ram[(record + bd::kRecordBorder) & (SH4::kRamSize - 1)], 2);
        }
        return false;
    }

    // The custom soundtrack: a music file's number (kMusicFiles), or -1 for another (the engines)
    int MusicNumber(Naomi &naomi, uint32_t name) {
        if (!InRam(name)) {
            return -1;
        }
        char text[24] = {};
        for (uint32_t n = 0; n + 1 < sizeof text; n++) {
            text[n] = static_cast<char>(naomi.ram[(name + n) & (SH4::kRamSize - 1)]);
            if (text[n] == 0) {
                break;
            }
        }
        for (int n = 0; n < static_cast<int>(std::size(bd::kMusicFiles)); n++) {
            if (std::strcmp(text, bd::kMusicFiles[n]) == 0) {
                return n;
            }
        }
        return -1;
    }
    // A stream started with a music file: that song asked for
    bool AtAdxStart(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        const int song = MusicNumber(naomi, cpu.R[5]);
        if (song >= 0) {
            TheSoundtrack().Asked(song, naomi.frame);
        }
        if (song >= kFirstBossSong && song <= kLastBossSong) {
            g_toBoss = false; // (Straight to the boss: there)
        }
        return false;
    }
    // A stream stopped: the music stopped, if the stream was playing the song asked for last (the music is on two streams, and
    // a boss's may start before its stage's is stopped; a stream started stops itself first)
    bool AtAdxStop(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (cpu.PR == bd::kAdxStopInStart) {
            return false;
        }
        const uint32_t file = InRam(cpu.R[4]) ? Read32(naomi, cpu.R[4] + bd::kStreamFile) : 0;
        const int song = InRam(file) ? MusicNumber(naomi, file + bd::kFileName) : -1;
        if (song >= 0 && song == TheSoundtrack().state.board) {
            TheSoundtrack().Asked(-1, naomi.frame);
        }
        return false;
    }

    // The score readout: the breaks, what the boss's time is worth now, the stage's score as its result would be now against
    // the border's quota (the last stage has none), and the rank
    // What the score readout and the Counters gadget show: the last break's hits, the stage's in all, what the boss's
    // time is worth now (none away from a boss), the stage's score with both counted, its border's quota (0: none) and the
    // rank
    struct Scoring {
        unsigned breakHits = 0;
        int breaks = 0, timePoints = 0;
        bool atBoss = false;
        long long stage = 0;
        uint32_t quota = 0;
        unsigned rank = 0;
    };
    Scoring ScoringNow(Naomi &naomi) {
        Scoring out;
        out.breakHits = Read16(naomi, bd::kBreak);
        out.breaks = Read16(naomi, bd::kBreaks);
        const int time = static_cast<int>(Read32(naomi, bd::kBossTime));
        int64_t bonus = int64_t{out.breaks} * bd::kBreakPoints;
        if (time != 0) { // (at a boss; hundredths of a second, as the result screen has it)
            out.atBoss = true;
            // (worked out in floats and cut to tens, as the board does)
            const float seconds = std::trunc(static_cast<float>(time) / 60.0f * 100.0f) / 100.0f;
            if (seconds < bd::kTimeFrom) {
                out.timePoints = static_cast<int>(static_cast<float>(bd::kTimeMost) +
                                                  seconds * static_cast<float>(seconds < 0 ? bd::kTimeLate : -bd::kTimeEarly));
                out.timePoints -= out.timePoints % 10;
            }
            bonus += out.timePoints;
        }
        out.stage = Read32(naomi, bd::kStageScore) + std::max<int64_t>(bonus, 0);
        out.rank = Read16(naomi, bd::kRank);
        if (Read16(naomi, bd::kStage) < bd::kStages - 1) {
            out.quota = Read32(naomi, bd::kQuota);
        }
        return out;
    }
    bool ScoringShown(Naomi &naomi) {
        const uint32_t flags = Read32(naomi, bd::kFlags);
        return InGame(flags) && (flags & bd::kPlayOn) && !g_toBoss;
    }

    void ScoreReadout(Naomi &naomi, std::vector<HudLine> &lines) {
        const Scoring now = ScoringNow(naomi);
        char text[96];
        int length = snprintf(text, sizeof text, "BREAK %u  ALL %d", now.breakHits, now.breaks);
        if (now.atBoss) {
            snprintf(text + length, sizeof text - static_cast<size_t>(length), "  TIME %+d", now.timePoints);
        }
        const auto add = [&](float y) {
            HudLine line;
            line.x = 0.01f;
            line.y = y;
            line.text = text;
            line.small = true;
            lines.push_back(line);
        };
        add(0.085f);
        if (now.quota != 0) {
            snprintf(text, sizeof text, "STAGE %lld / %u  RANK %u", now.stage, now.quota, now.rank);
        } else {
            snprintf(text, sizeof text, "STAGE %lld  RANK %u", now.stage, now.rank);
        }
        add(0.125f);
    }

    // The Counters gadget's lines: the score readout's, a counter a line
    std::string Counters(Naomi &naomi) {
        if (!ScoringShown(naomi)) {
            return {};
        }
        const Scoring now = ScoringNow(naomi);
        std::string out = "BREAK " + std::to_string(now.breakHits) + "\nALL " + std::to_string(now.breaks);
        if (now.atBoss) {
            out += "\nTIME " + std::string(now.timePoints >= 0 ? "+" : "") + std::to_string(now.timePoints);
        }
        out += "\nSTAGE " + std::to_string(now.stage);
        if (now.quota != 0) {
            out += "\nQUOTA " + std::to_string(now.quota);
        }
        return out + "\nRANK " + std::to_string(now.rank);
    }

    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(bd::kNewGame, AtNewGame, &naomi);
        naomi.cpu.SetNativeCall(bd::kStartValues, AtStartValues, &naomi);
        naomi.cpu.SetNativeCall(bd::kBorderChosen, AtBorderChosen, &naomi);
        naomi.cpu.SetNativeCall(bd::kShipLost, AtShipLost, &naomi);
        naomi.cpu.SetNativeCall(bd::kMiss, AtMiss, &naomi);
        naomi.cpu.SetNativeCall(bd::kAdxStart, AtAdxStart, &naomi);
        naomi.cpu.SetNativeCall(bd::kAdxStop, AtAdxStop, &naomi);
        naomi.cpu.SetNativeCall(bd::kWarning, AtWarning, &naomi);
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto value = [&](Feature f) { return static_cast<size_t>(f) < values.size() ? values[f] : 0; };
        auto on = [&](Feature f) { return value(f) != 0; };
        // Free play: the credits kept up (two players can join)
        if (on(kFreePlay) && Read32(naomi, bd::kCredits) < 2) {
            Write32(naomi, bd::kCredits, 9);
        }
        g_straightToTitle = on(kStraightToTitle);
        g_startStage = value(kStartStage);
        g_startBorder = value(kStartBorder);
        g_difficulty = value(kBoardDifficulty);
        g_keepBorder = on(kKeepBorder);
        const uint32_t flags = Read32(naomi, bd::kFlags);
        const bool playing = InGame(flags);
        // Straight to the boss: from a game's first stage's introduction (the border chosen), until the boss (or not found in
        // time, or the game left)
        g_toBossWanted = on(kStraightToBoss);
        if (g_newGame && (flags & bd::kIntroduction)) {
            g_newGame = false;
            g_toBoss = g_toBossWanted;
            g_toBossFrames = 0;
        }
        if (g_toBoss && (++g_toBossFrames > kToBossMost || !playing || !g_toBossWanted)) {
            g_toBoss = false;
        }
        // Can't be hit: the program's own switch (not in the attract's demo, whose misses are part of it)
        if (Loaded(naomi)) {
            const uint32_t canBeHit = playing && (on(kUnhittable) || g_toBoss) ? 0 : 1;
            if (Read32(naomi, bd::kCanBeHit) != canBeHit) {
                Write32(naomi, bd::kCanBeHit, canBeHit);
            }
        }
        // The laser kept full
        if (const uint32_t ship = Read32(naomi, bd::kShip); on(kLaserFull) && playing && InRam(ship)) {
            uint32_t bits = 0;
            std::memcpy(&bits, &kLaserMost, 4);
            Write32(naomi, ship + bd::kLaserMeter, bits);
        }
        std::vector<HudLine> lines;
        if (on(kScoreReadout) && playing && ScoringShown(naomi)) {
            ScoreReadout(naomi, lines);
        }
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

    ShownBoxes g_picture(1);

    // The kinds of box, and the Hit boxes page's row for each (its first choice the color it has here)
    enum BoxKind : size_t { kBoxShip, kBoxBullet, kBoxBody, kBoxShot };
    constexpr boxes::Kind kBoxKinds[] = {
        {"hit_box_ship", "Player", "Where your ship can be hit.", boxes::kYellow, 255, 255, 0},
        {"hit_box_bullet", "Enemy bullets", "What the enemies' bullets and lasers hit with.", boxes::kRed, 255, 70, 70},
        {"hit_box_body", "Enemies", "The enemies, and anything else that hurts your ship when it touches it.", boxes::kRed, 255, 70, 70},
        {"hit_box_shot", "Player shots", "What your shots and lasers hit with. Shown with Everything.", boxes::kYellow, 255, 230, 0},
    };
    boxes::Colors g_boxColors(kBoxKinds);

    // Hit boxes: the hit tests' circles (bdrdown.h, kColliders), already where the picture has them. The ship in yellow, what
    // can hit it (enemies, their bullets) in red; with Everything too the ship's shots and lasers (yellow) and the rest (green)
    void AfterFrame(Naomi &naomi, const std::vector<int> &values) {
        const int choice = static_cast<size_t>(kHitBoxes) < values.size() ? values[kHitBoxes] : 0;
        const uint32_t lists = Read32(naomi, bd::kColliders);
        if (choice == 0 || g_toBoss || !(Read32(naomi, bd::kFlags) & bd::kPlayOn) || !InRam(lists)) {
            g_picture.Clear();
            return;
        }
        g_boxColors.Read(values);
        std::vector<HudBox> boxes, ships;
        uint32_t hitsShip = 0; // (what can hit the ship, from its own collider)
        const auto each = [&](auto &&draw) {
            uint32_t at = Read32(naomi, lists + 4);
            for (int n = 0; n < 1024 && InRam(at); n++, at = Read32(naomi, at)) {
                draw(at, Read16(naomi, at + bd::kColliderIs));
            }
        };
        each([&](uint32_t at, uint16_t is) {
            if (is & bd::kIsShip) {
                hitsShip |= Read16(naomi, at + bd::kColliderHitBy);
            }
        });
        each([&](uint32_t at, uint16_t is) {
            const bool ship = (is & bd::kIsShip) != 0, enemy = (is & hitsShip) != 0;
            const bool mine = !ship && !enemy && !(Read16(naomi, at + bd::kColliderHitBy) & bd::kIsShip);
            if (!ship && !enemy && choice != 2) {
                return;
            }
            HudBox look;
            look.r = look.b = 60; // (neither side's, in green: none seen in any of the six stages, so with no row)
            if ((ship || enemy || mine) && !g_boxColors.Put(ship ? kBoxShip : mine ? kBoxShot : (is & bd::kIsBullet) ? kBoxBullet : kBoxBody, look)) {
                return;
            }
            const uint32_t count = std::min<uint32_t>(Read16(naomi, at + bd::kColliderCircles), 64);
            for (uint32_t n = 0; n < count; n++) {
                const uint32_t circle = at + bd::kColliderFirst + bd::kCircleSize * n;
                const float x = bd::kShownWidth / 2 + ReadFloat(naomi, circle), y = bd::kShownHeight / 2 + ReadFloat(naomi, circle + 4);
                const float half = std::max(ReadFloat(naomi, circle + 8), 1.5f);
                if (!(x + half > 0 && x - half < bd::kShownWidth && y + half > 0 && y - half < bd::kShownHeight)) {
                    continue;
                }
                HudBox box = look;
                box.left = (x - half) / bd::kShownWidth;
                box.right = (x + half) / bd::kShownWidth;
                box.top = (y - half) / bd::kShownHeight;
                box.bottom = (y + half) / bd::kShownHeight;
                box.fill = ship ? 255 : 0;
                box.round = true;
                (ship ? ships : boxes).push_back(box);
            }
        });
        boxes.insert(boxes.end(), ships.begin(), ships.end()); // (the ship last, over the rest)
        g_picture.Frame(naomi, std::move(boxes));
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the start-up warning. Off: as the board does.",
             recomp::kFeatureEnhanced, {}},
            {"start_stage", session::kPage, "Start at stage",
             "A game begins at this stage.", 0, {"1", "2", "3", "4", "5", "6"}},
            {"start_border", session::kPage, "Start on border",
             "The border a game's first stage is played on. Stage 6 has none.",
             0, {"As chosen in the game", "Green", "Yellow", "Red"}},
            {"straight_to_boss", session::kPage, "Straight to the boss",
             "New games skip to the boss. Practice point is set there if it's on.",
             0, {}},
            {"keep_border", session::kPage, "Stay on the border",
             "Losing a ship doesn't drop you to the next border. On red, the game doesn't end.", 0, {}},
            {"laser_full", session::kPage, "Laser always full",
             "The laser stays at its highest level: break lasers as often as you like.", 0, {}},
            {"unhittable", session::kPage, "Can't be hit",
             "Bullets, enemies and walls pass through your ship.", 0, {}},
            {"hit_boxes", session::kBoxPage, "Show hit boxes",
             "Everything adds your shots.",
             0, {"Off", "Ship and bullets", "Everything"}},
            {"score_readout", session::kPage, "Score readout",
             "Break and stage hits, boss time bonus, score against the border's quota, and rank.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. S shot, L laser, V speed.",
             0, {}},
            {"board_difficulty", "Board", "Difficulty", "DIFFICULTY in the game's test menu, for the games begun from now on.", 0,
             {"As the board is set", "Easy", "Normal", "Hard", "Mania"}},
        };
        boxes::AddRows(g.features, kBoxKinds);
        g.beforeFrame = BeforeFrame;
        g.afterFrame = AfterFrame;
        g.runOn = [](Naomi &) { return g_toBoss; };
        g.onBoard = OnBoard;
        g.counters = Counters;
        // (the input lag readout: the play on, the stick to the right moving the ship)
        g.playing = [](Naomi &naomi) {
            const uint32_t flags = Read32(naomi, bd::kFlags);
            return InGame(flags) && (flags & bd::kPlayOn) && !(flags & bd::kIntroduction) && InRam(Read32(naomi, bd::kShip));
        };
        g.lagPress = 0x0400;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        // (the custom soundtrack: the songs as the music's files, src/bdrdown.h)
        g.songs = {
            {0, "stage_1", "Stage 1 (STAGE1.ADX)"},
            {1, "stage_2", "Stage 2 (STAGE2.ADX)"},
            {2, "stage_3_green", "Stage 3, green border (STAGE3G.ADX)"},
            {3, "stage_3_yellow", "Stage 3, yellow border (STAGE3Y.ADX)"},
            {4, "stage_3_red", "Stage 3, red border (STAGE3R.ADX)"},
            {5, "stage_4", "Stage 4 (STAGE4A.ADX)"},
            {6, "stage_4_b", "Stage 4, its second part (STAGE4B.ADX)"},
            {7, "stage_4_v2", "Stage 4, another version (STAGE4V2.ADX)"},
            {8, "stage_5", "Stage 5 (STAGE5.ADX)"},
            {9, "stage_6", "Stage 6 (STAGE6AB.ADX)"},
            {10, "stage_6_b", "Stage 6, its second part (STAGE6CD.ADX)"},
            {11, "boss_1", "The boss of stage 1 (BOSS_A.ADX)"},
            {12, "boss_2", "The boss of stage 2 (BOSS_B.ADX)"},
            {13, "boss_3_start", "The boss of stage 3, its beginning (BOSS_C1.ADX)"},
            {14, "boss_3", "The boss of stage 3 (BOSS_C.ADX)"},
            {15, "boss_4", "The boss of stage 4 (BOSS_D.ADX)"},
            {16, "boss_5", "The boss of stage 5 (BOSS_E.ADX)"},
            {17, "boss_5_b", "The boss of stage 5, its second part (BOSS_E2.ADX)"},
            {18, "boss_6", "The boss of stage 6 (BOSS_F1.ADX)"},
            {19, "boss_6_b", "The boss of stage 6, its second part (BOSS_F2.ADX)"},
            {20, "last_boss", "The last boss (LASTBOSS.ADX)"},
            {21, "attract", "The attract show (ATRACT.ADX)"},
            {22, "select", "The start screen and the border select (SELECT.ADX)"},
            {23, "name", "Name entry (NAME.ADX)"},
            {24, "ending", "The ending (ENDING.ADX)"},
            {25, "ending_b", "Another ending (END_B.ADX)"},
            {26, "staff", "The staff roll (STAFF.ADX)"},
        };
        g.musicVoices = bd::kMusicVoices;
        // (attract mode: the credits the board kept emptied, or the game waits at its start screen)
        g.attractFrame = [](Naomi &naomi) { Write32(naomi, bd::kCredits, 0); };
        return g;
    }();
    return game;
}

} // namespace naomicomp
