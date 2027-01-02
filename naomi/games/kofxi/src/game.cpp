// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The King of Fighters XI: the game's features (games/kofxi/PROGRESS.md), from what kofxi.h knows of its RAM: free play,
// straight to the title, and the training mode (a session of two players' match, the clock, the health and the gauges
// kept, an input display, a combo readout, the dummy)
#include "kofxi.h"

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
    namespace kf = kofxi;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kStraightToTitle, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kPowerRefills,
        kSkillRefills, kGuardRefills,
        kStunGuard, kFrameData, kFrameLog, kFrameMeter, kHidden, kBoardLanguage, kBoardDifficulty, kBoardPlayTime,
        kBoardVersusLimit, kBoardContinue, kBoardContinueService, kBoardHowTo, kBoardBlood
    };

    uint16_t g_escape = kf::kC; // (the button that gets the dummy out of the throw it is held by, each frame)
    training::DummyOptions Options() {
        training::DummyOptions o;
        o.throwTech = [](int frame, uint16_t, uint16_t) { return frame % 4 < 2 ? g_escape : uint16_t{0}; };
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
        return Byte(naomi, kf::kKind) == kf::kKindGame && Byte(naomi, kf::kScene) == scene;
    }
    uint8_t Result(Naomi &naomi, int side) {
        return Byte(naomi, kf::Team(side) + kf::kResult);
    }
    // A round is being fought: the players have their controls and neither team is beaten
    bool Fighting(Naomi &naomi) {
        return InScene(naomi, kf::kSceneMatch) && Read<uint32_t>(naomi, kf::kFought) != 0 && Result(naomi, 0) == kf::kResultNone &&
               Result(naomi, 1) == kf::kResultNone;
    }
    // The member of a side's team that is fighting (0-2), its record and its object (0: none)
    int Member(Naomi &naomi, int side) {
        return std::min<int>(Byte(naomi, kf::Team(side) + kf::kOrder), kf::kMembersEach - 1);
    }
    uint32_t MemberRecord(int side, int member) {
        return kf::Team(side) + kf::kMembers + static_cast<uint32_t>(member) * kf::kMemberSize;
    }
    uint32_t ObjectOf(Naomi &naomi, int side, int member) {
        const uint32_t task = Read<uint32_t>(naomi, kf::Team(side) + kf::kTasks + 4 * static_cast<uint32_t>(member));
        const uint32_t object = (task >> 24) == 0x8C ? Read<uint32_t>(naomi, task + kf::kTaskObject) : 0;
        return (object >> 24) == 0x8C ? object : 0;
    }
    uint32_t Object(Naomi &naomi, int side) {
        return ObjectOf(naomi, side, Member(naomi, side));
    }
    int Health(Naomi &naomi, int side) {
        return std::max<int>(Read<int16_t>(naomi, MemberRecord(side, Member(naomi, side)) + kf::kHealth), 0);
    }
    int Across(Naomi &naomi, int side) {
        const uint32_t object = Object(naomi, side);
        return object ? Read<int16_t>(naomi, object + kf::kAcross) : 0;
    }
    // Which way a player looks: left when it stands right of the other
    bool LooksLeft(Naomi &naomi, int side) {
        const int me = Across(naomi, side), other = Across(naomi, 1 - side);
        return me == other ? side == 1 : me > other;
    }

    training::Frames::Doing Doing(Naomi &naomi, int side) {
        using Frames = training::Frames;
        const uint32_t object = Object(naomi, side);
        if (!object) {
            return Frames::kFree;
        }
        const uint32_t one = Read<uint32_t>(naomi, object + kf::kStatus1), two = Read<uint32_t>(naomi, object + kf::kStatus2);
        const uint16_t condition = Read<uint16_t>(naomi, object + kf::kCondition);
        if (two & kf::kHit) {
            return condition == kf::kConditionThrownC || condition == kf::kConditionThrownD ? Frames::kHeld : Frames::kHitStun;
        }
        if (two & kf::kGuardHit) {
            return Frames::kGuardStun;
        }
        if ((one & kf::kAttacking) || condition >= kf::kConditionShift || condition == kf::kConditionRoll || condition == kf::kConditionRollBack) {
            return Frames::kStartup;
        }
        return (one & kf::kInAir) ? Frames::kAir : Frames::kFree;
    }

    bool Versus(Naomi &naomi) {
        return Byte(naomi, kf::Team(0) + kf::kPlayedBy) == kf::kPerson && Byte(naomi, kf::Team(1) + kf::kPlayedBy) == kf::kPerson;
    }

    // Each of an object's boxes there now: its kind and its edges, across the stage and down it
    template <typename Each>
    void ForBoxes(Naomi &naomi, uint32_t object, Each each) {
        const uint8_t there = Byte(naomi, object + kf::kBoxesThere);
        const float wide = Read<float>(naomi, object + kf::kScaleAcross), high = Read<float>(naomi, object + kf::kScaleUp);
        const bool right = (Byte(naomi, object + kf::kFlags) & kf::kLooksRight) != 0;
        for (int n = 0; n < kf::kBoxesMost; n++) {
            if (!(there >> n & 1)) {
                continue;
            }
            const uint32_t box = object + kf::kBoxes + static_cast<uint32_t>(n) * kf::kBoxSize;
            const float across = static_cast<float>(Read<int16_t>(naomi, box)) * wide, up = static_cast<float>(Read<int16_t>(naomi, box + 2)) * high;
            const float x = static_cast<float>(Read<int16_t>(naomi, object + kf::kAcross)) + (right ? across : -across);
            const float y = static_cast<float>(Read<int16_t>(naomi, object + kf::kDown)) - up;
            const float halfWide = static_cast<float>(Byte(naomi, box + kf::kBoxHalfWide)) * wide;
            const float halfHigh = static_cast<float>(Byte(naomi, box + kf::kBoxHalfHigh)) * high;
            each(Byte(naomi, box + kf::kBoxKind), x - halfWide, y - halfHigh, x + halfWide, y + halfHigh);
        }
    }
    // The objects the game tests for hits (kofxi.h), each with whether it is a fighter
    template <typename Each>
    void ForTested(Naomi &naomi, Each each) {
        for (int n = 0; n < std::min(g_tested, kf::kTestedMost); n++) {
            const uint32_t object = Read<uint32_t>(naomi, kf::kTested + 8 * static_cast<uint32_t>(n));
            if ((object >> 24) != 0x8C) {
                continue;
            }
            bool fighter = false;
            for (int member = 0; member < 2 * kf::kMembersEach; member++) {
                fighter = fighter || ObjectOf(naomi, member / kf::kMembersEach, member % kf::kMembersEach) == object;
            }
            each(object, fighter);
        }
    }
    // The game's list of them as it is done with it, before it counts them away (nothing of the game's changed)
    bool AtTestedDone(SH4 &, void *context) {
        g_tested = Read<uint16_t>(*static_cast<Naomi *>(context), kf::kTestedCount);
        return false;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(kf::kTestedDone, AtTestedDone, &naomi);
        kf::OnBoardColours(naomi);
    }
    bool AttackOut(Naomi &naomi, uint32_t object) {
        bool out = false;
        ForBoxes(naomi, object, [&](uint8_t kind, float, float, float, float) { out = out || kind >= kf::kKindAttack; });
        return out;
    }
    // Frame data: what both sides' fighters did in the last frame
    void FramesFrame(Naomi &naomi) {
        bool busy[2], active[2], stunned[2], hit[2], frozen[2], air[2], held[2];
        for (int side = 0; side < 2; side++) {
            const uint32_t object = Object(naomi, side);
            const uint32_t one = object ? Read<uint32_t>(naomi, object + kf::kStatus1) : 0;
            const uint32_t two = object ? Read<uint32_t>(naomi, object + kf::kStatus2) : 0;
            const uint16_t condition = object ? Read<uint16_t>(naomi, object + kf::kCondition) : 0;
            hit[side] = (two & kf::kHit) != 0;
            held[side] = hit[side] && (condition == kf::kConditionThrownC || condition == kf::kConditionThrownD);
            stunned[side] = hit[side] || (two & kf::kGuardHit);
            frozen[side] = (two & kf::kFrozen) != 0;
            busy[side] = !stunned[side] && ((one & kf::kAttacking) || condition >= kf::kConditionShift || condition == kf::kConditionRoll ||
                                            condition == kf::kConditionRollBack);
            active[side] = busy[side] && AttackOut(naomi, object);
            air[side] = !busy[side] && (one & kf::kInAir);
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }

    // How a fighter's attack has to be guarded (kofxi.h): the one out now, else the one its next frame brings
    uint8_t AttackGuard(Naomi &naomi, uint32_t object) {
        constexpr uint8_t kHow = kf::kGuardLow | kf::kGuardHigh;
        if (!object) {
            return 0;
        }
        const uint8_t now = Byte(naomi, object + kf::kAttackGuard) & kHow;
        if (now) {
            return now;
        }
        const uint32_t place = Byte(naomi, kf::kFilePlaces + Read<uint16_t>(naomi, object + kf::kCharacterOf));
        const uint32_t file = Read<uint32_t>(naomi, kf::kFiles + place * kf::kFileSize);
        return (file >> 24) == 0x8C ? Byte(naomi, file + Read<uint32_t>(naomi, object + kf::kNextFrame) + kf::kFrameGuard) & kHow : 0;
    }

    // "Played by the game": the game's own computer player on player 2's fighters for as long as the row says so, and its
    // levels held where "CPU difficulty" has them (the game's own put back after)
    std::array<int, 2> g_ownLevels{-1, -1};
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row level("dummy_cpu_level");
        const bool computer = Two().Does(on) == training::kPlayedByGame && Versus(naomi);
        if (Versus(naomi)) {
            for (int member = 0; member < kf::kMembersEach; member++) {
                const uint32_t object = ObjectOf(naomi, 1, member);
                if (object && Byte(naomi, object + kf::kWorkedBy) == (computer ? kf::kByPad : kf::kByComputer)) {
                    Write<uint8_t>(naomi, object + kf::kWorkedBy, computer ? kf::kByComputer : kf::kByPad);
                }
            }
        }
        constexpr uint32_t kLevels[2] = {kf::kGameLevel, kf::kStageLevel};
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
            const uint32_t one = Object(naomi, 0), two = Object(naomi, 1);
            const uint32_t status = one ? Read<uint32_t>(naomi, one + kf::kStatus1) : 0;
            view.doing = Doing(naomi, 1);
            view.onRight = !LooksLeft(naomi, 0);
            view.x = static_cast<float>(Across(naomi, 1));
            view.stunned = two && Read<uint16_t>(naomi, two + kf::kCondition) == kf::kConditionDizzy;
            view.move = two ? Read<uint16_t>(naomi, two + kf::kActionNumber) : -1;
            view.y = two ? static_cast<float>(Read<int16_t>(naomi, two + kf::kDown)) : 0.0f;
            // (from the frame player 1's attack begins to a moment after it ends, and while something thrown is out)
            bool thrown = false;
            if (guards(on)) {
                ForTested(naomi, [&](uint32_t object, bool fighter) { thrown = thrown || (!fighter && AttackOut(naomi, object)); });
            }
            g_guardFor = (status & kf::kAttacking) || thrown ? 6 : std::max(g_guardFor - 1, 0);
            view.attackInRange = guards(on) && g_guardFor > 0;
            // (as the attack needs, known a frame of its animation ahead; until then an attack from the air is guarded
            // standing, the others crouching)
            const uint8_t how = AttackGuard(naomi, one);
            view.guardStanding = (how & kf::kGuardHigh) || (!(how & kf::kGuardLow) && (status & kf::kInAir));
        }
        const uint32_t dummy = fight ? Object(naomi, 1) : 0;
        g_escape = dummy && Read<uint16_t>(naomi, dummy + kf::kCondition) == kf::kConditionThrownD ? kf::kD : kf::kC;
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (!fight) {
            return;
        }
        ComputerFrame(naomi, on);
        // Knocked down: A and B together, pressed afresh every four frames while it falls, until it lands
        const bool falling = dummy && (Read<uint32_t>(naomi, dummy + kf::kStatus2) & kf::kHit) && (Read<uint32_t>(naomi, dummy + kf::kStatus1) & kf::kInAir);
        if (falling && !g_wasFalling) {
            g_rolls = getsUp(on) == 1 || (getsUp(on) == 2 && Two().OneInTwo());
        }
        g_wasFalling = falling;
        if (falling && getsUp(on) && g_rolls) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | (naomi.frame % 4 < 2 ? kf::kA | kf::kB : 0));
        }
        // An answer with a button, as its stun ends
        if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), !view.onRight, kReversalButtons)) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
        }
    }

    const char *CharacterName(uint16_t number) {
        return number < std::size(kf::kCharacterNames) ? kf::kCharacterNames[number] : "?";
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
                g_combos.Frame(side, static_cast<unsigned>(Health(naomi, side)), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kStunGuard] && fight) {
            // Each side's stun (dizzy at 0) and guard (crushed at 0), from its member's record
            for (int side = 0; side < 2; side++) {
                const uint32_t record = MemberRecord(side, Member(naomi, side));
                char stun[24], guarding[24];
                snprintf(stun, sizeof(stun), "stun %d / %d", kf::kFull - std::max<int>(Read<int16_t>(naomi, record + kf::kStun), 0), kf::kFull);
                snprintf(guarding, sizeof(guarding), "guard %d / %d", std::max<int>(Read<int16_t>(naomi, record + kf::kGuard), 0), kf::kFull);
                for (const char *text : {stun, guarding}) {
                    lines.push_back({side == 0 ? 0.03f : 0.97f, columns[side].Take(1), side == 0 ? -1 : 1, text});
                }
            }
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], fight && LooksLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, kf::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] != 0));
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
                    start.character = CharacterName(object ? Read<uint16_t>(naomi, object + kf::kCharacterOf) : 0xFFFF);
                    start.input = training::Notation(naomi.mie.inputs.player[n], LooksLeft(naomi, n), kf::kButtonNames);
                    start.air = object && (Read<uint32_t>(naomi, object + kf::kStatus1) & kf::kInAir);
                    start.id = object ? Read<uint16_t>(naomi, object + kf::kActionNumber) : 0;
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
            // (in a training session the clock may run: from 99 again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Read<uint16_t>(naomi, kf::kClockSeconds) <= 1) {
                Write<uint16_t>(naomi, kf::kClockSeconds, kf::kClockFull);
                Write<uint16_t>(naomi, kf::kClockFrames, kf::kClockFramesFull);
            }
        }
        for (int side = 0; side < 2; side++) {
            if (on[kInfiniteHealth]) {
                // Health full again at once, or once a side has not been hit for a moment; until then it is held above
                // what a hit takes, so that nobody is knocked out. The members waiting are kept full
                constexpr int16_t kLeast = 60;
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
                const int fighting = Member(naomi, side);
                for (int member = 0; member < kf::kMembersEach; member++) {
                    const uint32_t at = MemberRecord(side, member);
                    const int16_t health = Read<int16_t>(naomi, at + kf::kHealth);
                    const int16_t to = full || member != fighting ? kf::kFull : std::max(health, kLeast);
                    Write<int16_t>(naomi, at + kf::kHealth, to);
                    Write<int16_t>(naomi, at + kf::kHealthRed, std::max(Read<int16_t>(naomi, at + kf::kHealthRed), to));
                }
                g_combos.Refilled(side, static_cast<unsigned>(Health(naomi, side)));
            }
            if (on[kPowerRefills]) {
                Write<uint16_t>(naomi, kf::Team(side) + kf::kPower, kf::kPowerFull);
            }
            if (on[kSkillRefills]) {
                Write<uint16_t>(naomi, kf::Team(side) + kf::kSkill, kf::kSkillFull);
            }
            if (on[kGuardRefills]) {
                Write<int16_t>(naomi, MemberRecord(side, Member(naomi, side)) + kf::kGuard, kf::kFull);
            }
            g_healthBefore[side] = Health(naomi, side);
        }
    }

    // In a training session's order screen, a member's button (A, B or C) pressed again once that member has its place
    // chooses the next one without: one button, pressed three times, takes the team as it was chosen
    void OrderPresses(Naomi &naomi) {
        constexpr uint16_t kMemberButtons[kf::kMembersEach] = {kf::kA, kf::kB, kf::kC};
        constexpr uint16_t kAny = kf::kA | kf::kB | kf::kC;
        for (int player = 0; player < 2; player++) {
            uint16_t &held = naomi.mie.inputs.player[player];
            bool placed[kf::kMembersEach] = {};
            for (uint32_t place = 0; place < kf::kMembersEach; place++) {
                const uint8_t member = Byte(naomi, kf::Team(player) + kf::kOrder + place);
                if (member < kf::kMembersEach) {
                    placed[member] = true;
                }
            }
            for (int member = 0; member < kf::kMembersEach; member++) {
                if ((held & kAny) != kMemberButtons[member] || !placed[member]) {
                    continue;
                }
                for (int next = 0; next < kf::kMembersEach; next++) {
                    if (!placed[next]) {
                        held = static_cast<uint16_t>((held & ~kAny) | kMemberButtons[next]);
                        break;
                    }
                }
                break;
            }
        }
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy while it
    // runs (kofxi.h); the board's saved settings and what its test menu shows are not changed, and the board's own is put
    // back when "As the board is set" is chosen again
    struct BoardSetting {
        Feature row;
        uint32_t at;
        uint8_t bit; // (a switch of a byte's: On, Off; 0: a number, the choice's place after the first)
    };
    constexpr BoardSetting kBoardSettings[] = {
        {kBoardLanguage, kf::kSetLanguage, 0},           {kBoardDifficulty, kf::kSetDifficulty, 0},
        {kBoardPlayTime, kf::kSetPlayTime, 0},           {kBoardVersusLimit, kf::kSetVersusLimit, 0},
        {kBoardContinue, kf::kSetSwitches, kf::kSwitchContinue}, {kBoardContinueService, kf::kSetSwitches, kf::kSwitchContinueService},
        {kBoardHowTo, kf::kSetSwitches, kf::kSwitchHowTo},       {kBoardBlood, kf::kSetSwitches, kf::kSwitchBlood},
    };
    std::array<int, std::size(kBoardSettings)> g_own = [] {
        std::array<int, std::size(kBoardSettings)> own;
        own.fill(-1);
        return own;
    }();
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (Byte(naomi, kf::kSetCopied) != 1) {
            return; // (the game has not read them yet)
        }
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
    }

    // The hit boxes, with the picture they belong to (runtime/shown_boxes.h)
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row boxesOn("boxes");
        static ShownBoxes picture(1);
        std::vector<HudBox> boxes;
        if (boxesOn(on) && InScene(naomi, kf::kSceneMatch)) {
            // (in the wide picture the stage is moved over at its ends, and the boxes with it: video_wide_view)
            const float over = naomi.nativeVideo.wideOptions.on ? naomi.nativeVideo.wideRules.Slide(naomi.cpu) : 0.0f;
            const float left = static_cast<float>(Read<int16_t>(naomi, kf::kViewLeft)) - over, top = static_cast<float>(Read<int16_t>(naomi, kf::kViewTop));
            ForTested(naomi, [&](uint32_t object, bool fighter) {
                ForBoxes(naomi, object, [&](uint8_t kind, float x0, float y0, float x1, float y1) {
                    const bool body = (kind && kind <= kf::kKindBodyMost) || (kind >= kf::kKindGuarding && kind <= kf::kKindGuardingLast);
                    if (kind < kf::kKindAttack && !(fighter && body)) {
                        return;
                    }
                    HudBox box{(x0 - left) / 640.0f, (y0 - top) / 480.0f, (x1 - left) / 640.0f, (y1 - top) / 480.0f};
                    if (training::StyleBox(on, kind < kf::kKindAttack ? training::kBoxHurt : fighter ? training::kBoxAttack : training::kBoxShot, box)) {
                        boxes.push_back(box);
                    }
                });
            });
        }
        picture.Frame(naomi, std::move(boxes));
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        static training::Carried<training::Frames, training::Combos, training::Reversal, training::InputHistory, std::array<int, 2>, std::array<int, 2>, std::array<bool, 2>, int, int, std::array<int, 2>, bool, bool> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_inputs, g_healthBefore, g_sinceHurt, g_wasHit, g_guardFor, g_tested, g_ownLevels, g_wasFalling, g_rolls);
        const bool fight = Fighting(naomi);
        if (training::RoundAgain()) {
            g_combos.Clear();
            g_reversal.Clear();
            g_frames.Clear();
            g_guardFor = 0;
            Two().Afresh();
        }
        for (int side = 0; side < 2; side++) {
            const bool dropped = Health(naomi, side) < g_healthBefore[side];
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
        const uint8_t scene = Byte(naomi, kf::kScene), kind = Byte(naomi, kf::kKind);
        if ((on[kFreePlay] || session::Driving()) && (scene == kf::kSceneAttract || kind != 0) &&
            Read<uint16_t>(naomi, kf::kCredits) < 3 && naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        // Straight to the title: the warning's last frame at once
        if (on[kStraightToTitle] && scene == kf::kSceneWarning) {
            const uint16_t left = Read<uint16_t>(naomi, kf::kWarningLeft);
            if (left > 1 && left <= kf::kWarningMost) {
                Write<uint16_t>(naomi, kf::kWarningLeft, 1);
            }
        }
        BoardFrame(naomi, on);
        // Hidden characters: the developers' switches for those chosen (0 on every board), theirs alone
        const uint32_t switches = Read<uint32_t>(naomi, kf::kSwitchesThree);
        Write<uint32_t>(naomi, kf::kSwitchesThree, (switches & ~kf::kSwitchHidden) | kf::kHiddenChoices[std::clamp(on[kHidden], 0, 3)]);
        if (session::On()) {
            // A training session: the how-to-play screens passed on the way, and no hurry on the choice screens
            // (one player chooses for both sides)
            if (session::Driving() && InScene(naomi, kf::kSceneHowTo) && Byte(naomi, kf::kPlayerIn) && Byte(naomi, kf::kPlayerIn + 1)) {
                naomi.mie.inputs.player[0] = naomi.frame % 16 < 6 ? kf::kA : 0;
            }
            if (InScene(naomi, kf::kSceneSelect) && Byte(naomi, kf::kSelectTime) < kf::kSelectTimeFull) {
                Write<uint8_t>(naomi, kf::kSelectTime, kf::kSelectTimeFull);
            }
            if (InScene(naomi, kf::kSceneOrder)) {
                if (Byte(naomi, kf::kOrderTime) < kf::kOrderTimeFull) {
                    Write<uint8_t>(naomi, kf::kOrderTime, kf::kOrderTimeFull);
                }
                OrderPresses(naomi);
            }
        }
    }

    // Training sessions (runtime/session.h): the choice screens are the character select (three each), then the leader's
    // choice and the order's on the next; on each, player 1 chooses for itself and then for player 2
    uint8_t PlayersIn(Naomi &naomi) {
        if (Byte(naomi, kf::kKind) != kf::kKindGame) {
            return 0;
        }
        return static_cast<uint8_t>((Byte(naomi, kf::kPlayerIn) ? 1 : 0) | (Byte(naomi, kf::kPlayerIn + 1) ? 2 : 0));
    }
    bool Selecting(Naomi &naomi) {
        return InScene(naomi, kf::kSceneSelect) || InScene(naomi, kf::kSceneOrder);
    }
    bool Choosing(Naomi &naomi) {
        return InScene(naomi, kf::kSceneSelect);
    }
    bool LeaderChosen(Naomi &naomi, int player) {
        return (Byte(naomi, kf::Team(player) + kf::kChosen) & kf::kChosenLeader) != 0;
    }
    bool Chosen(Naomi &naomi, int player) {
        if (InScene(naomi, kf::kSceneSelect)) {
            for (int member = 0; member < kf::kMembersEach; member++) {
                if (Byte(naomi, MemberRecord(player, member) + kf::kCharacter) == 0xFF) {
                    return false;
                }
            }
            return true;
        }
        if (!LeaderChosen(naomi, 0) || !LeaderChosen(naomi, 1)) {
            return LeaderChosen(naomi, player);
        }
        for (uint32_t place = 0; place < kf::kMembersEach; place++) {
            if (Byte(naomi, kf::Team(player) + kf::kOrder + place) == 0xFF) {
                return false;
            }
        }
        return true;
    }
    // Start over's places: in the middle as a match begins, or in a corner a step apart
    void Place(Naomi &naomi, int where, bool swapped) {
        constexpr int kApart = 110;
        const int view = where == 1 ? 0 : where == 2 ? kf::kViewLast : kf::kViewFirst;
        const int left = where == 1   ? view + kf::kLimitInside
                         : where == 2 ? view + kf::kViewWidth - kf::kLimitInside - kApart
                                      : view + 160;
        const int right = where ? left + kApart : view + kf::kViewWidth - 160;
        Write<int16_t>(naomi, kf::kViewLeft, static_cast<int16_t>(view));
        Write<int16_t>(naomi, kf::kViewLeftAgain, static_cast<int16_t>(view));
        Write<int16_t>(naomi, kf::kViewRight, static_cast<int16_t>(view + kf::kViewWidth));
        Write<int16_t>(naomi, kf::kLimitLeft, static_cast<int16_t>(view + kf::kLimitInside));
        Write<int16_t>(naomi, kf::kLimitRight, static_cast<int16_t>(view + kf::kViewWidth - kf::kLimitInside));
        for (int side = 0; side < 2; side++) {
            const uint32_t object = Object(naomi, side);
            if (!object) {
                continue;
            }
            const auto x = static_cast<int16_t>((side == 0) != swapped ? left : right);
            Write<int16_t>(naomi, object + kf::kAcross, x);
            Write<uint32_t>(naomi, object + kf::kAcrossFine, static_cast<uint32_t>(x) << 16);
            for (const uint32_t copy : kf::kAcrossCopies) {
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
            s.stage = kf::kStage;
            s.stageNames.assign(std::begin(kf::kStageNames), std::end(kf::kStageNames));
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    // Online sets: a match's result, from the sides' records while its scene is on
    int MatchResult(Naomi &naomi) {
        if (!InScene(naomi, kf::kSceneMatch) || Byte(naomi, kf::kSettingUp)) {
            return -1;
        }
        const uint8_t one = Result(naomi, 0), two = Result(naomi, 1);
        if (one == kf::kResultNone || two == kf::kResultNone) {
            return 0;
        }
        if ((one == kf::kResultWon) == (two == kf::kResultWon)) {
            return 3;
        }
        return one == kf::kResultWon ? 1 : 2;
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
             "Skips the ten-second warning at start-up.",
             recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time",
             "The match's clock stays at 99. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the match's best. A full bar is 112.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. A and C punch, B and D kick, E special.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both teams' power gauge kept at its most (three stocks).", 0, {}},
            {"skill_refill", session::kPage, "Skill stock refills",
             "Both teams' skill gauge stays full, at two stocks.", 0, {}},
            {"guard_refill", session::kPage, "Infinite guard gauge", "Both players' guard gauge kept full, so nobody's guard is crushed.", 0, {}},
            {"stun_guard", session::kPage, "Stun and guard gauge",
             "Each side's stun (dizzy when it is full) and what is left of its guard gauge (crushed at 0).", 0, {}},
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
             "Gai Tendo, Silber, Jazu, Hayate, Adelheid, Shion and Magaki, left of Ash on the next character select.",
             0, {"Off", "All", "Without Shion and Magaki", "Only Shion and Magaki"}},
            {"board_language", "Board", "Language",
             "The language of the how-to-play screens and between matches. Default: Japanese.",
             0, {"As the board is set", "Japanese", "English"}},
            {"board_difficulty", "Board", "Difficulty", "DIFFICULTY in the game's test menu: 1 the easiest, 8 the hardest. Default: 4.", 0,
             {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8"}},
            {"board_play_time", "Board", "Play time", "PLAY TIME: how fast the match's clock runs. Default: Normal.", 0,
             {"As the board is set", "Slow", "A little slow", "Normal", "A little fast", "Fast"}},
            {"board_versus_limit", "Board", "Versus limit",
             "Your game against challengers ends after this many wins in a row. Default: no limit.", 0,
             {"As the board is set", "No limit", "10 wins", "20 wins", "30 wins"}},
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
        g.model = &kf::Viewer();
        g.colours = &kf::Colours();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            Write<uint8_t>(naomi, kf::Team(side) + kf::kPlayedBy, kf::kPerson);
            Write<uint8_t>(naomi, kf::kPlayerIn + static_cast<uint32_t>(side), 1);
            Write<uint8_t>(naomi, kf::kPlayerInToo + static_cast<uint32_t>(side), 1);
            Write<uint8_t>(naomi, kf::kPlayersInBits, 3);
            for (int member = 0; member < kf::kMembersEach; member++) {
                if (const uint32_t object = ObjectOf(naomi, side, member)) {
                    Write<uint8_t>(naomi, object + kf::kWorkedBy, kf::kByPad);
                }
            }
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
