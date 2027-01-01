// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Fist of the North Star (Hokuto no Ken) on the Atomiswave: its features (issue #17)
#include "fotns.h"

#include <algorithm>
#include <bit>
#include <cstring>

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

namespace naomicomp {

namespace {
    enum Feature { kFreePlay, kInfiniteHealth, kInfiniteTime, kInfiniteMeter, kInputDisplay, kDamage, kFrameData, kFrameMeter, kDummy, kComputerLevel, kDummyGuard,
                   kReversal, kRecovery, kGetUp, kRecord, kReplay, kBoxes }; // (in the order of the list below)
    // The buttons as the input display names them (the cabinet's A to D, E the Boost button)
    constexpr const char *kButtonNames[6] = {"A", "B", "C", "D", "E", "6"};
    constexpr uint16_t kButtonC = 0x0080; // (player 2's C: the dummy's recovery in the air)
    // The dummy's choices: the toolkit's (the last, CPU: the game's own computer player)
    const std::vector<std::string> &kDummyChoices = training::kDummyChoices;
    training::InputHistory g_inputs;
    training::Combos g_combos;
    bool g_wasHit[2] = {};
    training::Recorder g_recorder;
    training::Frames g_frames;
    training::Reversal g_reversal;
    constexpr int kReversalButtons[4] = {1, 2, 3, 4}; // (A, B, C, D: light and strong punch, light and strong kick)
    // Each side's frame count as it was last frame (it stands still through a hit's freeze), and guard stun: from the
    // frame an attack connects with the side guarding (the count starts again) to the last with the guard bit on
    uint16_t g_ticks[2] = {};
    bool g_guardStun[2] = {};
    // The dummy's guard after the first hit: armed by a hit, until a second goes by with nothing coming
    unsigned g_recoverTap = 0;
    // The dummy's getting up: whether it stays down this knock-down (At random: decided as it lands), and the random state
    bool g_wasDown = false, g_stayDown = false;
    uint32_t g_getUpRandom = 0x2545F491u;
    bool g_guardArmed = false;
    int g_guardQuiet = 0;
    // The round's clock as a frame began (after Infinite time's write), and whether it has run in this fight: the round
    // is fought from the first frame it goes down (RoundFought)
    uint32_t g_clockBefore = 0;
    bool g_clockRan = false;

