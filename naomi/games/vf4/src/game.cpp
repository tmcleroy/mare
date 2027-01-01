// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Virtua Fighter 4 Final Tuned: the game's features (games/vf4/PROGRESS.md), from what vf4.h knows of its RAM: no
// network wait at the start; free play; the training mode (sessions, health and time, the input display, the combo
// readout, the dummy) as Project Justice's (games/pjustic), with VF4's own guard button
#include "vf4.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/romset.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace naomicomp {

namespace {
    // No network wait at the start: the game's network library is told the network is off, as an operator's setting
    // would have it, and the result's screen counts one frame, not 1,800 (vf4.h kNetworkOff). With no cable the game
    // counts through a network check of 3,600 frames and shows its result for 30 seconds otherwise. Written into the
    // program in the disc's image before the boot copies it to RAM, where the image holds what is expected there (the
    // header's list from 0x360: cart offset, RAM address, length)
    void NetworkOff(std::vector<uint8_t> &rom, const std::string &) {
        auto word = [&](size_t at) {
            uint32_t v = 0;
            if (at + 4 <= rom.size()) {
                std::memcpy(&v, &rom[at], 4);
            }
            return v;
        };
        for (const vf4::CodeWord &w : vf4::kNetworkOff) {
            for (size_t at = 0x360; at + 12 <= 0x420 && word(at) != 0xFFFFFFFFu; at += 12) {
                const uint32_t from = word(at), to = word(at + 4) & 0x1FFFFFFFu, length = word(at + 8);
                const uint32_t ram = w.address & 0x1FFFFFFFu;
                if (ram < to || ram + 2 > to + static_cast<uint64_t>(length) || from + static_cast<uint64_t>(ram - to) + 2 > rom.size()) {
                    continue;
                }
                uint8_t *p = &rom[from + (ram - to)];
                if ((p[0] | (p[1] << 8)) == w.was) {
                    p[0] = static_cast<uint8_t>(w.now);
                    p[1] = static_cast<uint8_t>(w.now >> 8);
                }
            }
        }
    }
} // namespace
// (set as the program starts, before the set is loaded: this file is always linked in, ThisGame being in it)
static const bool kNetworkOffHooked = (cartPatch = NetworkOff, true);

namespace {
    // (the features written here; the dummy's rows follow them, found by name)
    enum Feature { kFreePlay, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kFrameData, kFrameLog, kFrameMeter, kInfiniteHealth };

    constexpr const char *kButtonNames[6] = {vf4::kButtonNames[0], vf4::kButtonNames[1], vf4::kButtonNames[2], "", "", ""};
    constexpr uint16_t kDown = 0x1000;
    constexpr int kReversalButtons[4] = {1, 1, 2, 2}; // (the row's light and heavy punch: P; its kicks: K)

    training::InputHistory g_inputs;
    training::Frames g_frames;
    training::MoveLog g_moves;
    std::array<uint16_t, 2> g_held{}; // (what the game was told the frame before: what a move seen now began with)
    training::Combos g_combos;
    training::Reversal g_reversal;
    // What player 1's attacks look like to the guard, as each frame left it, by the board's frame number (so that frames
    // run again, as rollback runs them, start from the state the frame before them left, not from a later one's)
    struct GuardState {
        int guardFor = 0; // (the frames something may still be coming for)
        uint16_t pressedLast = 0;
    };
    GuardState g_guard[64];
    std::array<bool, 2> g_wasHit{};
    std::array<int, 2> g_sinceHurt{}; // (Health refills: frames since each side was last hit)
    uint16_t g_clockFull = 0;         // (the clock as the round began: what Infinite time holds it at)
    uint64_t g_clockFor = 0;          // (the board's frame it was last kept through)

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.stuns = false;
        // (VF4 guards with a button: the dummy says when, and the guard button is pressed here)
        o.guardedByGame = true;
        // (VF4 has no plain jump: up tapped is an evade, a step into the screen, and up held evades again and again,
        // circling; the only things in the air are jumping attacks, up and a button. So its Jumps is Evades: up tapped
        // each time the dummy is free to act, vf4.h kMoveEvadeIn)
        o.wayNames = {{training::kJumps, "Evades"}};
        o.jumpHeld = [](int since, bool free) -> uint16_t { return free && since >= 2 ? training::kUp : 0; };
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
    uint8_t Of(Naomi &naomi, int side, uint32_t field) {
        return Read<uint8_t>(naomi, vf4::Fighter(side) + field);
    }

