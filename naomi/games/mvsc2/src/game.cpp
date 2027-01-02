// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Marvel vs. Capcom 2's features
#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/model.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"
#include "mvsc2.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

namespace naomicomp {

std::vector<rewrite::Rewrite> RoundRewrites(); // round.cpp

namespace {
    static_assert(std::size(mvsc2::kCharacterNames) == 0x3B);
    // (the features written here; the dummy's, the Hit boxes page's and the board's rows follow them, found by name)
    enum Feature { kFreePlay, kInfiniteTime, kClockRuns, kDamage, kStunReadout, kInputDisplay, kFrameData, kFrameLog, kFrameMeter, kTiming, kInfiniteHealth, kInfiniteMeter, kJoinTwo, kUnlockAll };

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Frames g_frames;
    training::FightSteps g_steps;
    Naomi *g_board = nullptr; // (the board the frame begun last runs on)
    std::array<bool, 2> g_attackedLast{}; // (frame data: each side in a move the frame before)
    std::array<bool, 2> g_guardedLast{};  // (and in guard stun)
    std::array<uint32_t, 2> g_assist{}; // (each side's assist on the stage, the frame before)
    training::MoveLog g_moves;
    training::Reversal g_reversal;
    constexpr int kReversalButtons[4] = {1, 2, 4, 5}; // LP HP LK HK
    constexpr uint16_t kLP = 0x200, kHP = 0x100, kA1 = 0x80, kLK = 0x40, kHK = 0x20, kA2 = 0x10;
    bool g_wasHit[2] = {};
    uint16_t g_held[2] = {}; // (what the game was told the frame before: what a move seen now began with)
    // Health refills: each character's health the frame before, and the frames since it last fell
    std::array<uint16_t, 6> g_healthWas{};
    std::array<int, 6> g_sinceHurt{};
    // The dummy's getting up: whether it rolls away from this knock-down (Random: decided as it goes down)
    bool g_wasDown = false, g_rollThisTime = false;
    // The team slots "Played by the game" gave to the computer (to give back to player 2 when it is chosen no more)
    uint8_t g_computerGiven = 0;

    // Timing help: how a side's attacks met a character coming in, and when it handed a hyper on
    struct Timing {
        uint32_t other = 0;    // (the other side's character, the frame before)
        int sinceIn = 999;     // (since that character came in: after a snapback or a knock-out)
        bool incoming = false; // (in the air still, coming in)
        bool guarded = false;  // (and it has guarded there)
        int open = 0;          // (the frames so far it could not guard)
        uint8_t stun = 0;
        bool reeling = false;
        int hyper = 0, sinceHyper = 999; // (the frames of the side's own hyper, and since it ended)
        uint32_t own = 0;
        int sinceDown = 999, asked = 0, askedFor = 0; // (the frame of the hyper the next one was asked for on, and since)
        uint16_t held = 0;
        int shown = 0;         // (frames the words stay)
        std::array<char, 48> words{};
    };
    std::array<Timing, 2> g_timing{};
    // The dummy's assists: the frames since one of its was last out, and which it calls next
    int g_assistAway = 0;
    bool g_secondAssist = false;