    uint8_t &Byte(Naomi &naomi, uint32_t address) {
        return *naomi.RamWrite(address, 1);
    }
    template <typename T>
    T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof v);
        return v;
    }
    template <typename T>
    void Write(Naomi &naomi, uint32_t address, T v) {
        std::memcpy(&Byte(naomi, address), &v, sizeof v);
    }
    // A pointer the game keeps, if it points into RAM (0 otherwise: not set up yet)
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Read<uint32_t>(naomi, address);
        return (p & 0x1F000000u) == 0x0C000000u ? p : 0;
    }

    // A side's fighter record (0: not in a fight)
    uint32_t Fighter(Naomi &naomi, int side) {
        const uint32_t fight = Pointer(naomi, fotns::kFighters);
        return fight ? Pointer(naomi, fight + fotns::kFighterTable + 4 * side) : 0;
    }
    // Whether a side's attack can hit now (its attack box out)
    bool AttackOut(Naomi &naomi, int side) {
        const uint32_t record = Fighter(naomi, side);
        const uint32_t object = record ? Pointer(naomi, record + fotns::kObject) : 0;
        return object && Byte(naomi, object + fotns::kAttackIdle) == 0;
    }
    bool Fighting(Naomi &naomi) {
        return Fighter(naomi, 0) && Fighter(naomi, 1);
    }
    uint32_t Work(Naomi &naomi, int side) {
        return Pointer(naomi, fotns::kWorkTable + 4 * static_cast<uint32_t>(side));
    }
    uint8_t State(Naomi &naomi, int side) {
        const uint32_t work = Work(naomi, side);
        return work ? Byte(naomi, work + fotns::kState) : 0;
    }
    bool FacingLeft(Naomi &naomi, int side) {
        const uint32_t record = Fighter(naomi, side);
        return record && Byte(naomi, record + fotns::kFacing) == 0xFF;
    }

    // A gauge bar moved from one value to another, as the game's own routines move it (fotns.h)
    void MoveBar(Naomi &naomi, uint32_t bar, int side, int16_t before, int16_t after) {
        const uint32_t entry = bar + fotns::kBarStride * static_cast<uint32_t>(side);
        Write<int16_t>(naomi, entry + 0, before);
        Write<int16_t>(naomi, entry + 2, after);
        Write<int16_t>(naomi, entry + 4, before);
        Write<int16_t>(naomi, entry + 6, fotns::kBarMoving);
        Write<int16_t>(naomi, entry + 8, fotns::kBarStep);
        Write<int16_t>(naomi, entry + 10, fotns::kBarSpeed);
        Write<int16_t>(naomi, entry + 12, 1);
    }

    // Player 2 handed to the game's computer player and back (fotns.h): the game's own routines, as its attract demo
    // runs them, called where the game asks whether a side is a person (0x8C101354, each frame of a fight), one after
    // another, with that call's registers kept and given back when the last returns there
    struct GameCall {
        uint32_t routine, r4, r5;
    };
    struct Handover {
        std::vector<GameCall> calls; // (still to run, the next first)
        bool inside = false;
        uint32_t r[8] = {}, pr = 0;
    } g_handover;

    bool AtIsPerson(SH4 &c, void *) {
        Handover &h = g_handover;
        if (!h.inside && h.calls.empty()) {
            return false;
        }
        if (!h.inside) {
            for (int i = 0; i < 8; i++) {
                h.r[i] = c.R[i];
            }
            h.pr = c.PR;
            h.inside = true;
        }
        if (h.calls.empty()) {
            // (back from the last: the call it came in on goes on as it was)
            for (int i = 0; i < 8; i++) {
                c.R[i] = h.r[i];
            }
            c.PR = h.pr;
            h.inside = false;
            return false;
        }
        const GameCall call = h.calls.front();
        h.calls.erase(h.calls.begin());
        c.R[4] = call.r4;
        c.R[5] = call.r5;
        c.PR = fotns::kIsPerson;
        c.PC = call.routine;
        return true;
    }

    void OnBoard(Naomi &naomi) {
        g_handover = {};
        (void)naomi;
    }
    // (the native call put in the first time it is needed: until then the game runs as it is)
    void HandOver(Naomi &naomi, std::vector<GameCall> calls) {
        if (!naomi.cpu.HasNativeCall(fotns::kIsPerson)) {
            naomi.cpu.SetNativeCall(fotns::kIsPerson, AtIsPerson, nullptr);
        }
        g_handover.calls = std::move(calls);
    }

    // Training sessions (runtime/session.h)
    uint8_t PlayersIn(Naomi &naomi) {
        uint8_t in = 0;
        for (uint32_t player = 0; player < 2; player++) {
            if (Read<uint32_t>(naomi, fotns::kPlayers + fotns::kPlayerStride * player + fotns::kPlayerIn) == 1) {
                in |= static_cast<uint8_t>(1u << player);
            }
        }
        return in;
    }
    bool Selecting(Naomi &naomi) {
        const uint8_t step = Byte(naomi, fotns::kSceneStep);
        return Byte(naomi, fotns::kScene) == fotns::kSceneSelect && step >= fotns::kStepChoosing;
    }
    // Whether each player has made its choice on the select screen: the game's own flag (fotns.h kChosen). It was
    // followed from the controls before (a choosing button pressed once the screen had been up half a second), which
    // missed a choice the game took sooner, so a session never handed player 1's controls to player 2
    bool Chosen(Naomi &naomi, int player) {
        return Selecting(naomi) && Byte(naomi, fotns::kChosen + fotns::kChosenStride * static_cast<uint32_t>(player)) != 0;
    }
    // Start over's places (session.h): the round's start as it was kept, its sides swapped or not, or a corner with
    // the sides kCornerApart apart and the camera there with them (the game keeps a fighter inside its view)
    void Place(Naomi &naomi, int where, bool swapped) {
        const uint32_t record[2] = {Fighter(naomi, 0), Fighter(naomi, 1)};
        if (!record[0] || !record[1]) {
            return;
        }
        float x[2] = {Read<float>(naomi, record[0] + fotns::kPosX), Read<float>(naomi, record[1] + fotns::kPosX)};
        if (where == 1) {
            x[0] = fotns::kWall;
            x[1] = fotns::kWall + fotns::kCornerApart;
        } else if (where == 2) {
            x[0] = fotns::kStageWidth - fotns::kWall - fotns::kCornerApart;
            x[1] = fotns::kStageWidth - fotns::kWall;
        }
        if (swapped) {
            std::swap(x[0], x[1]);
        }
        for (int side = 0; side < 2; side++) {
            Write<float>(naomi, record[side] + fotns::kPosX, x[side]);
            Write<float>(naomi, record[side] + fotns::kPosXCopy, x[side]);
        }
        // (the camera with them, and the bounds the game holds the fighters within (kept from the round's start,
        // where they were) the whole stage this once: the game puts them back from the camera itself next frame)
        const float middle = (x[0] + x[1]) / 2;
        const float left = std::clamp(middle - fotns::kPictureWidth / 2, 0.0f, fotns::kStageWidth - fotns::kPictureWidth);
        Write<float>(naomi, fotns::kCameraTarget, middle);
        for (const uint32_t at : fotns::kCameraLefts) {
            Write<float>(naomi, at, left);
        }
        Write<float>(naomi, fotns::kFighterBounds, 0.0f);
        Write<float>(naomi, fotns::kFighterBounds + 8, fotns::kStageWidth);
    }
    // Whether the round is being fought (the session keeps the round's start from the first frame this is true, for
    // Start over): from the first frame the round's clock goes down by one (the players have their controls the same
    // frame: a button held through the introductions came out on it) until a KO, time-out, clock reset or the fighters
    // leave. The fight byte (kFighting) is 1 from before the introductions, and the clock stands still now and then
    // (supers, a KO)
    bool RoundFought(Naomi &naomi) {
        if (!Fighting(naomi) || !fotns::IsFight(Byte(naomi, fotns::kScene))) {
            g_clockRan = false;
            return false;
        }
        const uint32_t match = Pointer(naomi, fotns::kMatch);
        const uint32_t clock = match ? Read<uint32_t>(naomi, match + fotns::kClock) : 0;
        const uint32_t w0 = Work(naomi, 0), w1 = Work(naomi, 1);
        const bool alive = w0 && w1 && Read<int16_t>(naomi, w0 + fotns::kHealth) > 0 &&
                           Read<int16_t>(naomi, w1 + fotns::kHealth) > 0;
        if (!alive || clock == 0 || clock > g_clockBefore) {
            g_clockRan = false;
            return false;
        }
        if (!g_clockRan) {
            g_clockRan = clock + 1 == g_clockBefore;
        }
        return g_clockRan;
    }
    // Online sets (Game::matchResult): -1 off the fight scenes, 0 while a match is fought, then, from the frame the game
    // has decided it, the side that won more of its rounds (the match's table of sides, +0xA: fotns.h), 3 if the two
    // are the same; the game clears the record a few frames before the next fight's scene, so 0 again then
    int MatchResult(Naomi &naomi) {
        const uint32_t match = Pointer(naomi, fotns::kMatch);
        const uint8_t scene = Byte(naomi, fotns::kScene);
        if (!match || !(fotns::IsFight(scene) || scene == fotns::kSceneChallenge)) {
            return -1;
        }
        const uint32_t sides = match + fotns::kMatchSides;
        const uint8_t one = Byte(naomi, sides + fotns::kMatchSideMatchWins);
        const uint8_t two = Byte(naomi, sides + fotns::kMatchSideSize + fotns::kMatchSideMatchWins);
        if (one == 0 && two == 0) {
            return 0;
        }
        return one > two ? 1 : two > one ? 2 : 3;
    }
    // Both sides played by people (Game::versus): both players in (each player's entry: not on the title or in the
    // attract loop) and neither side marked the computer's in the match's table of sides (player 2's side is
    // marked again once player 2 has lost a match and player 1 plays on against the computer); not a training
    // session (its dummy may be the computer's, and its health is kept). Not the pads' control modes: through a
    // two-player match the game sets them away from a person's between a round's KO and the next round (and at the
    // match's end), seen as versus going to 0 there in two-player runs
    bool Versus(Naomi &naomi) {
        const uint32_t match = Pointer(naomi, fotns::kMatch);
        if (!match || session::On() || PlayersIn(naomi) != 3) {
            return false;
        }
        for (uint32_t side = 0; side < 2; side++) {
            if (Byte(naomi, match + fotns::kMatchSides + fotns::kMatchSideSize * side + fotns::kMatchSideComputer) != 0) {
                return false;
            }
        }
        return true;
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = 0; // (the free play feature's coins, in a session too: credits alone do not let a player start)
            s.playersInNow = PlayersIn;
            s.choosing = Selecting;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = RoundFought;
            s.corners = true;
            s.place = Place;
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        const bool fight = Fighting(naomi);
        // A session's select screen does not run out of time
        if (session::On() && Selecting(naomi)) {
            if (const uint32_t select = Pointer(naomi, fotns::kSelectRecord)) {
                const uint32_t clock = Read<uint32_t>(naomi, select + fotns::kSelectClock);
                if (clock > 0 && clock < fotns::kSelectClockFull) {
                    Write<uint32_t>(naomi, select + fotns::kSelectClock, fotns::kSelectClockFull);
                }
            }
        }
        // A session's way in presses player 2's Start every few frames until the game counts player 2 in; here that
        // takes a moment, and a press after the one that joined picks player 2's character (Raoh, where its cursor
        // starts). Player 2's presses are let through a second apart, so the game has counted player 2 in (and the
        // session stopped pressing) before another can come: player 1's controls then choose player 2's character
        static uint64_t s_twoLast = 0;
        static bool s_twoHeld = false;
        if (session::Driving()) {
            const bool held = (naomi.mie.inputs.player[1] & 0x8000) != 0;
            if (held && !s_twoHeld) {
                if (s_twoLast && naomi.frame - s_twoLast < 60) {
                    naomi.mie.inputs.player[1] &= static_cast<uint16_t>(~0x8000);
                } else {
                    s_twoLast = naomi.frame;
                    s_twoHeld = true;
                }
            } else if (!held) {
                s_twoHeld = false;
            }
            if (s_twoHeld && naomi.frame - s_twoLast >= 8) {
                naomi.mie.inputs.player[1] &= static_cast<uint16_t>(~0x8000); // (a press held no longer than the session's)
            }
        } else {
            s_twoLast = 0;
            s_twoHeld = false;
        }
        // Free play (and a training session's way to the select screen): a coin dropped in the first chute whenever
        // the credits fall under three (so both players still have theirs at the select screen), through the board's
        // coin switch, so the game counts it as its own; not on the select screen or in a fight. (The coin record's
        // free-play byte is not the whole setting: fotns.h)
        if ((on(kFreePlay) || session::On()) && Byte(naomi, fotns::kScene) != fotns::kSceneSelect &&
            !fotns::IsFight(Byte(naomi, fotns::kScene)) &&
            Byte(naomi, fotns::kCredits) < 3 && naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        // Infinite time: the round's clock kept at 99 once it runs
        if (on(kInfiniteTime)) {
            if (const uint32_t match = Pointer(naomi, fotns::kMatch)) {
                const uint32_t clock = Read<uint32_t>(naomi, match + fotns::kClock);
                if (clock > 0 && clock < fotns::kClockFull) {
                    Write<uint32_t>(naomi, match + fotns::kClock, fotns::kClockFull);
                }
            }
        }
        // The dummy: player 2's stick held in fights (player 2 has to have joined)
        // The dummy as the game's computer player: player 2 marked the computer's in the match's table of sides, which
        // the game reads as each fight starts and sets the side up from (as against the computer in the arcade); and
        // given back to player 2's controls when the dummy is something else
        const bool computer = on(kDummy) && values[kDummy] == training::kDummyComputer;
        // (the match's table read as each fight starts, 0x8C0147E2: so set before it, on the select screen, and
        // only in a training session, where a person plays player 2 otherwise)
        if (const uint32_t match = Pointer(naomi, fotns::kMatch); match && session::On()) {
            Byte(naomi, match + fotns::kMatchSides + fotns::kMatchSideSize + fotns::kMatchSideComputer) = computer ? 1 : 0;
            // (and the computer's difficulty, if one is chosen: the match's, read as the computer is set up)
            if (on(kComputerLevel)) {
                Byte(naomi, match + fotns::kDifficulty) = static_cast<uint8_t>(values[kComputerLevel] - 1);
            }
        }
        if (fight) {
            const uint32_t record = Fighter(naomi, 1);
            // (the computer's set-up runs as the fight starts, from the table above: a fight already going is
            // handed over when it starts again. Given back at once: player 2's control mode set as the table now
            // says, a person's, and the character's person set-up run)
            const uint32_t two = Read<uint32_t>(naomi, fotns::kControlMode + fotns::kPadRecord);
            // (only in a training session: anywhere else a side that is the computer's is the game's opponent)
            if (session::On() && two == fotns::kControlComputer && !computer) {
                HandOver(naomi, {{fotns::kSetControl, 1, 1}, {fotns::kGiveToPerson, record, 0}});
            }
        }
        if (on(kDummy) && !computer && fight) {
            const uint16_t held = training::DummyStick(values[kDummy], FacingLeft(naomi, 1));
            naomi.mie.inputs.player[1] = static_cast<uint16_t>((naomi.mie.inputs.player[1] & 0x8000) | held);
        }
        // The dummy's guard: player 2 holds back (crouching or not) while player 1 is in an attack, or has one out that
        // can hit (the game takes the guard as an attack starts, so holding back sooner only walks the dummy back)
        if (on(kDummyGuard) && fight) {
            const uint32_t one = Work(naomi, 0), two = Work(naomi, 1);
            const bool coming = (one && Byte(naomi, one + fotns::kInAttack)) || AttackOut(naomi, 0);
            if (two && Byte(naomi, two + fotns::kBeingHit)) {
                g_guardArmed = true;
                g_guardQuiet = 0;
            } else if (!coming && g_guardArmed && ++g_guardQuiet > 60) {
                g_guardArmed = false;
            }
            const int mode = values[kDummyGuard];
            if (coming && (mode != 2 || g_guardArmed)) {
                // Crouching or standing: as the row says, or (All, After a hit) crouching unless player 1 is in the
                // air (a jumping attack has to be guarded standing) or its attack is an overhead (its guard type)
                bool crouch = mode == 4;
                if (mode <= 2) {
                    const bool overhead = one && (Byte(naomi, one + fotns::kGuardType) & fotns::kGuardOverhead);
                    crouch = !(State(naomi, 0) & fotns::kStateAir) && !overhead;
                }
                const uint16_t back = FacingLeft(naomi, 1) ? training::kRight : training::kLeft;
                naomi.mie.inputs.player[1] =
                    static_cast<uint16_t>((naomi.mie.inputs.player[1] & ~training::kSticks) | back | (crouch ? training::kDown : 0));
            }
        } else {
            g_guardArmed = false;
            g_guardQuiet = 0;
        }
        // (the clock as this frame begins: RoundFought)
        if (const uint32_t match = Pointer(naomi, fotns::kMatch)) {
            g_clockBefore = Read<uint32_t>(naomi, match + fotns::kClock);
        }
        // The dummy's recording (player 2 has to have joined)
        const uint16_t heldOne = naomi.mie.inputs.player[0];
        g_recorder.BeforeFrame(on(kRecord), on(kReplay), fight, naomi.mie.inputs.player[0], naomi.mie.inputs.player[1],
                               FacingLeft(naomi, 1), naomi.frame);
        {
            const uint32_t two = fight ? Fighter(naomi, 1) : 0;
            g_recorder.Log(naomi.frame, fight, static_cast<size_t>(kDummy) < values.size() ? values[kDummy] : 0, heldOne, naomi.mie.inputs.player[1],
                           two ? Read<float>(naomi, two + fotns::kPosX) : 0.0f, two ? Read<float>(naomi, two + fotns::kPosY) : 0.0f);
        }
        std::vector<HudLine> lines;
        g_recorder.Hud(lines);
        if (on(kInputDisplay)) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], fight && FacingLeft(naomi, player));
                g_inputs.Hud(player, kButtonNames, lines);
            }
        } else {
            g_inputs.Clear();
        }
        if (on(kDamage) && fight) {
            // Damage each side takes, a combo lasting while the game holds the side in hit stun
            for (int side = 0; side < 2; side++) {
                const uint32_t work = Pointer(naomi, fotns::kWorkTable + 4 * static_cast<uint32_t>(side));
                if (!work) {
                    continue;
                }
                const bool hit = Byte(naomi, work + fotns::kBeingHit) == 1;
                g_combos.Frame(side, Read<uint16_t>(naomi, work + fotns::kHealth), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines);
            }
        } else if (!on(kDamage)) {
            g_combos.Clear();
        }
        if (fight) {
            // Each side's state from the game's own: in an attack of its own (its attack box out or not), held in hit
            // stun (being hit) or guard stun, held by a hit's freeze (its frame count standing still)
            bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {}, frozen[2] = {};
            for (int side = 0; side < 2; side++) {
                const uint32_t work = Work(naomi, side);
                if (!work) {
                    continue;
                }
                const uint8_t state = Byte(naomi, work + fotns::kState);
                const uint16_t ticks = Read<uint16_t>(naomi, work + fotns::kTicks);
                frozen[side] = ticks == g_ticks[side];
                if (!(state & fotns::kStateGuard)) {
                    g_guardStun[side] = false;
                } else if (ticks == 0) {
                    g_guardStun[side] = true; // (an attack connected with the side guarding)
                }
                g_ticks[side] = ticks;
                hit[side] = Byte(naomi, work + fotns::kBeingHit) != 0;
                stunned[side] = hit[side] || g_guardStun[side];
                busy[side] = !stunned[side] && Byte(naomi, work + fotns::kInAttack) != 0;
                active[side] = busy[side] && AttackOut(naomi, side);
            }
            if (on(kFrameData) || on(kFrameMeter)) {
                g_frames.Frame(busy, active, stunned, hit, frozen);
                std::vector<HudBox> meter;
                g_frames.Hud(on(kFrameData), on(kFrameMeter), lines, meter);
                SetMeterBoxes(std::move(meter));
            }
            // The dummy's reversal: an action as its stun ends (player 2's controls, on top of the dummy's stick)
            if (const uint16_t act = g_reversal.Frame(on(kReversal) ? values[kReversal] : 0, stunned[1], FacingLeft(naomi, 1), kReversalButtons)) {
                naomi.mie.inputs.player[1] = static_cast<uint16_t>((naomi.mie.inputs.player[1] & 0x8000) | act);
            }
            // The dummy's recovery in the air: C tapped (two frames in four) while it is hit and off the ground, the
            // stick held away from player 1 or towards it as chosen. The game takes the first tap it allows (action 92,
            // recovering, in place of the fall, the knock-down and getting up: seen after a forward D)
            if (on(kRecovery) && values[kRecovery] >= 2 && hit[1] && (State(naomi, 1) & fotns::kStateAir)) {
                const bool left = FacingLeft(naomi, 1);
                uint16_t stick = 0;
                if (values[kRecovery] == 3) {
                    stick = left ? training::kRight : training::kLeft;
                } else if (values[kRecovery] == 4) {
                    stick = left ? training::kLeft : training::kRight;
                }
                g_recoverTap++;
                naomi.mie.inputs.player[1] =
                    static_cast<uint16_t>((naomi.mie.inputs.player[1] & 0x8000) | stick | ((g_recoverTap & 2) ? kButtonC : 0));
            }
            // The dummy's getting up after a knock-down: at once (as it would), late (down held while it lies there:
            // the game keeps it down 16 frames longer), or one or the other at random, decided as it comes to lie
            const bool down = State(naomi, 1) == fotns::kStateDown;
            if (down && !g_wasDown) {
                g_getUpRandom = g_getUpRandom * 1664525u + 1013904223u;
                g_stayDown = values.size() > kGetUp && (values[kGetUp] == 1 || (values[kGetUp] == 2 && (g_getUpRandom >> 16) & 1));
            }
            g_wasDown = down;
            if (down && g_stayDown && on(kGetUp)) {
                naomi.mie.inputs.player[1] = static_cast<uint16_t>((naomi.mie.inputs.player[1] & 0x8000) | training::kDown);
            }
        }
        if (!on(kFrameData) && !on(kFrameMeter)) {
            g_frames.Clear();
        }
        if (!MeterBoxes().empty() && (!on(kFrameMeter) || !fight)) {
            SetMeterBoxes({}); // (no meter outside a fight)
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
        // Infinite meter: both sides' Aura and Boost gauges kept full; each bar moved as the game moves it, when a
        // gauge has been spent or is not full yet
        if (on(kInfiniteMeter)) {
            for (int side = 0; side < 2; side++) {
                const uint32_t work = Work(naomi, side);
                if (!work) {
                    continue;
                }
                const float aura = Read<float>(naomi, work + fotns::kAura);
                if (aura < fotns::kAuraFull) {
                    Write<float>(naomi, work + fotns::kAura, fotns::kAuraFull);
                    MoveBar(naomi, fotns::kAuraBar, side, static_cast<int16_t>(aura), static_cast<int16_t>(fotns::kAuraFull));
                }
                const uint16_t boost = Read<uint16_t>(naomi, work + fotns::kBoost);
                if (boost < fotns::kBoostFull) {
                    Write<uint16_t>(naomi, work + fotns::kBoost, fotns::kBoostFull);
                    MoveBar(naomi, fotns::kBoostBar, side, static_cast<int16_t>(boost), static_cast<int16_t>(fotns::kBoostFull));
                }
            }
        }
        // (after the damage readout has seen this frame's health)
        // Health refill: both sides' health, and its refill limit, kept full
        if (on(kInfiniteHealth)) {
            for (uint32_t side = 0; side < 2; side++) {
                if (const uint32_t work = Pointer(naomi, fotns::kWorkTable + 4 * side)) {
                    Write<uint16_t>(naomi, work + fotns::kHealth, fotns::kHealthFull);
                    Write<uint16_t>(naomi, work + fotns::kHealthRefillLimit, fotns::kHealthFull);
                }
            }
        }

    }

    // The hit boxes: each side's, as the picture shows them (after the frame): attack boxes red, body boxes blue
    void AfterFrame(Naomi &naomi, const std::vector<int> &values) {
        static ShownBoxes picture(1);
        if (kBoxes >= values.size() || !values[kBoxes]) {
            picture.Clear();
            return;
        }
        if (!Fighting(naomi)) {
            picture.Frame(naomi, {});
            return;
        }
        const float left = Read<float>(naomi, fotns::kCameraLeft), top = Read<float>(naomi, fotns::kCameraTop);
        std::vector<HudBox> boxes;
        // Every entry of the collision pool (fotns.h kCollisionPool): the sides' character objects and the projectiles;
        // the two sides' objects alone if it is not there
        std::vector<std::pair<uint32_t, bool>> objects; // (object, a pool entry)
        if (const uint32_t pool = Pointer(naomi, fotns::kCollisionPool)) {
            for (uint32_t k = 0; k < fotns::kCollisionPoolSize; k++) {
                objects.push_back({pool + k * fotns::kObjectSize, true});
            }
        } else {
            for (int side = 0; side < 2; side++) {
                const uint32_t record = Fighter(naomi, side);
                objects.push_back({record ? Pointer(naomi, record + fotns::kObject) : 0, false});
            }
        }
        uint32_t fighters[2] = {};
        for (int side = 0; side < 2; side++) {
            const uint32_t record = Fighter(naomi, side);
            fighters[side] = record ? Pointer(naomi, record + fotns::kObject) : 0;
        }
        for (const auto &[object, other] : objects) {
            if (!object) {
                continue;
            }
            const uint32_t count = std::min<uint32_t>(Read<uint32_t>(naomi, object + fotns::kBoxCount), 16);
            for (uint32_t i = 0; i < count; i++) {
                const uint32_t box = object + fotns::kBoxes + i * fotns::kBoxSize;
                float edge[4];
                std::memcpy(edge, &Byte(naomi, box + fotns::kBoxEdges), sizeof edge);
                if (!(edge[2] > edge[0]) || !(edge[3] > edge[1])) {
                    continue;
                }
                const uint32_t kind = Read<uint32_t>(naomi, box + fotns::kBoxKind);
                if (other && kind > fotns::kBoxProjectile) {
                    continue; // (not a box)
                }
                HudBox b{(edge[0] - left) / fotns::kPictureWidth, (edge[1] - top) / fotns::kPictureHeight,
                         (edge[2] - left) / fotns::kPictureWidth, (edge[3] - top) / fotns::kPictureHeight};
                const bool fighter = object == fighters[0] || object == fighters[1];
                if (training::StyleBox(values, kind == fotns::kBoxAttack ? fighter ? training::kBoxAttack : training::kBoxShot
                                               : kind == fotns::kBoxBody ? training::kBoxHurt : training::kBoxOther, b)) {
                    boxes.push_back(b);
                }
            }
        }
        picture.Frame(naomi, std::move(boxes));
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Arcade", "Free play", "Start with no coins: a coin goes in whenever the credits run low.", recomp::kFeatureEnhanced, {}},
            {"infinite_health", session::kPage, "Health refills", "Both sides' health stays full. (Always so in a training session.)", 0, {}},
            {"infinite_time", session::kPage, "Infinite time", "The round's clock stays at 99. (Always so in a training session.)", 0, {}},
            {"infinite_meter", session::kPage, "Gauge refills", "Both sides' Aura and Boost gauges stay full.", 0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best.",
             0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded.",
             0, {}},
            {"dummy", session::kDummyPage, "Action",
             "What player 2 does. CPU: the computer plays, from the next Start.", 0,
             kDummyChoices},
            {"dummy_cpu_level", session::kDummyPage, "CPU difficulty",
             "How well the CPU plays, from the next Start.", 0,
             {"The game's", "Beginner", "Easy", "Normal", "Hard", "Maniac"}},
            {"dummy_guard", session::kDummyPage, "Guards",
             "When player 2 guards. Overrides Action.",
             0, {"Off", "All", "After a hit", "Standing", "Crouching"}},
            {"reversal", session::kDummyPage, "Reversal",
             "What player 2 does as soon as it can after a hit or guard. Player 2 must have joined.", 0,
             training::kReversalChoices},
            {"dummy_recovery", session::kDummyPage, "Recovers",
             "How player 2 recovers when knocked into the air.",
             0, {"As it falls", "In the air", "In the air, backwards", "In the air, forwards"}},
            {"dummy_getup", session::kDummyPage, "Gets up",
             "How the dummy gets up from a knockdown: at once, late, or either at random.",
             0, {"At once", "Late", "At random"}},
            {"dummy_record", session::kDummyPage, "Record",
             "You control player 2, for up to 20 seconds. Then turn on Replay. Player 2 must have joined.",
             recomp::kFeatureExclusive, {}},
            {"dummy_replay", session::kDummyPage, "Replay",
             "Player 2 does what was recorded, over and over, a second apart.",
             recomp::kFeatureExclusive, {}},
        };
        // (last, as kBoxes is; the colors they were drawn in before each kind had a row)
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxOther,
                             "Where fighters can be hit, and where attacks and projectiles land.",
                             {{training::kBoxHurt, 0, 80, 160, 255},
                              {training::kBoxAttack, 1, 255, 60, 60},
                              {training::kBoxShot, 1, 255, 60, 60},
                              {training::kBoxOther, 4, 250, 210, 60}});
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        g.model = &fotns::Viewer();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            const uint32_t match = Pointer(naomi, fotns::kMatch);
            if (match) {
                Byte(naomi, match + fotns::kMatchSides + fotns::kMatchSideSize * static_cast<uint32_t>(side) + fotns::kMatchSideComputer) = 0;
                Write<uint32_t>(naomi, fotns::kControlMode + fotns::kPadRecord * static_cast<uint32_t>(side), 0);
            }
            return match != 0;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