    uint8_t PlayersIn(Naomi &naomi) {
        uint8_t in = 0;
        for (int p = 0; p < 2; p++) {
            if (Read<uint8_t>(naomi, vf4::kHuman + static_cast<uint32_t>(p)) & vf4::kHumanBit) {
                in = static_cast<uint8_t>(in | (1u << p));
            }
        }
        return in;
    }
    // A round is being fought by someone (the attract's demonstration has no player in)
    bool Fighting(Naomi &naomi) {
        return Read<uint32_t>(naomi, vf4::kMode) == vf4::kModeMatch && Read<uint32_t>(naomi, vf4::kStep) == vf4::kStepFight && PlayersIn(naomi);
    }
    // Online sets (Game::matchResult): 0 in a match's fight; from a round's end (step 12) the side that has won the rounds
    // a versus match takes (the board's setting, read from the record's copy), 3 if both have; at the match's last step
    // the side with more rounds; -1 out of a match (the select, the match loading, the attract). Read at the round's end
    // and not at the match's: the loser's controls are let go the frame after the deciding round's count goes up (bit
    // 2 of kHuman cleared at step 12), so by step 15 the two are no longer both in (logged over three versus matches)
    bool RecordInRam(Naomi &naomi);
    int MatchResult(Naomi &naomi) {
        if (Read<uint32_t>(naomi, vf4::kMode) != vf4::kModeMatch) {
            return -1;
        }
        const uint32_t step = Read<uint32_t>(naomi, vf4::kStep);
        if (step < vf4::kStepEntrances || step > vf4::kStepMatchEnd) {
            return -1;
        }
        const uint8_t one = Read<uint8_t>(naomi, vf4::kRoundsWon), two = Read<uint8_t>(naomi, vf4::kRoundsWon + 1);
        if (step == vf4::kStepMatchEnd) {
            return one > two ? 1 : two > one ? 2 : 3;
        }
        const uint8_t need = Read<uint8_t>(naomi, vf4::kRecordCopies[0] + vf4::kRoundsVs);
        if (step < vf4::kStepRoundEnd || !RecordInRam(naomi) || need < 1 || need > 5 || (one < need && two < need)) {
            return 0;
        }
        return one >= need && two >= need ? 3 : one >= need ? 1 : 2;
    }
    // Both sides played by people, not a training session. In a match, until its winner is shown, neither side's kHuman
    // byte the never-played one (0x08: the attract's, the computer's side's): at the deciding round's end the loser's goes
    // to 0 (from 5 through the match) and to 0x08 only at the match's last step, so the round that decides is still a
    // versus one when its result is read
    bool Versus(Naomi &naomi) {
        if (session::On()) {
            return false;
        }
        const uint32_t step = Read<uint32_t>(naomi, vf4::kStep);
        if (Read<uint32_t>(naomi, vf4::kMode) == vf4::kModeMatch && step >= vf4::kStepEntrances && step < vf4::kStepMatchEnd) {
            return Read<uint8_t>(naomi, vf4::kHuman) != vf4::kHumanNotIn && Read<uint8_t>(naomi, vf4::kHuman + 1) != vf4::kHumanNotIn;
        }
        return PlayersIn(naomi) == 3;
    }
    bool InMatch(Naomi &naomi) {
        return Read<uint32_t>(naomi, vf4::kMode) == vf4::kModeMatch && PlayersIn(naomi);
    }