    // What the dummy can do here (runtime/dummy.h), and what is pressed for it
    training::DummyOptions Options() {
        training::DummyOptions o;
        o.guardActions = {
            // (guard_back_flag: both punches, freshly pressed, within the 20 frames from a guarded hit; tapped, since a press
            // through the hit's freeze is not taken)
            {"Advancing guard", [](int frame, uint16_t, uint16_t away) { return static_cast<uint16_t>(away | ((frame & 2) ? 0 : kLP | kHP)); }},
            // (vcounter_ck: back, down-back, down and an assist button in guard stun)
            {"Variable counter", [](int frame, uint16_t, uint16_t away) {
                 // (a frame each, again and again: the motion's clock may run out under the first)
                 const int at = (frame - 1) % 4;
                 return static_cast<uint16_t>(at == 0 ? away : at == 1 ? away | training::kDown : at == 2 ? training::kDown : training::kDown | kA1);
             }}};
        o.guardActionsWords = "What player 2 does after guarding. Variable counter costs a level: turn on Gauge refills.";
        // (escape_first_ck, escape_second_ck: the stick to either side and a heavy button just pressed, in the first frames of
        // being caught and again a little later; some throws allow neither)
        o.throwTech = [](int frame, uint16_t, uint16_t away) { return static_cast<uint16_t>(away | ((frame & 1) ? kHP : 0)); };
        o.throwTechWords = "Player 2 techs throws when the game allows: no damage, the two fly apart.";
        o.getUp = {"Where it fell", "Rolling away", "At random"};
        o.getUpWords = "How player 2 gets up: where it fell, rolling away, or either at random.";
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
    // system work the game reads them from (mvsc2.h); the board's settings memory is not changed, nor what its test menu
    // shows. The board's own is put back when "As the board is set" is chosen again
    struct BoardSetting {
        uint32_t at;
        std::vector<uint8_t> values; // (the byte for each choice after the first)
    };
    const std::vector<BoardSetting> &BoardSettings() {
        static const std::vector<BoardSetting> settings = {
            {mvsc2::kSysDifficulty, {0, 1, 2, 3, 4, 5, 6, 7}}, {mvsc2::kSysDamage, {0, 1, 2, 3}},
            {mvsc2::kSysTimerSpeed, {0, 1, 2, 3}},             {mvsc2::kSysGameSpeed, {0, 1, 2}},
            {mvsc2::kSysContinue, {0, 1}},                     {mvsc2::kSysNoJoin, {0, 1}},
            {mvsc2::kSysEvent, {0, 1}},
        };
        return settings;
    }
    int16_t g_boardOwn[7] = {-1, -1, -1, -1, -1, -1, -1}; // (the board's own value of each, while one is chosen)
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        uint32_t sys = 0;
        std::memcpy(&sys, At(naomi, mvsc2::kSysPointer), 4);
        if (sys != mvsc2::kSys) {
            return; // (not the game's system work: the test menu, or the board starting)
        }
        const std::vector<BoardSetting> &settings = BoardSettings();
        static const size_t first = FeatureIndex("board_difficulty");
        for (size_t n = 0; n < settings.size(); n++) {
            uint8_t &now = *At(naomi, mvsc2::kSys + settings[n].at);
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

    // Unlock everything (a cheat): every character and its extra colours open in the live copy the screens read
    // (mvsc2.h, kUnlocksAt), and the board's backup memory kept as the player's own: the game writes the live copy's
    // bits into its record when it saves, so after each frame the record's unlock words are put back as they were
    // when the cheat came on, with their checks. Turned off, the live copy has the player's own again.
    uint32_t Word(const uint8_t *at) {
        uint32_t v;
        std::memcpy(&v, at, 4);
        return v;
    }
    void SetWord(uint8_t *at, uint32_t v) {
        std::memcpy(at, &v, 4);
    }
    // The records' check (the routine at 0x0C1F5D80): a CRC with 0x1021 added, not XORed, as the bits go out
    uint16_t CheckOf(const uint8_t *data, size_t size) {
        uint32_t r = 0xDEBDEB00u;
        const auto step = [&r] {
            for (int i = 0; i < 8; i++) {
                r = r >= 0x80000000u ? (r << 1) + 0x10210000u : r << 1;
            }
        };
        for (size_t i = 0; i < size; i++) {
            r = (r & 0xFFFFFF00u) + data[i];
            step();
        }
        step();
        return static_cast<uint16_t>(r >> 16);
    }
    bool g_unlocking = false;
    uint32_t g_ownUnlocks[4] = {};

    uint8_t *LiveUnlocks(Naomi &naomi) {
        const uint32_t live = Word(At(naomi, mvsc2::kUnlocksAt));
        return (live >> 24) == 0x0C ? At(naomi, live + mvsc2::kUnlockWords) : nullptr;
    }
    void UnlockBefore(Naomi &naomi, bool on) {
        if (on && !g_unlocking) {
            // (the player's own, from the backup memory's first record)
            for (int i = 0; i < 4; i++) {
                g_ownUnlocks[i] = Word(&naomi.sram[mvsc2::kSavedRecords[0] + mvsc2::kSavedUnlocks + 4 * i]);
            }
        }
        if (uint8_t *live = LiveUnlocks(naomi)) {
            for (int i = 0; i < 4; i++) {
                const uint32_t v = Word(live + 4 * i);
                if (on) {
                    SetWord(live + 4 * i, v | mvsc2::kUnlockMasks[i]);
                } else if (g_unlocking) {
                    // (the cheat's own bits taken out again)
                    SetWord(live + 4 * i, v & ~(mvsc2::kUnlockMasks[i] & ~g_ownUnlocks[i]));
                }
            }
        }
        g_unlocking = on;
    }
    void UnlockAfter(Naomi &naomi) {
        if (!g_unlocking) {
            return;
        }
        for (int c = 0; c < 2; c++) {
            uint8_t *record = &naomi.sram[mvsc2::kSavedRecords[c]];
            if (Word(record) == 0) {
                continue; // (no record yet)
            }
            bool changed = false;
            for (int i = 0; i < 4; i++) {
                if (Word(record + mvsc2::kSavedUnlocks + 4 * i) != g_ownUnlocks[i]) {
                    SetWord(record + mvsc2::kSavedUnlocks + 4 * i, g_ownUnlocks[i]);
                    changed = true;
                }
            }
            if (changed) {
                SetWord(&naomi.sram[mvsc2::kSavedChecks[c]], CheckOf(record, mvsc2::kRecordSize));
            }
        }
    }

    template <typename T>
    T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof(T));
        return v;
    }

    // The character a side is playing, or 0: not an assist's, though that may be in an earlier slot (kPlayed). The first of
    // the side's on the stage where the game names none of them
    uint32_t OnStage(Naomi &naomi, int side) {
        const uint32_t played = Read<uint32_t>(naomi, mvsc2::kPlayed + static_cast<uint32_t>(side) * 4);
        uint32_t first = 0;
        for (uint32_t slot = static_cast<uint32_t>(side); slot < 6; slot += 2) {
            const uint32_t base = mvsc2::kCharacters + slot * mvsc2::kCharacterSize;
            if (*At(naomi, base + mvsc2::kActive)) {
                if (base == played) {
                    return base;
                }
                first = first ? first : base;
            }
        }
        return first;
    }

    // Whether the character a player is playing faces left
    bool FacingLeft(Naomi &naomi, int player) {
        const uint32_t c = OnStage(naomi, player);
        return c ? *At(naomi, c + mvsc2::kFacing) == 0 : player == 1;
    }

    // How the attack of the character at `c` has to be guarded (its attack record's guard bits, as the game's guard
    // test 0x0C048712 reads them: mvsc2.h)
    uint8_t AttackGuard(Naomi &naomi, uint32_t c) {
        const uint32_t table = c ? Read<uint32_t>(naomi, c + mvsc2::kAttackTable) : 0;
        if ((table >> 24) != 0x0C) {
            return 0;
        }
        const uint32_t record = table + (*At(naomi, c + mvsc2::kAttackIndex) & 0x7Fu) * mvsc2::kAttackSize;
        return *At(naomi, record + mvsc2::kAttackGuard) & mvsc2::kGuardHow;
    }

