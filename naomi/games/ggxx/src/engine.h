// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The features of the Guilty Gear XX games (Guilty Gear XX, Accent Core): one engine, so one source. Each game's
// game.cpp names its facts (ggxx.h, ggxxac.h: the same names in its own namespace) as `gg` and includes this; the two
// differ only by what those headers say (addresses, the records' and objects' sizes, the first-start prompts).
#pragma once

#include "../../../machine/naomi.h"
#include "../../../runtime/colours.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/model.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace naomicomp {

void InstallWideStage(Naomi &naomi); // wide.cpp

namespace {
    enum Feature { kFreePlay, kInfiniteHealth, kInfiniteTime, kInfiniteMeter, kInputDisplay, kDummy, kDummyGuard, kDamage, kRecord, kReplay, kFrameData, kFrameMeter, kReversal, kRecovery, kBoxes };

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Recorder g_recorder;
    training::Frames g_frames;
    training::Reversal g_reversal;
    constexpr int kReversalButtons[4] = {4, 1, 2, 3}; // Punch, Kick, Slash, Heavy slash
    bool g_wasHit[2] = {};
    // The dummy's guard after the first hit: armed by a hit, until a second goes by with nothing to guard against
    bool g_guardArmed = false;
    // Whether the CPU choice gave player 2's side to the computer (to give back when it is chosen no more)
    bool g_computerGiven = false;
    unsigned g_recoverTap = 0;
    int g_guardQuiet = 0;

