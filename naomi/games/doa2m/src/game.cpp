// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Dead or Alive 2 Millennium: the game's features (games/doa2m/PROGRESS.md), from what doa2m.h knows of its RAM: free
// play, straight to the title, and the training mode (a session of two players' fight, the clock and health kept, an
// input display, a combo readout, frame data, hit boxes, the dummy)
#include "doa2m.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace naomicomp {

namespace {
    namespace d2 = doa2m;

    // (the features written here, in this order)
    enum Feature { kFreePlay, kStraightToTitle, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kFrameData, kFrameMeter, kInfiniteHealth, kTagBattle, kBoardDifficulty, kBoardLife, kBoardMatchPoint, kBoardLifeGauge, kBoardSetTime };

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.stuns = false;
        // (DOA2 guards with its Free button: the dummy says when, and Free is pressed here)
        o.guardedByGame = true;
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

    training::InputHistory g_inputs;
    training::Frames g_frames;
    training::Combos g_combos;
    training::Reversal g_reversal;
    std::array<uint32_t, 2> g_healthBefore{}; // (each side's health the frame before: a drop is a hit)
    std::array<int, 2> g_sinceHurt{};         // (Health refills: frames since each side was last hit)
    std::array<bool, 2> g_wasInHit{};
    std::array<uint32_t, 2> g_full{}; // (each side's health as its round began: what Health refills fill it to)
    constexpr uint16_t kDown = 0x1000;
    constexpr int kReversalButtons[4] = {2, 2, 3, 3}; // (the row's punches: P, the second button; its kicks: K)
    // What player 1's attacks look like to the guard, as each frame left it, by the board's frame number (frames run
    // again, as rollback runs them, start from what the frame before them left)
    struct GuardState {
        int guardFor = 0; // (the frames something may still be coming for)
        uint16_t pressedLast = 0;
    };
    GuardState g_guard[64];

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
    uint32_t Health(Naomi &naomi, int side) {
        return Read<uint16_t>(naomi, d2::Fighter(side) + d2::kHealth);
    }

    // The board's settings: the one chosen written while it is (0 "as the board is set"), the game's own put back after
    constexpr uint32_t kSettings[] = {d2::kSetCpuDifficulty, d2::kSetStoryLife, d2::kSetVsMatchPoint, d2::kSetVsLifeGauge,
                                      d2::kSetVsSetTime};
    std::array<int, 5> g_own{-1, -1, -1, -1, -1};
    void Settings(Naomi &naomi, const std::vector<int> &on) {
        for (int n = 0; n < 5; n++) {
            const uint32_t at = kSettings[n];
            const int value = on[kBoardDifficulty + n] - 1;
            if (value >= 0) {
                if (g_own[n] < 0 || Byte(naomi, at) != value) {
                    g_own[n] = Byte(naomi, at); // (the game's own, also as it reads its save at the start)
                }
                Write<uint8_t>(naomi, at, static_cast<uint8_t>(value));
            } else if (g_own[n] >= 0) {
                Write<uint8_t>(naomi, at, static_cast<uint8_t>(g_own[n]));
                g_own[n] = -1;
            }
        }
    }

