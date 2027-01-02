// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Melty Blood Actress Again: the game's features (games/mbaa/PROGRESS.md), their shape Fist of the North Star's
#include "mbaa.h"

#include <algorithm>
#include <cstring>

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

namespace naomicomp {

namespace {
    enum Feature { kFreePlay, kInfiniteHealth, kInfiniteTime, kCircuitKept, kInputDisplay, kDamage, kFrameData, kFrameMeter, kDummy,
                   kDummyGuard, kReversal, kRecord, kReplay, kHitBoxes }; // (in the order of the list below)
    constexpr const char *kButtonNames[6] = {"A", "B", "C", "D", "E", "6"};
    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Recorder g_recorder;
    training::Frames g_frames;
    int g_reversalLeft = 0; // (the frames the dummy still presses its reversal for)
    bool g_wasHit[2] = {};
    // The dummy's guard after the first hit: armed by a hit, until a second goes by with nothing coming
    bool g_guardArmed = false;
    int g_guardQuiet = 0;
    // The round's clock as the frame before began, and whether it has run in this round (RoundFought)
    int32_t g_clockBefore = 0;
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
    // A pointer the game keeps, if it points into RAM (0 otherwise)
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Read<uint32_t>(naomi, address);
        return (p & 0x1E000000u) == 0x0C000000u ? p : 0;
    }

    constexpr uint32_t Fighter(int side) {
        return mbaa::kFighters + mbaa::kFighterSize * static_cast<uint32_t>(side);
    }
    bool Fighting(Naomi &naomi) {
        return Read<uint32_t>(naomi, Fighter(0)) && Read<uint32_t>(naomi, Fighter(1)) && Pointer(naomi, Fighter(0) + mbaa::kFrame) &&
               Pointer(naomi, Fighter(1) + mbaa::kFrame);
    }
    bool FacingLeft(Naomi &naomi, int side) {
        return Byte(naomi, Fighter(side) + mbaa::kFacingLeft) != 0;
    }
    bool Stunned(Naomi &naomi, int side) {
        return Read<uint32_t>(naomi, Fighter(side) + mbaa::kFree) == 0;
    }
    // Held by a hit (not by a guarded one)
    bool Hit(Naomi &naomi, int side) {
        return Stunned(naomi, side) && Read<uint32_t>(naomi, Fighter(side) + mbaa::kGuardStun) == 0;
    }
    // In a move of its own
    bool InMove(Naomi &naomi, int side) {
        const uint16_t action = Read<uint16_t>(naomi, Fighter(side) + mbaa::kAction);
        return Read<uint16_t>(naomi, Fighter(side) + mbaa::kInMove) && action != 0 &&
               (action < mbaa::kActionMoving || action >= mbaa::kActionMoves) && !Stunned(naomi, side);
    }
    // The attack a side's move has or will have (0: none)
    uint32_t MoveAttack(Naomi &naomi, int side) {
        if (const uint32_t now = Pointer(naomi, Fighter(side) + mbaa::kAttack)) {
            return now;
        }
        const uint32_t action = Pointer(naomi, Fighter(side) + mbaa::kActionRecord);
        return action ? Pointer(naomi, action + mbaa::kActionAttacks) : 0;
    }

