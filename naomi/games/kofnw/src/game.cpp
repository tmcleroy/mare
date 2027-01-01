// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The King of Fighters Neowave: the game's features (games/kofnw/PROGRESS.md), from what kofnw.h knows of its RAM: free
// play, the training mode (a session of two players' match, the clock, the health and the gauges kept, the readouts, the
// hit boxes, the dummy), the hidden characters and the board's settings
#include "kofnw.h"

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
    namespace nw = kofnw;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kPowerRefills, kGuardRefills, kStunGuard,
        kFrameData, kFrameLog, kFrameMeter, kHidden, kBoardLanguage, kBoardDifficulty, kBoardTime, kBoardWinLimit
    };

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.getUp = {"As the game has it", "Recovery roll", "At random"};
        o.getUpWords = "How player 2 gets up. Recovery roll: rolls away on landing, where the game allows it.";
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

    // A box the game tested in its last step: whose record, what it is, and its edges (across the stage, down the screen)
    struct Tested {
        uint32_t object = 0;
        uint8_t kind = 0;
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    };

    // What a player asked for on the select: each pick as it was made, and whether its hidden character is wanted
    struct Wish {
        std::array<uint8_t, nw::kMembersEach> picks{0xFF, 0xFF, 0xFF};
        std::array<bool, nw::kMembersEach> hidden{};
        int sinceHeld = 60; // (frames since E was last held)
    };

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Reversal g_reversal;
    training::Frames g_frames;
    training::MoveLog g_moves;
    std::array<int, 2> g_healthBefore{}; // (the fighter's health the frame before: a drop is a hit)
    std::array<int, 2> g_sinceHurt{};    // (Health refills: frames since each side was last hit)
    std::array<bool, 2> g_wasHit{};
    std::vector<Tested> g_tested;               // (what the game's box test was given: AtBoxTest)
    bool g_wasFalling = false, g_rolls = false; // (the dummy knocked down, and to roll as it lands)
    int g_guardFor = 0;                         // (the frames something of player 1's may still be coming for)
    std::array<Wish, 2> g_wishes;
    std::array<int, 2> g_ownLevels{-1, -1};     // (the game's own computer levels, while "CPU difficulty" has them)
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

    // The character select, and after it the screen the order is chosen on: both teams picked, an order still to come
    bool Selects(Naomi &naomi) {
        return Byte(naomi, nw::kSelecting) == nw::kSelectRuns && Byte(naomi, nw::kPlayersIn) != 0;
    }
    bool Picked(Naomi &naomi, int side) {
        for (uint32_t n = 0; n < nw::kMembersEach; n++) {
            if (Byte(naomi, nw::Team(side) + nw::kPicks + n) == 0xFF) {
                return false;
            }
        }
        return true;
    }
    bool Ordered(Naomi &naomi, int side) {
        for (uint32_t n = 0; n < nw::kMembersEach; n++) {
            if (Byte(naomi, nw::Team(side) + nw::kOrder + n) >= nw::kMembersEach) {
                return false;
            }
        }
        return true;
    }
    bool Versus(Naomi &naomi) {
        return Byte(naomi, nw::kPlayersIn) == 3;
    }
    bool Orders(Naomi &naomi) {
        return Versus(naomi) && !Selects(naomi) && Picked(naomi, 0) && Picked(naomi, 1) && !(Ordered(naomi, 0) && Ordered(naomi, 1));
    }
    bool Beaten(Naomi &naomi, int side) {
        return Byte(naomi, nw::Team(side) + nw::kLost) >= nw::kMembersEach;
    }
    bool InMatch(Naomi &naomi) {
        return Byte(naomi, nw::kPlayersIn) != 0 && !Selects(naomi) && Picked(naomi, 0) && Picked(naomi, 1) && Ordered(naomi, 0) && Ordered(naomi, 1);
    }
    // A round is being fought: the players have their controls and it is not decided
    bool Fighting(Naomi &naomi) {
        return InMatch(naomi) && (Byte(naomi, nw::kControls) & nw::kControlsGiven) && Byte(naomi, nw::kRoundOver) == 0;
    }

    template <typename T>
    T Of(Naomi &naomi, int side, uint32_t field) {
        return Read<T>(naomi, nw::Fighter(side) + field);
    }
    int Health(Naomi &naomi, int side) {
        return std::max<int>(Of<int16_t>(naomi, side, nw::kHealth), 0);
    }
    int Across(Naomi &naomi, int side) {
        return Of<int16_t>(naomi, side, nw::kAcrossWhole);
    }
    // Which way a player looks: left when it stands right of the other
    bool LooksLeft(Naomi &naomi, int side) {
        const int me = Across(naomi, side), other = Across(naomi, 1 - side);
        return me == other ? side == 1 : me > other;
    }

    training::Frames::Doing Doing(Naomi &naomi, int side) {
        using Frames = training::Frames;
        const uint8_t one = Of<uint8_t>(naomi, side, nw::kDoing1), two = Of<uint8_t>(naomi, side, nw::kDoing2);
        const uint16_t action = Of<uint16_t>(naomi, side, nw::kActionNumber);
        if (action >= nw::kActionThrownFirst && action <= nw::kActionThrownLast) {
            return Frames::kHeld;
        }
        if ((two & nw::kReeling) == nw::kReeling || Of<uint8_t>(naomi, side, nw::kHitCount)) {
            return Frames::kHitStun;
        }
        if (two & nw::kGuardHit) {
            return Frames::kGuardStun;
        }
        const bool air = one & nw::kInAir;
        if ((one & nw::kAttacking) || (two & nw::kThrowing) || (Of<uint8_t>(naomi, side, nw::kDoing0) & nw::kRolling) ||
            (!air && !(Of<uint8_t>(naomi, side, nw::kMayStart) & nw::kMayAttack))) {
            return Frames::kStartup;
        }
        return air ? Frames::kAir : Frames::kFree;
    }

    bool IsFighter(uint32_t object) {
        return object == nw::Fighter(0) || object == nw::Fighter(1);
    }
    // One of an object's boxes, across the stage and down the screen as the game's own test has them (KOF 2002's)
    Tested BoxAt(Naomi &naomi, uint32_t object, uint32_t at, uint8_t kind) {
        const float across = static_cast<float>(Read<int8_t>(naomi, at + 1)), down = static_cast<float>(Read<int8_t>(naomi, at + 2));
        const float halfWide = static_cast<float>(Byte(naomi, at + 3)), halfHigh = static_cast<float>(Byte(naomi, at + 4));
        const bool right = Byte(naomi, object + nw::kFacing) & 1;
        const float x = static_cast<float>(Read<int16_t>(naomi, object + nw::kAcrossWhole)) + (right ? -across : across);
        const float y = static_cast<float>(Read<int16_t>(naomi, object + nw::kScreenDown) - nw::kPictureTop) + down;
        return {object, kind, x - halfWide, y - halfHigh, x + halfWide, y + halfHigh};
    }
    // As the game is about to test them (an attack that lands is taken away in there, so after the frame it is gone):
    // every box of the objects on its list (nothing of the game's changed)
    bool AtBoxTest(SH4 &, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        g_tested.clear();
        const int count = std::clamp<int>(Read<int16_t>(naomi, nw::kAttackersCount), 0, nw::kAttackersMost);
        for (int n = 0; n < count; n++) {
            const uint32_t object = nw::kObjects + Read<uint16_t>(naomi, nw::kAttackers + 2 * static_cast<uint32_t>(n));
            const uint8_t there = Byte(naomi, object + nw::kBoxesThere);
            for (uint32_t box = 0; box < 4; box++) {
                const uint32_t at = object + nw::kBoxes + box * nw::kBoxSize;
                const uint8_t kind = Byte(naomi, at);
                // (an attack in the second place is not one the game tests)
                if (!(there >> box & 1) || !kind || (box == 1 && nw::KindIs(kind) == nw::kIsAttack)) {
                    continue;
                }
                const bool attack = nw::KindIs(kind) == nw::kIsAttack;
                if (attack || nw::KindIs(kind) != nw::kIsShotHurt) {
                    g_tested.push_back(BoxAt(naomi, object, at, static_cast<uint8_t>(attack ? (IsFighter(object) ? training::kBoxAttack : training::kBoxShot)
                                                                                            : training::kBoxHurt)));
                }
            }
        }
        return false;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(nw::kBoxTest, AtBoxTest, &naomi);
    }
    bool AttackOut(uint32_t object) {
        return std::any_of(g_tested.begin(), g_tested.end(), [&](const Tested &t) { return t.object == object && t.kind == training::kBoxAttack; });
    }
    bool ShotOut(Naomi &naomi, int side) {
        return std::any_of(g_tested.begin(), g_tested.end(), [&](const Tested &t) {
            return t.kind == training::kBoxShot && (Byte(naomi, t.object + nw::kSide) & 1) == side;
        });
    }

    // Frame data: what both sides' fighters did in the last frame
    void FramesFrame(Naomi &naomi) {
        using Frames = training::Frames;
        bool busy[2], active[2], stunned[2], hit[2], frozen[2], air[2], held[2];
        for (int side = 0; side < 2; side++) {
            const Frames::Doing doing = Doing(naomi, side);
            held[side] = doing == Frames::kHeld;
            hit[side] = held[side] || doing == Frames::kHitStun;
            stunned[side] = hit[side] || doing == Frames::kGuardStun;
            frozen[side] = false;
            busy[side] = doing == Frames::kStartup;
            active[side] = busy[side] && AttackOut(nw::Fighter(side));
            air[side] = doing == Frames::kAir;
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }

    // "Played by the game": the game's own computer player on player 2's fighter for as long as the row says so, and its
    // level held where "CPU difficulty" has it (the game's own put back after)
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row level("dummy_cpu_level");
        const bool computer = Two().Does(on) == training::kPlayedByGame && Versus(naomi);
        if (Versus(naomi)) {
            const uint32_t at = nw::Fighter(1) + nw::kSide;
            const uint8_t side = Byte(naomi, at);
            Write<uint8_t>(naomi, at, static_cast<uint8_t>(computer ? side | nw::kComputer : side & ~nw::kComputer));
        }
        constexpr uint32_t kLevels[2] = {nw::kSetDifficulty, nw::kSetDifficultyAgain};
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
            const uint8_t one = Of<uint8_t>(naomi, 0, nw::kDoing1);
            view.doing = Doing(naomi, 1);
            view.onRight = !LooksLeft(naomi, 0);
            view.x = static_cast<float>(Across(naomi, 1));
            view.oneX = static_cast<float>(Across(naomi, 0));
            view.move = Of<uint16_t>(naomi, 1, nw::kActionNumber);
            view.y = static_cast<float>(Of<int16_t>(naomi, 1, nw::kUpWhole));
            view.stunned = Of<int16_t>(naomi, 1, nw::kStun) <= 0;
            // (from the frame player 1's attack begins to a moment after it ends, and while something thrown is out)
            g_guardFor = (one & nw::kAttacking) || ShotOut(naomi, 0) ? 6 : std::max(g_guardFor - 1, 0);
            view.attackInRange = guards(on) && g_guardFor > 0;
            // (as the attack needs, which its record says from its start; an attack from the air is guarded standing)
            const uint8_t how = Of<uint8_t>(naomi, 0, nw::kAttackGuard);
            view.guardStanding = (one & nw::kAttacking) && ((how & nw::kGuardHigh) || (!(how & nw::kGuardLow) && (one & nw::kInAir)));
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (!fight) {
            return;
        }
        ComputerFrame(naomi, on);
        // Knocked down: A and B together, pressed afresh every four frames while it falls, until it lands
        const bool falling = training::Reeling(view.doing) && (Of<uint8_t>(naomi, 1, nw::kDoing1) & nw::kInAir);
        if (falling && !g_wasFalling) {
            g_rolls = getsUp(on) == 1 || (getsUp(on) == 2 && Two().OneInTwo());
        }
        g_wasFalling = falling;
        if (falling && getsUp(on) && g_rolls) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | (naomi.frame % 4 < 2 ? nw::kA | nw::kB : 0));
        }
        // An answer with a button, as its stun ends
        if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), !view.onRight, kReversalButtons)) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
        }
    }

    const char *CharacterName(Naomi &naomi, int side) {
        const uint8_t place = Byte(naomi, nw::Team(side) + nw::kOrder + std::min<uint32_t>(Byte(naomi, nw::Team(side) + nw::kLost), nw::kMembersEach - 1));
        const uint8_t number = place < nw::kMembersEach ? Byte(naomi, nw::Team(side) + nw::kPicks + place) : 0xFF;
        return number < std::size(nw::kCharacterNames) ? nw::kCharacterNames[number] : "?";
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
            // Each side's stun (dizzy at 0) and guard gauge (crushed at 0)
            for (int side = 0; side < 2; side++) {
                char stun[24], guarding[24];
                snprintf(stun, sizeof(stun), "stun %d / %d", nw::kFull - std::max<int>(Of<int16_t>(naomi, side, nw::kStun), 0), nw::kFull);
                snprintf(guarding, sizeof(guarding), "guard %d / %d", std::max<int>(Of<int16_t>(naomi, side, nw::kGuard), 0), nw::kFull);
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
                g_inputs.Hud(player, nw::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] != 0));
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
                    start.character = CharacterName(naomi, n);
                    start.input = training::Notation(naomi.mie.inputs.player[n], LooksLeft(naomi, n), nw::kButtonNames);
                    start.air = Of<uint8_t>(naomi, n, nw::kDoing1) & nw::kInAir;
                    start.id = Of<uint16_t>(naomi, n, nw::kActionNumber);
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
            // (in a training session the clock may run: from 60 again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Byte(naomi, nw::kClock) <= 1) {
                Write<uint8_t>(naomi, nw::kClock, nw::kClockFull);
                Write<uint8_t>(naomi, nw::kClockFrames, Byte(naomi, nw::kClockSecond));
            }
        }
        for (int side = 0; side < 2; side++) {
            const uint32_t fighter = nw::Fighter(side);
            if (on[kInfiniteHealth]) {
                // Health full again at once, or once a side has not been hit for a moment; until then it is held above
                // what a hit takes, so that nobody is knocked out
                constexpr int16_t kLeast = 60;
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
                Write<int16_t>(naomi, fighter + nw::kHealth, full ? nw::kFull : std::max(Read<int16_t>(naomi, fighter + nw::kHealth), kLeast));
                g_combos.Refilled(side, static_cast<unsigned>(Health(naomi, side)));
            }
            if (on[kPowerRefills]) {
                // (as many as the mode of the member that is on holds, as the game itself fills it)
                const uint32_t member = std::min<uint32_t>(Byte(naomi, nw::Team(side) + nw::kLost), nw::kMembersEach - 1);
                const uint32_t mode = Byte(naomi, nw::kMemberModes + static_cast<uint32_t>(side) * nw::kMemberModesEach + member);
                if (mode < nw::kModes) {
                    const auto most = static_cast<uint8_t>(Read<uint16_t>(naomi, nw::kModeStocks + 2 * mode));
                    Write<uint8_t>(naomi, fighter + nw::kStocks, std::max(Byte(naomi, fighter + nw::kStocks), most));
                }
            }
            if (on[kGuardRefills]) {
                Write<int16_t>(naomi, fighter + nw::kGuard, nw::kFull);
            }
            g_healthBefore[side] = Health(naomi, side);
        }
    }

    // In a training session's order screen, a member's button (A, B or C) pressed again once that member has its place
    // chooses the next one without: one button, pressed three times, takes the team as it was chosen
    void OrderPresses(Naomi &naomi) {
        constexpr uint16_t kMemberButtons[nw::kMembersEach] = {nw::kA, nw::kB, nw::kC};
        constexpr uint16_t kAny = nw::kA | nw::kB | nw::kC;
        for (int player = 0; player < 2; player++) {
            uint16_t &held = naomi.mie.inputs.player[player];
            bool placed[nw::kMembersEach] = {};
            for (uint32_t place = 0; place < nw::kMembersEach; place++) {
                const uint8_t member = Byte(naomi, nw::Team(player) + nw::kOrder + place);
                if (member < nw::kMembersEach) {
                    placed[member] = true;
                }
            }
            for (int member = 0; member < nw::kMembersEach; member++) {
                if ((held & kAny) != kMemberButtons[member] || !placed[member]) {
                    continue;
                }
                for (int next = 0; next < nw::kMembersEach; next++) {
                    if (!placed[next]) {
                        held = static_cast<uint16_t>((held & ~kAny) | kMemberButtons[next]);
                        break;
                    }
                }
                break;
            }
        }
    }

    // Hidden characters: E held as a character is chosen takes the one that has no place of its own (kofnw.h). The pick
    // stays as chosen on the select (its portrait with it), whose end makes any other the select's own again, and is the
    // hidden one from then on
    void HiddenFrame(Naomi &naomi, bool on) {
        for (int player = 0; player < 2; player++) {
            Wish &wish = g_wishes[player];
            wish.sinceHeld = naomi.mie.inputs.player[player] & nw::kE ? 0 : std::min(wish.sinceHeld + 1, 60);
            for (uint32_t n = 0; n < nw::kMembersEach; n++) {
                const uint32_t at = nw::Team(player) + nw::kPicks + n;
                const uint8_t pick = Byte(naomi, at);
                if (Selects(naomi)) {
                    const bool made = pick != 0xFF && wish.picks[n] == 0xFF;
                    wish.picks[n] = pick;
                    if (pick == 0xFF || made) {
                        wish.hidden[n] = made && on && wish.sinceHeld <= 2;
                    }
                } else if (wish.hidden[n] && pick == wish.picks[n]) {
                    for (const nw::Hidden &h : nw::kHiddenFrom) {
                        if (pick == h.from) {
                            Write<uint8_t>(naomi, at, h.to);
                        }
                    }
                }
            }
        }
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy while it
    // runs (kofnw.h); the board's own is put back when "As the board is set" is chosen again
    struct BoardSetting {
        Feature row;
        uint32_t at;
    };
    constexpr BoardSetting kBoardSettings[] = {
        {kBoardLanguage, nw::kSetLanguage}, {kBoardDifficulty, nw::kSetDifficulty}, {kBoardDifficulty, nw::kSetDifficultyAgain},
        {kBoardTime, nw::kSetTime},         {kBoardWinLimit, nw::kSetWinLimit},
    };
    std::array<int, std::size(kBoardSettings)> g_own = [] {
        std::array<int, std::size(kBoardSettings)> own;
        own.fill(-1);
        return own;
    }();
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (Byte(naomi, nw::kSetRead) != 3) {
            return; // (the game has not read them yet)
        }
        for (size_t n = 0; n < std::size(kBoardSettings); n++) {
            const BoardSetting &setting = kBoardSettings[n];
            const int choice = on[setting.row];
            if (choice > 0) {
                if (g_own[n] < 0) {
                    g_own[n] = Byte(naomi, setting.at);
                }
                if (setting.row != kBoardDifficulty || g_ownLevels[0] < 0) {
                    Write<uint8_t>(naomi, setting.at, static_cast<uint8_t>(choice - 1));
                }
            } else if (g_own[n] >= 0) {
                Write<uint8_t>(naomi, setting.at, static_cast<uint8_t>(g_own[n]));
                g_own[n] = -1;
            }
        }
    }

    // The hit boxes, with the picture they belong to (runtime/shown_boxes.h)
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row boxesOn("boxes");
        static ShownBoxes picture(1);
        std::vector<HudBox> boxes;
        if (boxesOn(on) && InMatch(naomi)) {
            // (in the wide picture the stage is moved over at its ends, and the boxes with it: video_wide_view)
            const float over = naomi.nativeVideo.wideOptions.on ? naomi.nativeVideo.wideRules.Slide(naomi.cpu) : 0.0f;
            const float left = static_cast<float>(Read<int16_t>(naomi, nw::kViewLeft)) - over;
            const auto add = [&](const Tested &t) {
                HudBox box{(t.x0 - left) / nw::kViewWidth, t.y0 / nw::kViewHeight, (t.x1 - left) / nw::kViewWidth, t.y1 / nw::kViewHeight};
                if (training::StyleBox(on, t.kind, box)) {
                    boxes.push_back(box);
                }
            };
            for (const Tested &t : g_tested) {
                add(t);
            }
            for (int side = 0; side < 2; side++) {
                const uint32_t fighter = nw::Fighter(side);
                if (Byte(naomi, fighter + nw::kPushBox) != 0xFF) {
                    add(BoxAt(naomi, fighter, fighter + nw::kPushBox, training::kBoxPush));
                }
                if (Byte(naomi, fighter + nw::kThrowBoxThere)) {
                    add(BoxAt(naomi, fighter, fighter + nw::kThrowBox, training::kBoxThrow));
                }
                if (Read<int8_t>(naomi, fighter + nw::kThrownBox) >= 0) {
                    add(BoxAt(naomi, fighter, fighter + nw::kThrownBox, training::kBoxThrow));
                }
            }
        }
        picture.Frame(naomi, std::move(boxes));
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        static training::Carried<training::Frames, training::Combos, training::Reversal, training::InputHistory, std::array<int, 2>, std::array<int, 2>, std::array<bool, 2>, int, std::vector<Tested>, std::array<int, 2>, bool, bool, std::array<Wish, 2>> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_inputs, g_healthBefore, g_sinceHurt, g_wasHit, g_guardFor, g_tested, g_ownLevels, g_wasFalling, g_rolls, g_wishes);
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
        // switch, so the game counts it as its own. With one in as it has loaded, it goes to its title at once
        if ((on[kFreePlay] || session::Driving()) && Byte(naomi, nw::kSetRead) == 3 && Read<uint32_t>(naomi, nw::kCredits) < 3 &&
            naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        BoardFrame(naomi, on);
        HiddenFrame(naomi, on[kHidden] != 0);
        if (session::On()) {
            // A training session: no hurry on the choice screens (one player chooses for both sides)
            if (Selects(naomi) && Read<uint16_t>(naomi, nw::kSelectTime) < nw::kSelectTimeFull) {
                Write<uint16_t>(naomi, nw::kSelectTime, nw::kSelectTimeFull);
            }
            if (Orders(naomi)) {
                for (uint32_t n = 0; n < nw::kTasksMost; n++) {
                    const uint32_t task = nw::kTasks + n * nw::kTaskSize;
                    if (Read<uint32_t>(naomi, task) == nw::kOrderTimer) {
                        Write<uint16_t>(naomi, task + nw::kOrderTime, nw::kOrderTimeFull);
                    }
                }
                OrderPresses(naomi);
            }
        }
    }

    // Training sessions (runtime/session.h): the choice screens are the character select (a mode and three characters
    // each), then the order's; on each, player 1 chooses for itself and then for player 2
    bool Choosing(Naomi &naomi) {
        return Selects(naomi) && Versus(naomi);
    }
    bool Selecting(Naomi &naomi) {
        return Choosing(naomi) || Orders(naomi);
    }
    bool Chosen(Naomi &naomi, int player) {
        if (!Selects(naomi)) {
            return Ordered(naomi, player);
        }
        if (Byte(naomi, nw::kSelectState) & nw::kModesToCome) {
            return (Byte(naomi, nw::kModesChosen) >> player & 1) != 0;
        }
        return Picked(naomi, player);
    }
    // Start over's places: in the middle as a match begins, or in a corner a step apart
    void Place(Naomi &naomi, int where, bool swapped) {
        constexpr int kApart = 55;
        const int view = where == 1 ? 0 : where == 2 ? nw::kViewLast : nw::kViewFirst;
        const int left = where == 1   ? view + nw::kLimitInside
                         : where == 2 ? view + nw::kViewWidth - nw::kLimitInside - kApart
                                      : view + 80;
        const int right = where ? left + kApart : view + nw::kViewWidth - 80;
        Write<int16_t>(naomi, nw::kViewLeft, static_cast<int16_t>(view));
        for (const uint32_t copy : nw::kViewLeftAgain) {
            Write<int16_t>(naomi, copy, static_cast<int16_t>(view));
        }
        for (int side = 0; side < 2; side++) {
            const int x = (side == 0) != swapped ? left : right;
            Write<uint32_t>(naomi, nw::Fighter(side) + nw::kAcross, static_cast<uint32_t>(x) << 16);
            Write<int16_t>(naomi, nw::Fighter(side) + nw::kScreenAcross, static_cast<int16_t>(x - view));
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.playersIn = nw::kPlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.stage = nw::kStage;
            s.stageNames.assign(std::begin(nw::kStageNames), std::end(nw::kStageNames));
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    // Online sets: a match's result, from how many of each team are beaten
    int MatchResult(Naomi &naomi) {
        if (!InMatch(naomi) || !Versus(naomi)) {
            return -1;
        }
        const bool one = Beaten(naomi, 0), two = Beaten(naomi, 1);
        return one && two ? 3 : two ? 1 : one ? 2 : 0;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play",
             "No coins: Start begins a game. The logos and attract show are skipped.",
             recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time",
             "The match's clock stays at 60. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the match's best. A full bar is 102.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. A and C punch, B and D kick, E Heat Mode.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both players' power gauge kept at the most stocks their mode holds.", 0, {}},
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
             "Hold E and choose Billy for Young Geese. The rest are unfinished KOF 2002 fighters: Chang for Kim, Yuri for May Lee, Whip for Vanessa, Maxima for Seth, Joe for Ramon, K' for K9999, Kula for Angel, Kyo for KUSANAGI, Vice for Omega Rugal.",
             0, {}},
            {"board_language", "Board", "Language",
             "The language of the character select and between matches. Default: Japanese.", 0,
             {"As the board is set", "Japanese", "English", "Spanish"}},
            {"board_difficulty", "Board", "Difficulty", "DIFFICULTY in the game's test menu: 1 the easiest, 8 the hardest. Default: 4.", 0,
             {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8"}},
            {"board_play_time", "Board", "Play time",
             "How many frames each second on the clock lasts. Higher is slower. Default: 50.", 0,
             {"As the board is set", "40", "50", "60", "70", "80", "90"}},
            {"board_versus_limit", "Board", "Winning limit",
             "Your game against challengers ends after this many wins in a row. Default: no limit.", 0,
             {"As the board is set", "No limit", "1 win", "2 wins", "3 wins", "4 wins", "5 wins", "6 wins", "7 wins", "8 wins", "9 wins"}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush | training::kBoxThrow,
                             "Where fighters can be hit, where attacks and projectiles land, how far throws reach, and the bodies that keep them apart.");
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            const uint32_t at = nw::Fighter(side) + nw::kSide;
            Write<uint8_t>(naomi, at, static_cast<uint8_t>(Byte(naomi, at) & ~nw::kComputer));
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