    bool InMatch(Naomi &naomi) {
        const uint8_t step = Byte(naomi, d2::kStep);
        return step == d2::kStepStory || step == d2::kStepTimeAttack || step == d2::kStepSurvival || step == d2::kStepTagFight;
    }
    // A round is being fought: the players have their controls
    // Online sets (Game::matchResult): in a two-player fight 0 until a side has won the rounds the board's VS MATCH POINT
    // asks (a tag battle: one, whatever it says: both tag matches of an online check's random play ended at the first
    // round won, the loser leaving, with the board set to two), then that side (3 if both have: a double knock-out); -1
    // out of one. The deciding knock-out's count goes up while both players are still in (the loser leaves ~185 frames on)
    int MatchResult(Naomi &naomi) {
        if (!InMatch(naomi)) {
            return -1;
        }
        const int need = Byte(naomi, d2::kStep) == d2::kStepTagFight ? 1 : Byte(naomi, d2::kSetVsMatchPoint) + 1;
        const int one = Byte(naomi, d2::Fighter(0) + d2::kRoundsWon), two = Byte(naomi, d2::Fighter(1) + d2::kRoundsWon);
        if (need > 5 || (one < need && two < need)) {
            return 0;
        }
        return one >= need && two >= need ? 3 : one >= need ? 1 : 2;
    }
    // Both players in a two-player fight (a tag battle too), not a training session
    bool Versus(Naomi &naomi) {
        return InMatch(naomi) && Read<uint32_t>(naomi, d2::kPlayerInOne) && Read<uint32_t>(naomi, d2::kPlayerInTwo) && !session::On();
    }
    bool Fighting(Naomi &naomi) {
        return InMatch(naomi) && Byte(naomi, d2::kRoundPart) == d2::kRoundFought;
    }
    uint8_t StateOf(Naomi &naomi, int side) {
        return Byte(naomi, d2::kState + static_cast<uint32_t>(side));
    }
    // Being hit (not guarding it)
    bool HitTaken(Naomi &naomi, int side) {
        return StateOf(naomi, side) == d2::kStateHit;
    }
    training::Frames::Doing Doing(Naomi &naomi, int side) {
        switch (StateOf(naomi, side)) {
        case d2::kStateHit:
            return training::Frames::kHitStun;
        case d2::kStateGuarded:
            return training::Frames::kGuardStun;
        case d2::kStateMove: {
            const uint8_t phase = Byte(naomi, d2::kMovePhase + static_cast<uint32_t>(side));
            return phase == d2::kPhaseActive ? training::Frames::kActive
                   : phase == d2::kPhaseRecovery ? training::Frames::kRecovery
                                                 : training::Frames::kStartup;
        }
        default:
            return training::Frames::kFree;
        }
    }
    void CountFrames(Naomi &naomi) {
        bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {};
        for (int side = 0; side < 2; side++) {
            const uint8_t state = StateOf(naomi, side);
            hit[side] = state == d2::kStateHit;
            stunned[side] = hit[side] || state == d2::kStateGuarded;
            busy[side] = state == d2::kStateMove;
            active[side] = busy[side] && Byte(naomi, d2::kMovePhase + static_cast<uint32_t>(side)) == d2::kPhaseActive;
        }
        g_frames.Frame(busy, active, stunned, hit);
    }
    // Which way a player looks: left when it stands right of the other (their places across the arena; the camera turns
    // with them, so this is the screen's left and right as long as nobody side-steps far round)
    bool LooksLeft(Naomi &naomi, int side) {
        const float me = Read<float>(naomi, d2::Fighter(side) + d2::kAcross), other = Read<float>(naomi, d2::Fighter(1 - side) + d2::kAcross);
        return me == other ? side == 1 : me > other;
    }