    // Whether a player stands right of the other on the screen: their places put along the camera's right (the eye to
    // the point it looks at, turned a quarter about the up)
    bool OnRight(Naomi &naomi, int side) {
        const float eyeX = Read<float>(naomi, vf4::kCamera), eyeZ = Read<float>(naomi, vf4::kCamera + 8);
        const float atX = Read<float>(naomi, vf4::kCamera + vf4::kCameraLooksAt), atZ = Read<float>(naomi, vf4::kCamera + vf4::kCameraLooksAt + 8);
        const float rightX = -(atZ - eyeZ), rightZ = atX - eyeX;
        const uint32_t me = vf4::Fighter(side), other = vf4::Fighter(1 - side);
        const float dx = Read<float>(naomi, me + vf4::kPlace) - Read<float>(naomi, other + vf4::kPlace);
        const float dz = Read<float>(naomi, me + vf4::kPlace + 8) - Read<float>(naomi, other + vf4::kPlace + 8);
        const float along = dx * rightX + dz * rightZ;
        return std::isfinite(along) ? along > 0 : side == 1;
    }

    bool Reeling(Naomi &naomi, int side) {
        return Read<int16_t>(naomi, vf4::Fighter(side) + vf4::kReeling) > 0;
    }
    bool HitTaken(Naomi &naomi, int side) {
        return Reeling(naomi, side) && Of(naomi, side, vf4::kHitTaken) != 0;
    }
    training::Frames::Doing Doing(Naomi &naomi, int side) {
        if (Reeling(naomi, side)) {
            return HitTaken(naomi, side) ? training::Frames::kHitStun : training::Frames::kGuardStun;
        }
        if (Of(naomi, side, vf4::kInMove)) {
            return Of(naomi, side, vf4::kPhase) == vf4::kPhaseHits ? training::Frames::kActive : training::Frames::kStartup;
        }
        return training::Frames::kFree;
    }

    // What the frame data goes by, from each side's own record: reeling (from the hit's landing until it can act) from a
    // hit or a guarded one, in a move, and the frames of the move it can hit on (its phase byte: vf4.h kPhase)
    void CountFrames(Naomi &naomi) {
        bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {};
        for (int side = 0; side < 2; side++) {
            stunned[side] = Reeling(naomi, side);
            hit[side] = HitTaken(naomi, side);
            busy[side] = !stunned[side] && Of(naomi, side, vf4::kInMove);
            active[side] = busy[side] && Of(naomi, side, vf4::kPhase) == vf4::kPhaseHits;
        }
        g_frames.Frame(busy, active, stunned, hit);
    }

