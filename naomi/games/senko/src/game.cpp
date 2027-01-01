// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Senko no Ronde: the game's features (games/senko/PROGRESS.md), from what senko.h knows of its RAM: free play, the training
// mode (a session of two players' match, the clock, the health and the gauge kept, the readouts, the hit boxes, the
// dummy), the board's settings and the custom soundtrack
#include "senko.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/soundtrack.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace naomicomp {

namespace {
    namespace sk = senko;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kSkipWarning, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kGaugeRefills, kBossForms,
        kFigures, kBoardDifficulty, kBoardPoints, kBoardCpuPoints, kBoardTime, kBoardCpuTime, kBoardStoryTime, kBoardEvent
    };

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.stuns = false;
        o.guards = false;
        o.wayNames = {{training::kStands, "Keeps still"}, {training::kCrouches, ""}, {training::kJumps, ""}};
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

    constexpr const char *kButtonNames[6] = {"A", "M", "S", "", "", ""};
    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Reversal g_reversal;
    std::array<int, 2> g_healthBefore{}; // (the health the frame before: a drop is a hit)
    std::array<int, 2> g_sinceHurt{};    // (Health refills: frames since each side was last hit)
    std::array<bool, 2> g_wasHit{};
    constexpr int kReversalButtons[4] = {1, 2, 3, 3};
    // (for the hooks, from the frame's features)
    bool g_skipWarning = false, g_boxesOn = false;
    int g_stage = 0;
    bool g_computerPlays = false; // ("Played by the game" asked for)
    int g_ownLevel = -1;          // (the game's own level while "CPU difficulty" holds another)
    std::vector<int> g_on;
    std::vector<HudBox> g_boxes; // (what the frame's hit test had)

    template <typename T>
    T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof(T));
        return v;
    }
    template <typename T>
    void Write(Naomi &naomi, uint32_t address, T v) {
        if (Read<T>(naomi, address) != v) {
            std::memcpy(naomi.RamWrite(address, sizeof(T)), &v, sizeof(T));
        }
    }
    uint32_t Word(Naomi &naomi, uint32_t address) {
        return Read<uint32_t>(naomi, address);
    }
    // A pointer the game keeps, if it points into RAM (0 otherwise)
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Word(naomi, address);
        return (p & 0x1E000003u) == 0x0C000000u ? p : 0;
    }

    uint8_t PlayersIn(Naomi &naomi) {
        const uint32_t game = Word(naomi, sk::kGame);
        return static_cast<uint8_t>((game & sk::kOneIn ? 1 : 0) | (game & sk::kTwoIn ? 2 : 0));
    }
    bool Versus(Naomi &naomi) {
        return PlayersIn(naomi) == 3;
    }
    uint32_t Rounder(Naomi &naomi, int side) {
        return Read<uint8_t>(naomi, sk::kStep) == sk::kStepMatch ? Pointer(naomi, sk::kRounders + 4 * static_cast<uint32_t>(side)) : 0;
    }
    bool InMatch(Naomi &naomi) {
        return Rounder(naomi, 0) && Rounder(naomi, 1);
    }
    // A round is being fought: the players have their controls and it is not decided (nor the one frame between the match's
    // loading and its being held for START)
    bool Fighting(Naomi &naomi) {
        if (!PlayersIn(naomi) || !InMatch(naomi) || Word(naomi, sk::kHeld) || !Word(naomi, sk::kClock)) {
            return false;
        }
        const auto notYet = [&](int side) { return (Word(naomi, Rounder(naomi, side) + sk::kDoing) & sk::kNotYet) == sk::kNotYet; };
        return Word(naomi, sk::kClock) != Word(naomi, sk::kClockFull) || !notYet(0) || !notYet(1);
    }
    template <typename T>
    T Of(Naomi &naomi, int side, uint32_t field) {
        return Read<T>(naomi, Rounder(naomi, side) + field);
    }
    uint32_t Side(uint32_t field, int side) {
        return field + sk::kSideSize * static_cast<uint32_t>(side);
    }
    // The health its next hit comes off: the boss form's own while in it
    int Health(Naomi &naomi, int side) {
        if (!Rounder(naomi, side)) {
            return 0;
        }
        const int boss = Of<int32_t>(naomi, side, sk::kBossHealth);
        return boss > 0 ? boss : std::max<int>(Of<int32_t>(naomi, side, sk::kHealth), 0);
    }
    bool Hit(Naomi &naomi, int side) {
        return (Of<uint32_t>(naomi, side, sk::kDoing) & sk::kReels) != 0;
    }

    // Player 2's side in a match: the dummy's. (A recording is played back as it was made: the arena is seen from above,
    // and the stick's directions are the screen's)
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row button("reversal");
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        if (fight) {
            view.doing = Hit(naomi, 1) ? training::Frames::kHitStun : training::Frames::kFree;
            view.x = Of<float>(naomi, 1, sk::kPosX);
            view.oneX = Of<float>(naomi, 0, sk::kPosX);
            view.y = Of<float>(naomi, 1, sk::kPosY);
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (!fight) {
            return;
        }
        if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), false, kReversalButtons)) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
        }
    }

    // "Played by the game" (ComputerCalls), at the level "CPU difficulty" has; the game's own is put back after
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row level("dummy_cpu_level");
        g_computerPlays = Two().Does(on) == training::kPlayedByGame;
        if (const int chosen = g_computerPlays && Versus(naomi) ? std::min(level(on), 8) : 0) {
            if (g_ownLevel < 0) {
                g_ownLevel = Read<uint8_t>(naomi, sk::kLevel);
            }
            Write<uint8_t>(naomi, sk::kLevel, static_cast<uint8_t>((chosen - 1) * sk::kLevels / 8)); // (eight choices, the game's four)
        } else if (g_ownLevel >= 0) {
            Write<uint8_t>(naomi, sk::kLevel, static_cast<uint8_t>(g_ownLevel));
            g_ownLevel = -1;
        }
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on, bool fight) {
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.19f}, {0.19f}};
        if (on[kDamage] && fight) {
            for (int side = 0; side < 2; side++) {
                const bool hit = Hit(naomi, side);
                g_combos.Frame(side, static_cast<unsigned>(Health(naomi, side)), hit, g_wasHit[static_cast<size_t>(side)]);
                g_wasHit[static_cast<size_t>(side)] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kFigures] && fight) {
            for (int side = 0; side < 2; side++) {
                char health[40], gauge[40];
                const int boss = Of<int32_t>(naomi, side, sk::kBossHealth);
                snprintf(health, sizeof(health), "%s %d", boss > 0 ? "boss" : "health", Health(naomi, side));
                snprintf(gauge, sizeof(gauge), "gauge %d%%", Of<int32_t>(naomi, side, sk::kGauge) * 100 / sk::kGaugeFull);
                for (const char *text : {health, gauge}) {
                    lines.push_back({side == 0 ? 0.03f : 0.97f, columns[side].Take(1), side == 0 ? -1 : 1, text});
                }
            }
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], false);
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, kButtonNames, lines, y, training::Column::kStep, columns[player].Left(false));
            }
        } else {
            g_inputs.Clear();
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }

    // The clock, the health, the gauge and the boss forms: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on, bool fight) {
        if (!fight) {
            return;
        }
        if (on[kInfiniteTime]) {
            // (in a training session the clock may run: from full again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            const uint32_t full = Word(naomi, sk::kClockFull);
            // (against the computer it runs on to three quarters first: the computer's ways of playing go by how much of
            // the round is gone, and with none gone it only waits where it began)
            const bool computer = !Versus(naomi) || g_computerPlays;
            const uint32_t held = computer ? full * 3 / 4 : full, now = Word(naomi, sk::kClock);
            if (full && (runs ? now <= sk::kClockSecond : now < held)) {
                Write<uint32_t>(naomi, sk::kClock, runs ? full : held);
            }
        }
        for (int side = 0; side < 2; side++) {
            const size_t n = static_cast<size_t>(side);
            const uint32_t rounder = Rounder(naomi, side);
            const bool boss = Read<int32_t>(naomi, rounder + sk::kBossHealth) > 0;
            if (on[kInfiniteHealth]) {
                // Health full again at once, or once a side has not been hit for a moment; until then it is held above
                // what a hit takes, so that nobody is brought to Vanish
                constexpr int32_t kLeast = sk::kHealthFull / 2;
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[n] >= training::kRefillAfter;
                for (const uint32_t at : {sk::kHealth, sk::kBossHealth}) {
                    const int32_t now = Read<int32_t>(naomi, rounder + at);
                    if (at == sk::kBossHealth && !boss) {
                        continue;
                    }
                    Write<int32_t>(naomi, rounder + at, full ? sk::kHealthFull : std::max(now, kLeast));
                }
                g_combos.Refilled(side, static_cast<unsigned>(Health(naomi, side)));
            }
            if (on[kGaugeRefills] && !boss) {
                Write<int32_t>(naomi, rounder + sk::kGauge, sk::kGaugeFull);
            }
            if (on[kBossForms] && Word(naomi, Side(sk::kBossForms, side)) < 2) {
                Write<uint32_t>(naomi, Side(sk::kBossForms, side), 2);
            }
            g_healthBefore[n] = Health(naomi, side);
        }
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's own copy of
    // them while it runs; the board's own is put back when "As the board is set" is chosen again
    struct BoardSetting {
        Feature row;
        uint32_t at;
        int size, first, step; // (its bytes; the first choice's value, and from one choice to the next)
    };
    constexpr BoardSetting kBoardSettings[] = {
        {kBoardDifficulty, sk::kSetDifficulty, 1, 0, 1}, {kBoardPoints, sk::kSetPoints, 1, 1, 1},      {kBoardCpuPoints, sk::kSetCpuPoints, 1, 1, 1},
        {kBoardTime, sk::kSetTime, 2, 50, 10},           {kBoardCpuTime, sk::kSetCpuTime, 2, 50, 10}, {kBoardStoryTime, sk::kSetStoryTime, 2, 90, 10},
        {kBoardEvent, sk::kSetEvent, 1, 0, 1},
    };
    std::array<int, std::size(kBoardSettings)> g_own = [] {
        std::array<int, std::size(kBoardSettings)> own;
        own.fill(-1);
        return own;
    }();
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (Word(naomi, sk::kSettings - 4) != sk::kSettingsMark) {
            return; // (the game has not read them yet)
        }
        for (size_t n = 0; n < std::size(kBoardSettings); n++) {
            const BoardSetting &setting = kBoardSettings[n];
            const uint32_t at = sk::kSettings + setting.at;
            const auto put = [&](int value) {
                if (setting.size == 2) {
                    Write<uint16_t>(naomi, at, static_cast<uint16_t>(value));
                } else {
                    Write<uint8_t>(naomi, at, static_cast<uint8_t>(value));
                }
            };
            if (const int choice = on[setting.row]; choice > 0) {
                if (g_own[n] < 0) {
                    g_own[n] = setting.size == 2 ? Read<uint16_t>(naomi, at) : Read<uint8_t>(naomi, at);
                }
                put(setting.first + (choice - 1) * setting.step);
            } else if (g_own[n] >= 0) {
                put(g_own[n]);
                g_own[n] = -1;
            }
        }
    }

    // A shape of the hit test's, into the picture: a circle, or the way one goes from its point along its line
    void Shape(unsigned kind, float x, float y, float alongX, float alongY, float radius, std::vector<HudBox> &boxes) {
        constexpr float kWidth = 640, kHeight = 480;
        if (!(radius > 0) || !(radius < kWidth) || !(std::abs(x) < 4 * kWidth) || !(std::abs(y) < 4 * kWidth) || !(std::abs(alongX) < 4 * kWidth) ||
            !(std::abs(alongY) < 4 * kWidth)) {
            return;
        }
        const auto add = [&](HudBox box) {
            if (training::StyleBox(g_on, kind, box)) {
                boxes.push_back(box);
            }
        };
        const auto circle = [&](float cx, float cy) {
            if (cx + radius < 0 || cx - radius > kWidth || cy + radius < 0 || cy - radius > kHeight) {
                return;
            }
            HudBox box{(cx - radius) / kWidth, (cy - radius) / kHeight, (cx + radius) / kWidth, (cy + radius) / kHeight};
            box.round = true;
            add(box);
        };
        circle(x, y);
        const float length = std::hypot(alongX, alongY);
        if (length < 0.5f) {
            return;
        }
        circle(x + alongX, y + alongY);
        const float sideX = -alongY / length * radius, sideY = alongX / length * radius;
        for (const float s : {-1.0f, 1.0f}) {
            HudBox edge{(x + s * sideX) / kWidth, (y + s * sideY) / kHeight, (x + alongX + s * sideX) / kWidth, (y + alongY + s * sideY) / kHeight};
            edge.line = true;
            add(edge);
        }
    }
    // "Played by the game": the game's own computer player, put on player 2's Rounder as the game puts it on its own
    // in a one-player match, and let go again. The game's own routines do it, called from here one after another
    // within the frame (each comes back to the address hooked)
    struct Calls {
        int step = 0;
        std::array<uint32_t, 16> r{};
        uint32_t pr = 0, rounder = 0, own = 0, make = 0;
    } g_calls;
    const sk::Computer *ComputerOf(uint32_t rounderClass) {
        const sk::Computer *found = nullptr;
        for (const sk::Computer &c : sk::kComputers) {
            found = c.playsClass < rounderClass ? &c : found;
        }
        return found;
    }
    bool IsComputer(uint32_t playsClass) {
        return std::any_of(std::begin(sk::kComputers), std::end(sk::kComputers), [&](const sk::Computer &c) { return c.playsClass == playsClass; });
    }
    bool ComputerCalls(SH4 &cpu, Naomi &naomi) {
        const auto call = [&](uint32_t address, uint32_t r4, uint32_t r5, uint32_t r6, int next) {
            cpu.R[4] = r4, cpu.R[5] = r5, cpu.R[6] = r6;
            cpu.PR = sk::kTestHits;
            cpu.PC = address;
            g_calls.step = next;
            return true;
        };
        const auto done = [&] {
            std::copy(g_calls.r.begin(), g_calls.r.end(), std::begin(cpu.R));
            cpu.PR = g_calls.pr;
            g_calls.step = 0;
            return false;
        };
        switch (g_calls.step) {
        case 0: {
            const uint32_t rounder = Versus(naomi) && Fighting(naomi) ? Rounder(naomi, 1) : 0;
            const uint32_t plays = rounder ? Pointer(naomi, rounder + sk::kPlays) : 0;
            // (not in a boss form: its own controls are around whichever these are, until it is over)
            if (!plays || Read<int32_t>(naomi, rounder + sk::kBossHealth) > 0 || IsComputer(Word(naomi, plays + sk::kPlaysClass)) == g_computerPlays) {
                return false;
            }
            std::copy(std::begin(cpu.R), std::end(cpu.R), g_calls.r.begin());
            g_calls.pr = cpu.PR;
            g_calls.rounder = rounder;
            if (g_computerPlays) {
                const sk::Computer *computer = ComputerOf(Word(naomi, rounder + sk::kClass));
                if (!computer) {
                    return false;
                }
                g_calls.own = plays;
                g_calls.make = computer->make;
                return call(sk::kAllocate, Word(naomi, sk::kHeap), sk::kPlaysSize, 0, 1);
            }
            const uint32_t own = Pointer(naomi, plays + sk::kInner), table = Word(naomi, plays + sk::kPlaysClass);
            if (!own) {
                return false;
            }
            Write<uint32_t>(naomi, own + sk::kInner, 0);
            Write<uint32_t>(naomi, rounder + sk::kPlays, own);
            Write<uint32_t>(naomi, plays + sk::kInner, 0); // (or the player's would go with it)
            return call(Word(naomi, table + sk::kLetGo), plays, 1, 0, 3);
        }
        case 1: // the memory is there
            if (!cpu.R[0]) {
                return done();
            }
            return call(g_calls.make, cpu.R[0], g_calls.rounder, g_calls.own, 2);
        case 2: // the computer's is made
            Write<uint32_t>(naomi, g_calls.rounder + sk::kPlays, cpu.R[0]);
            return done();
        default: // it is let go
            return done();
        }
    }

    // The hit test about to be run: its bodies are all there, and only then
    bool AtTestHits(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (g_calls.step || cpu.PR == sk::kTestHitsBack) {
            if (ComputerCalls(cpu, naomi)) {
                return true;
            }
        }
        if (!g_boxesOn || cpu.PR != sk::kTestHitsBack) {
            return false;
        }
        g_boxes.clear();
        for (size_t list = 0; list < 2; list++) {
            uint32_t body = Pointer(naomi, sk::kBodies[list]);
            for (uint32_t n = 0; body && n < sk::kBodiesMost; n++) {
                const uint32_t kind = Word(naomi, body + sk::kBodyKind), mask = Word(naomi, body + sk::kBodyMask);
                // (a close attack is there, of no kind, before and after it can hit)
                const unsigned shown = kind & sk::kIsShot                                             ? training::kBoxShot
                                       : (kind & sk::kIsClose) || (!(kind & 3) && (mask & sk::kIsHurt)) ? training::kBoxAttack
                                       : kind & sk::kIsHurt                                           ? training::kBoxHurt
                                       : kind & sk::kIsPush                                           ? training::kBoxPush
                                                                                                      : 0;
                const uint32_t shapes = shown ? Pointer(naomi, body + sk::kBodyShapes) : 0, 
                               count = std::min(Word(naomi, body + sk::kBodyShapeCount), sk::kShapesMost);
                for (uint32_t s = 0; shapes && s < count; s++) {
                    const auto f = [&](uint32_t at) { return Read<float>(naomi, shapes + s * sk::kShapeSize + at); };
                    Shape(shown, f(sk::kShapeX), f(sk::kShapeY), f(sk::kShapeAlongX), f(sk::kShapeAlongY), f(sk::kShapeRadius), g_boxes);
                }
                body = Pointer(naomi, body + sk::kBodyNext);
            }
        }
        return false;
    }
    void AfterFrame(Naomi &naomi, const std::vector<int> &) {
        static ShownBoxes picture(1);
        picture.Frame(naomi, g_boxesOn && InMatch(naomi) ? g_boxes : std::vector<HudBox>{});
    }

    // The Japan-only warning: over as soon as it is up
    bool AtWaitFrame(SH4 &cpu, void *) {
        if (g_skipWarning && cpu.PR == sk::kWarningBack) {
            cpu.R[14] = sk::kWarningOver;
        }
        return false;
    }
    // A session's stage
    bool AtLoadStage(SH4 &cpu, void *) {
        if (session::On() && g_stage > 0 && g_stage <= static_cast<int>(std::size(sk::kStages)) && cpu.PR == sk::kLoadStageBack) {
            cpu.R[4] = sk::kStages[g_stage - 1];
        }
        return false;
    }
    // The music, for a custom soundtrack
    bool AtSongStart(SH4 &cpu, void *context) {
        if (cpu.R[5] == 0 && cpu.R[4] < sk::kSongsCount) {
            TheSoundtrack().Asked(static_cast<int>(cpu.R[4]), static_cast<Naomi *>(context)->frame);
        }
        return false;
    }
    bool AtSongStop(SH4 &cpu, void *context) {
        if (cpu.R[4] == 0) {
            TheSoundtrack().Asked(-1, static_cast<Naomi *>(context)->frame);
        }
        return false;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(sk::kTestHits, AtTestHits, &naomi);
        naomi.cpu.SetNativeCall(sk::kWaitFrame, AtWaitFrame, &naomi);
        naomi.cpu.SetNativeCall(sk::kLoadStage, AtLoadStage, &naomi);
        naomi.cpu.SetNativeCall(sk::kSongStart, AtSongStart, &naomi);
        naomi.cpu.SetNativeCall(sk::kSongStop, AtSongStop, &naomi);
    }

    // The characters and their cartridges are being chosen, by two players
    bool Selecting(Naomi &naomi) {
        return Versus(naomi) && Read<uint8_t>(naomi, sk::kStep) == 0 && Word(naomi, sk::kSong) == sk::kSongSelect;
    }
    bool Chosen(Naomi &naomi, int player) {
        return Read<uint8_t>(naomi, sk::kStillChoosing + static_cast<uint32_t>(player)) == 0;
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static const training::Row boxes("boxes"), stage(session::kStage);
        static training::Carried<training::Combos, training::Reversal, training::InputHistory, std::array<int, 2>, std::array<int, 2>,
                                 std::array<bool, 2>, int>
            carried;
        carried.Frame(naomi.frame, g_combos, g_reversal, g_inputs, g_healthBefore, g_sinceHurt, g_wasHit, g_ownLevel);
        g_skipWarning = on[kSkipWarning] != 0;
        g_boxesOn = boxes(on) != 0;
        g_stage = stage(on);
        if (g_boxesOn) {
            g_on = on;
        }
        const bool fight = Fighting(naomi);
        if (training::RoundAgain()) {
            g_combos.Clear();
            g_reversal.Clear();
            Two().Afresh();
        }
        for (int side = 0; side < 2; side++) {
            const size_t n = static_cast<size_t>(side);
            g_sinceHurt[n] = Health(naomi, side) < g_healthBefore[n] ? 0 : std::min(g_sinceHurt[n] + 1, training::kRefillAfter);
        }
        DummyFrame(naomi, on, fight);
        ComputerFrame(naomi, on);
        Readouts(naomi, on, fight);
        Refills(naomi, on, fight);

        // Free play: the credits kept up (two players can join)
        if (on[kFreePlay] && Word(naomi, sk::kCredits) < 2) {
            Write<uint32_t>(naomi, sk::kCredits, 9);
        }
        BoardFrame(naomi, on);
        // A session's select screens do not run out of time
        if (session::On() && Selecting(naomi)) {
            const uint32_t left = Word(naomi, sk::kSelectTime);
            if (left > 0 && left < sk::kSelectTimeKept) {
                Write<uint32_t>(naomi, sk::kSelectTime, sk::kSelectTimeKept);
            }
        }
    }

    // Start over's places: where the round began, or there with the sides swapped
    void Place(Naomi &naomi, int, bool swapped) {
        if (swapped) {
            const float one = Of<float>(naomi, 0, sk::kPosX), two = Of<float>(naomi, 1, sk::kPosX);
            Write<float>(naomi, Rounder(naomi, 0) + sk::kPosX, two);
            Write<float>(naomi, Rounder(naomi, 1) + sk::kPosX, one);
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = sk::kCredits;
            s.playersInNow = PlayersIn;
            s.choosing = Selecting;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.corners = false;
            s.stageNames.assign(std::begin(sk::kStageNames), std::end(sk::kStageNames));
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    // Online sets: a match is won with the rounds the board is set to
    int MatchResult(Naomi &naomi) {
        if (!Versus(naomi) || !InMatch(naomi)) {
            return -1;
        }
        const uint32_t wins = Read<uint8_t>(naomi, sk::kSettings + sk::kSetPoints);
        const bool one = Word(naomi, Side(sk::kWins, 0)) >= wins, two = Word(naomi, Side(sk::kWins, 1)) >= wins;
        return one && two ? 3 : one ? 1 : two ? 2 : 0;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        const std::vector<std::string> points = {"As the board is set", "1", "2", "3", "4", "5"};
        const std::vector<std::string> times = {"As the board is set", "50", "60", "70", "80", "90", "100", "110", "120"};
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"skip_warning", "Game", "Skip the warning", "The notice shown at power-on (for use in Japan only) is gone at once.", 0, {}},
            {"infinite_time", session::kPage, "Infinite time",
             "The round's clock stays full, or at three quarters while the computer plays.", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best. A full bar is 10,000.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. A action, M main, S sub.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both players' gauge kept at MAX (outside a boss form).", 0, {}},
            {"infinite_boss", session::kPage, "Boss forms stay", "Both players always have two boss forms left.", 0, {}},
            {"gauge_figures", session::kPage, "Health and gauge", "What is left of each side's health and gauge, in figures.", 0, {}},
            {"board_difficulty", "Board", "Difficulty", "GAME DIFFICULTY in the game's test menu. Default: Normal.", 0,
             {"As the board is set", "Easy", "Normal", "Hard", "Mania"}},
            {"board_versus_rounds", "Board", "Versus rounds", "POINT VS HUMAN: how many rounds win a match between two players. Default: 2.", 0, points},
            {"board_rounds", "Board", "Rounds against the computer", "POINT VS CPU: how many rounds win a match against the computer. Default: 2.", 0,
             points},
            {"board_time_limit", "Board", "Versus time",
             "How many seconds a round between two players lasts (70 shows as 60). Default: 70.",
             0, times},
            {"board_play_time", "Board", "Time against the computer", "ROUND TIME VS CPU, the same against the computer. Default: 70.", 0, times},
            {"board_story_time", "Board", "Story time", "ROUND TIME CPU STORY, the same in the story. Default: 150.", 0,
             {"As the board is set", "90", "100", "110", "120", "130", "140", "150"}},
            {"board_event", "Board", "Event mode", "EVENT MODE in the test menu. Default: off.", 0, {"As the board is set", "Off", "On"}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush,
                             "Where each Rounder can be hit, where close attacks and shots land, and the bodies that keep them apart.");
        g.beforeFrame = BeforeFrame;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        // (the custom soundtrack: the songs as the game numbers them. A stage's is its character's, and another when both
        // players have that character)
        g.songs = {
            {0, "changpo", "Changpo (CHAMPO1.ADX)"},       {1, "changpo_2", "Changpo against Changpo (URA_CHA.ADX)"},
            {2, "mika", "Mika (MIKA.ADX)"},                {3, "mika_2", "Mika against Mika (URA_MIKA.ADX)"},
            {4, "cuilan", "Cuilan (TYLAN.ADX)"},           {5, "cuilan_2", "Cuilan against Cuilan (U_TUYLAN.ADX)"},
            {6, "fabian", "Fabian (FABIAN.ADX)"},          {7, "fabian_2", "Fabian against Fabian (U_FABI.ADX)"},
            {8, "lili", "Lili (LILI.ADX)"},                {9, "lili_2", "Lili against Lili (URA_LILI.ADX)"},
            {10, "sakurako", "Sakurako (SAKURA.ADX)"},     {11, "sakurako_2", "Sakurako against Sakurako (URA_SAKU.ADX)"},
            {12, "ernula", "Ernula (PERNA.ADX)"},          {13, "ernula_2", "Ernula against Ernula (URA_PER.ADX)"},
            {14, "karel", "Karel (KARERU.ADX)"},           {15, "karel_2", "Karel against Karel (U_KARERU.ADX)"},
            {16, "karel_ex", "KARERU_EX.ADX"},             {17, "ensyuu", "ENSYUU.ADX"},
            {18, "boss_1", "BOSS1_3.ADX"},                 {19, "boss_2", "BOSS2_1.ADX"},
            {20, "boss_3", "BOSS2_2.ADX"},                 {21, "select", "The choosing of characters (SELTEST2.ADX)"},
            {22, "practice", "The practice (PRACTIS.ADX)"}, {23, "opening_1", "OPEN_1.ADX"},
            {24, "opening_2", "OPEN_2.ADX"},               {25, "ending", "The ending (ENDING.ADX)"},
        };
        g.musicVoices = sk::kMusicVoices;
        // (attract mode: the credits the board kept emptied)
        g.attractFrame = [](Naomi &naomi) { Write<uint32_t>(naomi, sk::kCredits, 0); };
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            // (the computer's object taken from around the player's; it stays in memory, which the replay's own state has again after)
            const uint32_t rounder = Rounder(naomi, side), plays = rounder ? Pointer(naomi, rounder + sk::kPlays) : 0;
            const uint32_t own = plays && IsComputer(Word(naomi, plays + sk::kPlaysClass)) ? Pointer(naomi, plays + sk::kInner) : 0;
            if (own) {
                Write<uint32_t>(naomi, own + sk::kInner, 0);
                Write<uint32_t>(naomi, rounder + sk::kPlays, own);
            }
            if (rounder) {
                Write<uint32_t>(naomi, rounder + sk::kPad, sk::Pad(side));
            }
            return plays != 0;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
