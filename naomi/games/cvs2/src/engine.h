// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Capcom vs. SNK 2's features, for either disc: included by its game.cpp (games/cvs2, games/cvs2mf) after the disc's
// facts header, with `cv` naming its namespace (cvs2.h, cvs2mf.h: the same names)
#pragma once
#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/model.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <utility>

namespace naomicomp {

std::vector<rewrite::Rewrite> RoundRewrites(); // (the disc's: games/cvs2's round.cpp; none on the other)
std::vector<rewrite::Rewrite> GuardRewrites(); // (guard.cpp)
const model::Description &ModelFacts(); // (model_engine.h, built from the disc's model.cpp)
const colours::Description &ColourFacts(); // (model_engine.h, built from the disc's model.cpp)

namespace {
    // (the features written here; the dummy's, the Hit boxes page's and the board's rows follow them, found by name)
    enum Feature { kFreePlay, kInfiniteTime, kClockRuns, kDamage, kStunGuard, kComboTime, kInputDisplay, kFrameData, kFrameLog, kFrameMeter, kTiming, kInfiniteHealth, kInfiniteMeter, kInfiniteGuard, kJoinTwo, kUnlockAll };

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Frames g_frames;
    training::FightSteps g_steps;
    Naomi *g_board = nullptr; // (the board the frame begun last runs on)
    training::MoveLog g_moves;
    training::Reversal g_reversal;
    constexpr int kReversalButtons[4] = {1, 3, 4, 6}; // LP HP LK HK
    constexpr uint16_t kLP = 0x200, kMP = 0x100, kHP = 0x80, kLK = 0x40, kMK = 0x20;
    // The Guards row's own choices here (after the ones every game has): the game's own guard setting for each
    constexpr uint8_t kGameGuard[] = {cv::kParryAll, cv::kParryRandom, cv::kJustDefendAll, cv::kJustDefendRandom, cv::kGuardNever};
    bool g_guardSet = false;  // (the game's setting was set by the row: cleared when it is chosen no more)
    bool g_vitalSet = false;  // (and its vitality setting, by Health refills)
    std::array<bool, 2> g_attackedLast{}; // (frame data: each side in a move the frame before)
    std::array<bool, 2> g_frozeLast{}; // (frame data: each side held by a hit's freeze the frame before)
    uint16_t g_held[2] = {};  // (what the game was told the frame before: what a move seen now began with)
    // Whether "Played by the game" gave player 2's side to the computer (to give back when it is chosen no more)
    bool g_computerGiven = false;
    std::array<bool, 2> g_wasHit{};
    std::array<int, 2> g_sinceHurt{}; // (Health refills: frames since each side was last hit)
    int g_counterHits = 0;   // ("Counter hits", for the call where a hit is settled)
    // The dummy's safe fall: knocked into the air (so a landing to come), whether this one is taken (Random: decided as it
    // goes up)
    bool g_falling = false, g_safeThisTime = false;

    // Timing help: how early or late a side's parry, Just Defend or roll cancel was
    struct Timing {
        int windows[2] = {};     // (the parry's and the Just Defend's window as it was: opened by a tap)
        int sinceTap[2] = {999, 999}, sinceOpen[2] = {999, 999};
        bool letGo = false;      // (a Just Defend's window closed as the stick was let go, not by running out)
        int late = 0;            // (how late a tap now would be, after an attack touched it with none before; 0 none awaited)
        int sinceRoll = 999;     // (since the roll's two buttons)
        int button = 0;          // (the frames after them the next button came; 0 none yet)
        uint8_t state = 0;
        bool reeling = false;
        uint16_t held = 0, fresh = 0;
        int shown = 0;           // (frames the words stay)
        std::array<char, 48> words{};
    };
    std::array<Timing, 2> g_timing{};