    // What the game tests for a hit (doa2m.h kAttackKinds), as the camera sees it: a ball is a circle, a capsule a circle
    // at each end and the two lines along its sides
    void AddBoxes(Naomi &naomi, const std::vector<int> &on, std::vector<HudBox> &boxes) {
        const float across = Read<float>(naomi, d2::kPictureScale) / 640, up = Read<float>(naomi, d2::kPictureScale) / 480;
        if (!(across > 0.1f && across < 20 && up > 0.1f && up < 20)) {
            return;
        }
        float m[16];
        for (uint32_t k = 0; k < 16; k++) {
            m[k] = Read<float>(naomi, d2::kCameraView + 4 * k);
        }
        struct Circle {
            float x = 0, y = 0, wide = 0; // (in heights of the picture, from its middle)
            bool seen = false;
        };
        const auto circleOf = [&](uint32_t place, float wide) {
            float at[3], view[3];
            for (uint32_t k = 0; k < 3; k++) {
                at[k] = Read<float>(naomi, place + 4 * k);
            }
            for (uint32_t k = 0; k < 3; k++) {
                view[k] = at[0] * m[k] + at[1] * m[4 + k] + at[2] * m[8 + k] + m[12 + k];
            }
            Circle c;
            const float away = -view[2];
            c.seen = away > 0.1f && wide > 0; // (or behind the camera)
            if (c.seen) {
                c.x = up * view[0] / away, c.y = -up * view[1] / away, c.wide = up * wide / away;
                c.seen = std::isfinite(c.x + c.y + c.wide);
            }
            return c;
        };
        const float shape = across / up; // (a height's worth of picture, in its widths)
        const auto put = [&](const Circle &c, unsigned kind) {
            HudBox box;
            box.round = true;
            box.left = 0.5f + shape * (c.x - c.wide), box.right = 0.5f + shape * (c.x + c.wide);
            box.top = 0.5f + c.y - c.wide, box.bottom = 0.5f + c.y + c.wide;
            if (c.seen && training::StyleBox(on, kind, box)) {
                boxes.push_back(box);
            }
        };
        for (uint32_t side = 0; side < 2; side++) {
            const uint32_t fighter = d2::Fighter(static_cast<int>(side));
            const uint8_t state = Byte(naomi, fighter + d2::kRecordState);
            const auto among = [state](const auto &states) { return std::find(std::begin(states), std::end(states), state) != std::end(states); };
            const bool safe = among(d2::kSafeStates) || (among(d2::kSafeWhileGuarded) && Byte(naomi, fighter + d2::kRecordGuarded) == 1);
            for (uint32_t n = 0; n < d2::kPartCount && !safe; n++) {
                const uint8_t kind = Byte(naomi, d2::kPartKinds + 32 * side + 2 * n);
                if (kind == d2::kKindBall) {
                    put(circleOf(d2::kBallPlaces + 192 * side + 12 * n, Read<float>(naomi, d2::kBallWides + 64 * side + 4 * n)), training::kBoxHurt);
                } else if (kind == d2::kKindCapsule) {
                    const uint32_t ends = d2::kCapsuleEnds + 384 * side + 24 * n;
                    const float wide = Read<float>(naomi, d2::kCapsuleWides + 64 * side + 4 * n);
                    const Circle a = circleOf(ends, wide), b = circleOf(ends + 12, wide);
                    put(a, training::kBoxHurt);
                    put(b, training::kBoxHurt);
                    // The lines that touch both circles (none where one hides the other)
                    const float dx = b.x - a.x, dy = b.y - a.y, far = std::sqrt(dx * dx + dy * dy);
                    HudBox line;
                    line.line = true;
                    if (!a.seen || !b.seen || !(far > std::abs(a.wide - b.wide) + 0.001f) || !training::StyleBox(on, training::kBoxHurt, line)) {
                        continue;
                    }
                    const float along = (a.wide - b.wide) / far, out = std::sqrt(1 - along * along);
                    for (const float way : {-1.0f, 1.0f}) {
                        const float nx = (dx * along - way * dy * out) / far, ny = (dy * along + way * dx * out) / far;
                        line.left = 0.5f + shape * (a.x + nx * a.wide), line.top = 0.5f + a.y + ny * a.wide;
                        line.right = 0.5f + shape * (b.x + nx * b.wide), line.bottom = 0.5f + b.y + ny * b.wide;
                        boxes.push_back(line);
                    }
                }
            }
            if (Byte(naomi, fighter + d2::kRecordPhase) != d2::kPhaseActive) {
                continue;
            }
            for (uint32_t n = 0; n < d2::kAttackCount; n++) {
                if (Byte(naomi, d2::kAttackKinds + 30 * side + 2 * n) == d2::kKindBall) {
                    put(circleOf(d2::kAttackPlaces + 180 * side + 12 * n, Read<float>(naomi, d2::kAttackWides + 60 * side + 4 * n)), training::kBoxAttack);
                }
            }
        }
    }

    // For the dummy: something of player 1's may be coming from the frame player 1 presses Punch or Kick, and while
    // player 1 is in a move
    bool Coming(Naomi &naomi) {
        GuardState st = g_guard[(naomi.frame - 1) & 63];
        const uint16_t pressed = naomi.mie.inputs.player[0] & (d2::kPunch | d2::kKick);
        const training::Frames::Doing doing = Doing(naomi, 0);
        if (pressed & ~st.pressedLast) {
            st.guardFor = 20;
        } else if (doing == training::Frames::kStartup || doing == training::Frames::kActive) {
            st.guardFor = std::max(st.guardFor, 4);
        } else if (st.guardFor > 0) {
            st.guardFor--;
        }
        st.pressedLast = pressed;
        g_guard[naomi.frame & 63] = st;
        return st.guardFor > 0;
    }

    // "Played by the game" is the game's own one-player fight: chosen before a training session's Start, the session
    // does not take player 2 in (PlayersIn says it is), so the character select ends with player 1's choice and the
    // computer fights player 2's side, as in Story mode
    bool ComputerChosen(const std::vector<int> &on) {
        return Two().Does(on) == training::kPlayedByGame;
    }
    bool g_computerAsked = false; // (as the last frame's features had it: the session's callbacks are not given them)