    // The balls the game tests for a hit (vf4.h kWork), as the camera sees them: each a circle. (Two over each other in the
    // picture need not touch: one can be nearer)
    void AddBoxes(Naomi &naomi, const std::vector<int> &on, std::vector<HudBox> &boxes) {
        const float wide = Read<float>(naomi, vf4::kCameraWide), shape = Read<float>(naomi, vf4::kCameraShape);
        if (!(wide > 1 && wide < 170 && shape > 0.1f)) {
            return;
        }
        const float up = 0.5f / std::tan(wide * 3.14159265f / 360.0f), across = up / shape;
        float m[16];
        for (uint32_t k = 0; k < 16; k++) {
            m[k] = Read<float>(naomi, vf4::kCameraView + 4 * k);
        }
        for (int side = 0; side < 2; side++) {
            const uint32_t fighter = vf4::Fighter(side), work = Read<uint32_t>(naomi, fighter + vf4::kWork);
            const uint32_t balls = (work >> 24) == 0x0C ? Read<uint32_t>(naomi, work + vf4::kBallsNow) : 0;
            if ((balls >> 24) != 0x0C) {
                continue;
            }
            const uint32_t attacks = (Read<uint32_t>(naomi, fighter + vf4::kAttackFlags) & vf4::kAttackHits) ? Read<uint32_t>(naomi, work + vf4::kBallsAttack) : 0;
            const bool open = !(Read<uint32_t>(naomi, fighter + vf4::kBodyFlags) & vf4::kBodyNotHit) &&
                              !(Read<uint32_t>(naomi, fighter + vf4::kBodyFlags2) & vf4::kBodyNotHit2);
            for (uint32_t n = 0; n < vf4::kBallCount; n++) {
                const bool attack = (attacks >> n) & 1;
                if (!attack && !open) {
                    continue;
                }
                const float at[3] = {Read<float>(naomi, balls + 12 * n), Read<float>(naomi, balls + 12 * n + 4), Read<float>(naomi, balls + 12 * n + 8)};
                float view[3];
                for (uint32_t k = 0; k < 3; k++) {
                    view[k] = at[0] * m[k] + at[1] * m[4 + k] + at[2] * m[8 + k] + m[12 + k];
                }
                const float away = -view[2], round = Read<float>(naomi, work + vf4::kBallWide + 4 * n);
                if (!(away > 0.1f) || !(round > 0)) {
                    continue; // (behind the camera)
                }
                HudBox box;
                box.round = true;
                box.left = 0.5f + across * (view[0] - round) / away, box.right = 0.5f + across * (view[0] + round) / away;
                box.top = 0.5f - up * (view[1] + round) / away, box.bottom = 0.5f - up * (view[1] - round) / away;
                if (std::isfinite(box.left + box.right + box.top + box.bottom) &&
                    training::StyleBox(on, attack ? training::kBoxAttack : training::kBoxHurt, box)) {
                    boxes.push_back(box);
                }
            }
        }
    }

    // For the dummy: something of player 1's may be coming from the frame player 1 presses a button, and while player 1
    // is in a move
    bool Coming(Naomi &naomi) {
        GuardState st = g_guard[(naomi.frame - 1) & 63];
        const uint16_t pressed = naomi.mie.inputs.player[0] & (vf4::kPunch | vf4::kKick);
        if (pressed & ~st.pressedLast) {
            st.guardFor = 20;
        } else if (Of(naomi, 0, vf4::kInMove) && !Reeling(naomi, 0)) {
            st.guardFor = std::max(st.guardFor, 4);
        } else if (st.guardFor > 0) {
            st.guardFor--;
        }
        st.pressedLast = pressed;
        g_guard[naomi.frame & 63] = st;
        return st.guardFor > 0;
    }

    // "Played by the game": player 2's side given to the game's computer player as the match loads (player 2 made not
    // in: vf4.h kComputerSide), so from the next fight on; a fight that has begun keeps whoever plays it. The game itself then
    // takes player 2 as not in (Start again joins it), and a later match loads with player 2's own controls again
    bool Loading(Naomi &naomi) {
        const uint32_t mode = Read<uint32_t>(naomi, vf4::kMode), step = Read<uint32_t>(naomi, vf4::kStep);
        return (mode == vf4::kModeSelect && step == vf4::kStepSelectEnds) || (mode == vf4::kModeMatch && step < vf4::kStepEntrances);
    }
    void ComputerFrame(Naomi &naomi, bool computer) {
        if (computer && session::On() && Loading(naomi)) {
            Write<uint8_t>(naomi, vf4::kHuman + 1, vf4::kHumanNotIn);
        }
    }
    // The computer's level with "Played by the game", 1 to 8 as the row has it, as the board's five (vf4.h
    // kEnemyLevel: very easy to very hard), held through the Board page's choice of it
    constexpr int kComputerLevels[8] = {1, 1, 2, 2, 3, 4, 4, 5};

