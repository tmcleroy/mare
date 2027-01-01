// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Rumble Fish: the game's features (games/rumblef/PROGRESS.md), from what rumblef.h knows of its RAM: free play,
// straight to the title, the training mode (a session of two players' match, the clock, the health and the gauges kept,
// an input display, a combo readout, the dummy) and Greed on the character select
#include "rumblef.h"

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
    namespace rf = rumblef;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kStraightToTitle, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kGaugeRefills,
        kGuardRefills, kStunGuard, kFrameData, kFrameLog, kFrameMeter, kGreed,
        kBoardLanguage, kBoardLevel, kBoardTime, kBoardVersusTime, kBoardRounds, kBoardVersusRounds
    };
    enum GaugeRefill : int { kGaugesOff, kGaugesBoth, kGaugesOffense, kGaugesDefense };

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.throwTech = [](int frame, uint16_t towards, uint16_t) { return frame % 4 < 2 ? static_cast<uint16_t>(towards | rf::kSP) : uint16_t{0}; };
        o.throwTechWords = "Whether player 2 escapes your throws. At random: half the time.";
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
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
        return Scene(naomi) == rf::kSceneFight && (MatchState(naomi) & (rf::kControls | rf::kRoundOver)) == rf::kControls &&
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
        const uint16_t kind = Read<uint16_t>(naomi, step + rf::kStepKind);
        if (kind == rf::kKindCaught) {
            return Frames::kHeld;
        }
        if (kind > rf::kKindGuardAir || kind == rf::kKindDodge) {
            return Frames::kStartup;
        }
        return kind >= rf::kKindJump && kind <= rf::kKindDashBack ? Frames::kAir : Frames::kFree;
    }

    // A box the game tests: its kind, its middle across the stage and up it, half its width and height, its angle
    struct Volume {
        int kind;
        float x, y, wide, high, turn;
    };
    // A fighter's or a thrown thing's boxes that are there now, as 0x8C03D25A works them out
    template <typename Each>
    void VolumesOf(Naomi &naomi, uint32_t object, Each each) {
        constexpr float kTurn = 6.2831853f / 65536;
        const float x = Read<float>(naomi, object + rf::kAcrossBefore), y = Read<float>(naomi, object + rf::kUpBefore);
        const uint32_t step = StepOf(naomi, object), drawn = Pointer(naomi, object + rf::kParts), work = WorkOf(naomi, object);
        const bool right = (Word(naomi, object + rf::kState) & rf::kStateRight) != 0;
        if (!drawn) {
            // (of one picture)
            const uint32_t picture = Pointer(naomi, object + rf::kPicture), cells = picture ? Pointer(naomi, picture + rf::kPictureCells) : 0;
            if (!cells) {
                return;
            }
            const float wide = Read<float>(naomi, picture + rf::kPictureWide), high = Read<float>(naomi, picture + rf::kPictureHigh);
            const bool turned = step && (Word(naomi, step + rf::kStepTurns) & rf::kStepTurned);
            const float turn = turned ? static_cast<float>(Read<int16_t>(naomi, picture + rf::kPictureTurn)) * kTurn : 0;
            const int count = std::min<int>(static_cast<int>(Word(naomi, cells + 0x14)), rf::kBoxesMost);
            for (int n = 0; n < count; n++) {
                const uint32_t box = Pointer(naomi, cells + 0x18 + 4 * static_cast<uint32_t>(n));
                if (!box) {
                    return;
                }
                auto number = [&](uint32_t at) { return static_cast<float>(Read<int32_t>(naomi, box + at)); };
                const float across = right ? -number(4) : number(4);
                const float down = (Word(naomi, picture + rf::kPictureFlips) & rf::kFlipUp) ? -number(8) : number(8);
                const float c = std::cos(turn), s = std::sin(turn);
                each(Volume{Read<int32_t>(naomi, box), x + (c * across - s * down) * wide, y - (c * down + s * across) * high, number(12) * wide,
                            number(16) * high, -turn});
            }
            return;
        }
        const uint32_t data = work ? Pointer(naomi, work + rf::kWorkData) : 0;
        const uint32_t pose = Pointer(naomi, object + rf::kPose), places = pose ? Pointer(naomi, pose + rf::kPosePlaces) : 0;
        const int32_t whole = step ? Read<int32_t>(naomi, step + rf::kStepBox) : -1;
        if (const uint32_t boxes = data ? Pointer(naomi, data + rf::kDataBoxes) : 0; whole >= 0 && boxes) {
            const uint32_t box = boxes + rf::kDataBoxSize * static_cast<uint32_t>(whole);
            const float across = Read<float>(naomi, box + 12);
            float middle = x + (right ? across : -across);
            if ((Word(naomi, step + rf::kStepFlags) & rf::kStepBoxMoves) && places) {
                middle += Read<float>(naomi, places + rf::kPlaceAcross);
            }
            const int kind = Read<int32_t>(naomi, box);
            each(Volume{kind, middle, y + Read<float>(naomi, box + 16), Read<float>(naomi, box + 4), Read<float>(naomi, box + 8), 0});
            if (kind == 2) {
                return;
            }
        }
        const uint32_t model = Pointer(naomi, drawn + rf::kDrawnModel), cells = Pointer(naomi, drawn + rf::kDrawnCells);
        const uint32_t table = cells ? Pointer(naomi, cells + rf::kCellsTable) : 0, lists = model ? Pointer(naomi, model + rf::kModelLists) : 0;
        const uint32_t played = Pointer(naomi, object + rf::kPlayed);
        if (!places || !table || !lists || !played) {
            return;
        }
        const uint32_t body = Word(naomi, played + rf::kPlayedBody), attack = Word(naomi, played + rf::kPlayedAttack) & 0xFFFF;
        const uint32_t flips = Word(naomi, drawn + rf::kDrawnFlips);
        const bool flipAcross = flips & rf::kFlipAcross, flipUp = flips & rf::kFlipUp;
        const int parts = std::min<int>(static_cast<int>(Word(naomi, model + rf::kModelParts)), 64);
        const int each_ = static_cast<int>(Word(naomi, model + rf::kModelListsEach));
        for (int part = 0; part < parts; part++) {
            const uint32_t place = places + rf::kPlaceSize * static_cast<uint32_t>(part);
            const int32_t cell = Read<int32_t>(naomi, place + rf::kPlaceCell), list = Read<int32_t>(naomi, drawn + rf::kDrawnLists + 4 * static_cast<uint32_t>(part));
            if (cell < 0 || list < 0 || list >= each_) {
                continue;
            }
            const uint32_t of = Pointer(naomi, lists + rf::kModelListSize * static_cast<uint32_t>(part));
            const uint32_t one = of ? Pointer(naomi, of + 4 * static_cast<uint32_t>(list)) : 0, numbers = one ? Pointer(naomi, one) : 0;
            const uint32_t picture = numbers ? Pointer(naomi, table + 4 * Word(naomi, numbers + 4 * static_cast<uint32_t>(cell))) : 0;
            const int count = picture ? std::min<int>(Read<int16_t>(naomi, picture + rf::kCellBoxes), rf::kBoxesMost) : 0;
            const int16_t turned = Read<int16_t>(naomi, place + rf::kPlaceTurn);
            const float c = std::cos(static_cast<float>(turned) * kTurn), s = std::sin(static_cast<float>(turned) * kTurn);
            for (int n = 0; n < count; n++) {
                const uint32_t box = picture + rf::kCellFirst + rf::kCellBoxSize * static_cast<uint32_t>(n);
                const int kind = Read<int32_t>(naomi, box);
                const bool there = kind < 0 ? false
                                   : kind < 2 ? !(body & (kind == 1 ? 0x10000u : 0x20000u))
                                   : kind <= rf::kKindBodyMost ? (body & (0x10000u << kind)) != 0
                                                               : kind >= rf::kKindAttackBox && kind < rf::kKindAttackBox + 16 && (attack >> (kind - rf::kKindAttackBox) & 1);
                if (!there) {
                    continue;
                }
                const float across = flipAcross ? -Read<float>(naomi, box + 4) : Read<float>(naomi, box + 4);
                const float down = flipUp ? -Read<float>(naomi, box + 8) : Read<float>(naomi, box + 8);
                const int own = Read<int16_t>(naomi, box + 20);
                const int angle = flipAcross != flipUp ? turned - own : turned + own;
                each(Volume{kind, x + Read<float>(naomi, place + rf::kPlaceAcross) + c * across - s * down,
                            y - Read<float>(naomi, place + rf::kPlaceDown) - (c * down + s * across), Read<float>(naomi, box + 12) / 2,
                            Read<float>(naomi, box + 16) / 2, -static_cast<float>(angle) * kTurn});
            }
        }
    }
    bool AttackOut(Naomi &naomi, uint32_t object) {
        bool out = false;
        VolumesOf(naomi, object, [&](const Volume &v) { out = out || v.kind >= rf::kKindAttackBox; });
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

    // Its last frame of being held by a hit, a guarded one or a knock-down: what is pressed for the next frame acts
    bool AlmostFree(Naomi &naomi, int side) {
        const uint32_t object = Object(naomi, side), step = StepOf(naomi, object);
        if (!step || Stunned(naomi, side) || !(Word(naomi, object + rf::kState) & (rf::kStateHit | rf::kStateGuard))) {
            return false;
        }
        const uint16_t kind = Read<uint16_t>(naomi, step + rf::kStepKind);
        if (kind == rf::kKindDown) {
            return (Word(naomi, step + rf::kStepFlags) & rf::kStepGetsUp) && Read<float>(naomi, object + rf::kFrameNow) >= Read<float>(naomi, object + rf::kFrameLast);
        }
        return (kind == rf::kKindReels || kind == rf::kKindGuardReels || kind == rf::kKindGuardReelsLow) && Read<float>(naomi, object + rf::kReels) <= 0 &&
               Read<int16_t>(naomi, object + rf::kFreeze) <= 0;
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
            const uint32_t match = Pointer(naomi, rf::kMatch);
            // (in the wide picture the stage is moved over at its ends, and the boxes with it: video_wide_view_at)
            const float over = naomi.nativeVideo.wideOptions.on ? naomi.nativeVideo.wideRules.Slide(naomi.cpu) : 0.0f;
            const float left = Read<float>(naomi, match + rf::kMatchView) - 320 - over, foot = Read<float>(naomi, match + rf::kMatchViewUp);
            auto put = [&](const Volume &v, unsigned kind) {
                HudBox box;
                if (v.wide <= 0 || v.high <= 0 || !training::StyleBox(on, kind, box)) {
                    return;
                }
                const float x = v.x - left, y = 480 - (v.y - foot);
                const float c = std::cos(v.turn), s = std::sin(v.turn);
                float across[4], down[4];
                for (int n = 0; n < 4; n++) {
                    const float w = n == 0 || n == 3 ? -v.wide : v.wide, h = n < 2 ? -v.high : v.high;
                    across[n] = (x + c * w - s * h) / 640;
                    down[n] = (y - (s * w + c * h)) / 480;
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
                    } else if (fighter && v.kind <= rf::kKindBodyMost) {
                        put(v, training::kBoxHurt);
                    }
                });
                const uint32_t work = WorkOf(naomi, object), data = fighter && work ? Pointer(naomi, work + rf::kWorkData) : 0;
                if (const uint32_t numbers = data ? Pointer(naomi, data + rf::kDataNumbers) : 0) {
                    const bool low = Read<uint16_t>(naomi, StepOf(naomi, object) + rf::kStepStance) == rf::kStanceCrouch;
                    const uint32_t at = numbers + (low ? rf::kPushCrouching : rf::kPushStanding);
                    const float high = Read<float>(naomi, at + 4) / 2;
                    put(Volume{0, Read<float>(naomi, object + rf::kAcrossBefore), Read<float>(naomi, object + rf::kUpBefore) + high, Read<float>(naomi, at), high, 0},
                        training::kBoxPush);
                }
            }
        }
        picture.Frame(naomi, std::move(boxes));
    }

    // The game's computer player made ready for player 2's fighter, as the game does as a round begins (0x8C040C30 for a
    // fighter with kStateComputer): its work cleared, its level from the setting and the match, its first script
    void StartComputer(Naomi &naomi, uint32_t fighter, int level) {
        const uint32_t computer = rf::kComputer + rf::kComputerSize;
        const uint32_t data = Pointer(naomi, WorkOf(naomi, fighter) + rf::kWorkData);
        const uint32_t scripts = data ? Pointer(naomi, data + rf::kDataScripts) : 0;
        const uint32_t script = scripts ? Pointer(naomi, scripts) : 0;
        if (!script) {
            return;
        }
        for (uint32_t at = 0; at < rf::kComputerSize; at += 4) {
            Write<uint32_t>(naomi, computer + at, 0);
        }
        Write<uint8_t>(naomi, computer + rf::kComputerLevel, static_cast<uint8_t>(level));
        Write<uint32_t>(naomi, computer, (Word(naomi, script + rf::kScriptFlags) & rf::kScriptAtOnce) ? 4 : 0);
        Write<uint32_t>(naomi, computer + rf::kComputerScript, script);
        Write<uint32_t>(naomi, fighter + rf::kState, Word(naomi, fighter + rf::kState) | rf::kStateComputer);
    }
    // "Played by the game": the game's own computer player on player 2's fighter for as long as the row says so, at the
    // level of its own setting or the one "CPU difficulty" holds
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row chosen("dummy_cpu_level");
        const uint32_t fighter = Object(naomi, 1), work = WorkOf(naomi, fighter);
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
        const uint32_t match = std::min<uint32_t>(Word(naomi, rf::kProgress + rf::kProgressSize + rf::kProgressMatch), 7);
        const int own = Read<uint8_t>(naomi, rf::kLevels + 8 * setting + match);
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
            view.doing = AlmostFree(naomi, 1) ? training::Frames::kFree : Doing(naomi, 1);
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
                const uint32_t setting = std::min<uint32_t>(Word(naomi, Versus(naomi) ? rf::kSettingVersusTime : rf::kSettingTime), 2);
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

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's own copy while it
    // runs; the board's saved settings and what its test menu shows are not changed, and the board's own is put back when
    // "As the board is set" is chosen again
    struct BoardSetting {
        Feature row;
        uint32_t at;
        uint32_t first; // (the first choice after the board's own)
    };
    constexpr BoardSetting kBoardSettings[] = {
        {kBoardLanguage, rf::kSettingLanguage, 0}, {kBoardLevel, rf::kSettingLevel, 0},   {kBoardTime, rf::kSettingTime, 0},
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
        if ((on[kFreePlay] || session::Driving()) && scene >= rf::kSceneOpening && scene != rf::kSceneDimps &&
            Read<uint16_t>(naomi, rf::kCredits) < 3 && naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        // Straight to the title: the game's own way there when it starts with credits left from before (0x8C02E9DA), in
        // place of the two makers' logos
        if ((on[kStraightToTitle] || session::Driving()) && scene == rf::kSceneBoot && Read<int16_t>(naomi, rf::kSceneNext) == rf::kSceneDimps) {
            Write<int16_t>(naomi, rf::kSceneNext, rf::kSceneTitle);
        }
        // Greed on the character select, as with the test menu's password
        if (scene == rf::kSceneSelect && on[kGreed] && Word(naomi, rf::kLastCharacter) == rf::kGreed - 1) {
            Write<uint32_t>(naomi, rf::kLastCharacter, rf::kGreed);
        }
        if (session::On()) {
            // A training session: How To Play passed on the way (player 2 joins on the character select), and no hurry
            // there (one player chooses for both sides)
            if (session::Driving() && (scene == rf::kSceneHowTo || scene == rf::kSceneHowToEnd) && (Word(naomi, rf::kPlayersIn) & 1)) {
                naomi.mie.inputs.player[0] = naomi.frame % 16 < 6 ? rf::kLP : 0;
            }
            if (scene == rf::kSceneSelect && Word(naomi, rf::kSceneMoving) == 0) {
                if (const uint32_t clock = Pointer(naomi, rf::kClockWork)) {
                    Write<uint32_t>(naomi, clock + rf::kClockLeft, rf::kSelectTime);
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
        return ((Word(naomi, rf::kChosen) >> player) & 1) != 0;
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
            {"greed", "Cheats", "Greed can be chosen",
             "Greed, the last opponent, after Aran on the character select.",
             0, {}},
            {"board_language", "Board", "Language",
             "The language of How To Play, the profiles and what fighters say. Default: Japanese.",
             0, {"As the board is set", "Japanese", "English"}},
            {"board_level", "Board", "Game level", "GAME LEVEL in the game's test menu: 1 the easiest, 8 the hardest. Default: 3.", 0,
             {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8"}},
            {"board_time", "Board", "Single time", "SINGLE TIME: a round's clock against the computer. Default: 60 seconds.", 0,
             {"As the board is set", "45 seconds", "60 seconds", "90 seconds"}},
            {"board_versus_time", "Board", "Versus time", "VS TIME: a round's clock between two players. Default: 60 seconds.", 0,
             {"As the board is set", "45 seconds", "60 seconds", "90 seconds"}},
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
        g.model = &rumblef::Viewer();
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