    // The hurt boxes and live attack boxes of everything the game's hit test saw this frame (its two lists, mvsc2.h): the
    // characters on the stage, assists, and the things they throw, on the 640 x 480 screen; and the characters' push boxes
    // and throw boxes. Each kind as the Hit boxes page says
    void AddBoxes(Naomi &naomi, const std::vector<int> &on, std::vector<HudBox> &boxes) {
        // The stage through the camera, from a character on it (the things thrown keep the screen place they were
        // made with for a frame)
        float cameraX = 0, cameraY = 0;
        bool camera = false;
        for (int side = 0; side < 2 && !camera; side++) {
            if (const uint32_t c = OnStage(naomi, side)) {
                cameraX = Read<float>(naomi, c + mvsc2::kScreenX) - Read<float>(naomi, c + mvsc2::kXPos);
                cameraY = Read<float>(naomi, c + mvsc2::kScreenY) + Read<float>(naomi, c + mvsc2::kYPos);
                camera = true;
            }
        }
        for (uint32_t side = 0; side < 2; side++) {
            // (the side's character on the stage too when it is not on the list: nothing joins it while the game holds
            // the fight)
            const uint32_t count = std::min<uint32_t>(*At(naomi, mvsc2::kHitListCounts + side), mvsc2::kHitListMost);
            const uint32_t onStage = OnStage(naomi, static_cast<int>(side));
            bool listed = false;
            for (uint32_t n = 0; n <= count; n++) {
                const uint32_t c = n < count ? Read<uint32_t>(naomi, mvsc2::kHitLists + side * mvsc2::kHitListSize + n * 4)
                                             : listed ? 0 : onStage;
                listed = listed || c == onStage;
                if ((c >> 24) != 0x0C) {
                    continue;
                }
                const uint32_t table = Read<uint32_t>(naomi, c + mvsc2::kBoxTable);
                const uint32_t selection = Read<uint32_t>(naomi, c + mvsc2::kBoxSelection);
                if ((table >> 24) != 0x0C || (selection >> 24) != 0x0C) {
                    continue;
                }
                const bool character = c >= mvsc2::kCharacters && c < mvsc2::kCharacters + 6 * mvsc2::kCharacterSize;
                if (!character && !camera) {
                    continue;
                }
                const float sx = character ? Read<float>(naomi, c + mvsc2::kScreenX) : Read<float>(naomi, c + mvsc2::kXPos) + cameraX;
                const float sy = character ? Read<float>(naomi, c + mvsc2::kScreenY) : cameraY - Read<float>(naomi, c + mvsc2::kYPos);
                const float fx = Read<float>(naomi, c + mvsc2::kScaleX) * mvsc2::kBoxScaleX;
                const float fy = Read<float>(naomi, c + mvsc2::kScaleY) * mvsc2::kBoxScaleY;
                const float mirror = Read<int16_t>(naomi, c + mvsc2::kMirrored) ? -1.0f : 1.0f;
                auto addAt = [&](uint32_t at, training::BoxKind kind, float down = 1.0f) {
                    const float xo = Read<int16_t>(naomi, at), xr = Read<int16_t>(naomi, at + 2);
                    const float yo = Read<int16_t>(naomi, at + 4), yr = Read<int16_t>(naomi, at + 6);
                    if (xr <= 0 || yr <= 0) {
                        return;
                    }
                    const float cx = sx + mirror * xo * fx, cy = sy + down * yo * fy;
                    HudBox box;
                    box.left = (cx - xr * fx) / 640.0f;
                    box.right = (cx + xr * fx) / 640.0f;
                    box.top = (cy - yr * fy) / 480.0f;
                    box.bottom = (cy + yr * fy) / 480.0f;
                    if (training::StyleBox(on, kind, box)) {
                        boxes.push_back(box);
                    }
                };
                auto add = [&](unsigned index, training::BoxKind kind) { addAt(table + index * 8, kind); };
                if (*At(naomi, c + mvsc2::kCanBeHit)) {
                    for (uint32_t o : {4u, 6u, 8u, 10u}) {
                        if (const uint16_t i = Read<uint16_t>(naomi, selection + o) & mvsc2::kBoxIndex) {
                            add(i, training::kBoxHurt);
                        }
                    }
                }
                // (the attack box until it has hit, as the game's test asks, and the second one)
                if (*At(naomi, c + mvsc2::kCanHit) && !*At(naomi, c + mvsc2::kHasHit)) {
                    if (const uint16_t i = Read<uint16_t>(naomi, selection) & mvsc2::kBoxIndex) {
                        add(i, character ? training::kBoxAttack : training::kBoxShot);
                    }
                    const int16_t second = Read<int16_t>(naomi, selection + 2);
                    if (second > 0) {
                        add(second & mvsc2::kBoxIndex, character ? training::kBoxAttack : training::kBoxShot);
                    }
                }
                if (!character) {
                    continue;
                }
                // (a push box's middle is up from the feet, the others' down from them)
                addAt(table + mvsc2::kPushBoxes + (*At(naomi, c + mvsc2::kStance) & 3u) * 8u, training::kBoxPush, -1.0f);
                // (the box it throws with, while the frame has one, and the two it can be thrown by)
                if (const int16_t throws = Read<int16_t>(naomi, selection + mvsc2::kSecondBox); throws < 0) {
                    add(static_cast<uint16_t>(throws) & mvsc2::kBoxIndex, training::kBoxThrow);
                }
                for (uint32_t o : {mvsc2::kThrownByBox, mvsc2::kThrownByBox + 2}) {
                    if (const uint16_t i = Read<uint16_t>(naomi, selection + o) & mvsc2::kBoxIndex) {
                        add(i, training::kBoxThrow);
                    }
                }
            }
        }
    }

    // The animation frame it is on has an attack box, as the game's hit test asks (mvsc2.h)
    bool BoxOut(Naomi &naomi, uint32_t c) {
        const uint32_t selection = Read<uint32_t>(naomi, c + mvsc2::kBoxSelection);
        return *At(naomi, c + mvsc2::kCanHit) && (selection >> 24) == 0x0C &&
               ((Read<uint16_t>(naomi, selection) & mvsc2::kBoxIndex) || Read<int16_t>(naomi, selection + mvsc2::kSecondBox) > 0);
    }
    // Held still by a hit's freeze
    bool Frozen(Naomi &naomi, uint32_t c) {
        return *At(naomi, c + mvsc2::kHitFreeze) && !(*At(naomi, c + mvsc2::kFrameProgram) & mvsc2::kRunsInFreeze);
    }
    // In an attack of its own (a throw too)
    bool Attacking(Naomi &naomi, uint32_t c) {
        const uint8_t act = *At(naomi, c + mvsc2::kMove);
        return *At(naomi, c + mvsc2::kState) == mvsc2::kStateThrowing || act == mvsc2::kActNormal || act == mvsc2::kActSpecial ||
               act == mvsc2::kActSuper || act == mvsc2::kActThrow || act == mvsc2::kActCommand;
    }