    // Training sessions (runtime/session.h)
    uint8_t Step(Naomi &naomi, int player) {
        return Byte(naomi, mbaa::kSelectStep + mbaa::kSelectStride * static_cast<uint32_t>(player));
    }
    bool Choosing(uint8_t step) {
        return step >= mbaa::kStepCharacter && step <= mbaa::kStepColour;
    }
    uint8_t PlayersIn(Naomi &naomi) {
        uint8_t in = 0;
        for (int player = 0; player < 2; player++) {
            const uint8_t step = Step(naomi, player);
            if (Choosing(step) || step == mbaa::kStepDone) {
                in |= static_cast<uint8_t>(1u << player);
            }
        }
        return in;
    }
    // Online sets (Game::matchResult): 0 while the fighters are in use (the fight, the rounds' ends); once the game has
    // let them go at the match's end, the side that won more of its rounds (mbaa.h kRoundsWon), 3 if the same, until
    // the counts are cleared as the next fight begins; -1 with no fight and no counts. The fighters stay in use from
    // a match's first round to its last (seen over two-player matches of two rounds and of three)
    int MatchResult(Naomi &naomi) {
        const uint16_t one = Read<uint16_t>(naomi, mbaa::kRoundsWon), two = Read<uint16_t>(naomi, mbaa::kRoundsWon + 2);
        if (Read<uint32_t>(naomi, Fighter(0) + mbaa::kInUse)) {
            return 0;
        }
        if (one == 0 && two == 0) {
            return -1;
        }
        return one > two ? 1 : two > one ? 2 : 3;
    }
    // Both players in (each player's select entry: joined, choosing or chosen; the computer's side has none) and not a
    // training session
    bool Versus(Naomi &naomi) {
        return PlayersIn(naomi) == 3 && !session::On();
    }
    bool Selecting(Naomi &naomi) {
        return PlayersIn(naomi) == 3 && (Choosing(Step(naomi, 0)) || Choosing(Step(naomi, 1)));
    }
    bool Chosen(Naomi &naomi, int player) {
        return Step(naomi, player) == mbaa::kStepDone;
    }
    // Start over's places: where the round began, its sides swapped or not, or a corner with the sides as far apart as
    // they begin, and the camera there with them
    void Place(Naomi &naomi, int where, bool swapped) {
        int32_t x[2] = {Read<int32_t>(naomi, Fighter(0) + mbaa::kPosX), Read<int32_t>(naomi, Fighter(1) + mbaa::kPosX)};
        const int32_t apart = x[1] - x[0];
        if (where == 1) {
            x[0] = -mbaa::kStageEnd;
            x[1] = x[0] + apart;
        } else if (where == 2) {
            x[1] = mbaa::kStageEnd;
            x[0] = x[1] - apart;
        }
        if (swapped) {
            std::swap(x[0], x[1]);
        }
        for (int side = 0; side < 2; side++) {
            Write<int32_t>(naomi, Fighter(side) + mbaa::kPosX, x[side]);
            Write<int32_t>(naomi, Fighter(side) + mbaa::kLastX, x[side]);
        }
        const int32_t middle = std::clamp((x[0] + x[1]) / 2, -mbaa::kCameraEnd, mbaa::kCameraEnd);
        for (const uint32_t at : mbaa::kCameraX) {
            Write<int32_t>(naomi, at, middle);
        }
    }
    // The round is being fought: from the first frame its clock goes down until a KO, time-out, clock reset or the fighters leave
    bool RoundFought(Naomi &naomi) {
        if (!Fighting(naomi)) {
            g_clockRan = false;
            return false;
        }
        const int32_t clock = Read<int32_t>(naomi, mbaa::kClock);
        const bool alive = Read<int32_t>(naomi, Fighter(0) + mbaa::kHealth) > 0 &&
                           Read<int32_t>(naomi, Fighter(1) + mbaa::kHealth) > 0;
        if (!alive || clock <= 0 || clock > g_clockBefore) {
            g_clockRan = false;
            return false;
        }
        if (!g_clockRan) {
            g_clockRan = clock + 1 == g_clockBefore;
        }
        return g_clockRan;
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = mbaa::kCredits;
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
        FreshControls(naomi, values);
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        const bool fight = Fighting(naomi);
        uint16_t &one = naomi.mie.inputs.player[0], &two = naomi.mie.inputs.player[1];
        // Free play: the credits kept up (the BIOS library's count, which the game spends at Start)
        if (on(kFreePlay) && Read<uint32_t>(naomi, mbaa::kCredits) < 2) {
            Write<uint32_t>(naomi, mbaa::kCredits, 9);
        }
        // A session's select screen does not run out of time
        if (session::On() && Selecting(naomi)) {
            if (const int16_t clock = Read<int16_t>(naomi, mbaa::kSelectClock); clock > 0 && clock < mbaa::kSelectClockFull) {
                Write<int16_t>(naomi, mbaa::kSelectClock, mbaa::kSelectClockFull);
            }
        }
        // Infinite time: the round's clock kept at 99 once it runs
        if (on(kInfiniteTime) && fight) {
            const int32_t clock = Read<int32_t>(naomi, mbaa::kClock);
            if (clock > 0 && clock < mbaa::kClockFull) {
                Write<int32_t>(naomi, mbaa::kClock, mbaa::kClockFull);
            }
        }
        g_clockBefore = Read<int32_t>(naomi, mbaa::kClock);

        // The dummy: player 2's stick held in fights
        if (on(kDummy) && fight) {
            two = static_cast<uint16_t>((two & 0x8000) | training::DummyStick(values[kDummy], FacingLeft(naomi, 1)));
        }
        // Its guard: back held while player 1 is in a move that has an attack, crouching against what can be guarded so
        // (the attack's own guard type), or as the row says
        if (on(kDummyGuard) && fight) {
            const uint32_t attack = InMove(naomi, 0) ? MoveAttack(naomi, 0) : 0;
            if (Hit(naomi, 1)) {
                g_guardArmed = true;
                g_guardQuiet = 0;
            } else if (!attack && g_guardArmed && ++g_guardQuiet > 60) {
                g_guardArmed = false;
            }
            const int mode = values[kDummyGuard];
            // (back held all along, crouching: pressed as an attack lands it would be an EX Guard, and crouching it does not
            // walk away. Standing: only while something comes, so a fast attack may still be EX guarded)
            const bool holding = mode == 1 || mode == 4 || (mode == 2 && g_guardArmed) ||
                                 (mode == 3 && (attack || (Stunned(naomi, 1) && !Hit(naomi, 1))));
            if (holding) {
                const bool crouch = mode == 4 || (mode != 3 && !(attack && !(Byte(naomi, attack) & mbaa::kGuardCrouching)));
                const uint16_t back = FacingLeft(naomi, 1) ? training::kRight : training::kLeft;
                two = static_cast<uint16_t>((two & ~training::kSticks) | back | (crouch ? training::kDown : 0));
            }
        } else {
            g_guardArmed = false;
            g_guardQuiet = 0;
        }
        const uint16_t heldOne = one;
        g_recorder.BeforeFrame(on(kRecord), on(kReplay), fight, one, two, FacingLeft(naomi, 1), naomi.frame);
        g_recorder.Log(naomi.frame, fight, static_cast<size_t>(kDummy) < values.size() ? values[kDummy] : 0, heldOne, two,
                       fight ? static_cast<float>(Read<int32_t>(naomi, Fighter(1) + mbaa::kPosX)) / 128.0f : 0.0f,
                       fight ? static_cast<float>(Read<int32_t>(naomi, Fighter(1) + mbaa::kPosY)) / 128.0f : 0.0f);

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
            for (int side = 0; side < 2; side++) {
                const bool hit = Hit(naomi, side);
                g_combos.Frame(side, static_cast<unsigned>(std::max(0, Read<int32_t>(naomi, Fighter(side) + mbaa::kHealth))), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines);
            }
        } else {
            g_combos.Clear();
        }
        if (fight) {
            bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {}, frozen[2] = {};
            for (int side = 0; side < 2; side++) {
                stunned[side] = Stunned(naomi, side);
                hit[side] = Hit(naomi, side);
                busy[side] = InMove(naomi, side);
                active[side] = busy[side] && Pointer(naomi, Fighter(side) + mbaa::kAttack) != 0;
                frozen[side] = Read<uint16_t>(naomi, Fighter(side) + mbaa::kFreeze) != 0;
            }
            if (on(kFrameData) || on(kFrameMeter)) {
                g_frames.Frame(busy, active, stunned, hit, frozen);
                std::vector<HudBox> meter;
                g_frames.Hud(on(kFrameData), on(kFrameMeter), lines, meter);
                SetMeterBoxes(std::move(meter));
            }
            // The dummy's reversal. The game takes a press three frames late, so the toolkit's (from the stun's end on) would
            // come late: here it presses through the stun too (every other frame, on the ground, once the hit's freeze is
            // over), and the first frame the dummy is free finds a press
            if (on(kReversal)) {
                const bool ground = Read<int32_t>(naomi, Fighter(1) + mbaa::kPosY) == 0;
                if (stunned[1] && ground && !frozen[1]) {
                    g_reversalLeft = 4;
                } else if (g_reversalLeft > 0 && !stunned[1]) {
                    g_reversalLeft = busy[1] ? 0 : g_reversalLeft - 1;
                }
                if (g_reversalLeft > 0 && ground && !frozen[1]) {
                    const int choice = values[kReversal];
                    if (choice == 1) {
                        two = static_cast<uint16_t>((two & ~training::kSticks) | training::kUp | (FacingLeft(naomi, 1) ? training::kLeft : training::kRight));
                    } else if (naomi.frame & 1) {
                        two = static_cast<uint16_t>(two | (training::kButton1 >> (choice - 2)));
                    }
                }
            } else {
                g_reversalLeft = 0;
            }
        }
        if (!on(kFrameData) && !on(kFrameMeter)) {
            g_frames.Clear();
        }
        if (!MeterBoxes().empty() && (!on(kFrameMeter) || !fight)) {
            SetMeterBoxes({});
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
        // (after the damage readout has seen this frame's health) Health refill: each side's health full again once it is
        // out of hit stun, so a combo's damage shows on its bar
        if (on(kInfiniteHealth) && fight) {
            for (int side = 0; side < 2; side++) {
                const int32_t health = Read<int32_t>(naomi, Fighter(side) + mbaa::kHealth);
                if (health < mbaa::kHealthFull && (!Hit(naomi, side) || health < mbaa::kHealthFull / 4)) {
                    Write<int32_t>(naomi, Fighter(side) + mbaa::kHealth, mbaa::kHealthFull);
                    Write<int32_t>(naomi, Fighter(side) + mbaa::kRedHealth, mbaa::kHealthFull);
                }
            }
        }
        // The magic circuit kept at least at the amount chosen, while the side is free (a move's cost is seen to be paid)
        if (on(kCircuitKept) && fight) {
            const int32_t least = values[kCircuitKept] * 10000;
            for (int side = 0; side < 2; side++) {
                if (Read<int32_t>(naomi, Fighter(side) + mbaa::kCircuit) < least && !Stunned(naomi, side) && !InMove(naomi, side)) {
                    Write<int32_t>(naomi, Fighter(side) + mbaa::kCircuit, least);
                }
            }
        }
    }

