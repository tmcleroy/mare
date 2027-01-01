// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Project Justice: the game's features (games/pjustic/PROGRESS.md), from what pjustic.h knows of its RAM: free play; the
// training mode (sessions, the readouts, the dummy, hit boxes) as Street Fighter Zero 3 Upper's (games/sfz3u)
#include "pjustic.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>

namespace naomicomp {

namespace {
    namespace pj = pjustic;

    // (the features written here; the dummy's and the Hit boxes page's rows follow them, found by name)
    enum Feature { kFreePlay, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kFrameData, kFrameLog, kFrameMeter, kInfiniteHealth, kInfiniteMeter };

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Frames g_frames;
    training::MoveLog g_moves;
    training::Reversal g_reversal;
    constexpr uint16_t kLP = 0x200, kHP = 0x100, kLK = 0x40, kHK = 0x20;
    constexpr uint16_t kUp = 0x2000, kDown = 0x1000, kLeft = 0x0800, kRight = 0x0400;
    constexpr int kReversalButtons[4] = {1, 2, 4, 5}; // LP HP LK HK
    // The CPU difficulty row's levels (the game's 0-23), for its 1 to 8
    constexpr uint8_t kComputerLevels[8] = {0, 3, 6, 10, 13, 16, 20, 23};
    // The Gets up row
    enum GetsUp { kGetsUpItself, kGetsUpAtOnce, kGetsUpAway, kGetsUpTowards, kGetsUpAside, kGetsUpAtRandom };

    // What player 1's attacks look like to the guard, as each frame left it, by the board's frame number (so that frames run
    // again, as rollback runs them, start from the state the frame before them left, not from a later one's)
    struct GuardState {
        int guardFor = 0; // (the frames something may still be coming for)
        uint16_t pressedLast = 0;
    };
    GuardState g_guard[64];
    bool g_computerGiven = false; // ("Played by the game" gave player 2's side to the computer: given back when it is chosen no more)
    std::array<bool, 2> g_wasHit{};
    std::array<uint32_t, 2> g_held{};  // (what the game was told the frame before: what a move seen now began with)
    std::array<int, 2> g_sinceHurt{};  // (Health refills: frames since each side was last hit)
    int g_getsUp = 0;                  // (Gets up, at random: the way picked for this knock-down; 0 none yet)

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.stuns = false;
        o.throwTech = [](int frame, uint16_t, uint16_t) { return static_cast<uint16_t>((frame & 1) ? (kLP | kHP) : 0); };
        o.throwTechWords = "Whether player 2 escapes your throws, unhurt.";
        o.getUp = {"As the game has it", "At once", "Rolls away", "Rolls towards player 1", "Rolls aside", "At random"};
        o.getUpWords = "How player 2 gets up.";
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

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
    bool InRam(uint32_t address) {
        return ((address >> 24) == 0x8C || (address >> 24) == 0x0C) && (address & 3) == 0;
    }
    uint8_t Byte(Naomi &naomi, uint32_t address) {
        return Read<uint8_t>(naomi, address);
    }
    uint8_t Of(Naomi &naomi, int side, uint32_t field) {
        return Byte(naomi, pj::Fighter(side) + field);
    }
    uint32_t Flags(Naomi &naomi, uint32_t fighter) {
        return Read<uint32_t>(naomi, fighter + pj::kFlags);
    }
    bool LooksLeft(Naomi &naomi, int side) {
        return Of(naomi, side, pj::kLooksLeft) != 0;
    }

