// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Rumble Fish 2: the game's features (games/rumblef2/PROGRESS.md), from what rumblef2.h knows of its RAM: free play,
// straight to the title, the training mode (a session of two players' match, the clock, the health and the gauges kept,
// an input display, a combo readout, frame data, hit boxes, the dummy), the hidden characters and the Board page
#include "rumblef2.h"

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
#include <cstdio>
#include <cstring>
#include <iterator>
#include <utility>

namespace naomicomp {

namespace {
    namespace rf = rumblef2;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kStraightToTitle, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kGaugeRefills,
        kGuardRefills, kStunGuard, kFrameData, kFrameLog, kFrameMeter, kHiddenCharacters,
        kBoardLanguage, kBoardLevel, kBoardTime, kBoardVersusTime, kBoardRounds, kBoardVersusRounds
    };
    enum GaugeRefill : int { kGaugesOff, kGaugesBoth, kGaugesOffense, kGaugesDefense };

    training::Dummy &Two() {
        static training::Dummy dummy([] {
            training::DummyOptions o;
            o.throwTech = [](int frame, uint16_t towards, uint16_t) { return frame % 4 < 2 ? static_cast<uint16_t>(towards | rf::kSP) : uint16_t{0}; };
            o.throwTechWords = "Whether player 2 escapes your throws. At random: half the time.";
            return o;
        }());
        return dummy;
    }

    training::Frames g_frames;
    training::MoveLog g_moves;
    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Reversal g_reversal;
    std::array<float, 2> g_healthBefore{}; // (each side's health the frame before: a drop is a hit)
    std::array<int, 2> g_sinceHurt{};      // (Health refills: frames since each side was last hit)
    std::array<bool, 2> g_wasHit{};
    int g_guardFor = 0; // (the frames an attack of player 1's just over is still guarded for)
    constexpr int kReversalButtons[4] = {1, 2, 4, 5}; // (light and strong punch, light and strong kick)