    // What the dummy can do here (runtime/dummy.h), and what is pressed for it
    training::DummyOptions Options() {
        training::DummyOptions o;
        // (freshly pressed, so tapped: two frames in four, as a press through the hit's freeze is not taken)
        o.guardActions = {
            {"Guard cancel attack", [](int frame, uint16_t towards, uint16_t) { return static_cast<uint16_t>(towards | ((frame & 2) ? kMP | kMK : 0)); }},
            {"Guard cancel roll", [](int frame, uint16_t, uint16_t away) { return static_cast<uint16_t>(away | ((frame & 2) ? kLP | kLK : 0)); }}};
        o.guardActionsWords = "What player 2 does after guarding, in grooves that have it. Costs gauge: turn on Gauge refills.";
        o.throwTech = [](int frame, uint16_t, uint16_t away) { return static_cast<uint16_t>(away | ((frame & 1) ? kHP : 0)); };
        o.throwTechWords = "Player 2 techs throws when the game allows: no damage, the two fly apart.";
        o.getUp = {"As it falls", "Safe fall", "At random", "Delayed rise"};
        o.getUpWords = "How player 2 gets up. Safe fall: A, N and K grooves. Delayed rise: C, P and S.";
        o.ownGuards = {"Parry", "Parry at random", "Just Defend", "Just Defend at random", "Never"};
        o.ownGuardsWords = "When player 2 guards. Parry needs P groove, Just Defend needs K groove. The computer follows this too.";
        o.guardedByGame = true;
        o.counterHits = true;
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

    uint8_t *At(Naomi &naomi, uint32_t address) {
        return naomi.RamWrite(address, 16); // (read or written: its page counted as written, for rollback)
    }

    // The Board page: each of the board's settings as it is set (the first choice) or as chosen, written into the
    // system work the game reads them from (cvs2.h); the board's settings memory is not changed, nor what its test menu
    // shows. The board's own is put back when "As the board is set" is chosen again
    struct BoardSetting {
        const char *name;
        uint32_t at;
        std::vector<uint8_t> values; // (the byte for each choice after the first)
    };
    const std::vector<BoardSetting> &BoardSettings() {
        static const std::vector<BoardSetting> settings = {
            {"board_difficulty", cv::kSysDifficulty, {0, 1, 2, 3, 4, 5, 6, 7}},
            {"board_damage", cv::kSysDamage, {0, 1, 2, 3}},
            {"board_timer_speed", cv::kSysTimerSpeed, {0, 1, 2, 3}},
            {"board_game_speed", cv::kSysGameSpeed, {0, 1, 2, 3, 4}},
            {"board_continue", cv::kSysContinue, {0, 1}},
            {"board_join_in", cv::kSysNoJoin, {0, 1}},
            {"board_event", cv::kSysEvent, {0, 1}},
            {"board_battle", cv::kSysBattle, {0, 2, 1}},
        };
        return settings;
    }
    int16_t g_boardOwn[8] = {-1, -1, -1, -1, -1, -1, -1, -1}; // (the board's own value of each, while one is chosen)
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        uint32_t sys = 0;
        std::memcpy(&sys, At(naomi, cv::kMatchPointer), 4);
        if (sys != cv::kSys) {
            return; // (not the game's system work: the test program, or the board starting)
        }
        const std::vector<BoardSetting> &settings = BoardSettings();
        static const size_t first = FeatureIndex("board_difficulty");
        for (size_t n = 0; n < settings.size(); n++) {
            uint8_t &now = *At(naomi, cv::kSys + settings[n].at);
            const int choice = on[first + n];
            if (choice > 0 && static_cast<size_t>(choice) <= settings[n].values.size()) {
                if (g_boardOwn[n] < 0) {
                    g_boardOwn[n] = now;
                }
                now = settings[n].values[static_cast<size_t>(choice) - 1];
            } else if (g_boardOwn[n] >= 0) {
                now = static_cast<uint8_t>(g_boardOwn[n]);
                g_boardOwn[n] = -1;
            }
        }
    }
    // Unlock everything (a cheat): a team's place chosen with Ryu, Iori, Akuma or Rugal while that player holds Start
    // (or held it in the half second before) takes the hidden one instead (cvs2.h, kHiddenOf), from when the team is
    // complete until the fight
    uint8_t g_chosenWas[2][3] = {};
    uint8_t g_hidden[2][3] = {};
    int g_sinceStart[2] = {99, 99};
    void UnlockHidden(Naomi &naomi) {
        const bool fight = *At(naomi, cv::kScene) == cv::kSceneFight;
        for (int p = 0; p < 2; p++) {
            uint8_t *team = At(naomi, cv::kTeams + cv::kSideStride * static_cast<uint32_t>(p));
            g_sinceStart[p] = (naomi.mie.inputs.player[p] & 0x8000) ? 0 : std::min(g_sinceStart[p] + 1, 99);
            // (the hidden ones put in once the player's team is chosen, one to three: put in as each is chosen, the cursor's
            // next place went wrong)
            const bool complete = *At(naomi, cv::kSelectScreen) != cv::kScreenPlayers ||
                                  *At(naomi, cv::kSelectStep + static_cast<uint32_t>(p)) == cv::kPlayersDone;
            for (int i = 0; i < 3; i++) {
                const uint8_t chosen = team[cv::kTeamChosen + i];
                if (chosen == cv::kNotChosen) {
                    g_hidden[p][i] = 0; // (not chosen yet, or being chosen again)
                } else if (g_chosenWas[p][i] == cv::kNotChosen && !fight && g_sinceStart[p] < 30) {
                    for (const auto &[shown, hidden] : cv::kHiddenOf) {
                        if (team[i] == shown) {
                            g_hidden[p][i] = hidden;
                        }
                    }
                }
                if (g_hidden[p][i] && complete && !fight) {
                    team[i] = g_hidden[p][i];
                }
                g_chosenWas[p][i] = chosen;
            }
        }
    }
    // For the dummy's Standing and Crouching: is something of the other side's near enough for the character at
    // `record` to guard against, whatever it holds? (The game's own test as guard.cpp's WantsToGuard makes it, read)
    bool SomethingToGuard(Naomi &naomi, uint32_t record);
    // A side's record (from its health)
    uint32_t Side(int side) {
        return cv::kHealthP1 + static_cast<uint32_t>(side) * cv::kSideStride;
    }
    uint16_t Health(Naomi &naomi, int side, uint32_t which) {
        uint16_t v = 0;
        std::memcpy(&v, At(naomi, Side(side) + which), 2);
        return v;
    }
    bool FacingLeft(Naomi &naomi, int side) {
        return *At(naomi, Side(side) + cv::kFacing) == 0;
    }