    // Online sets (Game::matchResult): 0 in a match's rounds, at its end (step 4) the side with more rounds won (3 if
    // the same), -1 elsewhere. Read at the end, where the counts are final: the rounds a match takes are the board's
    // setting, not found here
    int MatchResult(Naomi &naomi) {
        const uint8_t step = Byte(naomi, pj::kStep);
        if (step == pj::kStepMatchOver) {
            const uint8_t one = Byte(naomi, pj::kRoundsWon), two = Byte(naomi, pj::kRoundsWon + 1);
            return one + two == 0 ? -1 : one > two ? 1 : two > one ? 2 : 3;
        }
        return step == pj::kStepFight || step == pj::kStepFight + 1 ? 0 : -1;
    }
    // Both players in, not a training session. The match's end too, once it has rounds won: the loser is let go the
    // frame after it begins
    bool Versus(Naomi &naomi) {
        if (session::On()) {
            return false;
        }
        if (Byte(naomi, pj::kStep) == pj::kStepMatchOver && Byte(naomi, pj::kRoundsWon) + Byte(naomi, pj::kRoundsWon + 1) != 0) {
            return true;
        }
        return Byte(naomi, pj::kPlayersIn) == 3;
    }
    // A round is being fought (the attract's demonstration has no player in)
    bool Fighting(Naomi &naomi) {
        return Byte(naomi, pj::kStep) == pj::kStepFight && Byte(naomi, pj::kControlsLive) == 1 && Byte(naomi, pj::kPlayersIn) != 0;
    }
    bool InMatch(Naomi &naomi) {
        return Byte(naomi, pj::kStep) >= pj::kStepFight && Byte(naomi, pj::kPlayersIn) != 0 && Byte(naomi, pj::Fighter(0) + pj::kInUse) != 0;
    }

    // A fighter's attack hit on this frame, or holds both still for having hit
    bool Landing(Naomi &naomi, uint32_t fighter) {
        const uint32_t other = Read<uint32_t>(naomi, fighter + pj::kOpponent);
        return InRam(other) && (Flags(naomi, fighter) & pj::kFlagAttack) &&
               (Byte(naomi, other + pj::kHitBy) == 1 || Byte(naomi, fighter + pj::kHitStop) || Byte(naomi, fighter + pj::kHitStopNext));
    }
    // A fighter's attack can hit on this frame (0C0D9020: the frames it can, until it has landed)
    bool CanHit(Naomi &naomi, uint32_t fighter) {
        return (Byte(naomi, fighter + pj::kCanHit) == pj::kCanHitNow && !(Flags(naomi, fighter) & pj::kFlagLanded)) || Landing(naomi, fighter);
    }
    // The things thrown that can hit (fireballs)
    template <typename F>
    void ForThrown(Naomi &naomi, F &&each) {
        uint32_t thing = Read<uint32_t>(naomi, pj::kThrown);
        for (int n = 0; n < 64 && InRam(thing); n++) {
            if (Byte(naomi, thing) && Byte(naomi, thing + pj::kThrownReady) == pj::kThrownIsReady && !Byte(naomi, thing + pj::kThrownSpent) &&
                !(Read<uint16_t>(naomi, thing + pj::kThrownFlags) & pj::kThrownHarmless) && Read<int16_t>(naomi, thing + pj::kThrownVolume) &&
                Byte(naomi, thing + pj::kThrownOwner) < pj::kFighterCount) {
                each(thing);
            }
            thing = Read<uint32_t>(naomi, thing + pj::kThrownNext);
        }
    }