    template <typename T>
    T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof(T));
        return v;
    }
    template <typename T>
    void Write(Naomi &naomi, uint32_t address, T v) {
        const T now = Read<T>(naomi, address);
        if (std::memcmp(&now, &v, sizeof(T)) != 0) {
            std::memcpy(naomi.RamWrite(address, sizeof(T)), &v, sizeof(T));
        }
    }
    uint32_t Word(Naomi &naomi, uint32_t address) {
        return Read<uint32_t>(naomi, address);
    }
    // (a pointer into the board's RAM, or 0)
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Word(naomi, address);
        return (p >> 24) == 0x8C ? p : 0;
    }

    int Scene(Naomi &naomi) {
        return Read<int16_t>(naomi, rf::kScene);
    }
    // (a match is on: from a round's introduction to its KO)
    bool InMatch(Naomi &naomi) {
        const int scene = Scene(naomi);
        return scene >= rf::kSceneRound && scene <= rf::kSceneTimeUp && Pointer(naomi, rf::kMatch) != 0;
    }
    uint32_t MatchState(Naomi &naomi) {
        const uint32_t match = Pointer(naomi, rf::kMatch);
        return match ? Word(naomi, match + rf::kMatchState) : 0;
    }
    // A thing in the fighters' list (0 and 1 the players' fighters), its work and the step of its move (0: none)
    uint32_t Object(Naomi &naomi, int n) {
        const uint32_t list = Pointer(naomi, rf::kObjects);
        return list ? Pointer(naomi, list + rf::kObjectList + 4 * static_cast<uint32_t>(n)) : 0;
    }
    uint32_t WorkOf(Naomi &naomi, uint32_t object) {
        return object ? Pointer(naomi, object + rf::kWork) : 0;
    }
    uint32_t StepOf(Naomi &naomi, uint32_t object) {
        return object ? Pointer(naomi, object + rf::kStep) : 0;
    }
    // A round is being fought: the players have their controls and neither is beaten
    bool Fighting(Naomi &naomi) {
        return Scene(naomi) == rf::kSceneFight && (MatchState(naomi) & rf::kControls) != 0 &&
               WorkOf(naomi, Object(naomi, 0)) && WorkOf(naomi, Object(naomi, 1));
    }
    bool Versus(Naomi &naomi) {
        return Word(naomi, rf::kVersus) == 1 && (Word(naomi, rf::kPlayersIn) & 3) == 3;
    }
    float Health(Naomi &naomi, int side) {
        const uint32_t object = Object(naomi, side);
        return object ? std::max(Read<float>(naomi, object + rf::kHealth), 0.0f) : 0;
    }
    unsigned Points(float health) {
        return static_cast<unsigned>(std::lround(health));
    }
    float Across(Naomi &naomi, int side) {
        const uint32_t object = Object(naomi, side);
        return object ? Read<float>(naomi, object + rf::kAcross) : 0;
    }
    // Which way a player looks: left when it stands right of the other
    bool LooksLeft(Naomi &naomi, int side) {
        const float me = Across(naomi, side), other = Across(naomi, 1 - side);
        return me == other ? side == 1 : me > other;
    }

    bool Stunned(Naomi &naomi, int side) {
        const uint32_t work = WorkOf(naomi, Object(naomi, side));
        return work && Read<int16_t>(naomi, work + rf::kStunned) > 0;
    }

    training::Frames::Doing Doing(Naomi &naomi, int side) {
        using Frames = training::Frames;
        const uint32_t object = Object(naomi, side), step = StepOf(naomi, object);
        if (!step) {
            return Frames::kFree;
        }
        const uint32_t state = Word(naomi, object + rf::kState);
        if ((state & rf::kStateHit) || Stunned(naomi, side)) {
            return Frames::kHitStun;
        }
        if (state & rf::kStateGuard) {
            return Frames::kGuardStun;
        }
        if (state & rf::kStateCaught) {
            return Frames::kHeld;
        }
        const uint16_t kind = Read<uint16_t>(naomi, step + rf::kStepKind);
        if (kind > rf::kKindGuardAir || kind == rf::kKindDodge) {
            return Frames::kStartup;
        }
        return kind >= rf::kKindJump && kind <= rf::kKindDashBack ? Frames::kAir : Frames::kFree;
    }

    // A box the game tests: its kind, its middle in the 640 x 480 picture, half its width and height, its angle
    struct Volume {
        int kind;
        float x, y, wide, high, turn;
    };
    // Where a thing stands, in the picture. The view draws near and away by the places alone (they are multiplied, the
    // pictures keep their size); the boxes are tested without that, so they go with their thing's own picture
    struct Standing {
        float x, y;        // in the picture
        float over, lower; // how far that is from where its boxes are reckoned
    };
    Standing PlaceOf(Naomi &naomi, uint32_t object) {
        const uint32_t match = Pointer(naomi, rf::kMatch);
        const float x = Read<float>(naomi, object + rf::kAcrossBefore), y = Read<float>(naomi, object + rf::kUpBefore);
        const float near = Read<float>(naomi, match + rf::kMatchNear) - 1;
        Standing p;
        // (in the wide picture the stage is moved over at its ends, and the boxes with it: video_wide_view_at)
        p.over = x * near + (naomi.nativeVideo.wideOptions.on ? naomi.nativeVideo.wideRules.Slide(naomi.cpu) : 0.0f);
        p.lower = -y * near;
        p.x = 320 + x - Read<float>(naomi, match + rf::kMatchView) + p.over;
        p.y = 480 - y + Read<float>(naomi, match + rf::kMatchViewUp) + p.lower;
        return p;
    }
    // A fighter's or a thrown thing's boxes that are there now, as 0x8C04C0B4 works them out
    template <typename Each>
    void VolumesOf(Naomi &naomi, uint32_t object, Each each) {
        constexpr float kTurn = 6.2831853f / 65536;
        if (Word(naomi, object + rf::kState) & rf::kStateUntouched) {
            return;
        }
        const Standing at = PlaceOf(naomi, object);
        if (const uint32_t drawn = Pointer(naomi, object + rf::kDrawn)) {
            const int count = std::min<int>(static_cast<int>(Word(naomi, drawn + rf::kDrawnCount)), rf::kBoxesMost);
            for (int n = 0; n < count; n++) {
                const uint32_t box = drawn + rf::kDrawnFirst + rf::kDrawnSize * static_cast<uint32_t>(n);
                if (Word(naomi, box + rf::kBoxIs) != 1) {
                    continue;
                }
                float corner[4];
                for (uint32_t k = 0; k < 4; k++) {
                    corner[k] = Read<float>(naomi, box + rf::kBoxCorners + 4 * k);
                }
                const float turn = static_cast<float>(Read<int32_t>(naomi, box + rf::kBoxTurn)) * kTurn, c = std::cos(turn), s = std::sin(turn);
                const float across = (corner[0] + corner[2]) / 2, down = (corner[1] + corner[3]) / 2;
                each(Volume{Read<int32_t>(naomi, box + rf::kBoxKind), Read<float>(naomi, box + rf::kBoxAcross) + c * across - s * down + at.over,
                            Read<float>(naomi, box + rf::kBoxDown) + s * across + c * down + at.lower,
                            std::abs(corner[2] - corner[0]) / 2, std::abs(corner[3] - corner[1]) / 2, turn});
            }
            return;
        }
        // (of one picture)
        const uint32_t step = StepOf(naomi, object), picture = Pointer(naomi, object + rf::kPicture);
        const uint32_t cells = picture ? Pointer(naomi, picture + rf::kPictureCells) : 0;
        if (!cells) {
            return;
        }
        const bool right = (Word(naomi, object + rf::kState) & rf::kStateRight) != 0;
        const float wide = Read<float>(naomi, picture + rf::kPictureWide), high = Read<float>(naomi, picture + rf::kPictureHigh);
        const bool turned = step && (Word(naomi, step + rf::kStepTurns) & rf::kStepTurned);
        const float turn = turned ? static_cast<float>(Read<int16_t>(naomi, picture + rf::kPictureTurn)) * kTurn : 0;
        const float c = std::cos(turn), s = std::sin(turn);
        const int count = std::min<int>(static_cast<int>(Word(naomi, cells + rf::kCellsCount)), rf::kBoxesMost);
        for (int n = 0; n < count; n++) {
            const uint32_t box = Pointer(naomi, cells + rf::kCellsFirst + 4 * static_cast<uint32_t>(n));
            if (!box) {
                return;
            }
            auto number = [&](uint32_t n) { return static_cast<float>(Read<int32_t>(naomi, box + n)); };
            const float across = (right ? -number(4) : number(4)) * wide;
            const float down = ((Word(naomi, picture + rf::kPictureFlips) & rf::kFlipUp) ? -number(8) : number(8)) * high;
            each(Volume{Read<int32_t>(naomi, box), at.x + c * across - s * down, at.y + s * across + c * down, number(12) * wide, number(16) * high, turn});
        }
    }
    bool AttackOut(Naomi &naomi, uint32_t object) {
        bool out = false;
        VolumesOf(naomi, object, [&](const Volume &v) { out = out || (v.kind >= rf::kKindAttackBox && v.wide > 0); });
        return out;
    }

    // Frame data: what both sides' fighters did in the last frame
    void FramesFrame(Naomi &naomi) {
        using Frames = training::Frames;
        bool busy[2], active[2], stunned[2], hit[2], frozen[2], air[2], held[2];
        for (int side = 0; side < 2; side++) {
            const uint32_t object = Object(naomi, side);
            const Frames::Doing doing = Doing(naomi, side);
            hit[side] = doing == Frames::kHitStun;
            held[side] = doing == Frames::kHeld;
            stunned[side] = hit[side] || held[side] || doing == Frames::kGuardStun;
            frozen[side] = Read<int16_t>(naomi, object + rf::kFreeze) > 0;
            busy[side] = doing == Frames::kStartup;
            active[side] = busy[side] && AttackOut(naomi, object);
            air[side] = doing == Frames::kAir;
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }

    // Something of player 1's to guard, and whether it has to be guarded standing: its fighter's attack from its first
    // frame, or what it has thrown
    bool AttackComing(Naomi &naomi, bool &standing) {
        for (int n = 0; n < rf::kObjectCount; n++) {
            const uint32_t object = n == 1 ? 0 : Object(naomi, n), step = StepOf(naomi, object);
            if (!step || Word(naomi, object + rf::kSide) != 0 || !Read<uint16_t>(naomi, step + rf::kStepStrength)) {
                continue;
            }
            standing = Read<uint16_t>(naomi, step + rf::kStepGuard) == rf::kGuardHigh;
            return true;
        }
        return false;
    }

    // The boxes over the picture, with the picture they belong to (runtime/shown_boxes.h): a box turned with its part is
    // drawn as its four edges
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row boxesOn("boxes");
        static ShownBoxes picture(1);
        std::vector<HudBox> boxes;
        if (boxesOn(on) && InMatch(naomi)) {
            auto put = [&](const Volume &v, unsigned kind) {
                HudBox box;
                if (v.wide <= 0 || v.high <= 0 || !training::StyleBox(on, kind, box)) {
                    return;
                }
                const float c = std::cos(v.turn), s = std::sin(v.turn);
                float across[4], down[4];
                for (int n = 0; n < 4; n++) {
                    const float w = n == 0 || n == 3 ? -v.wide : v.wide, h = n < 2 ? -v.high : v.high;
                    across[n] = (v.x + c * w - s * h) / 640;
                    down[n] = (v.y + s * w + c * h) / 480;
                }
                if (std::abs(s) < 0.001f) {
                    box.left = std::min(across[0], across[2]), box.right = std::max(across[0], across[2]);
                    box.top = std::min(down[0], down[2]), box.bottom = std::max(down[0], down[2]);
                    boxes.push_back(box);
                    return;
                }
                box.line = true;
                for (int n = 0; n < 4; n++) {
                    box.left = across[n], box.top = down[n], box.right = across[(n + 1) % 4], box.bottom = down[(n + 1) % 4];
                    boxes.push_back(box);
                }
            };
            for (int n = 0; n < rf::kObjectCount; n++) {
                const uint32_t object = Object(naomi, n);
                if (!object || !StepOf(naomi, object)) {
                    continue;
                }
                const bool fighter = n < 2;
                VolumesOf(naomi, object, [&](const Volume &v) {
                    if (v.kind >= rf::kKindAttackBox) {
                        put(v, fighter ? training::kBoxAttack : training::kBoxShot);
                    } else if (fighter) {
                        put(v, training::kBoxHurt);
                    }
                });
                const uint32_t work = WorkOf(naomi, object), data = fighter && work ? Pointer(naomi, work + rf::kWorkData) : 0;
                if (const uint32_t numbers = data ? Pointer(naomi, data + rf::kDataNumbers) : 0) {
                    const bool low = Read<uint16_t>(naomi, StepOf(naomi, object) + rf::kStepStance) == rf::kStanceCrouch;
                    const uint32_t at = numbers + (low ? rf::kPushCrouching : rf::kPushStanding);
                    const float high = Read<float>(naomi, at + 4) / 2;
                    const Standing foot = PlaceOf(naomi, object);
                    put(Volume{0, foot.x, foot.y - high, Read<float>(naomi, at), high, 0}, training::kBoxPush);
                }
            }
        }
        picture.Frame(naomi, std::move(boxes));
    }

    // The game's computer player made ready for player 2's fighter, as the game does as a round begins (0x8C0507DC for a
    // fighter with kStateComputer): its work cleared but for its character's scripts, its level, its first script
    void StartComputer(Naomi &naomi, uint32_t fighter, int level) {
        const uint32_t computer = rf::kComputer + rf::kComputerSize;
        const uint32_t scripts = Pointer(naomi, computer + rf::kComputerStart), more = Word(naomi, computer + rf::kComputerMore);
        const uint32_t list = scripts ? Pointer(naomi, scripts + rf::kScriptsList) : 0;
        const uint32_t script = list ? Pointer(naomi, list) : 0;
        if (!script) {
            return;
        }
        const uint32_t start = Word(naomi, computer + rf::kComputerStart);
        for (uint32_t at = 0; at < rf::kComputerSize; at += 4) {
            Write<uint32_t>(naomi, computer + at, 0);
        }
        Write<uint32_t>(naomi, computer + rf::kComputerStart, start);
        Write<uint32_t>(naomi, computer + rf::kComputerScripts, start);
        Write<uint32_t>(naomi, computer + rf::kComputerMore, more);
        Write<uint8_t>(naomi, computer + rf::kComputerLevel, static_cast<uint8_t>(level));
        Write<uint32_t>(naomi, computer, (Read<uint16_t>(naomi, script + rf::kScriptFlags) & rf::kScriptAtOnce) ? 4 : 0);
        Write<uint32_t>(naomi, computer + rf::kComputerScript, Word(naomi, list));
        Write<uint32_t>(naomi, fighter + rf::kState, Word(naomi, fighter + rf::kState) | rf::kStateComputer);
    }
    // "Played by the game": the game's own computer player on player 2's fighter for as long as the row says so, at the
    // level of its own setting or the one "CPU difficulty" holds
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row chosen("dummy_cpu_level");
        const uint32_t fighter = Object(naomi, 1), work = fighter ? WorkOf(naomi, fighter) : 0;
        if (!Versus(naomi) || !work) {
            return;
        }
        const uint32_t state = Word(naomi, fighter + rf::kState), computer = rf::kComputer + rf::kComputerSize;
        if (Two().Does(on) != training::kPlayedByGame) {
            if (state & rf::kStateComputer) {
                Write<uint32_t>(naomi, fighter + rf::kState, state & ~rf::kStateComputer);
                Write<float>(naomi, work + rf::kHandicaps, 1);
                Write<float>(naomi, work + rf::kHandicaps + 4, 1);
            }
            return;
        }
        const uint32_t setting = std::min<uint32_t>(Word(naomi, rf::kSettingLevel), 7);
        const uint32_t match = std::min<uint32_t>(Word(naomi, rf::kProgress + rf::kProgressMatch), 8);
        const int own = Read<uint8_t>(naomi, rf::kLevels + 9 * setting + match);
        const int level = std::clamp(chosen(on) ? chosen(on) - 1 : own, 0, 7);
        if (!(state & rf::kStateComputer)) {
            StartComputer(naomi, fighter, level);
        }
        Write<uint8_t>(naomi, computer + rf::kComputerLevel, static_cast<uint8_t>(level));
        for (uint32_t n = 0; n < 2; n++) {
            Write<float>(naomi, work + rf::kHandicaps + 4 * n, Read<float>(naomi, rf::kLevelHandicaps[n] + 4 * static_cast<uint32_t>(level)));
        }
    }

    // Player 2's side in a match: the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row guards("dummy_guard"), button("reversal");
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        if (fight) {
            view.doing = Doing(naomi, 1);
            view.onRight = !LooksLeft(naomi, 0);
            view.x = Across(naomi, 1);
            view.y = Read<float>(naomi, Object(naomi, 1) + rf::kUp);
            view.stunned = Stunned(naomi, 1);
            bool standing = false;
            const bool coming = AttackComing(naomi, standing);
            g_guardFor = coming ? 10 : std::max(g_guardFor - 1, 0);
            view.attackInRange = guards(on) && g_guardFor > 0;
            view.guardStanding = standing;
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (InMatch(naomi)) {
            ComputerFrame(naomi, on);
        }
        if (!fight) {
            return;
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
        training::Column columns[2] = {{0.25f}, {0.25f}};
        if (on[kDamage] && fight) {
            for (int side = 0; side < 2; side++) {
                const bool hit = Doing(naomi, side) == training::Frames::kHitStun;
                g_combos.Frame(side, Points(Health(naomi, side)), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kStunGuard] && fight) {
            // Each side's stun (stunned when it is full) and guard (crushed at 0)
            for (int side = 0; side < 2; side++) {
                const uint32_t work = WorkOf(naomi, Object(naomi, side));
                char stun[24], guarding[24];
                snprintf(stun, sizeof(stun), "stun %u / %u", Points(rf::kBalanceFull - std::max(Read<float>(naomi, work + rf::kBalance), 0.0f)), Points(rf::kBalanceFull));
                snprintf(guarding, sizeof(guarding), "guard %u / %u", Points(std::max(Read<float>(naomi, work + rf::kGuard), 0.0f)), Points(rf::kGuardFull));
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
                g_inputs.Hud(player, rf::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] != 0));
            }
        } else {
            g_inputs.Clear();
        }
        if ((on[kFrameData] || on[kFrameMeter]) && fight) {
            std::vector<HudBox> meter;
            g_frames.Hud(on[kFrameData] != 0, on[kFrameMeter] != 0, lines, meter, 0.72f, 0.938f); // (the meter under the gauges)
            SetMeterBoxes(std::move(meter));
        }
        if (!MeterBoxes().empty() && (!on[kFrameMeter] || !fight)) {
            SetMeterBoxes({});
        }
        if (on[kFrameLog] && fight) {
            for (int side = 0; side < 2; side++) {
                g_moves.Step(side, g_frames, [&](int n) {
                    training::MoveLog::Start start;
                    const uint32_t object = Object(naomi, n), step = StepOf(naomi, object);
                    const uint8_t character = Read<uint8_t>(naomi, object + rf::kCharacter);
                    start.character = character < std::size(rf::kCharacters) ? rf::kCharacters[character] : "?";
                    start.input = training::Notation(naomi.mie.inputs.player[n], LooksLeft(naomi, n), rf::kButtonNames);
                    start.air = step && Read<uint16_t>(naomi, step + rf::kStepStance) == rf::kStanceAir;
                    start.id = step ? Read<uint16_t>(naomi, step) : 0;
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
            // (in a training session the clock may run: from full again at its last second, so nobody loses on time)
            const uint32_t clock = Pointer(naomi, rf::kMatch) + rf::kMatchClock;
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Read<int32_t>(naomi, clock) <= 60) {
                const uint32_t setting = std::min<uint32_t>(Word(naomi, Versus(naomi) ? rf::kSettingVersusTime : rf::kSettingTime), 3);
                Write<uint32_t>(naomi, clock, Word(naomi, rf::kTimes + 4 * setting));
            }
        }
        for (int side = 0; side < 2; side++) {
            const uint32_t object = Object(naomi, side), work = WorkOf(naomi, object);
            if (on[kInfiniteHealth]) {
                // Health full again at once, or once a side has not been hit for a moment; until then it is held above
                // what a hit takes, so that nobody is knocked out
                constexpr float kLeast = 240;
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
                Write<float>(naomi, object + rf::kHealth, full ? rf::kHealthFull : std::max(Read<float>(naomi, object + rf::kHealth), kLeast));
                g_combos.Refilled(side, Points(Health(naomi, side)));
            }
            const int gauges = on[kGaugeRefills];
            if (gauges == kGaugesBoth || gauges == kGaugesOffense) {
                Write<float>(naomi, work + rf::kOffense, rf::kGaugeFull);
            }
            if (gauges == kGaugesBoth || gauges == kGaugesDefense) {
                Write<float>(naomi, work + rf::kDefense, rf::kGaugeFull);
            }
            if (on[kGuardRefills]) {
                Write<float>(naomi, work + rf::kGuard, rf::kGuardFull);
            }
            g_healthBefore[side] = Health(naomi, side);
        }
    }

    // The Board page: the board's own settings where the game reads them, put back when the row says so again
    struct BoardSetting {
        int row;
        uint32_t at, first;
    };
    constexpr BoardSetting kBoardSettings[] = {
        {kBoardLanguage, rf::kSettingLanguage, 0}, {kBoardLevel, rf::kSettingLevel, 0}, {kBoardTime, rf::kSettingTime, 0},
        {kBoardVersusTime, rf::kSettingVersusTime, 0}, {kBoardRounds, rf::kRoundsToWin, 1}, {kBoardVersusRounds, rf::kVersusRoundsToWin, 1},
    };
    std::array<int64_t, std::size(kBoardSettings)> g_own = [] {
        std::array<int64_t, std::size(kBoardSettings)> own;
        own.fill(-1);
        return own;
    }();
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (Scene(naomi) == rf::kSceneBoot) {
            return; // (the game has not read them yet)
        }
        for (size_t n = 0; n < std::size(kBoardSettings); n++) {
            const BoardSetting &setting = kBoardSettings[n];
            if (const int choice = on[setting.row]) {
                if (g_own[n] < 0) {
                    g_own[n] = Word(naomi, setting.at);
                }
                Write<uint32_t>(naomi, setting.at, setting.first + static_cast<uint32_t>(choice - 1));
            } else if (g_own[n] >= 0) {
                Write<uint32_t>(naomi, setting.at, static_cast<uint32_t>(g_own[n]));
                g_own[n] = -1;
            }
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        static training::Carried<training::Frames, training::Combos, training::Reversal, training::InputHistory, std::array<float, 2>, std::array<int, 2>, std::array<bool, 2>, int> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_inputs, g_healthBefore, g_sinceHurt, g_wasHit, g_guardFor);
        const bool fight = Fighting(naomi);
        if (training::RoundAgain()) {
            g_frames.Clear();
            g_combos.Clear();
            g_reversal.Clear();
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
        BoardFrame(naomi, on);

        const int scene = Scene(naomi);
        // Free play: a coin dropped in the first chute whenever the credits fall under three, through the board's coin
        // switch, so the game counts it as its own. The first takes the attract show to the title. Not while the game
        // starts (a coin of the first frames is lost). A training session's way there needs them too
        if ((on[kFreePlay] || session::Driving()) && scene >= rf::kSceneOpening && Read<uint16_t>(naomi, rf::kCredits) < 3 && naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        // Straight to the title, in place of the two makers' logos
        if ((on[kStraightToTitle] || session::Driving()) && scene == rf::kSceneBoot && Read<int16_t>(naomi, rf::kSceneNext) == rf::kSceneDimps) {
            Write<int16_t>(naomi, rf::kSceneNext, rf::kSceneTitle);
        }
        // The hidden characters, opened for player 1 as the game itself does it (either side's word opens them for both)
        if (on[kHiddenCharacters] && (scene == rf::kSceneHowTo || scene == rf::kSceneSelect)) {
            Write<uint32_t>(naomi, rf::kOpened, Word(naomi, rf::kOpened) | rf::kHidden);
        }
        if (session::On()) {
            // A training session: How To Play passed on the way (player 2 joins on the character select), and no hurry
            // there (one player chooses for both sides)
            if (session::Driving() && scene == rf::kSceneHowTo && (Word(naomi, rf::kPlayersIn) & 1)) {
                naomi.mie.inputs.player[0] = naomi.frame % 16 < 6 ? rf::kLP : 0;
            }
            if (scene == rf::kSceneSelect && Word(naomi, rf::kSceneMoving) == 0) {
                if (const uint32_t clock = Pointer(naomi, rf::kSelectClock)) {
                    Write<uint32_t>(naomi, clock + rf::kSelectLeft, rf::kSelectTime);
                }
            }
        }
    }

    // Training sessions (runtime/session.h): one choice screen, the character select; player 1 chooses for itself and
    // then for player 2
    uint8_t PlayersIn(Naomi &naomi) {
        return static_cast<uint8_t>(Word(naomi, rf::kPlayersIn) & 3);
    }
    bool Selecting(Naomi &naomi) {
        return Scene(naomi) == rf::kSceneSelect && Word(naomi, rf::kSceneMoving) == 0;
    }
    bool Chosen(Naomi &naomi, int player) {
        const uint32_t work = Pointer(naomi, rf::kSelectWork);
        return work && Read<int32_t>(naomi, work + rf::kSelectChosen + 4 * static_cast<uint32_t>(player)) >= 0;
    }
    // Start over's places: in the middle as a round begins, or in a corner a step apart
    void Place(Naomi &naomi, int where, bool swapped) {
        constexpr float kApart = 120;
        const float left = where == 1 ? -rf::kWall : where == 2 ? rf::kWall - kApart : -rf::kStart;
        const float right = where ? left + kApart : rf::kStart;
        Write<float>(naomi, Pointer(naomi, rf::kMatch) + rf::kMatchView, where == 1 ? -rf::kViewEnd : where == 2 ? rf::kViewEnd : 0);
        for (int side = 0; side < 2; side++) {
            const uint32_t object = Object(naomi, side);
            if (!object) {
                continue;
            }
            const float x = (side == 0) != swapped ? left : right;
            Write<float>(naomi, object + rf::kAcross, x);
            Write<float>(naomi, object + rf::kAcrossBefore, x);
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.playersInNow = PlayersIn;
            s.choosing = Selecting;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.stage = rf::kStage;
            s.stageNames.assign(std::begin(rf::kStages), std::end(rf::kStages));
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    // Online sets: a match's result, from the rounds each side has won once its last is over
    int MatchResult(Naomi &naomi) {
        const int scene = Scene(naomi);
        if (scene < rf::kSceneRound || scene > rf::kSceneWinner || !Versus(naomi)) {
            return -1;
        }
        if (scene < rf::kSceneOver) {
            return 0;
        }
        const uint32_t needed = Word(naomi, rf::kVersusRoundsToWin);
        const bool one = Word(naomi, rf::kRoundsWon) >= needed, two = Word(naomi, rf::kRoundsWon + 4) >= needed;
        return one && two ? 3 : one ? 1 : two ? 2 : 0;
    }

    // The wait for the next frame passed over in one go: the board's clock moves on by the turns it would have taken, so
    // everything after it is as it was (runtime/dispatch.cpp, IdleVisit)
    void OnBoard(Naomi &naomi) {
        if (!getenv("NAOMICOMP_NO_IDLE_SKIP")) {
            naomi.cpu.SetIdleLoop(rf::kFrameWait);
        }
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
             "Skips the two logos at start-up.",
             recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time",
             "The round's clock stays full. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best. A full bar is 400.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. LP and SP punch, LK and SK kick, D dodge.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills",
             "Both: Offense and Defense stay full, which gives Critical.", 0,
             {"Off", "Both", "Offense", "Defense"}},
            {"guard_refill", session::kPage, "Infinite guard gauge", "Both players' guard gauge kept full, so nobody's guard is crushed.", 0, {}},
            {"stun_guard", session::kPage, "Stun and guard gauge",
             "Each side's stun (stunned when it is full) and what is left of its guard gauge (crushed at 0).", 0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Grey: in the air.",
             0, {}},
            {"hidden_characters", "Game", "Hidden characters",
             "Greed, Hazama and Beatrice, in the last two rows of the character select.", recomp::kFeatureEnhanced, {}},
            {"board_language", "Board", "Language", "The language of the board's system settings. Default: Japanese.", 0,
             {"As the board is set", "Japanese", "English"}},
            {"board_level", "Board", "Game level", "GAME LEVEL in the game's test menu: 1 the easiest, 8 the hardest. Default: 3.", 0,
             {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8"}},
            {"board_time", "Board", "Single time", "SINGLE TIME: a round's clock against the computer. Default: 75 seconds.", 0,
             {"As the board is set", "45 seconds", "60 seconds", "75 seconds", "99 seconds"}},
            {"board_versus_time", "Board", "Versus time", "VS TIME: a round's clock between two players. Default: 75 seconds.", 0,
             {"As the board is set", "45 seconds", "60 seconds", "75 seconds", "99 seconds"}},
            {"board_rounds", "Board", "Single rounds",
             "SINGLE ROUND NUM: the rounds to win for a match against the computer. Default: 2.", 0, {"As the board is set", "1", "2", "3"}},
            {"board_versus_rounds", "Board", "Versus rounds",
             "VS ROUND NUM: the rounds to win for a match between two players. Default: 2.", 0, {"As the board is set", "1", "2", "3"}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush,
                             "Where fighters can be hit, where attacks and projectiles land, and the bodies that keep them apart. Throws don't use boxes.");
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        g.model = &rf::Viewer();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            const uint32_t fighter = Object(naomi, side), work = fighter ? WorkOf(naomi, fighter) : 0;
            if (!work) {
                return false;
            }
            if (const uint32_t state = Word(naomi, fighter + rf::kState); state & rf::kStateComputer) {
                Write<uint32_t>(naomi, fighter + rf::kState, state & ~rf::kStateComputer);
                Write<float>(naomi, work + rf::kHandicaps, 1);
                Write<float>(naomi, work + rf::kHandicaps + 4, 1);
            }
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