    template <typename T>
    T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof(T));
        return v;
    }

    bool SomethingToGuard(Naomi &naomi, uint32_t record) {
        auto ram = [](uint32_t a) { return (a >> 24) == 0x0C; };
        const uint8_t side = *At(naomi, record + cv::kSideByte);
        unsigned count = 0;
        for (uint32_t thing = Read<uint32_t>(naomi, cv::kThings); ram(thing) && count < 256;
             thing = Read<uint32_t>(naomi, thing + cv::kThingNext), count++) {
            if (*At(naomi, thing + cv::kThingActive) && *At(naomi, thing + cv::kThingKind) == cv::kThingThrown &&
                !*At(naomi, thing + cv::kThingSpent) && *At(naomi, thing + cv::kSideByte) != side) {
                const uint32_t frame = Read<uint32_t>(naomi, thing + cv::kFrame);
                if (ram(frame) && *At(naomi, frame + cv::kFrameAttack)) {
                    return true;
                }
            }
        }
        const uint32_t other = Read<uint32_t>(naomi, record + cv::kOpponent);
        if (!ram(other) || !*At(naomi, other + cv::kAttacking)) {
            return false;
        }
        const uint32_t move = Read<uint32_t>(naomi, other + cv::kMoveFrame);
        return ram(move) && static_cast<int8_t>(*At(naomi, move + 3)) >= 0;
    }

    // Where the fight is on the board's 640 x 480 picture (cvs2.h kCamera): as the game places its sprites, through the
    // fight's camera, which follows the fight across and up
    struct FightView {
        float x = 0, y = 95, scale = 1, shift = -0.41f;
        // a fight point (x across, y up) on the picture, from 0 to 1 each way
        float ScreenX(float px) const {
            return (320.0f + (px * cv::kFightScaleX - x) * scale) / 640.0f;
        }
        float ScreenY(float py) const {
            return (240.0f - shift * 240.0f - (py * cv::kFightScaleY - y) * scale) / 480.0f;
        }
    };
    FightView ReadFightView(Naomi &naomi) {
        FightView v;
        const float z = Read<float>(naomi, cv::kCamera + cv::kCameraZ), view = Read<float>(naomi, cv::kCamera + cv::kCameraView);
        if (!(z > 1.0f && z < 100000.0f) || !(view > 1.0f && view < 179.0f)) {
            // (no camera of the fight's yet: as it is with both on the ground in the middle)
            const uint32_t match = Read<uint32_t>(naomi, cv::kMatchPointer);
            v.x = (match >> 24) == 0x0C ? Read<int16_t>(naomi, match + cv::kCameraMiddle) * cv::kFightScaleX : 0.0f;
            return v;
        }
        v.x = Read<float>(naomi, cv::kCamera + cv::kCameraX);
        v.y = Read<float>(naomi, cv::kCamera + cv::kCameraY);
        v.shift = Read<float>(naomi, cv::kCamera + cv::kCameraShiftY);
        v.scale = 320.0f / std::tan(view * 3.14159265f / 360.0f) / z;
        return v;
    }

    // Each thing the characters threw that is in the air of the fight's (cvs2.h kThings)
    template <typename F>
    void ForThings(Naomi &naomi, F &&each) {
        unsigned count = 0;
        for (uint32_t thing = Read<uint32_t>(naomi, cv::kThings); (thing >> 24) == 0x0C && count < 256;
             thing = Read<uint32_t>(naomi, thing + cv::kThingNext), count++) {
            if (*At(naomi, thing + cv::kThingActive) && *At(naomi, thing + cv::kThingKind) == cv::kThingThrown &&
                *At(naomi, thing + cv::kThingStep) == cv::kThingFlying) {
                each(thing);
            }
        }
    }

    // Whether anything can hit a character this frame, as the game asks it (cvs2.h kCantBeHit)
    bool CanBeHit(Naomi &naomi, uint32_t c) {
        const uint32_t frame = Read<uint32_t>(naomi, c + cv::kFrame);
        return *At(naomi, c) == 1 && std::none_of(std::begin(cv::kCantBeHit), std::end(cv::kCantBeHit), [&](uint32_t at) { return *At(naomi, c + at) != 0; }) &&
               (frame >> 24) == 0x0C && *At(naomi, frame + cv::kFrameHurt) != 0;
    }

    // Held in hit or guard stun (not only going into a crouch, whose state has the same number)
    bool Reeling(Naomi &naomi, uint32_t c) {
        return *At(naomi, c + cv::kActs) == cv::kActsHeld;
    }

    // Both characters' hurt boxes (while anything can hit them), push boxes, the boxes they can be thrown by and attack boxes; what they throw: its attack
    // box and the box it meets the other side's things with; and, with Throw range, the reach of the two normal throws of
    // a character free to throw. Each kind as the Hit boxes page says
    void AddBoxes(Naomi &naomi, const std::vector<int> &on, std::vector<HudBox> &boxes) {
        static const training::Row throwRange("throw_range");
        const uint32_t match = Read<uint32_t>(naomi, cv::kMatchPointer);
        if ((match >> 24) != 0x0C) {
            return;
        }
        const FightView view = ReadFightView(naomi);
        auto ram = [](uint32_t a) { return (a >> 24) == 0x0C; };
        // (a box of the work at `w`: at the work's place, its x offset turned with the way it faces)
        auto add = [&](uint32_t w, uint32_t at, training::BoxKind kind) {
            const float x = Read<int16_t>(naomi, w + cv::kPosX), y = Read<int16_t>(naomi, w + cv::kPosY);
            const float mirror = *At(naomi, w + cv::kMirrored) ? -1.0f : 1.0f;
            const float xo = Read<int16_t>(naomi, at), yo = Read<int16_t>(naomi, at + 2);
            const float xr = Read<int16_t>(naomi, at + 4), yr = Read<int16_t>(naomi, at + 6);
            if (xr <= 0 || yr <= 0) {
                return;
            }
            const float cx = x + mirror * xo, cy = y + yo;
            HudBox box;
            box.left = view.ScreenX(cx - xr), box.top = view.ScreenY(cy + yr);
            box.right = view.ScreenX(cx + xr), box.bottom = view.ScreenY(cy - yr);
            if (training::StyleBox(on, kind, box)) {
                boxes.push_back(box);
            }
        };
        // (the box `slot` of the work's frame names, from its table; 0 none)
        auto addSlot = [&](uint32_t w, uint32_t slot, uint32_t tableSlot, training::BoxKind kind) {
            const uint32_t selection = Read<uint32_t>(naomi, w + cv::kSelection);
            const uint32_t table = Read<uint32_t>(naomi, w + cv::kHurtTables + tableSlot * 4);
            if (ram(selection) && ram(table)) {
                if (const uint8_t index = *At(naomi, selection + slot)) {
                    add(w, table + index * 8u, kind);
                }
            }
        };
        // (its attack's box, while its frame names one)
        auto addAttack = [&](uint32_t w, training::BoxKind kind) {
            const uint32_t frame = Read<uint32_t>(naomi, w + cv::kFrame);
            const uint32_t attacks = Read<uint32_t>(naomi, w + cv::kAttackTable);
            if (ram(frame) && ram(attacks)) {
                if (const uint8_t index = *At(naomi, frame + cv::kFrameAttack)) {
                    add(w, attacks + index * cv::kAttackRowSize, kind);
                }
            }
        };
        for (int side = 0; side < 2; side++) {
            const uint32_t c = Side(side) - cv::kRecordFromHealth;
            for (uint32_t slot = 0; slot < 3 && CanBeHit(naomi, c); slot++) {
                addSlot(c, slot, slot, training::kBoxHurt);
            }
            addSlot(c, cv::kPushTableSlot, cv::kPushTableSlot, training::kBoxPush);
            // (the box it can be thrown by: from the push boxes' table; 0 none, as in a jump or a throw's own frames)
            addSlot(c, cv::kThrowBoxSlot, cv::kPushTableSlot, training::kBoxThrow);
            addAttack(c, training::kBoxAttack);
            if (const uint32_t attacks = Read<uint32_t>(naomi, c + cv::kAttackTable);
                throwRange(on) && ram(attacks) && *At(naomi, c + cv::kRecordState) == 0 && !*At(naomi, c + cv::kJumping)) {
                for (uint32_t n = 0; n < 2; n++) {
                    if (const uint8_t row = *At(naomi, c + cv::kThrowRows + n)) {
                        add(c, attacks + row * cv::kAttackRowSize, training::kBoxThrow);
                    }
                }
            }
        }
        // What the characters throw (cvs2.h kThings): each thing in the air of the fight's, the box two things meet by
        // (its head box) and, while it can still hit, its attack's box
        ForThings(naomi, [&](uint32_t thing) {
            addSlot(thing, cv::kThingClashSlot, cv::kThingClashSlot, training::kBoxShot);
            if (!*At(naomi, thing + cv::kThingSpent)) {
                addAttack(thing, training::kBoxShot);
            }
        });
    }

    // Dizzy: knocked down by the hit that did it, and then swaying (cvs2.h)
    bool Dizzy(Naomi &naomi, uint32_t character) {
        return *At(naomi, character + cv::kDizzy) || (Reeling(naomi, character) && *At(naomi, character + cv::kRecordState) == cv::kStateHit && *At(naomi, character + cv::kReactionKind) == cv::kReactionSwaying);
    }

    // What the frame data goes by, from each side's own state: busy in an attack (its attack box out or not), held in hit or
    // guard stun: being hit, or held (kActs 1: a guarded attack's stun as well as a hit's), or the freeze of an attack
    // that connected while not attacking itself (the state byte is 0 through a guarded attack's freeze). What it threw
    // counts too, from the frame it can hit. The first frame out of the stun's state 1 is the first the side can act: a press on the frame before starts an attack two frames later, one
    // earlier is lost (PROGRESS.md). In the air, and thrown, too
    training::Frames::Seen LookAtFrame(Naomi &naomi) {
        training::Frames::Seen seen;
        auto &[busy, active, stunned, hit, frozen, air, held, others] = seen;
        for (int side = 0; side < 2; side++) {
            const uint32_t me = Side(side), c = me - cv::kRecordFromHealth;
            frozen[side] = *At(naomi, me + cv::kHitFreeze) != 0; // (both sides', from the frame an attack connects)
            // (and the frame after a freeze, which the defender spends in state 0 before its stun's state 1)
            const bool afterFreeze = g_frozeLast[side] && !frozen[side];
            g_frozeLast[side] = frozen[side];
            const uint8_t state = *At(naomi, me + static_cast<uint32_t>(cv::kState));
            hit[side] = *At(naomi, me + cv::kComboHits) != 0;
            // (normals, specials and supers: pl_atck_flag is up through each, to its last frame)
            const bool attacking = *At(naomi, c + cv::kActs) == cv::kActsFree && (state == cv::kStateAttack || *At(naomi, c + cv::kAttacking));
            stunned[side] = hit[side] || Reeling(naomi, c) || ((frozen[side] || afterFreeze) && !attacking);
            // (and the frame after a move, back in its stance: the next can start only on the one after it, where a side
            // out of a stun can on its first. Measured by pressing on each frame in turn: PROGRESS.md)
            busy[side] = !stunned[side] && (attacking || g_attackedLast[side]);
            g_attackedLast[side] = attacking;
            const uint32_t frame = Read<uint32_t>(naomi, c + cv::kFrame);
            active[side] = attacking && !stunned[side] && (frame >> 24) == 0x0C && *At(naomi, frame + cv::kFrameAttack) != 0;
            air[side] = *At(naomi, c + cv::kJumping) != 0;
            held[side] = static_cast<int8_t>(*At(naomi, c + cv::kCaught)) < 0;
        }
        ForThings(naomi, [&](uint32_t thing) {
            const uint32_t frame = Read<uint32_t>(naomi, thing + cv::kFrame);
            if (!*At(naomi, thing + cv::kThingSpent) && (frame >> 24) == 0x0C && *At(naomi, frame + cv::kFrameAttack)) {
                others.shots[*At(naomi, thing + cv::kSideByte) & 1]++;
            }
        });
        return seen;
    }
    // As each step of the fight begins (game_move_sub, run twice in a frame at the board's speed): the game's own code runs
    bool FightStep(SH4 &c, void *) {
        if (g_board && &g_board->cpu == &c) {
            g_steps.Step(g_board->frame, [] { return LookAtFrame(*g_board); });
        }
        return false;
    }

    // Player 2's side in a fight: the computer's or the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row recovery("dummy_recovery"), computerLevel("dummy_cpu_level"), button("reversal"), guards("dummy_guard"),
            counterHits("dummy_counter_hit");
        const bool computer = Two().Does(on) == training::kPlayedByGame;
        const uint32_t dummy = Side(1) - cv::kRecordFromHealth;
        const uint32_t sys = Read<uint32_t>(naomi, cv::kMatchPointer);
        const bool sysThere = (sys >> 24) == 0x0C;
        if (computer && fight) {
            // The computer plays player 2, at the board's difficulty chosen (its level as a round begins at it) or as
            // the game has it
            if (!*At(naomi, dummy + cv::kComputerPlays)) {
                *At(naomi, dummy + cv::kComputerPlays) = 1;
                g_computerGiven = true;
            }
            if (computerLevel(on) && sysThere) {
                const int n = computerLevel(on) - 1;
                const uint8_t level = cv::kComputerLevels[n];
                const uint16_t times8 = static_cast<uint16_t>(level * 8);
                *At(naomi, sys + cv::kDifficulty) = static_cast<uint8_t>(n);
                *At(naomi, sys + cv::kMatchLevel) = level;
                *At(naomi, dummy + cv::kSideLevel) = level;
                std::memcpy(At(naomi, cv::kComputerLevelTimes8), &times8, 2);
            }
        } else if (g_computerGiven && !computer) {
            *At(naomi, dummy + cv::kComputerPlays) = 0;
            g_computerGiven = false;
        }
        JvsInputs &in = naomi.mie.inputs;
        if (on[kJoinTwo] && !computer && fight) {
            // Player 2 joins (a challenger) while the computer has player 2's side: Start tapped every second
            static unsigned tick = 0;
            if (*At(naomi, dummy + cv::kComputerPlays) && (++tick % 60) < 6) {
                in.player[1] |= 0x8000;
            }
        }
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight && sysThere && *At(naomi, sys + cv::kRoundStep) == cv::kRoundFought;
        const int guard = guards(on);
        if (view.fighting) {
            view.doing = g_frames.Now(1);
            view.onRight = FacingLeft(naomi, 1);
            view.stunned = Dizzy(naomi, dummy);
            view.x = Read<int16_t>(naomi, dummy + cv::kPosX);
            view.y = Read<int16_t>(naomi, dummy + cv::kPosY);
            view.attackInRange = guard && SomethingToGuard(naomi, dummy);
            view.guardStanding = true; // (asked only by the ways the game does not work out itself)
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        // The dummy's guard: the game's own training settings (cvs2.h: guard all, parry, Just Defend, never; for the computer
        // too), told each frame whether what is coming is to be guarded
        if (sysThere) {
            uint8_t game = 0;
            if (fight && guard >= training::kGuardsOwn) {
                game = kGameGuard[std::min<size_t>(static_cast<size_t>(guard - training::kGuardsOwn), std::size(kGameGuard) - 1)];
            } else if (fight && (guard == training::kGuardsAlways ||
                                 (Two().GuardsNow() && guard != training::kGuardsStanding && guard != training::kGuardsCrouching))) {
                game = cv::kGuardAll;
            }
            uint8_t &setting = *At(naomi, sys + cv::kSysGuard + 1);
            if (game) {
                setting = game;
                g_guardSet = true;
            } else if (g_guardSet) {
                setting = 0;
                g_guardSet = false;
            }
        }
        g_counterHits = view.fighting ? counterHits(on) : 0;
        if (view.fighting) {
            // An answer with a button, as its stun ends
            if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), view.onRight, kReversalButtons)) {
                in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
            }
        }
        if (recovery(on) && fight) {
            // The dummy's safe fall: both punches pressed (every other frame, so each is a fresh press) on the frames it
            // lands from a knock-down, where the game takes them (cvs2.h; the A, N and K grooves); or its delayed rise
            // (C, P and S): both punches held as it lands from the bounce. At random: one of its groove's or neither
            const bool safeFalls = *At(naomi, dummy + cv::kSafeFallOk) == 1;
            const int how = recovery(on) == 2 ? (safeFalls ? 1 : 3) : recovery(on);
            const bool hit = Reeling(naomi, dummy) && *At(naomi, dummy + cv::kRecordState) == cv::kStateHit;
            const bool air = Read<int16_t>(naomi, dummy + cv::kPosY) > 0;
            if (hit && air && !g_falling) {
                g_falling = true;
                g_safeThisTime = recovery(on) != 2 || Two().OneInTwo();
            } else if (!hit) {
                g_falling = false;
            }
            const uint8_t phase = *At(naomi, dummy + cv::kHitPhase);
            if (g_falling && g_safeThisTime && how == 1 && phase == cv::kPhaseLanding && (naomi.frame & 1)) {
                in.player[1] = static_cast<uint16_t>((in.player[1] & ~training::kButtons) | cv::kSafeFallButtons);
            } else if (g_falling && g_safeThisTime && how == 3 && phase == cv::kPhaseBounce) {
                in.player[1] = static_cast<uint16_t>((in.player[1] & ~training::kButtons) | cv::kSafeFallButtons);
            }
        } else {
            g_falling = false;
        }
    }

    // "Counter hits": where the game settles a hit on player 2 (cvs2.h, kHitTaken), marked as a counter hit first, unless it
    // was reeling or thrown already. The game's routine then runs as ever
    bool MarkCounterHit(SH4 &c, void *) {
        const uint32_t dummy = Side(1) - cv::kRecordFromHealth;
        if (g_counterHits && c.R[5] == dummy && c.Read8(dummy + cv::kWasState) != 1 && c.Read8(dummy + cv::kWasState) != 3 &&
            (g_counterHits == 1 || Two().OneInTwo())) {
            c.Write8(dummy + cv::kCounterHit, 1);
            c.Write8(dummy + cv::kCounterAsked, 1);
        }
        return false;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(cv::kHitTaken, MarkCounterHit, nullptr);
        naomi.cpu.SetNativeCall(cv::kFightStepRoutine, FightStep, nullptr);
    }

    void TimingFrame(Naomi &naomi, int side) {
        Timing &t = g_timing[static_cast<size_t>(side)];
        const uint32_t c = Side(side) - cv::kRecordFromHealth;
        const auto say = [&](const char *format, auto... values) {
            snprintf(t.words.data(), t.words.size(), format, values...);
            t.shown = 180;
        };
        const auto s = [](int n) { return n == 1 ? "" : "s"; };
        const uint8_t state = *At(naomi, c + cv::kRecordState);
        const bool reeling = Reeling(naomi, c), struck = reeling && !t.reeling;
        const bool can[2] = {*At(naomi, c + cv::kParryOk) == 1, *At(naomi, c + cv::kJustDefendOk) == 1};
        const uint32_t at[2] = {cv::kParryWindows, cv::kJustDefendWindows};
        const uint8_t done[2] = {cv::kStateParry, cv::kStateJustDefend};
        const char *const names[2] = {"parry", "Just Defend"};
        const uint16_t input = naomi.mie.inputs.player[side], fresh = static_cast<uint16_t>(input & ~t.held);
        const uint16_t forward = FacingLeft(naomi, side) ? 0x0800 : 0x0400, back = static_cast<uint16_t>(0x0C00 ^ forward);
        for (int way = 0; way < 2; way++) {
            int window = 0;
            for (uint32_t n = 0; n < 3; n++) {
                window = std::max<int>(window, static_cast<int8_t>(*At(naomi, c + at[way] + n)));
            }
            const int was = t.windows[way];
            t.windows[way] = window;
            t.sinceTap[way] = window && !was ? 0 : std::min(t.sinceTap[way] + 1, 999);
            t.sinceOpen[way] = window ? 0 : std::min(t.sinceOpen[way] + 1, 999);
            if (way == 1 && was && !window) {
                t.letGo = was > 2;
            }
            if (!can[way]) {
                continue;
            }
            if (state == done[way] && t.state != done[way]) {
                const int since = was ? t.sinceTap[way] : 0; // (never seen open: tapped on the hit's own frame)
                say("%s: tapped %d frame%s before", names[way], since, s(since));
                t.late = 0;
            } else if (struck && was > 2) {
                say("%s: in time, wrong height", names[way]); // (the window was open, and the attack wanted another)
            } else if (struck && t.sinceOpen[way] < 30) {
                const int early = std::max(t.sinceOpen[way], 1); // (with 1 or 2 left it runs out before the hit is tested)
                say(way == 1 && t.letGo ? "%s: let go %d frame%s too soon" : "%s: %d frame%s too early", names[way], early, s(early));
            } else {
                // (a press is read by the game a frame on, and a hit seen here a frame after it: the last frame's press was one late)
                const uint16_t tap = way ? back : static_cast<uint16_t>(forward | 0x1000);
                const int late = struck ? ((t.fresh & tap) ? 1 : (fresh & tap) ? 2 : 0) : (t.late && (fresh & tap)) ? t.late : 0;
                if (late) {
                    say("%s: %d frame%s too late", names[way], late, s(late));
                    t.late = 0;
                } else if (struck) {
                    t.late = 2;
                }
            }
        }
        if (t.late && ++t.late > 13) {
            t.late = 0; // (no answer to it)
        }
        t.fresh = fresh;
        // A roll cancel: the roll's two buttons, then the special's
        constexpr uint16_t kRoll = kLP | kLK;
        const uint16_t pressed = fresh & training::kButtons;
        t.sinceRoll = std::min(t.sinceRoll + 1, 999);
        if ((input & kRoll) == kRoll && (pressed & kRoll)) {
            t.sinceRoll = 0;
            t.button = 0;
        } else if (pressed && !t.button && t.sinceRoll <= 12) {
            t.button = t.sinceRoll;
        }
        if (t.state == cv::kStateRoll && state != cv::kStateRoll && *At(naomi, c + cv::kAttacking) && *At(naomi, c + cv::kRollSafe) && t.button) {
            say("roll cancel: %d frame%s after the roll", t.button, s(t.button));
            t.sinceRoll = 999;
        } else if (t.button && t.sinceRoll == t.button + 4 && state == cv::kStateRoll) {
            if (t.button > cv::kRollCancelFrames) {
                say("roll cancel: %d frame%s too late", t.button - cv::kRollCancelFrames, s(t.button - cv::kRollCancelFrames));
            } else {
                say("roll cancel: %s", "in time, no special");
            }
        }
        t.state = state;
        t.reeling = reeling;
        t.held = input;
        t.shown = std::max(t.shown - 1, 0);
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on, bool fight) {
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.19f}, {0.19f}};
        auto line = [&](int side, float y, const char *text) { lines.push_back({side == 0 ? 0.03f : 0.97f, y, side == 0 ? -1 : 1, text}); };
        if (on[kDamage] && fight) {
            // Damage each side takes, a combo lasting while the game keeps the side in its being-hit state
            for (int side = 0; side < 2; side++) {
                const bool hit = *At(naomi, Side(side) + cv::kComboHits) != 0;
                g_combos.Frame(side, Health(naomi, side, cv::kHealthNow), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kStunGuard] && fight) {
            // Each side's stun (to the dizzy) and guard gauge (to the break), from its record (cvs2.h)
            for (int side = 0; side < 2; side++) {
                const uint32_t c = Side(side) - cv::kRecordFromHealth;
                const int guard = static_cast<int8_t>(*At(naomi, c + cv::kGuardGauge));
                const int guardMost = static_cast<int8_t>(*At(naomi, c + cv::kGuardMost));
                char stun[24], guarding[24];
                if (Dizzy(naomi, c)) {
                    snprintf(stun, sizeof(stun), "DIZZY");
                } else {
                    snprintf(stun, sizeof(stun), "stun %u / %u", *At(naomi, c + cv::kStun), *At(naomi, c + cv::kStunMost));
                }
                if (*At(naomi, c + cv::kGuardBroken) || *At(naomi, c + cv::kGuardBreakTimer)) {
                    snprintf(guarding, sizeof(guarding), "guard BROKEN");
                } else {
                    snprintf(guarding, sizeof(guarding), "guard %d / %d", std::max(guard, 0), guardMost);
                }
                // (a line each: side by side, the two players' met in the middle of a 4:3 picture)
                line(side, columns[side].Take(1), stun);
                line(side, columns[side].Take(1), guarding);
            }
        }
        if (on[kComboTime] && fight) {
            // The A groove's custom combo going on: what is left of it, as a bar of text
            for (int side = 0; side < 2; side++) {
                const float y = columns[side].Take(1);
                const int left = Read<int16_t>(naomi, Side(side) - cv::kRecordFromHealth + cv::kCustomCombo);
                if (left > 0) {
                    constexpr int kCells = 12;
                    std::string bar = "CUSTOM COMBO ";
                    bar.append(static_cast<size_t>(std::clamp((left * kCells + cv::kCustomComboMost - 1) / cv::kCustomComboMost, 0, kCells)), '|');
                    line(side, y, bar.c_str());
                }
            }
        }
        if (on[kTiming] && fight) {
            for (int side = 0; side < 2; side++) {
                TimingFrame(naomi, side);
                const float y = columns[side].Take(1);
                if (g_timing[static_cast<size_t>(side)].shown) {
                    line(side, y, g_timing[static_cast<size_t>(side)].words.data());
                }
            }
        }
        if (on[kInputDisplay]) {
            // What each player holds, turned to the way their character faces
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], FacingLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.30f);
                columns[player].y = y;
                g_inputs.Hud(player, cv::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] && fight));
            }
        } else {
            g_inputs.Clear();
        }
        if (fight && (on[kFrameData] || on[kFrameMeter])) {
            std::vector<HudBox> meter;
            g_frames.Hud(on[kFrameData] != 0, on[kFrameMeter] != 0, lines, meter);
            SetMeterBoxes(std::move(meter));
        }
        if (!MeterBoxes().empty() && (!on[kFrameMeter] || !fight)) {
            SetMeterBoxes({}); // (no meter outside a fight)
        }
        if (on[kFrameLog] && fight) {
            for (int side = 0; side < 2; side++) {
                g_moves.Step(side, g_frames, [&](int n) {
                    const uint32_t c = Side(n) - cv::kRecordFromHealth;
                    training::MoveLog::Start start;
                    const uint8_t id = *At(naomi, c + cv::kCharacterId);
                    start.character = id < std::size(cv::kCharacterNames) ? cv::kCharacterNames[id] : std::to_string(id);
                    start.input = training::Notation(g_held[n], FacingLeft(naomi, n), cv::kButtonNames);
                    start.air = *At(naomi, c + cv::kJumping) != 0;
                    start.id = Read<uint32_t>(naomi, c + cv::kFrame);
                    return start;
                });
            }
        }
        for (int player = 0; player < 2; player++) {
            g_held[player] = naomi.mie.inputs.player[player];
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }

    // The clock, the gauges and the health: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on, bool fight) {
        const uint32_t sys = Read<uint32_t>(naomi, cv::kMatchPointer);
        const bool sysThere = (sys >> 24) == 0x0C;
        if (on[kInfiniteTime] && fight && sysThere) {
            // The round's clock held at 99 (in a training session it may run: from 99 again at its last second, so nobody
            // loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Read<uint16_t>(naomi, sys + cv::kClockSeconds) <= 1) {
                const uint16_t seconds = 99, frames = 59;
                std::memcpy(At(naomi, sys + cv::kClockSeconds), &seconds, 2);
                std::memcpy(At(naomi, sys + cv::kClockFrames), &frames, 2);
            }
        }
        for (int side = 0; side < 2 && fight; side++) {
            const uint32_t c = Side(side) - cv::kRecordFromHealth;
            if (on[kInfiniteMeter] && !Read<int16_t>(naomi, c + cv::kCustomCombo)) {
                // Both groove gauges kept at their groove's top (not through a custom combo, whose time the gauge shows)
                const uint8_t groove = *At(naomi, Side(side) + cv::kGroove);
                if (groove < 6) {
                    std::memcpy(At(naomi, Side(side) + cv::kGauge), &cv::kGaugeTop[groove], 2);
                }
            }
            if (on[kInfiniteGuard] && !*At(naomi, c + cv::kGuardBroken)) {
                *At(naomi, c + cv::kGuardGauge) = *At(naomi, c + cv::kGuardMost);
            }
        }
        // Health full again at once, or once a side has not been hit for a moment: meanwhile the game's own vitality setting
        // keeps a hit from knocking anybody out (cvs2.h, kVitalNoKnockOut)
        const bool later = on[kInfiniteHealth] == training::kRefillLater && fight;
        if (sysThere && (later || g_vitalSet)) {
            std::memset(At(naomi, sys + cv::kSysVital), later ? cv::kVitalNoKnockOut : 0, 2);
            g_vitalSet = later;
        }
        for (int side = 0; side < 2 && on[kInfiniteHealth]; side++) {
            const uint32_t c = Side(side) - cv::kRecordFromHealth;
            const bool hurt = *At(naomi, Side(side) + cv::kComboHits) || Reeling(naomi, c) ||
                              static_cast<int8_t>(*At(naomi, c + cv::kCaught)) < 0;
            g_sinceHurt[side] = hurt ? 0 : std::min(g_sinceHurt[side] + 1, training::kRefillAfter);
            const uint16_t most = Health(naomi, side, cv::kHealthMost);
            if (most && (on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter)) {
                std::memcpy(At(naomi, Side(side) + cv::kHealthNow), &most, 2);
                g_combos.Refilled(side, most);
            }
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static training::Carried<training::Frames, training::Combos, training::Reversal, bool, bool, bool, bool, bool, std::array<bool, 2>,
                                 std::array<bool, 2>, std::array<int, 2>, std::array<Timing, 2>, training::FightSteps, std::array<bool, 2>>
            carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_guardSet, g_vitalSet, g_computerGiven, g_falling, g_safeThisTime, g_frozeLast,
                      g_wasHit, g_sinceHurt, g_timing, g_steps, g_attackedLast);
        g_board = &naomi;
        BoardFrame(naomi, on);
        if (on[kUnlockAll]) {
            UnlockHidden(naomi);
        }
        const bool fight = *At(naomi, cv::kScene) == cv::kSceneFight;
        if (training::RoundAgain()) {
            g_frames.Clear();
            g_combos.Clear();
            Two().Afresh();
        }
        if (fight) {
            g_steps.Take(g_frames, naomi.frame, [&] { return LookAtFrame(naomi); });
        } else {
            g_steps.Clear();
            g_frames.Clear();
        }
        DummyFrame(naomi, on, fight);
        Readouts(naomi, on, fight);
        Refills(naomi, on, fight);
        if (on[kFreePlay]) {
            // Free play: the credits kept topped up (a game takes two)
            uint8_t &credits = *At(naomi, cv::kCredits);
            if (credits < 9) {
                credits = 9;
            }
        }
    }
} // namespace