    // The volumes the game tests for a hit, as the camera sees them: each an upright cylinder about a bone, drawn as the
    // upright box it fills in the picture. (Two boxes over each other in the picture need not touch: one can be nearer.)
    struct Point {
        float x = 0, y = 0, z = 0;
    };
    Point PointAt(Naomi &naomi, uint32_t address) {
        return {Read<float>(naomi, address), Read<float>(naomi, address + 4), Read<float>(naomi, address + 8)};
    }
    void AddVolume(Naomi &naomi, uint32_t volume, Point at, uint32_t fighter, training::BoxKind kind, const std::vector<int> &on,
                   std::vector<HudBox> &boxes) {
        const float wide = Read<int16_t>(naomi, volume) * Read<float>(naomi, fighter + pj::kWidthScale);
        const float tall = Read<float>(naomi, fighter + pj::kHeightScale);
        const float up = Read<int16_t>(naomi, volume + 2) * tall, down = Read<int16_t>(naomi, volume + 4) * tall;
        if (!(wide > 0)) {
            return;
        }
        // (the world's x is the fight's along, its z the fight's across turned about)
        const float world[3] = {at.z, at.y, -at.x};
        float view[3];
        for (uint32_t n = 0; n < 3; n++) {
            view[n] = Read<float>(naomi, pj::kView + 48 + 4 * n);
            for (uint32_t k = 0; k < 3; k++) {
                view[n] += world[k] * Read<float>(naomi, pj::kView + 16 * k + 4 * n);
            }
        }
        const float away = -view[2];
        if (!(away > 1.0f)) {
            return; // (behind the camera)
        }
        const float across = 0.5f * Read<float>(naomi, pj::kProjection) / away, upwards = 0.5f * Read<float>(naomi, pj::kProjection + 20) / away;
        HudBox box;
        box.left = 0.5f + across * (view[0] - wide), box.right = 0.5f + across * (view[0] + wide);
        box.top = 0.5f - upwards * (view[1] + up), box.bottom = 0.5f - upwards * (view[1] - down);
        if (std::isfinite(box.left + box.right + box.top + box.bottom) && training::StyleBox(on, kind, box)) {
            boxes.push_back(box);
        }
    }
    void AddBoxes(Naomi &naomi, const std::vector<int> &on, std::vector<HudBox> &boxes) {
        auto bone = [&](uint32_t fighter, uint32_t number, Point &at) {
            const uint32_t matrix = Read<uint32_t>(naomi, fighter + pj::kBones + 4 * number);
            if (number > 63 || !InRam(matrix)) {
                return false;
            }
            at = PointAt(naomi, matrix + pj::kBonePlace);
            return true;
        };
        Point at;
        for (int n = 0; n < pj::kFighterCount; n++) {
            const uint32_t fighter = pj::Fighter(n);
            if (!Byte(naomi, fighter + pj::kInUse) || !Byte(naomi, fighter + pj::kFighting)) {
                continue;
            }
            const uint32_t data = Read<uint32_t>(naomi, fighter + pj::kCharacterData);
            const uint32_t body = InRam(data) ? Read<uint32_t>(naomi, data + pj::kBodyVolumes) : 0;
            const uint32_t leftOut = Read<uint32_t>(naomi, pj::kLeftOut + 4u * Byte(naomi, fighter + pj::kLeftOutSet));
            // (nothing is tested while it cannot be hit)
            const bool open = !Read<uint16_t>(naomi, fighter + pj::kUntouchable) && !(Flags(naomi, fighter) & pj::kFlagHolds);
            for (uint32_t k = 0; k < pj::kBodyVolumeCount && open && InRam(body) && (leftOut >> 24) == 0x0C; k++) {
                if (!Byte(naomi, leftOut + k) && bone(fighter, Byte(naomi, pj::kBodyBones + k), at)) {
                    AddVolume(naomi, body + k * pj::kVolumeSize, at, fighter, training::kBoxHurt, on, boxes);
                }
            }
            for (uint32_t k = 0; k < pj::kAttackVolumeCount && CanHit(naomi, fighter); k++) {
                const uint32_t volume = fighter + pj::kAttackVolumes + k * pj::kVolumeSize;
                if (bone(fighter, Read<uint16_t>(naomi, volume + 6), at)) {
                    AddVolume(naomi, volume, at, fighter, training::kBoxAttack, on, boxes);
                }
            }
        }
        ForThrown(naomi, [&](uint32_t thing) {
            AddVolume(naomi, thing + pj::kThrownVolume, PointAt(naomi, thing + pj::kThrownPlace), pj::Fighter(Byte(naomi, thing + pj::kThrownOwner)),
                      training::kBoxShot, on, boxes);
        });
    }