    // Player 2's side in a fight: the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row guards("dummy_guard"), button("reversal");
        const bool computer = ComputerChosen(on);
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        if (fight) {
            view.doing = Doing(naomi, 1);
            view.onRight = !LooksLeft(naomi, 0);
            view.x = Read<float>(naomi, d2::Fighter(1) + d2::kAcross);
            view.y = Read<float>(naomi, d2::Fighter(1) + d2::kUp);
            view.attackInRange = guards(on) && Coming(naomi);
            // (the height of what is coming is not read yet: guarded standing, which takes highs and mids)
            view.guardStanding = true;
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (computer || !fight) {
            return;
        }
        if (Two().GuardsNow()) {
            // (Free, crouching where the row asks for it: Free held with the stick down guards lows)
            in.player[1] = static_cast<uint16_t>(in.player[1] | d2::kFree);
            if (guards(on) == training::kGuardsCrouching) {
                in.player[1] = static_cast<uint16_t>(in.player[1] | kDown);
            }
        }
        // An answer with a button, as its stun ends
        if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), !view.onRight, kReversalButtons)) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
        }
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on, bool fight) {
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.24f}, {0.24f}};
        if (on[kDamage] && fight) {
            for (int side = 0; side < 2; side++) {
                const uint32_t health = Health(naomi, side);
                const bool hit = HitTaken(naomi, side);
                g_combos.Frame(side, health, hit, g_wasInHit[side]);
                g_wasInHit[side] = hit;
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
                g_inputs.Hud(player, d2::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] && fight));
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
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }

    // The clock and the health: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on, bool fight) {
        if (on[kInfiniteTime] && fight) {
            // (in a training session the clock may run: from 99 again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Byte(naomi, d2::kClockSeconds) <= 1) {
                Write<uint8_t>(naomi, d2::kClockSeconds, d2::kClockFull);
            }
        }
        if (on[kInfiniteHealth] && InMatch(naomi) && Byte(naomi, d2::kRoundPart) != d2::kRoundIntro) {
            // Health full again at once, or once a side has not been hit for a moment; until then it is held above what
            // a combo takes, so that nobody is knocked out
            constexpr uint32_t kLeast = 150;
            for (int side = 0; side < 2; side++) {
                const uint32_t health = Health(naomi, side);
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
                const uint32_t to = full ? (g_full[side] ? g_full[side] : d2::kHealthFull) : std::max(health, kLeast);
                Write<uint16_t>(naomi, d2::Fighter(side) + d2::kHealth, static_cast<uint16_t>(to));
                g_combos.Refilled(side, to);
            }
        }
        for (int side = 0; side < 2; side++) {
            g_healthBefore[side] = Health(naomi, side);
            if (InMatch(naomi) && Byte(naomi, d2::kRoundPart) == d2::kRoundIntro && g_healthBefore[side]) {
                g_full[side] = g_healthBefore[side]; // (full as the round begins: the board's life setting, or a tag battle's)
            }
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static training::Carried<training::Frames, training::Combos, training::Reversal, std::array<uint32_t, 2>, std::array<int, 2>, std::array<bool, 2>, std::array<uint32_t, 2>> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_healthBefore, g_sinceHurt, g_wasInHit, g_full);
        const bool fight = Fighting(naomi);
        if (fight) {
            CountFrames(naomi);
        } else {
            g_frames.Clear();
        }
        if (training::RoundAgain()) {
            g_frames.Clear();
            g_combos.Clear();
            g_reversal.Clear();
            Two().Afresh();
        }
        for (int side = 0; side < 2; side++) {
            const bool dropped = Health(naomi, side) < g_healthBefore[side];
            g_sinceHurt[side] = dropped ? 0 : std::min(g_sinceHurt[side] + 1, training::kRefillAfter);
        }
        g_computerAsked = ComputerChosen(on);
        DummyFrame(naomi, on, fight);
        Readouts(naomi, on, fight);
        Refills(naomi, on, fight);
        Settings(naomi, on);
        if (on[kFreePlay] && Read<uint32_t>(naomi, d2::kCredits) < 2) {
            // Free play: the credits kept up (two players can join)
            Write<uint32_t>(naomi, d2::kCredits, 9);
        }
        if (on[kTagBattle] && session::On() && Byte(naomi, d2::kStep) == d2::kStepChoosing && Byte(naomi, d2::kSelectScreen) == d2::kModeSelect) {
            // Tag battle in a training session: the mode select's cursor held on it (the game takes it as its count ends)
            Write<uint8_t>(naomi, d2::kModeCursor, d2::kModeTag);
            Write<uint8_t>(naomi, d2::kModeCursor + 1, d2::kModeTag);
        }
        if (on[kStraightToTitle] && Byte(naomi, d2::kStep) == d2::kStepAttract && Read<uint32_t>(naomi, d2::kIoTestLeft) > 1) {
            // Straight to the title: the I/O board's test at the start (some 50 seconds of a countdown) ended at once
            Write<uint32_t>(naomi, d2::kIoTestLeft, 1);
        }
    }
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        // The boxes of the step the picture on the screen shows
        static const training::Row shown("boxes");
        static ShownBoxes picture(1); // (2 had a punch's balls a frame behind the arm)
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

    // Training sessions (runtime/session.h): the way there is player 1's Start (the mode select then takes Story mode by
    // itself) and player 2's at the character select, which then has both players choose
    uint8_t PlayersIn(Naomi &naomi) {
        const bool one = Read<uint32_t>(naomi, d2::kPlayerInOne) != 0;
        // (the computer to play player 2: player 2 said to be in with player 1, so that the session does not take it in)
        const bool two = Read<uint32_t>(naomi, d2::kPlayerInTwo) != 0 || (one && g_computerAsked && session::On());
        return static_cast<uint8_t>((one ? 1 : 0) | (two ? 2 : 0));
    }
    bool Selecting(Naomi &naomi) {
        return Byte(naomi, d2::kStep) == d2::kStepChoosing && Byte(naomi, d2::kSelectScreen) == d2::kCharacterSelect;
    }
    bool Choosing(Naomi &naomi) {
        return Selecting(naomi) && PlayersIn(naomi) == 3;
    }
    bool Chosen(Naomi &naomi, int player) {
        if (player == 1 && g_computerAsked && session::On() && !Read<uint32_t>(naomi, d2::kPlayerInTwo)) {
            return Byte(naomi, d2::kChosenOne) != 0; // (the computer's fighter: the game's own choice)
        }
        return Byte(naomi, player ? d2::kChosenTwo : d2::kChosenOne) != 0;
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = d2::kCredits;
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
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the I/O board's test at start-up (about 50 seconds). Off: as the board does.",
             recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time", "The round's clock stays at 99. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. F free, P punch, K kick.",
             0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"training_tag", session::kPage, "Tag battle",
             "Train two against two. Free, Punch and Kick together: tag. From the next Start.",
             0, {}},
        };
        g.features.push_back({"board_difficulty", "Board", "Difficulty",
                              "How well the computer fights. Default: Normal.",
                              0, {"As the board is set", "Beginner", "Normal", "Hard", "Very hard"}});
        g.features.push_back({"board_life", "Board", "Story life", "LIFE (the STORY MODE page), 1 to 5. Default: 2.", 0,
                              {"As the board is set", "1", "2", "3", "4", "5"}});
        g.features.push_back({"board_match_point", "Board", "Versus rounds",
                              "VS MATCH POINT: the rounds to win a versus match, 1 to 5. Default: 2.", 0,
                              {"As the board is set", "1", "2", "3", "4", "5"}});
        g.features.push_back({"board_life_gauge", "Board", "Versus life",
                              "VS LIFE GAUGE: how much health each side has in a versus match. Default: Normal.", 0,
                              {"As the board is set", "Smallest", "Small", "Normal", "Large", "Largest", "No limit"}});
        g.features.push_back({"board_set_time", "Board", "Versus round time",
                              "VS SET TIME: a versus round's clock. Default: 40 seconds.", 0,
                              {"As the board is set", "30 seconds", "40 seconds", "50 seconds", "60 seconds", "No limit"}});
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack,
                             "Blue: where a player can be hit. Red: attacks. In 3D, boxes that overlap on screen can still miss.");
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.session = &Session();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            Write<uint8_t>(naomi, d2::Fighter(side) + d2::kByPad, 1);
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