    // Player 2's side in a fight: the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row guards("dummy_guard"), button("reversal");
        const bool computer = Two().Does(on) == training::kPlayedByGame;
        ComputerFrame(naomi, computer);
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        if (fight) {
            view.doing = Doing(naomi, 1);
            view.onRight = OnRight(naomi, 1);
            view.x = Read<float>(naomi, vf4::Fighter(1) + vf4::kPlace);
            view.y = Read<float>(naomi, vf4::Fighter(1) + vf4::kPlace + 4);
            view.move = Read<uint16_t>(naomi, vf4::Fighter(1) + vf4::kMoveId);
            view.attackInRange = guards(on) && Coming(naomi);
            // (a low attack guarded crouching, the rest standing: vf4.h kMoveLow)
            view.guardStanding = !(Read<uint16_t>(naomi, vf4::Fighter(0) + vf4::kMoveHit) & vf4::kMoveLow);
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (computer) {
            return; // (player 2's controls do nothing in the computer's fight)
        }
        if (fight && Two().Does(on) == training::kCrouches && (view.move == vf4::kMoveEvadeOut || view.move == vf4::kMoveEvadeIn)) {
            // (Crouches from an evade: down held as it ends would go on circling, so the guard button with it until then,
            // vf4.h kMoveEvadeIn)
            in.player[1] = static_cast<uint16_t>(in.player[1] | vf4::kGuard);
        }
        if (fight && Two().GuardsNow()) {
            // (the guard button, crouching where the row asks for it or the attack is low: the stick held back as well
            // changes nothing)
            in.player[1] = static_cast<uint16_t>(in.player[1] | vf4::kGuard);
            if (!view.guardStanding && guards(on) != training::kGuardsStanding) {
                in.player[1] = static_cast<uint16_t>(in.player[1] | kDown);
            }
        }
        if (fight) {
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
                const bool hit = HitTaken(naomi, side);
                g_combos.Frame(side, Read<uint16_t>(naomi, vf4::Fighter(side) + vf4::kLife), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], fight ? OnRight(naomi, player) : player == 1);
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] && fight));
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
                    const uint32_t id = Read<uint32_t>(naomi, vf4::kFighterChosen + 4u * static_cast<uint32_t>(n));
                    start.character = id < std::size(vf4::kFighterNames) ? vf4::kFighterNames[id] : std::to_string(id);
                    start.input = training::Notation(g_held[n], OnRight(naomi, n), kButtonNames);
                    start.id = Read<uint16_t>(naomi, vf4::Fighter(n) + vf4::kMoveId);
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

    // The clock and the health: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on, bool fight) {
        if (Read<uint32_t>(naomi, vf4::kStep) == vf4::kStepReady) {
            g_clockFull = Read<uint16_t>(naomi, vf4::kClock);
        }
        if (on[kInfiniteTime] && fight && !g_clockFull) {
            // (a fight not seen from its start, as from a save state loaded in it, perhaps of another round: the clock
            // held from where it is, which with Infinite time on is the full clock, held there when the state was saved:
            // as it was before the last frame counted it down)
            g_clockFull = static_cast<uint16_t>(Read<uint16_t>(naomi, vf4::kClock) + 1);
        }
        if (on[kInfiniteTime] && fight && g_clockFull) {
            // (in a training session the clock may run: from full again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Read<uint16_t>(naomi, vf4::kClock) <= 60) {
                Write<uint16_t>(naomi, vf4::kClock, g_clockFull);
                Write<float>(naomi, vf4::kClockFloat, static_cast<float>(g_clockFull));
            }
        }
        if (!on[kInfiniteHealth] || !InMatch(naomi)) {
            return;
        }
        // Health full again at once, or once a side has not been hit for a moment; until then it is held above what one
        // hit takes, so that nobody is knocked out
        for (int side = 0; side < 2; side++) {
            const uint32_t fighter = vf4::Fighter(side);
            const uint16_t most = Read<uint16_t>(naomi, fighter + vf4::kLifeMost);
            if (!most) {
                continue;
            }
            g_sinceHurt[side] = HitTaken(naomi, side) ? 0 : std::min(g_sinceHurt[side] + 1, training::kRefillAfter);
            const uint16_t least = static_cast<uint16_t>(most * 2 / 5);
            uint16_t life = Read<uint16_t>(naomi, fighter + vf4::kLife);
            const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
            life = full ? most : std::max(life, least);
            Write<uint16_t>(naomi, fighter + vf4::kLife, life);
            g_combos.Refilled(side, life);
        }
    }

    // The Board page: each of the test menu's game settings as the board has it (the first choice) or as chosen, held
    // in the game's two copies of its record in main RAM (vf4.h kRecordCopies), which it reads them from. The game
    // writes those copies back to the battery RAM now and then, so after each frame the battery RAM's record is given
    // the board's own value back wherever it took a chosen one, with its check made again: the board's own settings,
    // what its test menu shows, are not changed. The game's own value is put back in the copies when "As the board
    // is set" is chosen again; a value the game changes itself while a choice holds (its test menu) is taken as its own
    struct BoardSetting {
        const char *id;
        uint32_t at[4];
        int count;   // (how many of the record's bytes: the corner icons' four switches)
        uint8_t first; // (the value of the first choice after "As the board is set"; each next one is one more)
    };
    constexpr BoardSetting kBoard[] = {
        {"board_enemy_level", {vf4::kEnemyLevel}, 1, 0}, {"board_life_1p", {vf4::kLife1P}, 1, 0},
        {"board_life_vs", {vf4::kLifeVs}, 1, 0},         {"board_rounds_1p", {vf4::kRounds1P}, 1, 1},
        {"board_rounds_vs", {vf4::kRoundsVs}, 1, 1},     {"board_time_1p", {vf4::kTime1P}, 1, 0},
        {"board_time_vs", {vf4::kTimeVs}, 1, 0},         {"board_stage_select", {vf4::kStageSelect}, 1, 0},
        {"board_continue", {vf4::kContinue}, 1, 0},
        {"board_corner_icons", {vf4::kCornerSwitches[0], vf4::kCornerSwitches[1], vf4::kCornerSwitches[2], vf4::kCornerSwitches[3]}, 4, 0},
    };
    constexpr size_t kBoardCount = sizeof kBoard / sizeof kBoard[0];
    struct BoardHeld {
        bool held = false;
        uint8_t own[4] = {}, put = 0;
    };
    std::array<BoardHeld, kBoardCount> g_board{};

    bool RecordInRam(Naomi &naomi) {
        for (const uint32_t copy : vf4::kRecordCopies) {
            if (Read<uint32_t>(naomi, copy) != vf4::kRecordMark) {
                return false; // (not read from the battery RAM yet)
            }
        }
        return true;
    }
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (!RecordInRam(naomi)) {
            return;
        }
        static const size_t first = FeatureIndex(kBoard[0].id);
        for (size_t n = 0; n < kBoardCount; n++) {
            const BoardSetting &s = kBoard[n];
            BoardHeld &h = g_board[n];
            const int choice = on[first + n];
            const uint32_t copy = vf4::kRecordCopies[0];
            if (choice > 0) {
                const uint8_t value = static_cast<uint8_t>(s.first + choice - 1);
                bool own = !h.held;
                for (int b = 0; b < s.count; b++) {
                    own = own || Read<uint8_t>(naomi, copy + s.at[b]) != value;
                }
                if (own) {
                    for (int b = 0; b < s.count; b++) {
                        h.own[b] = Read<uint8_t>(naomi, copy + s.at[b]);
                    }
                }
                for (const uint32_t c : vf4::kRecordCopies) {
                    for (int b = 0; b < s.count; b++) {
                        Write<uint8_t>(naomi, c + s.at[b], value);
                    }
                }
                h.held = true;
                h.put = value;
            } else if (h.held) {
                for (const uint32_t c : vf4::kRecordCopies) {
                    for (int b = 0; b < s.count; b++) {
                        if (Read<uint8_t>(naomi, c + s.at[b]) == h.put) {
                            Write<uint8_t>(naomi, c + s.at[b], h.own[b]);
                        }
                    }
                }
                h.held = false;
            }
        }
    }
    // The record's check (the NAOMI's: a CRC with 0x1021 added, not XORed, as the bits go out; as mvsc2's)
    uint16_t RecordCheck(const uint8_t *data, size_t size) {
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
    void KeepRecord(Naomi &naomi) {
        bool any = false;
        for (const BoardHeld &h : g_board) {
            any = any || h.held;
        }
        uint8_t *sram = naomi.sram.data();
        if (!any || naomi.sram.size() < vf4::kRecordInSram + 2 * vf4::kRecordSize) {
            return;
        }
        uint32_t size = 0;
        uint16_t check = 0;
        std::memcpy(&size, sram + vf4::kRecordSizeAt, 4);
        std::memcpy(&check, sram + vf4::kRecordCheckAt, 2);
        uint8_t *record = sram + vf4::kRecordInSram;
        if (size != vf4::kRecordSize || check != RecordCheck(record, size)) {
            return; // (not made yet, or the game in the middle of writing it: left alone)
        }
        bool changed = false;
        for (size_t n = 0; n < kBoardCount; n++) {
            const BoardHeld &h = g_board[n];
            for (int b = 0; h.held && b < kBoard[n].count; b++) {
                const uint32_t at = kBoard[n].at[b];
                if (record[at] == h.put && h.own[b] != h.put) {
                    record[at] = record[size + at] = h.own[b];
                    changed = true;
                }
            }
        }
        if (changed) {
            check = RecordCheck(record, size);
            std::memcpy(sram + vf4::kRecordCheckAt, &check, 2);
            std::memcpy(sram + vf4::kRecordCheckAt2, &check, 2);
        }
    }

    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        KeepRecord(naomi);
        // The boxes of the step the picture on the screen shows
        static const training::Row shown("boxes");
        static ShownBoxes picture(2); // (1 stood away from the fighters as a hit pushed them apart)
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

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static training::Carried<training::Frames, training::Combos, training::Reversal, std::array<bool, 2>, std::array<int, 2>, uint16_t, uint64_t> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_wasHit, g_sinceHurt, g_clockFull, g_clockFor);
        // (a frame that does not follow the last one, and is not one run again for a rollback, which puts back what that
        // frame had: a save state loaded, perhaps from another round, so the round's clock is not known; Refills reads it)
        if (naomi.frame != g_clockFor + 1) {
            g_clockFull = 0;
        }
        g_clockFor = naomi.frame;
        const bool fight = Fighting(naomi);
        if (fight) {
            CountFrames(naomi);
        } else {
            g_frames.Clear();
        }
        if (training::RoundAgain()) {
            g_frames.Clear();
            g_combos.Clear();
            Two().Afresh();
        }
        {
            // (the computer's level, with "Played by the game", as the Board page's choice of the computer's level)
            static const training::Row computerLevel("dummy_cpu_level");
            static const size_t enemyLevel = FeatureIndex("board_enemy_level");
            if (Two().Does(on) == training::kPlayedByGame && session::On() && computerLevel(on) > 0) {
                std::vector<int> board = on;
                board[enemyLevel] = kComputerLevels[std::min(computerLevel(on), 8) - 1];
                BoardFrame(naomi, board);
            } else {
                BoardFrame(naomi, on);
            }
        }
        DummyFrame(naomi, on, fight);
        Readouts(naomi, on, fight);
        Refills(naomi, on, fight);
        if (on[kFreePlay] && Read<uint32_t>(naomi, vf4::kCredits) < 2) {
            // Free play: the credits kept up (two players can join)
            Write<uint32_t>(naomi, vf4::kCredits, 9);
        }
    }

    // Training sessions (runtime/session.h)
    bool Selecting(Naomi &naomi) {
        return Read<uint32_t>(naomi, vf4::kMode) == vf4::kModeSelect && Read<uint32_t>(naomi, vf4::kStep) == vf4::kStepChoosing;
    }
    bool Choosing(Naomi &naomi) {
        return Selecting(naomi) && PlayersIn(naomi) == 3;
    }
    bool Chosen(Naomi &naomi, int player) {
        return Read<uint8_t>(naomi, vf4::kChosen + static_cast<uint32_t>(player)) != 0;
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = vf4::kCredits;
            s.playersInNow = PlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.corners = false;
            s.alwaysOn = {"infinite_health", "infinite_time"};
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
            {"infinite_time", session::kPage, "Infinite time",
             "The clock doesn't move. Always on in training, unless Clock runs is on.", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best. A full bar is 201.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. P punch, K kick, G guard.",
             0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack,
                             "Blue: where a player can be hit. Red: attacks. In 3D, boxes that overlap on screen can still miss.");
        // The Board page (kBoard's order)
        constexpr const char *kAsSet = "As the board is set";
        g.features.push_back({"board_enemy_level", "Board", "Computer's level",
                              "How well the computer plays. Default: Normal.", 0,
                              {kAsSet, "Very easy", "Easy", "Normal", "Hard", "Very hard"}});
        g.features.push_back({"board_life_1p", "Board", "Life against the computer",
                              "How much life each fighter has in a game against the computer (ENERGY). Default: 200.", 0,
                              {kAsSet, "180", "200", "220", "240"}});
        g.features.push_back({"board_life_vs", "Board", "Life in versus",
                              "How much life each fighter has in a versus game (ENERGY VS). Default: 200.", 0,
                              {kAsSet, "180", "200", "220", "240"}});
        g.features.push_back({"board_rounds_1p", "Board", "Rounds against the computer",
                              "The rounds a player must win to win a match against the computer (MATCH POINT). Default: 2.", 0,
                              {kAsSet, "1", "2", "3", "4", "5"}});
        g.features.push_back({"board_rounds_vs", "Board", "Rounds in versus",
                              "The rounds a player must win to win a versus match (MATCH POINT VS). Default: 2.", 0,
                              {kAsSet, "1", "2", "3", "4", "5"}});
        g.features.push_back({"board_time_1p", "Board", "Round time against the computer",
                              "How long a round against the computer lasts, in seconds (TIME LIMIT). Default: 30.", 0,
                              {kAsSet, "30", "45", "60"}});
        g.features.push_back({"board_time_vs", "Board", "Round time in versus",
                              "How long a versus round lasts, in seconds (TIME LIMIT VS). Default: 30.", 0,
                              {kAsSet, "30", "45", "60"}});
        g.features.push_back({"board_stage_select", "Board", "Stage select",
                              "Whether the stage is picked at random or by the player (STAGE SELECT). Default: at random.", 0,
                              {kAsSet, "At random", "By the player"}});
        g.features.push_back({"board_continue", "Board", "Continue", "Whether a game lost against the computer can be continued (CONTINUE). Default: on.", 0,
                              {kAsSet, "On", "Off"}});
        g.features.push_back({"board_corner_icons", "Board", "Card and network icons",
                              "The card reader and network icons in the bottom corners, which do nothing here. Off: hidden.", 0,
                              {kAsSet, "Off"}});
        g.wideDescription = "16:9 in fights: more of the stage, nothing stretched. The title, menus and select stay 4:3 in the "
                            "middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.session = &Session();
        g.pictureByGpu = true;
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            const uint32_t n = static_cast<uint32_t>(side);
            Write<uint8_t>(naomi, vf4::kHuman + n, Read<uint8_t>(naomi, vf4::kHuman + (1 - n)));
            Write<uint32_t>(naomi, vf4::Fighter(side) + vf4::kBodyFlags, Read<uint32_t>(naomi, vf4::Fighter(side) + vf4::kBodyFlags) | vf4::kBodyByPerson);
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