namespace {
    // The boxes of the step the picture on the screen shows
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row shown("boxes");
        static ShownBoxes picture(1);
        if (!shown(on)) {
            picture.Clear();
            return;
        }
        std::vector<HudBox> boxes;
        if (*At(naomi, cv::kScene) == cv::kSceneFight) {
            AddBoxes(naomi, on, boxes);
        }
        picture.Frame(naomi, std::move(boxes));
    }
} // namespace

namespace {
    // Training sessions (runtime/session.h)
    uint32_t Match(Naomi &naomi) {
        const uint32_t match = Read<uint32_t>(naomi, cv::kMatchPointer);
        return (match >> 24) == 0x0C ? match : 0;
    }
    bool Choosing(Naomi &naomi) {
        return *At(naomi, cv::kSelectScreen) == cv::kScreenGroove;
    }
    bool Selecting(Naomi &naomi) {
        const uint8_t screen = *At(naomi, cv::kSelectScreen);
        return *At(naomi, cv::kScene) != cv::kSceneFight &&
               (screen == cv::kScreenGroove || screen == cv::kScreenPlayers || screen == cv::kScreenRatio);
    }
    bool Chosen(Naomi &naomi, int player) {
        const uint8_t step = *At(naomi, cv::kSelectStep + static_cast<uint32_t>(player));
        switch (*At(naomi, cv::kSelectScreen)) {
        case cv::kScreenGroove: return step == cv::kGrooveDone;
        case cv::kScreenPlayers: return step == cv::kPlayersDone;
        case cv::kScreenRatio: return step == cv::kRatioDone;
        default: return false;
        }
    }
    bool Fighting(Naomi &naomi) {
        const uint32_t match = Match(naomi);
        return *At(naomi, cv::kScene) == cv::kSceneFight && match && *At(naomi, match + cv::kRoundStep) == cv::kRoundFought;
    }
    // Online sets (Game::matchResult): out of the fights -1; in them the sides that have won the match (cvs2.h kMatchWon):
    // 0 while it is fought, then 1 or 2 the side that won it, 3 a draw, until the fights are left
    int MatchResult(Naomi &naomi) {
        const uint32_t match = Match(naomi);
        if (*At(naomi, cv::kScene) != cv::kSceneFight || !match) {
            return -1;
        }
        const uint8_t won = *At(naomi, match + cv::kMatchWon);
        return won <= 3 ? won : -1;
    }
    // Both sides played by people: the match started as a versus (cvs2.h kVersus) and the computer plays neither side
    bool Versus(Naomi &naomi) {
        const uint32_t match = Match(naomi);
        if (!match || !*At(naomi, match + cv::kVersus)) {
            return false;
        }
        for (int n = 0; n < 2; n++) {
            if (*At(naomi, Side(n) - cv::kRecordFromHealth + cv::kComputerPlays)) {
                return false;
            }
        }
        return true;
    }
    // The players put in the middle (as the round began) or a corner, sides swapped or not, and the camera with them
    void Place(Naomi &naomi, int where, bool swapped) {
        const uint32_t match = Match(naomi);
        if (!match) {
            return;
        }
        int16_t x[2];
        int16_t middle = Read<int16_t>(naomi, match + cv::kCameraMiddle);
        for (int n = 0; n < 2; n++) {
            x[n] = Read<int16_t>(naomi, Side(n) - cv::kRecordFromHealth + cv::kPosX);
        }
        constexpr int16_t apart = 60;
        if (where == 1) {
            x[0] = -cv::kWall;
            x[1] = -cv::kWall + apart;
            middle = -cv::kCameraMost;
        } else if (where == 2) {
            x[0] = cv::kWall - apart;
            x[1] = cv::kWall;
            middle = cv::kCameraMost;
        }
        if (swapped) {
            std::swap(x[0], x[1]);
        }
        for (int n = 0; n < 2; n++) {
            std::memcpy(At(naomi, Side(n) - cv::kRecordFromHealth + cv::kPosX), &x[n], 2);
        }
        const int16_t left = static_cast<int16_t>(middle - 192), right = static_cast<int16_t>(middle + 192);
        std::memcpy(At(naomi, match + cv::kCameraMiddle), &middle, 2);
        std::memcpy(At(naomi, match + cv::kCameraLeft), &left, 2);
        std::memcpy(At(naomi, match + cv::kCameraRight), &right, 2);
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = cv::kCredits;
            s.playersIn = cv::kPlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.alwaysOn = {"infinite_health", "infinite_time"};
            s.stage = cv::kStageAt;
            s.stageNames.assign(std::begin(cv::kStageNames), std::end(cv::kStageNames));
            return s;
        }();
        return d;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time", "The round's clock stays at 99. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best.",
             0, {}},
            {"stun_guard", session::kPage, "Stun and guard readout",
             "Under each bar: the stun taken against what stuns, and the guard gauge.",
             0, {}},
            {"custom_combo_readout", session::kPage, "Custom combo time",
             "How much time is left in an A groove custom combo.", 0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.",
             0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard. \"projectile\": it hits with what it throws.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Purple: thrown. Grey: in the air. Orange strip: a projectile can hit.",
             0, {}},
            {"timing_help", session::kPage, "Timing help",
             "How many frames early or late your roll cancels, parries and Just Defends are.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both players' groove gauge kept full, filled again after a custom combo.", 0, {}},
            {"guard_refill", session::kPage, "Infinite guard gauge", "Both players' guard gauge kept full, so nobody's guard is crushed.", 0, {}},
            {"join_two", session::kPage, "Player 2 joins",
             "Player 2 joins fights against the computer, so you can use the dummy alone. Tab chooses their team.", 0, {}},
            {"unlock_all", "Cheats", "Unlock everything",
             "Hold Start and choose Ryu, Iori, Akuma or Rugal for Evil Ryu, Orochi Iori, Shin Akuma or God Rugal.",
             recomp::kFeatureEnhanced, {}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush | training::kBoxThrow,
                             "Blue: where a player can be hit. Red: attacks. Orange: projectiles. Green: bodies. Yellow: throws.");
        g.features.push_back({"throw_range", session::kBoxPage, "Throw range",
                              "With hit boxes on: the box the other's throw must touch, while a player can throw.",
                              0, {}});
        // The Board page (BoardSettings' order)
        constexpr const char *kAsSet = "As the board is set";
        g.features.push_back({"board_difficulty", "Board", "Difficulty",
                              "How well the computer plays (1 to 8). Default: 2. In training, CPU difficulty sets it.",
                              0, {kAsSet, "1 (easy)", "2", "3", "4", "5", "6", "7", "8 (hard)"}});
        g.features.push_back({"board_damage", "Board", "Damage", "How much each hit takes (DAMAGE LEVEL): x0.8, x1, x1.2, x1.4. Default: x1.",
                              0, {kAsSet, "Low (x0.8)", "Normal (x1)", "Higher (x1.2)", "Highest (x1.4)"}});
        g.features.push_back({"board_timer_speed", "Board", "Timer speed", "How fast the round's clock counts (TIMER SPEED, slow to fast). Default: 2.",
                              0, {kAsSet, "1 (slow)", "2", "3", "4 (fast)"}});
        g.features.push_back({"board_game_speed", "Board", "Game speed",
                              "How fast the fights run. Default: 3.", 0,
                              {kAsSet, "1 (slow)", "2", "3", "4", "5 (fast)"}});
        g.features.push_back({"board_continue", "Board", "Continue", "Whether a game over can be continued (off in an event).", 0, {kAsSet, "Off", "On"}});
        g.features.push_back({"board_join_in", "Board", "Join-in", "Whether a second player can join a game against the computer.", 0,
                              {kAsSet, "On", "Off"}});
        g.features.push_back({"board_event", "Board", "Event",
                              "Event mode: both players start a match together, the loser leaves, no continue.", 0, {kAsSet, "Off", "On"}});
        g.features.push_back({"board_battle", "Board", "Battle type",
                              "Ratio match: teams share ratio points. Default: ratio match.", 0,
                              {kAsSet, "Ratio match", "3 on 3 match", "Single match"}});
        g.onBoard = OnBoard;
        g.pictureWaits = g.listsWait = true;
        g.lagFrames = 4; // (docs/LATENCY.md)
        g.beforeFrame = BeforeFrame;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.session = &Session();
        g.model = &ModelFacts();
        g.colours = &ColourFacts();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            *At(naomi, Side(side) - cv::kRecordFromHealth + cv::kComputerPlays) = 0;
            return true;
        };
        g.rewrites = RoundRewrites();
        for (const rewrite::Rewrite &r : GuardRewrites()) {
            g.rewrites.push_back(r);
        }
        return g;
    }();
    return game;
}

} // namespace naomicomp
