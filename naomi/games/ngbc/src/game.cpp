// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// NeoGeo Battle Coliseum: the game's features (games/ngbc/PROGRESS.md), from what ngbc.h knows of its RAM: free play,
// straight to the title, and the training mode (a session of two players' match, the clock, the health and the gauges
// kept, an input display, a combo readout, the dummy)
#include "ngbc.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

namespace naomicomp {

namespace {
    namespace nb = ngbc;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kStraightToTitle, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kPowerRefills,
        kAssaultReady, kGuardRefills, kGuardGauge, kFrameData, kFrameLog, kFrameMeter, kHidden, kBoardLanguage,
        kBoardDifficulty, kBoardPlayTime, kBoardVersusLimit, kBoardContinue, kBoardContinueService, kBoardHowTo, kBoardBlood
    };

    // (a press afresh every four frames: two on, two off)
    constexpr bool Tapped(int frame) {
        return (frame - 1) % 4 < 2;
    }
    training::DummyOptions Options() {
        training::DummyOptions o;
        o.stuns = false; // (nobody is ever dizzy in this game: ngbc.h)
        // (the how-to-play screens' "GC STEP" and "GC CHANGE")
        o.guardActions = {
            {"Step", [](int frame, uint16_t towards, uint16_t) { return Tapped(frame) ? towards : uint16_t{0}; }},
            {"Change", [](int frame, uint16_t, uint16_t) { return Tapped(frame) ? nb::kE : uint16_t{0}; }}};
        o.guardActionsWords = "What player 2 does after guarding. Change tags its partner in. Costs power: turn on Gauge refills.";
        o.throwTech = [](int frame, uint16_t, uint16_t) { return Tapped(frame) ? static_cast<uint16_t>(nb::kC | nb::kD) : uint16_t{0}; };
        o.throwTechWords = "Whether player 2 escapes your throws. At random: half the time.";
        o.getUp = {"As the game has it", "Recovery roll", "At random"};
        o.getUpWords = "How player 2 gets up. Recovery roll: rolls away on landing, where the game allows it.";
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Reversal g_reversal;
    training::Frames g_frames;
    training::MoveLog g_moves;
    std::array<int, 2> g_healthBefore{}; // (the fighting member's health the frame before: a drop is a hit)
    std::array<int, 2> g_sinceHurt{};    // (Health refills: frames since each side was last hit)
    std::array<bool, 2> g_wasHit{};
    std::array<int, 2> g_wasMember{};    // (who was fighting the frame before: a tag is no hit)
    int g_tested = 0;   // (how many objects the game tested for hits in the last frame: AtTestedDone)
    bool g_wasFalling = false, g_rolls = false; // (the dummy knocked down, and to roll as it lands)
    int g_guardFor = 0; // (the frames something of player 1's may still be coming for)
    constexpr int kReversalButtons[4] = {1, 2, 4, 5}; // (A, C, B, D: light and strong punch, light and strong kick)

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
    uint8_t Byte(Naomi &naomi, uint32_t address) {
        return Read<uint8_t>(naomi, address);
    }

    bool InScene(Naomi &naomi, uint8_t scene) {
        return Byte(naomi, nb::kKind) == nb::kKindGame && Byte(naomi, nb::kScene) == scene;
    }
    uint8_t Result(Naomi &naomi, int side) {
        return Byte(naomi, nb::Team(side) + nb::kResult);
    }
    // The match is being fought: the players have their controls, there is time left and neither team has won
    bool Fighting(Naomi &naomi) {
        return InScene(naomi, nb::kSceneMatch) && Read<uint32_t>(naomi, nb::Team(0) + nb::kTasks + 4) != 0 &&
               Read<uint32_t>(naomi, nb::Team(1) + nb::kTasks + 4) != 0 && Result(naomi, 0) == 0 && Result(naomi, 1) == 0 &&
               (Read<uint16_t>(naomi, nb::kClockSeconds) != 0 || Read<uint16_t>(naomi, nb::kClockFrames) != 0);
    }
    // The member of a side's team that is fighting (0 or 1), its record and its object (0: none)
    int Member(Naomi &naomi, int side) {
        return std::min<int>(Byte(naomi, nb::Team(side) + nb::kOrder), nb::kMembersEach - 1);
    }
    uint32_t MemberRecord(int side, int member) {
        return nb::Team(side) + nb::kMembers + static_cast<uint32_t>(member) * nb::kMemberSize;
    }
    uint32_t ObjectOf(Naomi &naomi, int side, int member) {
        const uint32_t task = Read<uint32_t>(naomi, nb::Team(side) + nb::kTasks + 4 * static_cast<uint32_t>(member));
        const uint32_t object = (task >> 24) == 0x8C ? Read<uint32_t>(naomi, task + nb::kTaskObject) : 0;
        return (object >> 24) == 0x8C ? object : 0;
    }
    uint32_t Object(Naomi &naomi, int side) {
        return ObjectOf(naomi, side, Member(naomi, side));
    }
    int Health(Naomi &naomi, int side) {
        return std::max<int>(Read<int16_t>(naomi, MemberRecord(side, Member(naomi, side)) + nb::kHealth), 0);
    }
    // How far that health can come back while the member waits (its red part)
    int HealthRed(Naomi &naomi, int side) {
        return std::max<int>(Read<int16_t>(naomi, MemberRecord(side, Member(naomi, side)) + nb::kHealthRed), 0);
    }
    int Across(Naomi &naomi, int side) {
        const uint32_t object = Object(naomi, side);
        return object ? Read<int16_t>(naomi, object + nb::kAcross) : 0;
    }
    // Which way a player looks: left when it stands right of the other
    bool LooksLeft(Naomi &naomi, int side) {
        const int me = Across(naomi, side), other = Across(naomi, 1 - side);
        return me == other ? side == 1 : me > other;
    }

    bool Thrown(uint16_t condition) {
        return condition >= nb::kConditionThrown && condition <= nb::kConditionThrownLast;
    }

    training::Frames::Doing Doing(Naomi &naomi, int side) {
        using Frames = training::Frames;
        const uint32_t object = Object(naomi, side);
        if (!object) {
            return Frames::kFree;
        }
        const uint32_t one = Read<uint32_t>(naomi, object + nb::kStatus1), two = Read<uint32_t>(naomi, object + nb::kStatus2);
        const uint16_t condition = Read<uint16_t>(naomi, object + nb::kCondition);
        if (two & nb::kHit) {
            return Thrown(condition) ? Frames::kHeld : Frames::kHitStun;
        }
        if (two & nb::kGuardHit) {
            return Frames::kGuardStun;
        }
        if ((one & nb::kAttacking) || condition >= nb::kConditionShift || condition == nb::kConditionRoll || condition == nb::kConditionRollBack) {
            return Frames::kStartup;
        }
        return (one & nb::kInAir) ? Frames::kAir : Frames::kFree;
    }

    bool Versus(Naomi &naomi) {
        return Byte(naomi, nb::Team(0) + nb::kPlayedBy) == nb::kPerson && Byte(naomi, nb::Team(1) + nb::kPlayedBy) == nb::kPerson;
    }

    // Each of an object's boxes there now: its kind and its edges, across the stage and down it
    template <typename Each>
    void ForBoxes(Naomi &naomi, uint32_t object, Each each) {
        const uint8_t there = Byte(naomi, object + nb::kBoxesThere);
        const float wide = Read<float>(naomi, object + nb::kScaleAcross), high = Read<float>(naomi, object + nb::kScaleUp);
        const uint8_t flags = Byte(naomi, object + nb::kFlags);
        const bool right = (flags & nb::kLooksRight) != 0, over = (flags & nb::kUpsideDown) != 0;
        for (int n = 0; n < nb::kBoxesMost; n++) {
            if (!(there >> n & 1)) {
                continue;
            }
            const uint32_t box = object + nb::kBoxes + static_cast<uint32_t>(n) * nb::kBoxSize;
            const float across = static_cast<float>(Read<int16_t>(naomi, box + nb::kBoxAcross)) * wide, up = static_cast<float>(Read<int16_t>(naomi, box + nb::kBoxUp)) * high;
            const float x = static_cast<float>(Read<int16_t>(naomi, object + nb::kAcross)) + (right ? across : -across);
            const float y = static_cast<float>(Read<int16_t>(naomi, object + nb::kDown)) + (over ? up : -up);
            const float halfWide = static_cast<float>(Byte(naomi, box + nb::kBoxHalfWide)) * wide;
            const float halfHigh = static_cast<float>(Byte(naomi, box + nb::kBoxHalfHigh)) * high;
            each(Byte(naomi, box + nb::kBoxKind), x - halfWide, y - halfHigh, x + halfWide, y + halfHigh);
        }
    }
    // The objects the game tests for hits (ngbc.h), each with whether it is a fighter
    template <typename Each>
    void ForTested(Naomi &naomi, Each each) {
        for (int n = 0; n < std::min(g_tested, nb::kTestedMost); n++) {
            const uint32_t object = Read<uint32_t>(naomi, nb::kTested + 8 * static_cast<uint32_t>(n));
            if ((object >> 24) != 0x8C) {
                continue;
            }
            bool fighter = false;
            for (int member = 0; member < 2 * nb::kMembersEach; member++) {
                fighter = fighter || ObjectOf(naomi, member / nb::kMembersEach, member % nb::kMembersEach) == object;
            }
            each(object, fighter);
        }
    }
    // The game's list of them as it is done with it, before it counts them away (nothing of the game's changed)
    bool AtTestedDone(SH4 &, void *context) {
        g_tested = Read<uint16_t>(*static_cast<Naomi *>(context), nb::kTestedCount);
        return false;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(nb::kTestedDone, AtTestedDone, &naomi);
        nb::OnBoardColours(naomi);
    }
    bool AttackOut(Naomi &naomi, uint32_t object) {
        bool out = false;
        ForBoxes(naomi, object, [&](uint8_t kind, float, float, float, float) { out = out || kind >= nb::kKindAttack; });
        return out;
    }
    // Frame data: what both sides' fighters did in the last frame
    void FramesFrame(Naomi &naomi) {
        bool busy[2], active[2], stunned[2], hit[2], frozen[2], air[2], held[2];
        for (int side = 0; side < 2; side++) {
            const uint32_t object = Object(naomi, side);
            const uint32_t one = object ? Read<uint32_t>(naomi, object + nb::kStatus1) : 0;
            const uint32_t two = object ? Read<uint32_t>(naomi, object + nb::kStatus2) : 0;
            const uint16_t condition = object ? Read<uint16_t>(naomi, object + nb::kCondition) : 0;
            hit[side] = (two & nb::kHit) != 0;
            held[side] = hit[side] && Thrown(condition);
            stunned[side] = hit[side] || (two & nb::kGuardHit);
            frozen[side] = (two & nb::kFrozen) != 0;
            busy[side] = !stunned[side] && ((one & nb::kAttacking) || condition >= nb::kConditionShift || condition == nb::kConditionRoll ||
                                            condition == nb::kConditionRollBack);
            active[side] = busy[side] && AttackOut(naomi, object);
            air[side] = !busy[side] && (one & nb::kInAir);
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }

    // How a fighter's attack has to be guarded (ngbc.h): the one out now, else the one its next frame brings
    uint8_t AttackGuard(Naomi &naomi, uint32_t object) {
        constexpr uint8_t kHow = nb::kGuardLow | nb::kGuardHigh;
        if (!object) {
            return 0;
        }
        const uint8_t now = Byte(naomi, object + nb::kAttackGuard) & kHow;
        if (now) {
            return now;
        }
        const uint32_t place = Byte(naomi, nb::kFilePlaces + Read<uint16_t>(naomi, object + nb::kCharacterOf));
        const uint32_t file = Read<uint32_t>(naomi, nb::kFiles + place * nb::kFileSize);
        return (file >> 24) == 0x8C ? Byte(naomi, file + Read<uint32_t>(naomi, object + nb::kNextFrame) + nb::kFrameGuard) & kHow : 0;
    }

    // "Played by the game": the game's own computer player on player 2's fighters for as long as the row says so, and its
    // levels held where "CPU difficulty" has them (the game's own put back after)
    std::array<int, 2> g_ownLevels{-1, -1};
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row level("dummy_cpu_level");
        const bool computer = Two().Does(on) == training::kPlayedByGame && Versus(naomi);
        if (Versus(naomi)) {
            for (int member = 0; member < nb::kMembersEach; member++) {
                const uint32_t object = ObjectOf(naomi, 1, member);
                if (object && Byte(naomi, object + nb::kWorkedBy) == (computer ? nb::kByPad : nb::kByComputer)) {
                    Write<uint8_t>(naomi, object + nb::kWorkedBy, computer ? nb::kByComputer : nb::kByPad);
                }
            }
        }
        constexpr uint32_t kLevels[2] = {nb::kGameLevel, nb::kStageLevel};
        const int chosen = computer ? level(on) : 0;
        for (int n = 0; n < 2; n++) {
            if (chosen) {
                if (g_ownLevels[n] < 0) {
                    g_ownLevels[n] = Byte(naomi, kLevels[n]);
                }
                Write<uint8_t>(naomi, kLevels[n], static_cast<uint8_t>(std::min(chosen, 8) - 1));
            } else if (g_ownLevels[n] >= 0) {
                Write<uint8_t>(naomi, kLevels[n], static_cast<uint8_t>(g_ownLevels[n]));
                g_ownLevels[n] = -1;
            }
        }
    }

    // Player 2's side in a match: the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row guards("dummy_guard"), button("reversal"), getsUp("dummy_recovery");
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        if (fight) {
            const uint32_t two = Object(naomi, 1);
            uint32_t one = Object(naomi, 0), status = one ? Read<uint32_t>(naomi, one + nb::kStatus1) : 0;
            if (!(status & nb::kAttacking)) {
                // (in a double assault, and as a tag brings the other in with an attack: the partner's)
                const uint32_t partner = ObjectOf(naomi, 0, 1 - Member(naomi, 0));
                const uint32_t partners = partner ? Read<uint32_t>(naomi, partner + nb::kStatus1) : 0;
                if (partners & nb::kAttacking) {
                    one = partner;
                    status = partners;
                }
            }
            view.doing = Doing(naomi, 1);
            view.onRight = !LooksLeft(naomi, 0);
            view.x = static_cast<float>(Across(naomi, 1));
            view.move = two ? Read<uint16_t>(naomi, two + nb::kActionNumber) : -1;
            view.y = two ? static_cast<float>(Read<int16_t>(naomi, two + nb::kDown)) : 0.0f;
            // (from the frame player 1's attack begins to a moment after it ends, and while something thrown is out)
            bool thrown = false;
            uint8_t thrownHow = 0;
            if (guards(on)) {
                ForTested(naomi, [&](uint32_t object, bool fighter) {
                    if (!fighter && AttackOut(naomi, object)) {
                        thrown = true;
                        thrownHow |= Byte(naomi, object + nb::kAttackGuard) & (nb::kGuardLow | nb::kGuardHigh);
                    }
                });
            }
            g_guardFor = (status & nb::kAttacking) || thrown ? 6 : std::max(g_guardFor - 1, 0);
            view.attackInRange = guards(on) && g_guardFor > 0;
            // (as the attack needs, known a frame of its animation ahead; until then an attack from the air is guarded
            // standing, the others crouching)
            // (something thrown, with its thrower's attack over, as it needs itself)
            const bool alone = thrown && !(status & nb::kAttacking);
            const uint8_t how = alone ? thrownHow : AttackGuard(naomi, one);
            view.guardStanding = (how & nb::kGuardHigh) || (!alone && !(how & nb::kGuardLow) && (status & nb::kInAir));
        }
        const uint32_t dummy = fight ? Object(naomi, 1) : 0;
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (!fight) {
            return;
        }
        ComputerFrame(naomi, on);
        // Knocked down: A and B together, pressed afresh every four frames while it falls, until it lands
        const bool falling = dummy && (Read<uint32_t>(naomi, dummy + nb::kStatus2) & nb::kHit) && (Read<uint32_t>(naomi, dummy + nb::kStatus1) & nb::kInAir);
        if (falling && !g_wasFalling) {
            g_rolls = getsUp(on) == 1 || (getsUp(on) == 2 && Two().OneInTwo());
        }
        g_wasFalling = falling;
        if (falling && getsUp(on) && g_rolls) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | (naomi.frame % 4 < 2 ? nb::kA | nb::kB : 0));
        }
        // An answer with a button, as its stun ends
        if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), !view.onRight, kReversalButtons)) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
        }
    }

    const char *CharacterName(uint16_t number) {
        return number < std::size(nb::kCharacterNames) ? nb::kCharacterNames[number] : "?";
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on, bool fight) {
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.25f}, {0.25f}};
        if (on[kDamage] && fight) {
            for (int side = 0; side < 2; side++) {
                const training::Frames::Doing doing = Doing(naomi, side);
                const bool hit = doing == training::Frames::kHitStun || doing == training::Frames::kHeld;
                g_combos.Frame(side, static_cast<unsigned>(Health(naomi, side)), hit, g_wasHit[side], HealthRed(naomi, side));
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kGuardGauge] && fight) {
            // What is left of each side's guard (crushed at 0), from its member's record
            for (int side = 0; side < 2; side++) {
                char text[24];
                snprintf(text, sizeof(text), "guard %d / %d", std::max<int>(Read<int16_t>(naomi, MemberRecord(side, Member(naomi, side)) + nb::kGuard), 0), nb::kFull);
                lines.push_back({side == 0 ? 0.03f : 0.97f, columns[side].Take(1), side == 0 ? -1 : 1, text});
            }
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], fight && LooksLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, nb::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] != 0));
            }
        } else {
            g_inputs.Clear();
        }
        if ((on[kFrameData] || on[kFrameMeter]) && fight) {
            std::vector<HudBox> meter;
            g_frames.Hud(on[kFrameData] != 0, on[kFrameMeter] != 0, lines, meter);
            SetMeterBoxes(std::move(meter));
        }
        if (!MeterBoxes().empty() && (!on[kFrameMeter] || !fight)) {
            SetMeterBoxes({});
        }
        if (on[kFrameLog] && fight) {
            for (int side = 0; side < 2; side++) {
                g_moves.Step(side, g_frames, [&](int n) {
                    training::MoveLog::Start start;
                    const uint32_t object = Object(naomi, n);
                    start.character = CharacterName(object ? Read<uint16_t>(naomi, object + nb::kCharacterOf) : 0xFFFF);
                    start.input = training::Notation(naomi.mie.inputs.player[n], LooksLeft(naomi, n), nb::kButtonNames);
                    start.air = object && (Read<uint32_t>(naomi, object + nb::kStatus1) & nb::kInAir);
                    start.id = object ? Read<uint16_t>(naomi, object + nb::kActionNumber) : 0;
                    return start;
                });
            }
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }

    // The clock, the health and the gauges: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on, bool fight) {
        if (!fight) {
            return;
        }
        if (on[kInfiniteTime]) {
            // (in a training session the clock may run: from its start again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs) {
                Write<uint16_t>(naomi, nb::kClockFrames, Read<uint16_t>(naomi, nb::kClockSecond));
            } else if (Read<uint16_t>(naomi, nb::kClockSeconds) <= 1) {
                Write<uint16_t>(naomi, nb::kClockSeconds, nb::kClockVersus);
            }
        }
        for (int side = 0; side < 2; side++) {
            if (on[kInfiniteHealth]) {
                // Health full again at once, or once a side has not been hit for a moment; until then it is held above
                // what a hit takes, so that nobody is knocked out. The members waiting are kept full
                constexpr int16_t kLeast = 120;
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
                const int fighting = Member(naomi, side);
                for (int member = 0; member < nb::kMembersEach; member++) {
                    const uint32_t at = MemberRecord(side, member);
                    const int16_t health = Read<int16_t>(naomi, at + nb::kHealth);
                    const int16_t to = full || member != fighting ? nb::kFull : std::max(health, kLeast);
                    Write<int16_t>(naomi, at + nb::kHealth, to);
                    Write<int16_t>(naomi, at + nb::kHealthRed, std::max(Read<int16_t>(naomi, at + nb::kHealthRed), to));
                }
                g_combos.Refilled(side, static_cast<unsigned>(Health(naomi, side)), HealthRed(naomi, side));
            }
            if (on[kPowerRefills]) {
                Write<uint32_t>(naomi, nb::Team(side) + nb::kPower, nb::kPowerFull);
            }
            if (on[kAssaultReady]) {
                Write<uint16_t>(naomi, nb::Team(side) + nb::kAssaultWait, 0);
                for (uint32_t member = 0; member < nb::kMembersEach; member++) {
                    Write<uint16_t>(naomi, nb::Team(side) + nb::kMayAssault + 2 * member, 1);
                }
            }
            if (on[kGuardRefills]) {
                Write<int16_t>(naomi, MemberRecord(side, Member(naomi, side)) + nb::kGuard, nb::kFull);
            }
            g_healthBefore[side] = Health(naomi, side);
        }
    }

    // Hidden characters: out of the lists of those each player cannot choose while the cheat is on, and the board's own
    // put back after
    std::array<uint64_t, 2> g_ownLocked{};
    void LockedCharacters(Naomi &naomi, bool all) {
        for (uint32_t player = 0; player < 2; player++) {
            const uint32_t at = nb::kLocked + player * nb::kLockedSize;
            const uint64_t locked = Read<uint64_t>(naomi, at);
            if (all) {
                g_ownLocked[player] |= locked & nb::kHiddenCharacters;
                Write<uint64_t>(naomi, at, locked & ~nb::kHiddenCharacters);
            } else if (g_ownLocked[player]) {
                Write<uint64_t>(naomi, at, locked | g_ownLocked[player]);
                g_ownLocked[player] = 0;
            }
        }
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy while it
    // runs (ngbc.h); the board's saved settings and what its test menu shows are not changed, and the board's own is put
    // back when "As the board is set" is chosen again
    struct BoardSetting {
        Feature row;
        uint32_t at;
        uint8_t bit; // (a switch of a byte's: On, Off; 0: a number, the choice's place after the first)
    };
    constexpr BoardSetting kBoardSettings[] = {
        {kBoardLanguage, nb::kSetLanguage, 0},           {kBoardDifficulty, nb::kSetDifficulty, 0},
        {kBoardPlayTime, nb::kSetPlayTime, 0},           {kBoardVersusLimit, nb::kSetVersusLimit, 0},
        {kBoardContinue, nb::kSetSwitches, nb::kSwitchContinue}, {kBoardContinueService, nb::kSetSwitches, nb::kSwitchContinueService},
        {kBoardHowTo, nb::kSetSwitches, nb::kSwitchHowTo},       {kBoardBlood, nb::kSetSwitches, nb::kSwitchBlood},
    };
    constexpr size_t kPlayTimeRow = 2;
    static_assert(kBoardSettings[kPlayTimeRow].row == kBoardPlayTime);
    std::array<int, std::size(kBoardSettings)> g_own = [] {
        std::array<int, std::size(kBoardSettings)> own;
        own.fill(-1);
        return own;
    }();
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (!Byte(naomi, nb::kStarted)) {
            return; // (the game has not read them yet)
        }
        const bool ownTime = !on[kBoardPlayTime] && g_own[kPlayTimeRow] < 0;
        for (size_t n = 0; n < std::size(kBoardSettings); n++) {
            const BoardSetting &setting = kBoardSettings[n];
            const uint8_t now = Byte(naomi, setting.at), mask = setting.bit ? setting.bit : 0xFF;
            const int choice = on[setting.row];
            if (choice > 0) {
                if (g_own[n] < 0) {
                    g_own[n] = now & mask;
                }
                const uint8_t want = setting.bit ? (choice == 1 ? setting.bit : 0) : static_cast<uint8_t>(choice - 1);
                Write<uint8_t>(naomi, setting.at, static_cast<uint8_t>((now & ~mask) | want));
            } else if (g_own[n] >= 0) {
                Write<uint8_t>(naomi, setting.at, static_cast<uint8_t>((now & ~mask) | g_own[n]));
                g_own[n] = -1;
            }
        }
        // (the game works the clock's second out of PLAY TIME once, as it starts)
        if (!ownTime) {
            Write<uint16_t>(naomi, nb::kClockSecond, nb::kClockSeconds60[std::min<size_t>(Byte(naomi, nb::kSetPlayTime), std::size(nb::kClockSeconds60) - 1)]);
        }
    }

    // The hit boxes, with the picture they belong to (runtime/shown_boxes.h)
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row boxesOn("boxes");
        static ShownBoxes picture(1);
        std::vector<HudBox> boxes;
        if (boxesOn(on) && InScene(naomi, nb::kSceneMatch)) {
            // (in the wide picture the stage is moved over at its ends, and the boxes with it: video_wide_view)
            const float over = naomi.nativeVideo.wideOptions.on ? naomi.nativeVideo.wideRules.Slide(naomi.cpu) : 0.0f;
            float camera[4][4], lens[2];
            for (uint32_t n = 0; n < 16; n++) {
                camera[n / 4][n % 4] = Read<float>(naomi, nb::kCamera + 4 * n);
            }
            lens[0] = Read<float>(naomi, nb::kLens), lens[1] = Read<float>(naomi, nb::kLens + 4);
            ForTested(naomi, [&](uint32_t object, bool fighter) {
                ForBoxes(naomi, object, [&](uint8_t kind, float x0, float y0, float x1, float y1) {
                    const bool body = (kind && kind <= nb::kKindBodyMost) || (kind >= nb::kKindGuarding && kind <= nb::kKindGuardingLast);
                    if (kind < nb::kKindAttack && !(fighter && body)) {
                        return;
                    }
                    // (its corners as the game's camera sees them, and the box about those: they are less than three columns
                    // from upright)
                    HudBox box{1e9f, 1e9f, -1e9f, -1e9f};
                    for (const auto &[x, y] : {std::pair{x0, y0}, std::pair{x1, y0}, std::pair{x0, y1}, std::pair{x1, y1}}) {
                        float seen[3];
                        for (int n = 0; n < 3; n++) {
                            seen[n] = x * camera[0][n] + (y - nb::kCameraRow) * camera[1][n] + nb::kDepth * camera[2][n] + camera[3][n];
                        }
                        if (seen[2] > -1.0f) {
                            return; // (behind the camera: not the match's)
                        }
                        const float u = (320.0f + lens[0] * seen[0] / -seen[2] + over) / 640.0f, v = (240.0f + lens[1] * seen[1] / -seen[2]) / 480.0f;
                        box.left = std::min(box.left, u);
                        box.top = std::min(box.top, v);
                        box.right = std::max(box.right, u);
                        box.bottom = std::max(box.bottom, v);
                    }
                    if (training::StyleBox(on, kind < nb::kKindAttack ? training::kBoxHurt : fighter ? training::kBoxAttack : training::kBoxShot, box)) {
                        boxes.push_back(box);
                    }
                });
            });
        }
        picture.Frame(naomi, std::move(boxes));
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        static training::Carried<training::Frames, training::Combos, training::Reversal, training::InputHistory, std::array<int, 2>, std::array<int, 2>, std::array<bool, 2>, std::array<int, 2>, int, int, std::array<int, 2>, std::array<uint64_t, 2>, bool, bool> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_inputs, g_healthBefore, g_sinceHurt, g_wasHit, g_wasMember, g_guardFor, g_tested, g_ownLevels, g_ownLocked, g_wasFalling, g_rolls);
        const bool fight = Fighting(naomi);
        if (training::RoundAgain()) {
            g_combos.Clear();
            g_reversal.Clear();
            g_frames.Clear();
            g_guardFor = 0;
            Two().Afresh();
        }
        for (int side = 0; side < 2; side++) {
            const int member = Member(naomi, side);
            const bool dropped = member == g_wasMember[side] && Health(naomi, side) < g_healthBefore[side];
            if (member != g_wasMember[side]) {
                g_combos.Refilled(side, static_cast<unsigned>(Health(naomi, side)), HealthRed(naomi, side));
            }
            g_wasMember[side] = member;
            g_sinceHurt[side] = dropped ? 0 : std::min(g_sinceHurt[side] + 1, training::kRefillAfter);
        }
        if (fight) {
            FramesFrame(naomi);
        }
        DummyFrame(naomi, on, fight);
        Readouts(naomi, on, fight);
        Refills(naomi, on, fight);

        // Free play: a coin dropped in the first chute whenever the credits fall under three, through the board's coin
        // switch, so the game counts it as its own. The first takes the attract show to the title. Not while the game
        // starts (it counts those coins only later, all at once). A training session's way there needs them too
        const uint8_t scene = Byte(naomi, nb::kScene), kind = Byte(naomi, nb::kKind);
        if ((on[kFreePlay] || session::Driving()) && (scene == nb::kSceneAttract || kind != 0) &&
            Read<uint16_t>(naomi, nb::kCredits) < 3 && naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        // Straight to the title: the board's wait for a card reader and a network unit (ngbc.h) at its end at once, each of
        // its tries begun long ago
        if (on[kStraightToTitle] && !Byte(naomi, nb::kStarted)) {
            bool waiting = true;
            for (const nb::Call &call : nb::kUnitWait) {
                waiting = waiting && Read<uint32_t>(naomi, call.at) == call.returns;
            }
            if (waiting) {
                Write<uint32_t>(naomi, nb::kUnitWaitBegan, 1);
            }
        }
        // The wide picture stops where this stage does (video_wide_view's ends are the ordinary stages', the camera near). They
        // are given for the view's left edge, and the view is wider as the camera goes back
        if (const int least = Read<int16_t>(naomi, nb::kMiddleLeast), most = Read<int16_t>(naomi, nb::kMiddleMost); least < 0 && most > 0) {
            const int across = std::clamp(Read<int16_t>(naomi, nb::kViewRight) - Read<int16_t>(naomi, nb::kViewLeft), 2 * nb::kViewHalf, 3 * nb::kViewHalf);
            naomi.nativeVideo.wideRules.viewFirst = static_cast<float>(least - nb::kViewHalf - nb::kStagePast);
            naomi.nativeVideo.wideRules.viewLast = static_cast<float>(most + nb::kViewHalf + nb::kStagePast - across);
        }
        BoardFrame(naomi, on);
        LockedCharacters(naomi, on[kHidden] != 0);
        if (session::On()) {
            // A training session: the how-to-play screens passed on the way
            if (session::Driving() && kind == nb::kKindGame && scene != nb::kSceneSelect && Byte(naomi, nb::kPlayerIn) && Byte(naomi, nb::kPlayerIn + 1)) {
                naomi.mie.inputs.player[0] = naomi.frame % 16 < 6 ? nb::kA : 0;
            }
        }
        // No hurry on a session's choice screens (one player chooses for both sides): the developers' switch for their clocks
        const uint32_t switches = Read<uint32_t>(naomi, nb::kSwitches);
        const bool still = session::On() && (InScene(naomi, nb::kSceneSelect) || InScene(naomi, nb::kSceneOrder));
        Write<uint32_t>(naomi, nb::kSwitches, still ? switches | nb::kSwitchTimeStop : switches & ~nb::kSwitchTimeStop);
    }

    // Training sessions (runtime/session.h): the choice screens are the character select (two each), then the order's
    // choice; on each, player 1 chooses for itself and then for player 2
    uint8_t PlayersIn(Naomi &naomi) {
        if (Byte(naomi, nb::kKind) != nb::kKindGame) {
            return 0;
        }
        return static_cast<uint8_t>((Byte(naomi, nb::kPlayerIn) ? 1 : 0) | (Byte(naomi, nb::kPlayerIn + 1) ? 2 : 0));
    }
    bool Selecting(Naomi &naomi) {
        return InScene(naomi, nb::kSceneSelect) || InScene(naomi, nb::kSceneOrder);
    }
    bool Choosing(Naomi &naomi) {
        return InScene(naomi, nb::kSceneSelect);
    }
    bool Chosen(Naomi &naomi, int player) {
        if (InScene(naomi, nb::kSceneSelect)) {
            return Byte(naomi, nb::Team(player) + nb::kChosen) >= nb::kMembersEach;
        }
        return (Read<uint32_t>(naomi, nb::kOrdersChosen) >> player & 1) != 0;
    }
    // Start over's places: in the middle as a match begins, or in a corner a step apart
    void Place(Naomi &naomi, int where, bool swapped) {
        constexpr int kApart = 110;
        const int middle = where ? Read<int16_t>(naomi, where == 1 ? nb::kMiddleLeast : nb::kMiddleMost) : 0, side = nb::kViewHalf - nb::kLimitInside;
        const int left = where == 1 ? middle - side : where == 2 ? middle + side - kApart : -160;
        const int right = where ? left + kApart : 160;
        Write<int16_t>(naomi, nb::kViewMiddle, static_cast<int16_t>(middle));
        Write<int16_t>(naomi, nb::kViewLeft, static_cast<int16_t>(middle - nb::kViewHalf));
        Write<int16_t>(naomi, nb::kViewRight, static_cast<int16_t>(middle + nb::kViewHalf));
        Write<int16_t>(naomi, nb::kLimitLeft, static_cast<int16_t>(middle - side));
        Write<int16_t>(naomi, nb::kLimitRight, static_cast<int16_t>(middle + side));
        for (int player = 0; player < 2; player++) {
            const uint32_t object = Object(naomi, player);
            if (!object) {
                continue;
            }
            const auto x = static_cast<int16_t>((player == 0) != swapped ? left : right);
            Write<int16_t>(naomi, object + nb::kAcross, x);
            Write<uint32_t>(naomi, object + nb::kAcrossFine, static_cast<uint32_t>(x) << 16);
            for (const uint32_t copy : nb::kAcrossCopies) {
                Write<int16_t>(naomi, object + copy, x);
            }
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.playersInNow = PlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.stage = nb::kStage;
            s.stageNames.assign(std::begin(nb::kStageNames), std::end(nb::kStageNames));
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    // Online sets: a match's result, from the sides' records while its scene is on
    int MatchResult(Naomi &naomi) {
        if (!InScene(naomi, nb::kSceneMatch) || Result(naomi, 0) == 0xFF || Result(naomi, 1) == 0xFF) {
            return -1;
        }
        const bool one = Result(naomi, 0) == nb::kResultWon, two = Result(naomi, 1) == nb::kResultWon;
        // (a tie: nobody has won, and the match goes)
        return one ? (two ? 3 : 1) : two ? 2 : Byte(naomi, nb::kLeaving) == 2 ? 3 : 0;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play",
             "No coins needed: just press Start. Skips the attract show.",
             recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the 15-second search for a card reader and network at start-up. Off: as the board does.",
             recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time",
             "The match's clock stands still. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the match's best. Also how much life comes back while the partner fights. A full bar is 224.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. A and C punch, B and D kick, E tag.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both teams' power gauge kept at its most (three stocks).", 0, {}},
            {"assault_ready", session::kPage, "Double assault ready",
             "Double assault is always ready. Off: twenty seconds after each tag.", 0, {}},
            {"guard_refill", session::kPage, "Infinite guard gauge", "Both players' guard gauge kept full, so nobody's guard is crushed.", 0, {}},
            {"guard_gauge", session::kPage, "Guard gauge", "What is left of each side's guard gauge (crushed at 0).", 0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Grey: in the air.",
             0, {}},
            {"hidden_characters", "Cheats", "Hidden characters",
             "Bottom row: Athena, Neo-Dio and Mars People. Past the other rows: Shishioh, Mizuchi and Goodman. From the next select.",
             0, {}},
            {"board_language", "Board", "Language",
             "The language of the how-to-play screens and between matches. Default: Japanese.",
             0, {"As the board is set", "Japanese", "English", "Spanish"}},
            {"board_difficulty", "Board", "Difficulty", "DIFFICULTY in the game's test menu. Default: Normal. From the next game.", 0,
             {"As the board is set", "Beginner", "Very easy", "Easy", "Normal", "Hard", "Very hard", "Hardest"}},
            {"board_play_time", "Board", "Play time", "PLAY TIME: how fast the match's clock runs. Default: Normal.", 0,
             {"As the board is set", "Normal", "A little fast", "Fast", "Slow", "A little slow"}},
            {"board_versus_limit", "Board", "Versus limit",
             "Your game against challengers ends after this many wins in a row. Default: no limit.", 0,
             {"As the board is set", "No limit", "10 wins", "20 wins", "30 wins", "1 win"}},
            {"board_continue", "Board", "Continue", "CONTINUE: whether a game can be continued with another credit.", 0,
             {"As the board is set", "On", "Off"}},
            {"board_continue_service", "Board", "Continue service",
             "CONT.SERVICE: after a continue, a choice of help for the next match.", 0, {"As the board is set", "On", "Off"}},
            {"board_how_to_play", "Board", "How to play", "HOW TO PLAY: the screens of moves before the character select.", 0,
             {"As the board is set", "On", "Off"}},
            {"board_blood", "Board", "Blood", "BLOOD: whether hits draw blood.", 0, {"As the board is set", "On", "Off"}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot,
                             "Where fighters can be hit, and where attacks and projectiles land. Throws don't use boxes.");
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        g.model = &nb::Viewer();
        g.colours = &nb::Colours();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            Write<uint8_t>(naomi, nb::Team(side) + nb::kPlayedBy, nb::kPerson);
            Write<uint8_t>(naomi, nb::kPlayerIn + static_cast<uint32_t>(side), 1);
            Write<uint8_t>(naomi, nb::kPlayerInToo + static_cast<uint32_t>(side), 1);
            for (const uint32_t bits : nb::kPlayersInBits) {
                Write<uint8_t>(naomi, bits, static_cast<uint8_t>(Byte(naomi, bits) | 3));
            }
            for (int member = 0; member < nb::kMembersEach; member++) {
                if (const uint32_t object = ObjectOf(naomi, side, member)) {
                    Write<uint8_t>(naomi, object + nb::kWorkedBy, nb::kByPad);
                }
            }
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