    // What the frame data goes by, from each side's own state: reeling (from the frame of contact, through the hit's freeze,
    // until it can act) from a hit or a guarded one, in an attack (on a frame it can hit or not), held still by a hit, in the
    // air, held by a throw or a team attack
    void CountFrames(Naomi &naomi) {
        bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {}, frozen[2] = {}, air[2] = {}, held[2] = {};
        for (int side = 0; side < 2; side++) {
            const uint32_t fighter = pj::Fighter(side), flags = Flags(naomi, fighter);
            const uint8_t state = Byte(naomi, fighter + pj::kState);
            frozen[side] = Byte(naomi, fighter + pj::kHitStopNext) != 0;
            stunned[side] = state == pj::kStateReeling;
            hit[side] = stunned[side] && !(flags & pj::kFlagGuarded);
            busy[side] = !stunned[side] && (flags & (pj::kFlagAttack | pj::kFlagHolds));
            active[side] = busy[side] && CanHit(naomi, fighter);
            air[side] = !stunned[side] && Byte(naomi, fighter + pj::kStance) == pj::kStanceAir;
            held[side] = state == pj::kStateHeld || (flags & pj::kFlagHeld);
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }

    // For the dummy: something of player 1's may be coming from the frame player 1 presses a button while it attacks, and
    // while one of the things it threw is out
    bool Coming(Naomi &naomi) {
        GuardState st = g_guard[(naomi.frame - 1) & 63];
        const uint16_t pressed = naomi.mie.inputs.player[0] & training::kButtons;
        if (pressed & ~st.pressedLast) {
            st.guardFor = 20;
        } else if (Flags(naomi, pj::Fighter(0)) & pj::kFlagAttack) {
            st.guardFor = std::max(st.guardFor, 4);
        } else if (st.guardFor > 0) {
            st.guardFor--;
        }
        st.pressedLast = pressed;
        ForThrown(naomi, [&](uint32_t thing) {
            if (Byte(naomi, thing + pj::kThrownOwner) != 1) {
                st.guardFor = std::max(st.guardFor, 2);
            }
        });
        g_guard[naomi.frame & 63] = st;
        return st.guardFor > 0;
    }
    // Whether player 1's attack has to be guarded standing (crouching cannot guard it)
    bool MustStand(Naomi &naomi) {
        const uint32_t one = pj::Fighter(0);
        const uint8_t guard = Byte(naomi, one + pj::kAttack + pj::kAttackGuard);
        return (Flags(naomi, one) & pj::kFlagAttack) && (guard & pj::kNotCrouching) && !(guard & pj::kNotStanding);
    }

    // Player 2 on the floor: what is held to get up the way chosen (0: nothing)
    uint16_t GettingUp(Naomi &naomi, int way, bool onRight) {
        const uint32_t two = pj::Fighter(1);
        const bool lies = Byte(naomi, two + pj::kState) == pj::kStateReeling && Byte(naomi, two + pj::kStateStep) == pj::kStepDown &&
                          Byte(naomi, two + pj::kStateStep2) == pj::kStep2Lies;
        if (!lies || way == kGetsUpItself) {
            g_getsUp = 0;
            return 0;
        }
        if (!g_getsUp) {
            g_getsUp = way != kGetsUpAtRandom ? way : kGetsUpAtOnce + static_cast<int>((static_cast<uint32_t>(naomi.frame) * 2654435761u) >> 30);
        }
        if ((naomi.frame / 2) % 2) {
            return 0; // (pressed afresh every other pair of frames)
        }
        switch (g_getsUp) {
        case kGetsUpAway: return onRight ? kRight : kLeft;
        case kGetsUpTowards: return onRight ? kLeft : kRight;
        case kGetsUpAside: return kDown;
        default: return kUp;
        }
    }

    // Player 2's side in a fight: the computer's or the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row computerLevel("dummy_cpu_level"), guards("dummy_guard"), recovery("dummy_recovery"), button("reversal");
        const bool computer = Two().Does(on) == training::kPlayedByGame;
        const uint32_t record = pj::kComputer + pj::kComputerSize;
        if (computer && fight) {
            if (!Byte(naomi, record)) {
                Write<uint8_t>(naomi, record, 1);
                g_computerGiven = true;
            }
            if (computerLevel(on) > 0) {
                Write<uint8_t>(naomi, pj::kComputerLevel, kComputerLevels[std::min(computerLevel(on), 8) - 1]);
            }
        } else if (g_computerGiven && !computer) {
            Write<uint8_t>(naomi, record, 0);
            g_computerGiven = false;
        }
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        if (fight) {
            view.doing = g_frames.Now(1);
            view.onRight = LooksLeft(naomi, 1);
            view.x = Read<float>(naomi, pj::Fighter(1) + pj::kAcross);
            view.y = Read<float>(naomi, pj::Fighter(1) + pj::kUp);
            view.attackInRange = guards(on) && Coming(naomi);
            view.guardStanding = guards(on) && MustStand(naomi);
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (fight && !computer) {
            if (const uint16_t up = GettingUp(naomi, recovery(on), view.onRight)) {
                in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | up);
            }
            // An answer with a button, as its stun ends
            if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), view.onRight, kReversalButtons)) {
                in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
            }
        }
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on, bool fight) {
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.24f}, {0.24f}};
        if (on[kDamage] && fight) {
            for (int side = 0; side < 2; side++) {
                const bool hit = (Of(naomi, side, pj::kState) == pj::kStateReeling && !(Flags(naomi, pj::Fighter(side)) & pj::kFlagGuarded)) ||
                                 g_frames.Now(side) == training::Frames::kHeld;
                g_combos.Frame(side, Read<uint16_t>(naomi, pj::Fighter(side) + pj::kHealth), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], LooksLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, pj::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] && fight));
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
            SetMeterBoxes({});
        }
        if (on[kFrameLog] && fight) {
            for (int side = 0; side < 2; side++) {
                g_moves.Step(side, g_frames, [&](int n) {
                    training::MoveLog::Start start;
                    const uint8_t id = Byte(naomi, pj::kTeams + 4u * static_cast<uint32_t>(n));
                    start.character = id < std::size(pj::kCharacterNames) ? pj::kCharacterNames[id] : std::to_string(id);
                    start.input = training::Notation(static_cast<uint16_t>(g_held[n]), LooksLeft(naomi, n), pj::kButtonNames);
                    start.air = Of(naomi, n, pj::kStance) == pj::kStanceAir;
                    start.id = Read<uint32_t>(naomi, pj::Fighter(n) + pj::kAttack);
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
        if (on[kInfiniteTime] && fight) {
            // (in a training session the clock may run: from 99 again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Byte(naomi, pj::kClock) <= 1) {
                Write<uint8_t>(naomi, pj::kClock, pj::kClockFull);
            }
        }
        for (int side = 0; side < 2 && fight && on[kInfiniteMeter]; side++) {
            Write<uint8_t>(naomi, pj::Fighter(side) + pj::kGauge, pj::kGaugeFull);
        }
        if (!on[kInfiniteHealth] || !InMatch(naomi)) {
            return;
        }
        // Health full again at once, or once a side has not been hit for a moment; until then it is held above what one hit
        // takes, so that nobody is knocked out
        constexpr uint16_t kLeast = 120;
        for (int side = 0; side < 2; side++) {
            const uint8_t state = Of(naomi, side, pj::kState);
            const bool hurt = state == pj::kStateReeling || state == pj::kStateHeld;
            g_sinceHurt[side] = hurt ? 0 : std::min(g_sinceHurt[side] + 1, training::kRefillAfter);
            uint16_t health = Read<uint16_t>(naomi, pj::Fighter(side) + pj::kHealth);
            const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
            health = full ? pj::kHealthFull : std::max(health, kLeast);
            Write<uint16_t>(naomi, pj::Fighter(side) + pj::kHealth, health);
            g_combos.Refilled(side, health);
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static training::Carried<training::Frames, training::Combos, training::Reversal, bool, std::array<bool, 2>, std::array<int, 2>, int> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_computerGiven, g_wasHit, g_sinceHurt, g_getsUp);
        const bool fight = Fighting(naomi);
        if (training::RoundAgain()) {
            g_frames.Clear();
            g_combos.Clear();
            Two().Afresh();
        }
        if (fight) {
            CountFrames(naomi);
        } else {
            g_frames.Clear();
        }
        DummyFrame(naomi, on, fight);
        Readouts(naomi, on, fight);
        Refills(naomi, on, fight);
        if (on[kFreePlay] && Read<uint32_t>(naomi, pj::kCredits) < 2) {
            // Free play: the credits kept up (two players can join)
            Write<uint32_t>(naomi, pj::kCredits, 9);
        }
    }

    // The boxes of the step the picture on the screen shows
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row shown("boxes");
        static ShownBoxes picture(1);
        if (!shown(on)) {
            picture.Clear();
            return;
        }
        std::vector<HudBox> boxes;
        if (Fighting(naomi)) {
            AddBoxes(naomi, on, boxes);
        }
        picture.Frame(naomi, std::move(boxes));
    }

    // Training sessions (runtime/session.h)
    bool Selecting(Naomi &naomi) {
        return Byte(naomi, pj::kStep) == pj::kStepChoosing && Byte(naomi, pj::kSubStep) == 0 && Byte(naomi, pj::kChoosing) == 1;
    }
    bool Choosing(Naomi &naomi) {
        return Selecting(naomi) && Byte(naomi, pj::kPlayersIn) == 3;
    }
    bool Chosen(Naomi &naomi, int player) {
        return (Byte(naomi, pj::kChosen) >> player) & 1;
    }
    // The players where the round began, sides swapped or not (the arena has no corners)
    void Place(Naomi &naomi, int, bool swapped) {
        if (!swapped) {
            return;
        }
        for (int n = 0; n < 2; n++) {
            const uint32_t fighter = pj::Fighter(n);
            for (const uint32_t place : {pj::kAcross, pj::kAlong}) { // (the line between them lies either way, by stage)
                Write<float>(naomi, fighter + place, -Read<float>(naomi, fighter + place));
            }
            Write<uint16_t>(naomi, fighter + pj::kTurn, static_cast<uint16_t>(Read<uint16_t>(naomi, fighter + pj::kTurn) + 0x8000));
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = pj::kCredits;
            s.playersIn = pj::kPlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.corners = false;
            s.alwaysOn = {"infinite_health", "infinite_time"};
            s.stage = pj::kStage;
            s.stageNames.assign(std::begin(pj::kStageNames), std::end(pj::kStageNames));
            s.stageNumbers.assign(std::begin(pj::kStageNumbers), std::end(pj::kStageNumbers));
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
             "The combo's hits and damage, and the round's best. A full bar is 200.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.",
             0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Purple: thrown. Grey: in the air.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both teams' gauge kept at its most (5), for team attacks and party attacks at any time.", 0, {}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot,
                             "Blue: where a player can be hit. Red: attacks. Orange: projectiles. In 3D, boxes that overlap on screen can still miss.");
        g.wideDescription = "16:9 in fights and their scenes: more of the arena, nothing stretched. The title and menus stay 4:3 "
                            "in the middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.session = &Session();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            Write<uint8_t>(naomi, pj::kComputer + pj::kComputerSize * static_cast<uint32_t>(side), 0);
            Write<uint8_t>(naomi, pj::kPlayersIn, 3);
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