    // What the frame data goes by, from each side's character's own state: in a move (its attack box live or not), held in
    // hit stun (a knock-down, getting up and a dizzy too) or guard stun, in a hit's freeze, in the air, thrown
    training::Frames::Seen LookAtFrame(Naomi &naomi) {
        training::Frames::Seen seen;
        auto &[busy, active, stunned, hit, frozen, air, held, others] = seen;
        for (int side = 0; side < 2; side++) {
            if (const uint32_t c = OnStage(naomi, side)) {
                const uint8_t state = *At(naomi, c + mvsc2::kState), act = *At(naomi, c + mvsc2::kMove);
                held[side] = state == mvsc2::kStateThrown;
                hit[side] = state == mvsc2::kStateHit || act == mvsc2::kActDizzy || act == mvsc2::kActGetUp || act == mvsc2::kActDown ||
                            act == mvsc2::kActAirRecover;
                // (and the frame after a guard's stun: unlike a hit's, nothing can be started on its first)
                const bool guarding = (act == mvsc2::kActGuard || act == mvsc2::kActAirGuard) && *At(naomi, c + mvsc2::kGuardTimer);
                stunned[side] = hit[side] || guarding || g_guardedLast[side];
                g_guardedLast[side] = guarding;
                // (coming in with a tag's hit, or leaving: it can't act either)
                // (and the frame after a move, back in its stance: the next can start only on the one after it, where a
                // side out of a stun can on its first. Measured by pressing on each frame in turn: PROGRESS.md)
                const bool attacking = Attacking(naomi, c) || act == mvsc2::kActTag;
                busy[side] = !stunned[side] && (attacking || g_attackedLast[side]);
                g_attackedLast[side] = attacking;
                active[side] = attacking && !stunned[side] && BoxOut(naomi, c);
                frozen[side] = Frozen(naomi, c);
                air[side] = *At(naomi, c + mvsc2::kStance) == mvsc2::kStanceAir;
            }
        }
        // The assist called, and what either has thrown that can hit the other side
        for (uint32_t side = 0; side < 2; side++) {
            const uint32_t played = OnStage(naomi, static_cast<int>(side));
            uint32_t assist = 0;
            for (uint32_t slot = side; slot < 6 && !assist; slot += 2) {
                const uint32_t c = mvsc2::kCharacters + slot * mvsc2::kCharacterSize;
                assist = c != played && *At(naomi, c + mvsc2::kActive) ? c : 0;
            }
            if (assist) {
                others.assist[side] = true;
                others.assistActive[side] = BoxOut(naomi, assist);
                others.assistFrozen[side] = Frozen(naomi, assist);
            }
            const uint8_t state = assist ? *At(naomi, assist + mvsc2::kState) : 0;
            // (another than the frame before's: tagged in, or it left as the next came)
            others.assistStopped[side] = (g_assist[side] && assist && assist != g_assist[side]) || (g_assist[side] && g_assist[side] == played) ||
                                         state == mvsc2::kStateHit || state == mvsc2::kStateThrown;
            g_assist[side] = assist;
            const uint32_t count = std::min<uint32_t>(*At(naomi, mvsc2::kHitListCounts + side), mvsc2::kHitListMost);
            for (uint32_t n = 0; n < count; n++) {
                const uint32_t c = Read<uint32_t>(naomi, mvsc2::kHitLists + side * mvsc2::kHitListSize + n * 4);
                const bool character = c >= mvsc2::kCharacters && c < mvsc2::kCharacters + 6 * mvsc2::kCharacterSize;
                if ((c >> 24) != 0x0C || character || !*At(naomi, c + mvsc2::kCanHit)) {
                    continue;
                }
                const uint32_t owner = Read<uint32_t>(naomi, c + mvsc2::kOwner);
                others.shots[side] += owner == played ? 1 : 0;
                others.assistShots[side] += assist && owner == assist ? 1 : 0;
            }
        }
        return seen;
    }
    // As each step of the fight begins (all_work_move, run twice in a frame at turbo): the game's own code runs
    bool FightStep(SH4 &c, void *) {
        if (g_board && &g_board->cpu == &c) {
            g_steps.Step(g_board->frame, [] { return LookAtFrame(*g_board); });
        }
        return false;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(mvsc2::kFightStepRoutine, FightStep, nullptr);
    }

    // For the dummy: whether something of player 1's may be there to guard (its character in an attack, an assist's, or a
    // thing thrown near it), and whether it is to be guarded standing (crouching only for what has to be guarded low: a
    // crouch taken up as an attack comes may not guard it)
    void LookForAttack(Naomi &naomi, uint32_t one, uint32_t two, training::DummyView &view) {
        bool low = false;
        auto saw = [&](uint32_t c) {
            view.attackInRange = true;
            low = low || AttackGuard(naomi, c) == mvsc2::kGuardCrouching;
        };
        if (one && Attacking(naomi, one)) {
            saw(one);
        }
        constexpr float kNear = 340.0f;
        const float x = two ? Read<float>(naomi, two + mvsc2::kXPos) : 0.0f;
        const uint32_t count = std::min<uint32_t>(*At(naomi, mvsc2::kHitListCounts), mvsc2::kHitListMost);
        for (uint32_t n = 0; two && n < count; n++) {
            const uint32_t c = Read<uint32_t>(naomi, mvsc2::kHitLists + n * 4);
            if ((c >> 24) == 0x0C && c != one && *At(naomi, c + mvsc2::kCanHit) && !*At(naomi, c + mvsc2::kHasHit) &&
                std::abs(Read<float>(naomi, c + mvsc2::kXPos) - x) < kNear) {
                saw(c);
            }
        }
        view.guardStanding = !low;
    }