    // One record's boxes (a fighter's, or a projectile's) in the picture
    void RecordBoxes(Naomi &naomi, const std::vector<int> &values, uint32_t record, bool thrown, float cameraX, float cameraY, std::vector<HudBox> &boxes) {
        const uint32_t frame = Pointer(naomi, record + mbaa::kFrame);
        if (!frame) {
            return;
        }
        const float x = mbaa::kPictureWidth / 2 + (static_cast<float>(Read<int32_t>(naomi, record + mbaa::kPosX)) - cameraX) / mbaa::kUnit;
        const float y = mbaa::kGround + (static_cast<float>(Read<int32_t>(naomi, record + mbaa::kPosY)) - cameraY) / mbaa::kUnit;
        const bool left = Byte(naomi, record + mbaa::kFacingLeft) != 0;
        for (const bool attack : {false, true}) {
            const unsigned count = std::min<unsigned>(Byte(naomi, frame + (attack ? mbaa::kAttackCount : mbaa::kBodyCount)), 32);
            const uint32_t list = Pointer(naomi, frame + (attack ? mbaa::kAttackBoxes : mbaa::kBodyBoxes));
            // (an attack's boxes only while it can hit; the first body box is the one that keeps the sides apart)
            if (!list || (attack && !Pointer(naomi, record + mbaa::kAttack))) {
                continue;
            }
            for (unsigned i = 0; i < count; i++) {
                const uint32_t box = Pointer(naomi, list + 4 * i);
                if (!box) {
                    continue;
                }
                float edge[4];
                for (uint32_t e = 0; e < 4; e++) {
                    edge[e] = static_cast<float>(Read<int16_t>(naomi, box + 2 * e)) * mbaa::kBoxPixels;
                }
                if (left) {
                    const float was = edge[0];
                    edge[0] = -edge[2];
                    edge[2] = -was;
                }
                HudBox b{(x + edge[0]) / mbaa::kPictureWidth, (y + edge[1]) / mbaa::kPictureHeight, (x + edge[2]) / mbaa::kPictureWidth,
                         (y + edge[3]) / mbaa::kPictureHeight};
                if (training::StyleBox(values, attack ? thrown ? training::kBoxShot : training::kBoxAttack : i == 0 ? training::kBoxPush : training::kBoxHurt, b)) {
                    boxes.push_back(b);
                }
            }
        }
    }
    void AfterFrame(Naomi &naomi, const std::vector<int> &values) {
        static ShownBoxes picture(1);
        if (kHitBoxes >= values.size() || !values[kHitBoxes]) {
            picture.Clear();
            return;
        }
        if (!Fighting(naomi)) {
            picture.Frame(naomi, {});
            return;
        }
        const float x = static_cast<float>(Read<int32_t>(naomi, mbaa::kCameraX[0])), y = static_cast<float>(Read<int32_t>(naomi, mbaa::kCameraY));
        std::vector<HudBox> boxes;
        for (uint32_t k = 0; k < mbaa::kFighterCount; k++) {
            if (Read<uint32_t>(naomi, Fighter(static_cast<int>(k)) + mbaa::kInUse)) {
                RecordBoxes(naomi, values, Fighter(static_cast<int>(k)), false, x, y, boxes);
            }
        }
        for (uint32_t k = 0; k < mbaa::kEffectsRead; k++) {
            const uint32_t entry = mbaa::kEffects + mbaa::kEffectSize * k;
            if (Read<uint32_t>(naomi, entry)) {
                RecordBoxes(naomi, values, entry + mbaa::kEffectFields, true, x, y, boxes);
            }
        }
        picture.Frame(naomi, std::move(boxes));
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"infinite_health", session::kPage, "Health refill",
             "Both sides' health is full again once a combo is over. (Always so in a training session.)", 0, {}},
            {"infinite_time", session::kPage, "Infinite time", "The round's clock stays at 99. (Always so in a training session.)", 0, {}},
            {"circuit", session::kPage, "Magic circuit",
             "Both sides' magic circuits come back to at least this much whenever they are doing nothing.", 0, {"Off", "100%", "200%", "300%"}},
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
             "What player 2 does, in training or once they have joined.",
             0, {"Off", "Stand", "Crouch", "Jump", "Guard", "Crouch guard"}},
            {"dummy_guard", session::kDummyPage, "Guards",
             "When player 2 guards. Overrides Action.",
             0, {"Off", "All", "After a hit", "Standing", "Crouching"}},
            {"reversal", session::kDummyPage, "Reversal",
             "The dummy's action on the first frames it is free after hit or guard stun.", 0, {"Off", "Jump", "A", "B", "C", "D (shield)"}},
            {"dummy_record", session::kDummyPage, "Record",
             "You control player 2, for up to 20 seconds. Then turn on Replay.",
             recomp::kFeatureExclusive, {}},
            {"dummy_replay", session::kDummyPage, "Replay", "Player 2 does what was recorded, over and over, a second apart.",
             recomp::kFeatureExclusive, {}},
        };
        // (last, as kHitBoxes is; the colors they were drawn in before each kind had a row)
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush,
                             "Where fighters can be hit, where attacks and projectiles land, and the bodies that keep them apart.",
                             {{training::kBoxHurt, 0, 80, 160, 255},
                              {training::kBoxAttack, 1, 255, 60, 60},
                              {training::kBoxShot, 1, 255, 60, 60},
                              {training::kBoxPush, -1, 170, 170, 170, "Gray"}});
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        g.afterFrame = AfterFrame;
        g.onBoard = mbaa::OnBoardColours;
        g.session = &Session();
        g.model = &mbaa::Viewer();
        g.colours = &mbaa::Colours();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            Write<uint8_t>(naomi, Fighter(side) + mbaa::kByComputer, 0);
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