    uint8_t *At(Naomi &naomi, uint32_t address) {
        return naomi.RamWrite(address, 16); // (read or written: its page counted as written, for rollback)
    }
    template <typename T>
    T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof(T));
        return v;
    }
    template <typename T>
    void Write(Naomi &naomi, uint32_t address, T v) {
        std::memcpy(At(naomi, address), &v, sizeof(T));
    }
    uint32_t Record(int side) {
        return gg::kRecordP1 + static_cast<uint32_t>(side) * gg::kRecordStride;
    }
    uint32_t Object(int side) {
        return gg::kObjectP1 + static_cast<uint32_t>(side) * gg::kObjectStride;
    }
    // Where the select screen's countdown is: a global, or a place in the select screen's own memory (0 before the
    // game has made it)
    uint32_t SelectClock(Naomi &naomi) {
        if (!gg::kSelectWork) {
            return gg::kSelectClock;
        }
        const uint32_t work = Read<uint32_t>(naomi, gg::kSelectWork);
        return (work >> 24) == 0x0C || (work >> 24) == 0x0D ? work + gg::kSelectClock : 0;
    }
    bool Fighting(Naomi &naomi) {
        return *At(naomi, gg::kRoundPhase) == gg::kPhaseFought;
    }
    // A side faces left when the other is on its left (the game turns a character to the other at once on the ground;
    // through a jump over the other this is a few frames ahead of it)
    bool FacingLeft(Naomi &naomi, int side) {
        return Read<int32_t>(naomi, Object(side) + gg::kPosX) > Read<int32_t>(naomi, Object(1 - side) + gg::kPosX);
    }
    uint16_t State(Naomi &naomi, int side) {
        return Read<uint16_t>(naomi, Object(side) + gg::kState);
    }
    // Nothing can be done: through an attack, hit stun or guard stun
    bool Locked(Naomi &naomi, int side) {
        return (Read<uint16_t>(naomi, Object(side) + gg::kFlags) & gg::kFlagsLockedMask) == gg::kFlagsLocked;
    }
    bool BeingHit(Naomi &naomi, int side) {
        return Read<uint16_t>(naomi, Record(side) + gg::kBeingHit) != 0;
    }
    // An object's boxes this frame (the game's header): each handed to `box` with its kind and its edges in the world, in pixels
    template <typename F>
    void EachBoxOf(Naomi &naomi, uint32_t o, F box) {
        const uint32_t list = Read<uint32_t>(naomi, o + gg::kBoxList), extra = Read<uint32_t>(naomi, o + gg::kBoxExtra);
        const int count = static_cast<int8_t>(*At(naomi, o + gg::kBoxCount));
        auto ram = [](uint32_t a) { return (a >> 24) == 0x0C || (a >> 24) == 0x0D; };
        const float x = static_cast<float>(Read<int32_t>(naomi, o + gg::kPosX)) / 100.0f;
        const float y = static_cast<float>(Read<int32_t>(naomi, o + gg::kPosY)) / 100.0f;
        const bool mirrored = *At(naomi, o + gg::kMirrored) == 1;
        const int16_t scaleX = Read<int16_t>(naomi, o + gg::kBoxScaleX), scaleY = Read<int16_t>(naomi, o + gg::kBoxScaleY);
        const float sx = scaleX > 0 ? static_cast<float>(scaleX) / 1000.0f : 1.0f;
        const float sy = scaleY > 0 ? static_cast<float>(scaleY) / 1000.0f : sx;
        auto one = [&](uint32_t at) {
            const float w = Read<uint16_t>(naomi, at + 4), h = Read<uint16_t>(naomi, at + 6);
            float bx = Read<int16_t>(naomi, at);
            if (mirrored) {
                bx = -bx - w;
            }
            const float by = Read<int16_t>(naomi, at + 2);
            box(Read<uint32_t>(naomi, at + 8), x + bx * sx, y + by * sy, x + (bx + w) * sx, y + (by + h) * sy);
        };
        for (int i = 0; ram(list) && i < count && i < 32; i++) {
            one(list + static_cast<uint32_t>(i) * gg::kBoxSize);
        }
        if (ram(extra)) {
            one(extra);
        }
    }
    template <typename F>
    void EachBox(Naomi &naomi, int side, F box) {
        EachBoxOf(naomi, Object(side), box);
    }
    // An attack box is out this frame
    bool AttackOut(Naomi &naomi, int side) {
        bool out = false;
        EachBox(naomi, side, [&](uint32_t kind, float, float, float, float) { out = out || kind == gg::kBoxAttack; });
        return out;
    }
    // The hurt boxes and attack boxes of both characters and of the other objects the game's hit test
    // goes through (what they throw), through the stage's camera
    void AddBoxes(Naomi &naomi, const std::vector<int> &on, std::vector<HudBox> &boxes) {
        const float cameraX = Read<float>(naomi, gg::kStageCamera), cameraY = Read<float>(naomi, gg::kStageCamera + 4);
        const float zoom = Read<float>(naomi, gg::kStageCamera + 8);
        const uint32_t others = Read<uint32_t>(naomi, gg::kOtherObjects);
        for (uint32_t n = 0; n < 2 + gg::kOtherObjectCount; n++) {
            uint32_t o = Object(static_cast<int>(n));
            if (n >= 2) {
                o = others + (n - 2) * gg::kObjectStride;
                if (((others >> 24) != 0x0C && (others >> 24) != 0x0D) || !(Read<uint32_t>(naomi, o + gg::kObjectFlags) & gg::kObjectLive)) {
                    continue;
                }
            }
            EachBoxOf(naomi, o, [&](uint32_t kind, float left, float top, float right, float bottom) {
                if (kind != gg::kBoxAttack && kind != gg::kBoxHurt && kind != 0) {
                    return;
                }
                const bool attack = kind == gg::kBoxAttack;
                HudBox one{(left - cameraX) * zoom / 640.0f, (top - cameraY) * zoom / 480.0f, (right - cameraX) * zoom / 640.0f,
                           (bottom - cameraY) * zoom / 480.0f};
                if (training::StyleBox(on, !attack ? training::kBoxHurt : n < 2 ? training::kBoxAttack : training::kBoxShot, one)) {
                    boxes.push_back(one);
                }
            });
        }
    }
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static ShownBoxes picture(1);
        if (!on[kBoxes]) {
            picture.Clear();
            return;
        }
        std::vector<HudBox> boxes;
        if (*At(naomi, gg::kRoundPhase) != 0) {
            AddBoxes(naomi, on, boxes);
        }
        picture.Frame(naomi, std::move(boxes));
    }

    bool GuardStun(Naomi &naomi, int side) {
        const uint16_t state = State(naomi, side);
        return state == gg::kStateGuardStand || state == gg::kStateGuardCrouch || state == gg::kStateGuardAir;
    }

    // The board's first start (ggxx.h): the game's two "press Start to set the defaults" screens are answered at
    // once, as a board that has been set up never shows them. Each is a native call where the check returns: when it
    // found a new board, the game goes on where its wait for Start ends (and writes its defaults itself)
    bool AnswerPrompt(SH4 &c, void *context) {
        const gg::Prompt &p = *static_cast<const gg::Prompt *>(context);
        if (c.R[0] == 0 || c.Read16(p.checked) != (p.code & 0xFFFF) || c.Read16(p.checked + 2) != (p.code >> 16)) {
            return false; // (nothing to ask, or other code there: the game's code runs)
        }
        c.PC = p.over;
        return true;
    }

    void OnBoard(Naomi &naomi) {
        for (const gg::Prompt &p : gg::kPrompts) {
            naomi.cpu.SetNativeCall(p.checked, AnswerPrompt, const_cast<gg::Prompt *>(&p));
        }
        InstallWideStage(naomi);
    }

    bool Selecting(Naomi &naomi);

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        const bool fight = Fighting(naomi);
        if (session::On() && Selecting(naomi)) {
            // A session's select screen does not run out of time
            if (const uint32_t clock = SelectClock(naomi)) {
                *At(naomi, clock) = gg::kSelectClockFull;
            }
        }
        const bool computer = on[kDummy] == training::kDummyComputer;
        if (computer && fight) {
            // The computer plays player 2 (at the game's own difficulty)
            if (!*At(naomi, Record(1) + gg::kComputerPlays)) {
                *At(naomi, Record(1) + gg::kComputerPlays) = gg::kComputerPlaysAgainst;
                g_computerGiven = true;
            }
        } else if (g_computerGiven && !computer) {
            *At(naomi, Record(1) + gg::kComputerPlays) = 0;
            g_computerGiven = false;
        }
        if (on[kDummy] && !computer && fight) {
            // Player 2's stick held by the dummy in fights (player 2 has to have joined)
            const uint16_t held = training::DummyStick(on[kDummy], FacingLeft(naomi, 1));
            naomi.mie.inputs.player[1] = static_cast<uint16_t>((naomi.mie.inputs.player[1] & 0x8000) | held);
        }
        if (on[kDummyGuard] && fight) {
            // The dummy guards (holds back, crouching or not) only while player 1 is in an attack or the dummy is
            // already guarding, so it does not walk back the rest of the time; or only from a combo's first hit on
            const bool coming = (Locked(naomi, 0) && !BeingHit(naomi, 0) && !GuardStun(naomi, 0)) || GuardStun(naomi, 1);
            if (BeingHit(naomi, 1)) {
                g_guardArmed = true;
                g_guardQuiet = 0;
            } else if (!coming && g_guardArmed && ++g_guardQuiet > 60) {
                g_guardArmed = false;
            }
            const int mode = on[kDummyGuard];
            if (coming && (mode != 3 || g_guardArmed)) {
                const uint16_t back = FacingLeft(naomi, 1) ? training::kRight : training::kLeft;
                naomi.mie.inputs.player[1] = static_cast<uint16_t>((naomi.mie.inputs.player[1] & ~training::kSticks) | back |
                                                                   (mode == 2 ? training::kDown : 0));
            }
        } else {
            g_guardArmed = false;
            g_guardQuiet = 0;
        }
        if (on[kInfiniteTime] && fight) {
            Write<uint16_t>(naomi, gg::kClock, gg::kClockFull);
        }
        if (on[kInfiniteMeter] && fight) {
            for (int side = 0; side < 2; side++) {
                Write<uint32_t>(naomi, Record(side) + gg::kTension, gg::kTensionFull);
            }
        }
        // The dummy's recording (player 2 has to have joined)
        const uint16_t heldOne = naomi.mie.inputs.player[0];
        g_recorder.BeforeFrame(on[kRecord] != 0, on[kReplay] != 0, fight, naomi.mie.inputs.player[0], naomi.mie.inputs.player[1],
                               FacingLeft(naomi, 1), naomi.frame);
        g_recorder.Log(naomi.frame, fight, on[kDummy], heldOne, naomi.mie.inputs.player[1],
                       fight ? static_cast<float>(Read<int32_t>(naomi, Object(1) + gg::kPosX)) / 100.0f : 0.0f,
                       fight ? static_cast<float>(Read<int32_t>(naomi, Object(1) + gg::kPosY)) / 100.0f : 0.0f);
        std::vector<HudLine> lines;
        g_recorder.Hud(lines);
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], fight && FacingLeft(naomi, player));
                g_inputs.Hud(player, gg::kButtonNames, lines);
            }
        } else {
            g_inputs.Clear();
        }
        if (on[kDamage] && fight) {
            // Damage each side takes, a combo lasting while the game keeps the side in its being-hit state
            for (int side = 0; side < 2; side++) {
                const bool hit = BeingHit(naomi, side);
                g_combos.Frame(side, Read<uint16_t>(naomi, Record(side) + gg::kHealth), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines);
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (fight) {
            // Each side's state from the game's own: held in hit stun or guard stun, or busy in an attack (the object
            // locked otherwise), with an attack box in its list or not
            bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {};
            for (int side = 0; side < 2; side++) {
                hit[side] = BeingHit(naomi, side);
                stunned[side] = hit[side] || GuardStun(naomi, side);
                busy[side] = !stunned[side] && Locked(naomi, side);
                active[side] = busy[side] && AttackOut(naomi, side);
            }
            if (on[kFrameData] || on[kFrameMeter]) {
                g_frames.Frame(busy, active, stunned, hit);
                std::vector<HudBox> meter;
                g_frames.Hud(on[kFrameData] != 0, on[kFrameMeter] != 0, lines, meter);
                SetMeterBoxes(std::move(meter));
            }
            // The dummy's recovery in the air: Punch pressed two frames in four while it is hit off the ground, with the
            // stick the way chosen
            if (on[kRecovery] && hit[1] && Read<int32_t>(naomi, Object(1) + gg::kPosY) < 0) {
                const bool left = FacingLeft(naomi, 1);
                uint16_t stick = 0;
                if (on[kRecovery] == 2) {
                    stick = left ? training::kRight : training::kLeft;
                } else if (on[kRecovery] == 3) {
                    stick = left ? training::kLeft : training::kRight;
                }
                g_recoverTap++;
                naomi.mie.inputs.player[1] = static_cast<uint16_t>((naomi.mie.inputs.player[1] & 0x8000) | stick | ((g_recoverTap & 2) ? 0x0040 : 0));
            }
            // The dummy's reversal: an action as its stun ends (player 2's controls, on top of the dummy's stick)
            if (const uint16_t act = g_reversal.Frame(on[kReversal], stunned[1], FacingLeft(naomi, 1), kReversalButtons)) {
                naomi.mie.inputs.player[1] = static_cast<uint16_t>((naomi.mie.inputs.player[1] & 0x8000) | act);
            }
        }
        if (!on[kFrameData] && !on[kFrameMeter]) {
            g_frames.Clear();
        }
        if (!MeterBoxes().empty() && (!on[kFrameMeter] || !fight)) {
            SetMeterBoxes({}); // (no meter outside a fight)
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
        if (on[kInfiniteHealth] && fight) {
            // Both sides' health kept full (after the damage readout has seen the last frame's hits)
            for (int side = 0; side < 2; side++) {
                Write<uint16_t>(naomi, Record(side) + gg::kHealth, gg::kHealthFull);
            }
        }
        if (on[kFreePlay]) {
            // Free play: the credits kept topped up
            uint8_t &credits = *At(naomi, gg::kCredits);
            if (credits < 9) {
                credits = 9;
            }
        }
    }

    // Training sessions (runtime/session.h)
    uint8_t PlayersIn(Naomi &naomi) {
        return static_cast<uint8_t>((*At(naomi, gg::kSideVacant) ? 0 : 1) | (*At(naomi, gg::kSideVacant + 1) ? 0 : 2));
    }
    // Online sets (Game::matchResult, Game::versus). No count of the rounds each side has won was found in RAM (dumps
    // and logs over two-player matches compared at each round's end), but the game says who lost a two-player match
    // itself: the loser's side is let go (kSideVacant set) once the match is over, as the winner plays on against the
    // computer, and the loser may come back in as a challenger. So: 0 while both players are in (the select screen,
    // the fight, the rounds' ends), the side still in once one has left (1 or 2), -1 with neither (the title, the
    // attract loop: both sides are let go the same frame as the board starts). The one frame that counts is the one
    // the loser is let go on: both were in before it (Game::versus is read before the frame). Seen headless with
    // two-player random play (--random SEED:600:3, free play): XX's seeds 5 and 9 (player 2 won both rounds of each, on
    // KOs and once on time with more health; player 1's side let go 180 to 250 frames after the last round's end), 11
    // and 13 (player 2's) and 17 (player 1's: player 2's side let go), and Accent Core's seed 5 (player 2's, the last
    // round on time), with shots of the last rounds. Not seen: a drawn match (both let go: not counted)
    int MatchResult(Naomi &naomi) {
        const uint8_t in = PlayersIn(naomi);
        return in == 3 ? 0 : in == 1 ? 1 : in == 2 ? 2 : -1;
    }
    // Both players in, neither side the computer's (a record's kComputerPlays), and not a training session
    bool Versus(Naomi &naomi) {
        return PlayersIn(naomi) == 3 && !session::On() && !*At(naomi, Record(0) + gg::kComputerPlays) &&
               !*At(naomi, Record(1) + gg::kComputerPlays);
    }
    bool Selecting(Naomi &naomi) {
        const uint32_t clock = SelectClock(naomi);
        return PlayersIn(naomi) == 3 && clock && *At(naomi, clock) && !*At(naomi, gg::kRoundPhase);
    }
    bool Chosen(Naomi &naomi, int player) {
        return *At(naomi, gg::kSideChosen + static_cast<uint32_t>(player)) != 0;
    }
    // The players put where the round began or in a corner, sides swapped or not (the camera follows them by itself)
    void Place(Naomi &naomi, int where, bool swapped) {
        int32_t x[2] = {Read<int32_t>(naomi, Object(0) + gg::kPosX), Read<int32_t>(naomi, Object(1) + gg::kPosX)};
        if (where == 1) {
            x[0] = -gg::kCorner;
            x[1] = -gg::kCorner + gg::kCornerApart;
        } else if (where == 2) {
            x[0] = gg::kCorner - gg::kCornerApart;
            x[1] = gg::kCorner;
        }
        if (swapped) {
            std::swap(x[0], x[1]);
        }
        for (int side = 0; side < 2; side++) {
            Write<int32_t>(naomi, Object(side) + gg::kPosX, x[side]);
        }
        if (where) {
            // (the game keeps the characters inside the camera's view: the view goes to the corner with them)
            const int32_t middle = where == 1 ? -gg::kStageEdge + gg::kViewWidth / 2 : gg::kStageEdge - gg::kViewWidth / 2;
            for (const uint32_t at : gg::kCameraMiddle) {
                Write<int32_t>(naomi, at, middle);
            }
            Write<int32_t>(naomi, gg::kCameraLeft, middle - gg::kViewWidth / 2);
            for (int side = 0; side < 2; side++) {
                Write<int32_t>(naomi, gg::kCameraFollows + static_cast<uint32_t>(side) * 4, x[side]);
            }
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = gg::kCredits;
            s.playersInNow = PlayersIn;
            s.choosing = Selecting;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

#include "viewer.h"
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"infinite_health", session::kPage, "Health refills", "Both sides' health stays full. (Always so in a training session.)", 0, {}},
            {"infinite_time", session::kPage, "Infinite time", "The round's clock stays at 99. (Always so in a training session.)", 0, {}},
            {"infinite_meter", session::kPage, "Infinite tension", "Both tension gauges stay full.", 0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.",
             0, {}},
            {"dummy", session::kDummyPage, "Action",
             "What player 2 does: stands, crouches, jumps or guards; or CPU, the game's own computer player.",
             0, training::kDummyChoices},
            {"dummy_guard", session::kDummyPage, "Guards",
             "When player 2 guards. Overrides Action.",
             0, {"Off", "Standing", "Crouching", "After a hit"}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best.",
             0, {}},
            {"dummy_record", session::kDummyPage, "Record",
             "You control player 2, for up to 20 seconds. Then turn on Replay. Player 2 must have joined.",
             recomp::kFeatureExclusive, {}},
            {"dummy_replay", session::kDummyPage, "Replay",
             "Player 2 does what was recorded, over and over, a second apart.",
             recomp::kFeatureExclusive, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded.",
             0, {}},
            {"reversal", session::kDummyPage, "Reversal",
             "What player 2 does as soon as it can after a hit or guard. Player 2 must have joined.", 0,
             {"Off", "Jump", "Punch", "Kick", "Slash", "Heavy slash"}},
            {"dummy_recovery", session::kDummyPage, "Recovers",
             "How the dummy recovers when hit in the air: not at all, in place, or away from or towards you.",
             0, {"As it falls", "In the air", "In the air, backwards", "In the air, forwards"}},
        };
        // (last, as kBoxes is; the colors they were drawn in before each kind had a row)
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot,
                             "Where fighters can be hit, and where attacks and projectiles land.",
                             {{training::kBoxHurt, 0, 80, 160, 255}, {training::kBoxAttack, 1, 255, 60, 60}, {training::kBoxShot, 1, 255, 60, 60}});
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        g.model = &Viewer();
        if (gg::kPaletteTables) {
            g.colours = &Colours();
        }
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            *At(naomi, Record(side) + gg::kComputerPlays) = 0;
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