    // Player 2's side in a fight: the computer's or the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row recovery("dummy_recovery"), level("dummy_cpu_level"), button("reversal");
        const bool scene = *At(naomi, mvsc2::kScene) == mvsc2::kSceneFight;
        const bool computer = Two().Does(on) == training::kPlayedByGame;
        if (computer && scene) {
            // The computer plays player 2's team (each of its slots), at the level chosen or as the game has it
            for (uint32_t slot = 1; slot < 6; slot += 2) {
                uint8_t &flag = *At(naomi, mvsc2::kCharacters + slot * mvsc2::kCharacterSize + mvsc2::kIsComputer);
                if (!flag) {
                    flag = 1;
                    g_computerGiven |= static_cast<uint8_t>(1u << slot);
                }
            }
            if (level(on)) {
                const uint16_t of31 = static_cast<uint16_t>((level(on) - 1) * mvsc2::kComputerLevelMost / 7);
                std::memcpy(At(naomi, mvsc2::kComputerLevel), &of31, 2);
            }
        } else if (g_computerGiven && !computer) {
            for (uint32_t slot = 1; slot < 6; slot += 2) {
                if (g_computerGiven & (1u << slot)) {
                    *At(naomi, mvsc2::kCharacters + slot * mvsc2::kCharacterSize + mvsc2::kIsComputer) = 0;
                }
            }
            g_computerGiven = 0;
        }
        const uint32_t one = scene ? OnStage(naomi, 0) : 0, two = scene ? OnStage(naomi, 1) : 0;
        if (on[kJoinTwo] && !computer && scene) {
            // Player 2 joins (a challenger) while the computer has player 2's side: Start tapped every second
            static unsigned tick = 0;
            if (two && *At(naomi, two + mvsc2::kIsComputer) && (++tick % 60) < 6) {
                naomi.mie.inputs.player[1] |= 0x8000;
            }
        }
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = scene && *At(naomi, mvsc2::kRoundStep) == mvsc2::kRoundFought && two;
        if (view.fighting) {
            view.doing = g_frames.Now(1);
            view.onRight = FacingLeft(naomi, 1);
            view.stunned = *At(naomi, two + mvsc2::kMove) == mvsc2::kActDizzy;
            view.x = Read<float>(naomi, two + mvsc2::kXPos);
            view.y = Read<float>(naomi, two + mvsc2::kYPos);
            LookForAttack(naomi, one, two, view);
        }
        JvsInputs &in = naomi.mie.inputs;
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (view.fighting) {
            // An answer with a button, as its stun ends
            if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), view.onRight, kReversalButtons)) {
                in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
            }
        }
        // The dummy calls its partners in: a second after the last one left, tapped again while the game does not take it
        static const training::Row assists("dummy_assist");
        g_assistAway = !view.fighting || g_assist[1] ? 0 : g_assistAway + 1;
        if (assists(on) && !computer && !Two().Recording() && g_assistAway >= 60 && !training::Reeling(view.doing)) {
            if (g_assistAway % 30 == 0) {
                g_secondAssist = assists(on) == 2 || (assists(on) == 3 && Two().OneInTwo());
            }
            if (g_assistAway % 30 < 2) {
                in.player[1] |= g_secondAssist ? kA2 : kA1;
            }
        }
        // The dummy rolls away as it gets up from a knock-down, as a player's motion (or the game's computer player) has it
        // do: the knocked-down states' routines (0x0C03CAF8 and its like) roll when +0x236 is below 0
        const bool down = recovery(on) && two && *At(naomi, two + mvsc2::kState) == mvsc2::kStateHit &&
                          *At(naomi, two + mvsc2::kStance) == mvsc2::kStanceDown;
        if (down && !g_wasDown) {
            g_rollThisTime = recovery(on) == 1 || Two().OneInTwo();
        }
        if (down && g_rollThisTime) {
            *At(naomi, two + mvsc2::kGetUpRoll) = 0xFF;
        }
        g_wasDown = down;
    }

    void TimingFrame(Naomi &naomi, int side) {
        Timing &t = g_timing[static_cast<size_t>(side)];
        const auto say = [&](const char *format, auto... values) {
            snprintf(t.words.data(), t.words.size(), format, values...);
            t.shown = 180;
        };
        const auto s = [](int n) { return n == 1 ? "" : "s"; };
        const uint32_t own = OnStage(naomi, side), other = OnStage(naomi, 1 - side);
        if (!own || !other) {
            t = {};
            return;
        }
        // The other side's character coming in: from the frame it is there until it lands
        const uint8_t move = *At(naomi, other + mvsc2::kMove), state = *At(naomi, other + mvsc2::kState);
        const uint8_t stun = move == mvsc2::kActGuard || move == mvsc2::kActAirGuard ? *At(naomi, other + mvsc2::kGuardTimer) : 0;
        const bool air = *At(naomi, other + mvsc2::kStance) == mvsc2::kStanceAir;
        const bool reeling = state == mvsc2::kStateHit || state == mvsc2::kStateThrown;
        t.sinceIn = std::min(t.sinceIn + 1, 999);
        if (other != t.other) {
            t.incoming = t.other && air && move != mvsc2::kActTag && move != mvsc2::kActSuper;
            t.sinceIn = t.incoming ? 0 : 999;
            t.guarded = false;
            t.open = 0;
            t.stun = 0;
            t.reeling = reeling;
        }
        const bool struck = reeling && !t.reeling, blocked = stun > t.stun;
        const bool open = t.incoming && t.guarded && air && !stun && !reeling && *At(naomi, other + mvsc2::kAirGuardSpent);
        if (t.sinceIn < 120) {
            if (struck && t.open) {
                say("guard break: hit on frame %d", t.open + 1);
            } else if (struck && t.incoming && t.guarded) {
                say("guard break: %s", "hit, no gap");
            } else if (struck && t.incoming) {
                say("incoming: hit %d frame%s after", t.sinceIn, s(t.sinceIn));
            } else if (blocked && t.incoming && air) {
                say(t.guarded ? "guard break: too early, guarded" : "incoming: guarded %d frame%s after", t.sinceIn, s(t.sinceIn));
                t.guarded = true;
            } else if (blocked && t.guarded && !t.incoming) {
                say("guard break: too late, %d frame%s open", t.open, s(t.open));
                t.sinceIn = 999;
            }
            if (struck) {
                t.sinceIn = 999;
            }
        }
        t.open += open ? 1 : 0;
        t.incoming = t.incoming && air && !struck;
        // The side's own hyper, handed on to a partner: the partner's motion (down, not long before) and two buttons
        const uint16_t input = naomi.mie.inputs.player[side], fresh = static_cast<uint16_t>(input & ~t.held);
        t.sinceDown = (input & training::kDown) ? 0 : std::min(t.sinceDown + 1, 999);
        const auto both = [&](uint16_t two) { return (input & two) == two && (fresh & two); };
        const bool asked = t.sinceDown <= 12 && (both(kLP | kHP) || both(kLK | kHK));
        const bool super = *At(naomi, own + mvsc2::kMove) == mvsc2::kActSuper;
        const bool handed = t.own && own != t.own && t.sinceHyper == 0;
        if (t.asked && ++t.askedFor > 8) {
            say("delayed hyper: not taken %d frame%s in", t.asked, s(t.asked));
            t.asked = 0;
        }
        if (handed) {
            say("delayed hyper: %d frame%s in", t.asked ? t.asked : t.hyper, s(t.asked ? t.asked : t.hyper));
            t.asked = 0;
            t.sinceHyper = 999;
        } else if (super) {
            t.hyper = t.sinceHyper ? 1 : t.hyper + 1;
            t.sinceHyper = 0;
            if (asked && t.hyper > 10) { // (not the buttons of this one)
                t.asked = t.hyper;
                t.askedFor = 0;
            }
        } else {
            t.sinceHyper = std::min(t.sinceHyper + 1, 999);
            if (t.sinceHyper <= 20 && asked) {
                say("delayed hyper: %d frame%s after the end", t.sinceHyper, s(t.sinceHyper));
                t.sinceHyper = 999;
            }
        }
        t.own = own;
        t.other = other;
        t.stun = stun;
        t.reeling = reeling;
        t.held = input;
        t.shown = std::max(t.shown - 1, 0);
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on) {
        const bool scene = *At(naomi, mvsc2::kScene) == mvsc2::kSceneFight;
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.23f}, {0.23f}};
        if (on[kDamage] && scene) {
            // Damage each side takes (its three characters' health), a combo lasting while the game keeps the side
            // in its being-hit state. What is off the red health is gone for good, the rest comes back
            for (int side = 0; side < 2; side++) {
                unsigned health = 0;
                int red = 0;
                bool hit = false;
                for (uint32_t slot = static_cast<uint32_t>(side); slot < 6; slot += 2) {
                    const uint32_t base = mvsc2::kCharacters + slot * mvsc2::kCharacterSize;
                    health += Read<uint16_t>(naomi, base + mvsc2::kHealth);
                    red += Read<uint16_t>(naomi, base + mvsc2::kRedHealth);
                    const uint8_t state = *At(naomi, base + mvsc2::kState);
                    hit = hit || (*At(naomi, base + mvsc2::kActive) && (state == mvsc2::kStateHit || state == mvsc2::kStateThrown));
                }
                g_combos.Frame(side, health, hit, g_wasHit[side], red);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kStunReadout] && scene) {
            // The stun of the character on point: what it has taken, and what stuns it
            for (int side = 0; side < 2; side++) {
                const float y = columns[side].Take(1);
                const uint32_t c = OnStage(naomi, side);
                if (!c) {
                    continue;
                }
                const uint8_t left = *At(naomi, c + mvsc2::kStunLeft);
                char text[32] = "DIZZY";
                if (*At(naomi, c + mvsc2::kMove) != mvsc2::kActDizzy) {
                    if (left >= mvsc2::kStunFull) {
                        continue;
                    }
                    snprintf(text, sizeof(text), "stun %u / %u", mvsc2::kStunFull - left, mvsc2::kStunFull);
                }
                lines.push_back({side == 0 ? 0.03f : 0.97f, y, side == 0 ? -1 : 1, text});
            }
        }
        if (on[kTiming] && scene) {
            for (int side = 0; side < 2; side++) {
                TimingFrame(naomi, side);
                const float y = columns[side].Take(1);
                if (g_timing[static_cast<size_t>(side)].shown) {
                    lines.push_back({side == 0 ? 0.03f : 0.97f, y, side == 0 ? -1 : 1, g_timing[static_cast<size_t>(side)].words.data()});
                }
            }
        }
        if (on[kInputDisplay]) {
            // What each player holds, turned to the way their character on the stage faces
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], FacingLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.30f);
                columns[player].y = y;
                g_inputs.Hud(player, mvsc2::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] && scene));
            }
        } else {
            g_inputs.Clear();
        }
        if (scene && (on[kFrameData] || on[kFrameMeter])) {
            std::vector<HudBox> meter;
            g_frames.Hud(on[kFrameData] != 0, on[kFrameMeter] != 0, lines, meter);
            SetMeterBoxes(std::move(meter));
        }
        if (!MeterBoxes().empty() && (!on[kFrameMeter] || !scene)) {
            SetMeterBoxes({}); // (no meter outside a fight)
        }
        if (on[kFrameLog] && scene) {
            for (int side = 0; side < 2; side++) {
                g_moves.Step(side, g_frames, [&](int n) {
                    const uint32_t c = OnStage(naomi, n);
                    training::MoveLog::Start start;
                    const uint8_t id = *At(naomi, c + mvsc2::kCharacterId);
                    start.character = id < std::size(mvsc2::kCharacterNames) ? mvsc2::kCharacterNames[id] : std::to_string(id);
                    start.input = training::Notation(g_held[n], FacingLeft(naomi, n), mvsc2::kButtonNames);
                    start.air = *At(naomi, c + mvsc2::kStance) == mvsc2::kStanceAir;
                    start.id = Read<uint16_t>(naomi, c + mvsc2::kAnimation);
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

    // The clock and the gauges, and every character's health: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on) {
        if (on[kInfiniteTime]) {
            // (in a training session the clock may run: from 99 again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || *At(naomi, mvsc2::kClock) <= 1) {
                *At(naomi, mvsc2::kClock) = 99;
                *At(naomi, mvsc2::kClockShown) = 99;
            }
        }
        if (on[kInfiniteMeter]) {
            // Both sides' hyper combo gauges kept at the top level
            for (uint32_t side = 0; side < 2; side++) {
                *At(naomi, mvsc2::kGaugeLevel + side) = mvsc2::kGaugeMaxLevel;
            }
        }
        if (!on[kInfiniteHealth]) {
            return;
        }
        // Health (and red health) full again: at once, or once a character has not been hit for a moment; until then it is held
        // above what one hit takes, as nothing in the arcade program stops a knock-out
        constexpr uint16_t kLeast = 100;
        for (uint32_t slot = 0; slot < 6; slot++) {
            const uint32_t base = mvsc2::kCharacters + slot * mvsc2::kCharacterSize;
            if (!*At(naomi, base + mvsc2::kCharacterId) && !*At(naomi, base + mvsc2::kActive)) {
                continue;
            }
            uint16_t health = Read<uint16_t>(naomi, base + mvsc2::kHealth);
            g_sinceHurt[slot] = health < g_healthWas[slot] ? 0 : std::min(g_sinceHurt[slot] + 1, training::kRefillAfter);
            const uint8_t state = *At(naomi, base + mvsc2::kState);
            const bool full = on[kInfiniteHealth] == training::kRefillNow ||
                              (g_sinceHurt[slot] >= training::kRefillAfter && state != mvsc2::kStateHit && state != mvsc2::kStateThrown);
            if (full) {
                health = mvsc2::kFullHealth;
                std::memcpy(At(naomi, base + mvsc2::kRedHealth), &health, 2);
            } else {
                health = std::max(health, kLeast);
                const uint16_t red = std::max(Read<uint16_t>(naomi, base + mvsc2::kRedHealth), health);
                std::memcpy(At(naomi, base + mvsc2::kRedHealth), &red, 2);
            }
            std::memcpy(At(naomi, base + mvsc2::kHealth), &health, 2);
            g_healthWas[slot] = health;
        }
        for (int side = 0; side < 2; side++) {
            unsigned health = 0;
            int red = 0;
            for (uint32_t slot = static_cast<uint32_t>(side); slot < 6; slot += 2) {
                const uint32_t base = mvsc2::kCharacters + slot * mvsc2::kCharacterSize;
                health += Read<uint16_t>(naomi, base + mvsc2::kHealth);
                red += Read<uint16_t>(naomi, base + mvsc2::kRedHealth);
            }
            g_combos.Refilled(side, health, red);
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static training::Carried<training::Frames, std::array<uint32_t, 2>, training::Combos, training::Reversal, bool, bool, uint8_t, std::array<uint16_t, 6>,
                                 std::array<int, 6>, std::array<Timing, 2>, int, bool, training::FightSteps, std::array<bool, 2>, std::array<bool, 2>>
            carried;
        carried.Frame(naomi.frame, g_frames, g_assist, g_combos, g_reversal, g_wasDown, g_rollThisTime, g_computerGiven, g_healthWas, g_sinceHurt,
                      g_timing, g_assistAway, g_secondAssist, g_steps, g_attackedLast, g_guardedLast);
        g_board = &naomi;
        BoardFrame(naomi, on);
        if (on[kUnlockAll] || g_unlocking) {
            UnlockBefore(naomi, on[kUnlockAll] != 0);
        }
        if (training::RoundAgain()) {
            g_frames.Clear();
            g_combos.Clear();
            Two().Afresh();
        }
        // (from "FIGHT" on: the characters coming in play moves too)
        if (*At(naomi, mvsc2::kScene) == mvsc2::kSceneFight && *At(naomi, mvsc2::kRoundStep) >= mvsc2::kRoundFought) {
            g_steps.Take(g_frames, naomi.frame, [&] { return LookAtFrame(naomi); });
        } else {
            g_steps.Clear();
            g_frames.Clear();
        }
        DummyFrame(naomi, on);
        Readouts(naomi, on);
        Refills(naomi, on);
        if (on[kFreePlay]) {
            // Free play: the credits kept topped up (the game shows nine, and either player starts with Start)
            uint8_t &credits = *naomi.RamWrite(mvsc2::kCredits, 1);
            if (credits < 9) {
                credits = 9;
            }
        }
    }
} // namespace


namespace {
    // The boxes of the step the picture on the screen shows
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        UnlockAfter(naomi);
        static const training::Row shown("boxes");
        static ShownBoxes picture(1);
        if (!shown(on)) {
            picture.Clear();
            return;
        }
        std::vector<HudBox> boxes;
        if (*At(naomi, mvsc2::kScene) == mvsc2::kSceneFight) {
            AddBoxes(naomi, on, boxes);
        }
        picture.Frame(naomi, std::move(boxes));
    }
} // namespace

namespace {
    // Training sessions (runtime/session.h)
    uint32_t FirstRecord(int player) {
        return mvsc2::kCharacters + static_cast<uint32_t>(player) * mvsc2::kCharacterSize;
    }
    bool Selecting(Naomi &naomi) {
        return *At(naomi, mvsc2::kScene) == mvsc2::kSceneSelect;
    }
    bool Choosing(Naomi &naomi) {
        return Selecting(naomi);
    }
    bool Chosen(Naomi &naomi, int player) {
        const uint32_t r = FirstRecord(player);
        const bool three = *At(naomi, r + mvsc2::kSelectCount) == 3;
        return player == 0 ? three && *At(naomi, r + mvsc2::kSelectDoing) == mvsc2::kSelectDone : three;
    }
    bool Fighting(Naomi &naomi) {
        const uint8_t step = *At(naomi, mvsc2::kRoundStep);
        return *At(naomi, mvsc2::kScene) == mvsc2::kSceneFight && step == mvsc2::kRoundFought;
    }
    // Online sets (Game::matchResult): a match is one round (a side's three characters all out, or more health left
    // when the clock runs out). Through the fight's steps 0 (none decided yet); at step 5, the round's end, the round
    // record's result (games/mvsc2/src/round.cpp: 0 player 1's side, 1 player 2's, 0xFF a draw)
    int MatchResult(Naomi &naomi) {
        if (*At(naomi, mvsc2::kScene) != mvsc2::kSceneFight) {
            return -1;
        }
        const uint8_t step = *At(naomi, mvsc2::kRoundStep);
        if (step < 5) {
            return 0;
        }
        const uint8_t result = *At(naomi, mvsc2::kRound + mvsc2::kRoundResult);
        return result == 0 ? 1 : result == 1 ? 2 : 3;
    }
    // Both sides people's: both players in, and none of the six characters the computer's (+0x525)
    bool Versus(Naomi &naomi) {
        if ((*At(naomi, mvsc2::kPlayersIn) & 3) != 3) {
            return false;
        }
        for (uint32_t slot = 0; slot < 6; slot++) {
            if (*At(naomi, mvsc2::kCharacters + slot * mvsc2::kCharacterSize + mvsc2::kIsComputer)) {
                return false;
            }
        }
        return true;
    }
    // The players where the round began or in a corner, sides swapped or not, and the camera with them (mvsc2.h)
    void Place(Naomi &naomi, int where, bool swapped) {
        const uint32_t c[2] = {OnStage(naomi, 0), OnStage(naomi, 1)};
        if (!c[0] || !c[1]) {
            return;
        }
        float x[2] = {Read<float>(naomi, c[0] + mvsc2::kXPos), Read<float>(naomi, c[1] + mvsc2::kXPos)};
        if (where) {
            const float side = where == 1 ? -1.0f : 1.0f;
            const float limit = Read<float>(naomi, mvsc2::kCameraLimit);
            const float camera = side * limit;
            x[0] = side * (limit + mvsc2::kWallPastCamera - (where == 1 ? 0.0f : mvsc2::kCornerApart));
            x[1] = side * (limit + mvsc2::kWallPastCamera - (where == 1 ? mvsc2::kCornerApart : 0.0f));
            for (uint32_t copy : mvsc2::kCameraCopies) {
                std::memcpy(At(naomi, copy), &camera, 4);
            }
            const float left = camera - mvsc2::kCameraHalfWidth, right = camera + mvsc2::kCameraHalfWidth;
            std::memcpy(At(naomi, mvsc2::kCameraLeftEdge), &left, 4);
            std::memcpy(At(naomi, mvsc2::kCameraRightEdge), &right, 4);
        }
        if (swapped) {
            std::swap(x[0], x[1]);
        }
        std::memcpy(At(naomi, c[0] + mvsc2::kXPos), &x[0], 4);
        std::memcpy(At(naomi, c[1] + mvsc2::kXPos), &x[1], 4);
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = mvsc2::kCredits;
            s.playersIn = mvsc2::kPlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.alwaysOn = {"infinite_health", "infinite_time"};
            s.stage = mvsc2::kStage;
            s.stageNames.assign(std::begin(mvsc2::kStageNames), std::end(mvsc2::kStageNames));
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
             "The combo's hits and damage, and the round's best. Also how much life comes back.",
             0, {}},
            {"stun_readout", session::kPage, "Stun readout",
             "Under each bar: the stun the point character has taken against what stuns it.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.",
             0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard. Assists count from when they come in.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Purple: thrown. Grey: in the air. The strip: orange while a projectile can hit, else the assist.",
             0, {}},
            {"timing_help", session::kPage, "Timing help",
             "How many frames early or late you are: attacks on incoming characters, guard breaks and delayed hypers.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both players' hyper combo gauge kept full.", 0, {}},
            {"join_two", session::kPage, "Player 2 joins",
             "Player 2 joins fights against the computer, so you can use the dummy alone. Tab chooses their team.", 0, {}},
            {"unlock_all", "Cheats", "Unlock everything",
             "Every character and extra colour, without playing up to level 84.",
             recomp::kFeatureEnhanced, {}},
        };
        training::AddDummyRows(g.features, Two().Options());
        g.features.push_back({"dummy_assist", session::kDummyPage, "Calls an assist",
                              "Player 2 calls a partner in whenever it can. Not while recorded or played by the game.",
                              recomp::kFeatureSession, {"Off", "First partner", "Second partner", "Either, at random"}});
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush | training::kBoxThrow,
                             "Blue: where a character can be hit. Red: attacks. Orange: projectiles. Green: bodies. Yellow: throws.");
        // The Board page (BoardSettings' order)
        constexpr const char *kAsSet = "As the board is set";
        g.features.push_back({"board_difficulty", "Board", "Difficulty",
                              "How fast the computer gets better. In training, CPU difficulty sets it. Default: 2.",
                              0, {kAsSet, "1 (easy)", "2", "3", "4", "5", "6", "7", "8 (hard)"}});
        g.features.push_back({"board_damage", "Board", "Damage", "How much each hit takes (DAMAGE LEVEL, low to high). Default: 2.",
                              0, {kAsSet, "1 (low)", "2", "3", "4 (high)"}});
        g.features.push_back({"board_timer_speed", "Board", "Timer speed", "How fast the round's clock counts (TIMER SPEED, slow to fast). Default: 2.",
                              0, {kAsSet, "1 (slow)", "2", "3", "4 (fast)"}});
        g.features.push_back({"board_game_speed", "Board", "Game speed",
                              "Players pick: normal or turbo is chosen at the select. Default: players pick.",
                              0, {kAsSet, "Players pick", "Normal", "Turbo"}});
        g.features.push_back({"board_continue", "Board", "Continue", "Whether a game over can be continued (off in an event).", 0, {kAsSet, "Off", "On"}});
        g.features.push_back({"board_join_in", "Board", "Join-in", "Whether a second player can join a game against the computer.", 0,
                              {kAsSet, "On", "Off"}});
        g.features.push_back({"board_event", "Board", "Event",
                              "Event mode: both players start a match together, no continue, no score or name entry.", 0, {kAsSet, "Off", "On"}});
        g.pictureWaits = g.listsWait = true;
        g.lagFrames = 4; // (docs/LATENCY.md)
        g.beforeFrame = BeforeFrame;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.session = &Session();
        g.model = &mvsc2::Viewer();
        g.colours = &mvsc2::Colours();
        g.rewrites = RoundRewrites();
        g.onBoard = OnBoard;
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            for (uint32_t slot = static_cast<uint32_t>(side); slot < 6; slot += 2) {
                *At(naomi, mvsc2::kCharacters + slot * mvsc2::kCharacterSize + mvsc2::kIsComputer) = 0;
            }
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
