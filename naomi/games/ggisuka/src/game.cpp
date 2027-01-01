// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Guilty Gear Isuka: the game's features (games/ggisuka/PROGRESS.md), from what ggisuka.h knows of its RAM: free play, the
// training mode (a session of two players' match, the clock, the health and the gauges kept, the readouts, the hit boxes, the
// dummy) and online sets
#include "ggisuka.h"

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
    namespace gg = ggisuka;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kTensionRefills, kBurstRefills, kGauges,
        kFrameData, kFrameLog, kFrameMeter, kBoardDifficulty, kBoardTime, kBoardDuelEnd, kBoardBlood
    };

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.stuns = false;
        // Two buttons at once in the air: recovering there, as soon as the game lets it
        static constexpr auto tap = [](int frame, uint16_t stick) {
            return static_cast<uint16_t>(stick | ((frame & 2) ? 0x0040 : 0));
        };
        o.airRecovery = {{"Where it is", [](int frame, uint16_t, uint16_t) { return tap(frame, 0); }},
                         {"Towards player 1", [](int frame, uint16_t towards, uint16_t) { return tap(frame, towards); }},
                         {"Away from player 1", [](int frame, uint16_t, uint16_t away) { return tap(frame, away); }}};
        o.airRecoveryWords = "How player 2 recovers when hit into the air.";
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
    std::array<int, 2> g_healthBefore{};   // (the health the frame before: a drop is a hit)
    std::array<int, 2> g_sinceHurt{};      // (Health refills: frames since each side was last hit)
    std::array<uint32_t, 2> g_ageBefore{}; // (a frame that does not count is a hit's freeze)
    std::array<bool, 2> g_wasHit{};
    int g_guardFor = 0;                    // (the frames something of player 1's may still be coming for)
    bool g_computerGiven = false;          // (player 2 is the computer's because the row says so)
    constexpr int kReversalButtons[4] = {4, 1, 2, 3}; // Punch, Kick, Slash, Heavy slash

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
    uint32_t Word(Naomi &naomi, uint32_t address) {
        return Read<uint32_t>(naomi, address);
    }
    // A pointer the game keeps, if it points into RAM (0 otherwise)
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Word(naomi, address);
        return (p & 0x1E000003u) == 0x0C000000u ? p : 0;
    }

    uint32_t Record(int side) {
        return gg::kRecords + static_cast<uint32_t>(side) * gg::kRecordSize;
    }
    // A side's character (0: none)
    uint32_t Fighter(Naomi &naomi, int side) {
        const uint32_t first = Pointer(naomi, gg::kObjects);
        const uint32_t object = first ? first + static_cast<uint32_t>(side) * gg::kObjectSize : 0;
        return object && Read<uint8_t>(naomi, gg::kRoundPhase) && Pointer(naomi, object + gg::kOwnRecord) == Record(side) ? object : 0;
    }
    uint8_t PlayersIn(Naomi &naomi) {
        uint8_t in = 0;
        for (uint32_t side = 0; side < 2; side++) {
            in |= static_cast<uint8_t>(Word(naomi, gg::kSideIn + side * gg::kSideInSize) == 1 ? 1u << side : 0u);
        }
        return in;
    }
    bool Versus(Naomi &naomi) {
        return Read<uint8_t>(naomi, gg::kPeople) == 1 && Read<uint8_t>(naomi, gg::kPeople + 1) == 1;
    }
    // A round is being fought: the players have their controls
    bool Fighting(Naomi &naomi) {
        return Read<uint8_t>(naomi, gg::kRoundPhase) == gg::kPhaseFought && Fighter(naomi, 0) && Fighter(naomi, 1);
    }
    template <typename T>
    T Of(Naomi &naomi, int side, uint32_t field) {
        return Read<T>(naomi, Fighter(naomi, side) + field);
    }
    int Health(Naomi &naomi, int side) {
        return std::max<int>(Read<int16_t>(naomi, Record(side) + gg::kHealth), 0);
    }
    bool LooksLeft(Naomi &naomi, int side) {
        return Of<uint8_t>(naomi, side, gg::kLooksRight) == 0;
    }
    // Which side of the other it stands on (it may have its back to it)
    bool OnRight(Naomi &naomi, int side) {
        const int32_t me = Of<int32_t>(naomi, side, gg::kPosX), other = Of<int32_t>(naomi, 1 - side, gg::kPosX);
        return me == other ? side == 1 : me > other;
    }

    training::Frames::Doing Doing(Naomi &naomi, int side) {
        using Frames = training::Frames;
        if (Read<uint16_t>(naomi, Record(side) + gg::kFramesHit)) {
            return Frames::kHitStun;
        }
        const auto state = Of<uint16_t>(naomi, side, gg::kState);
        if (state == gg::kStateGuardStand || state == gg::kStateGuardCrouch || state == gg::kStateGuardAir) {
            return Frames::kGuardStun;
        }
        if ((Of<uint16_t>(naomi, side, gg::kDoing) & gg::kDoingLockedMask) == gg::kDoingLocked) {
            return Frames::kStartup;
        }
        return Of<int32_t>(naomi, side, gg::kPosY) < 0 ? Frames::kAir : Frames::kFree;
    }

    // An object's boxes this frame: each handed to `box` with its kind and its edges in the world, in pixels
    template <typename Fn>
    void Boxes(Naomi &naomi, uint32_t object, Fn &&fn) {
        const uint32_t list = Pointer(naomi, object + gg::kBoxList), extra = Pointer(naomi, object + gg::kBoxExtra);
        const int count = std::min<int>(Read<int8_t>(naomi, object + gg::kBoxCount), 32);
        const float x = static_cast<float>(Read<int32_t>(naomi, object + gg::kPosX)) / 100.0f;
        const float y = static_cast<float>(Read<int32_t>(naomi, object + gg::kPosY)) / 100.0f;
        const bool right = Read<uint8_t>(naomi, object + gg::kLooksRight) == 1;
        const auto scaleX = Read<int16_t>(naomi, object + gg::kBoxScaleX), scaleY = Read<int16_t>(naomi, object + gg::kBoxScaleY);
        const float sx = scaleX > 0 ? static_cast<float>(scaleX) / 1000.0f : 1.0f, sy = scaleY > 0 ? static_cast<float>(scaleY) / 1000.0f : sx;
        const auto one = [&](uint32_t at) {
            const float w = Read<uint16_t>(naomi, at + 4), h = Read<uint16_t>(naomi, at + 6);
            float bx = Read<int16_t>(naomi, at);
            if (right) {
                bx = -bx - w;
            }
            const float by = Read<int16_t>(naomi, at + 2);
            fn(Word(naomi, at + 8), x + bx * sx, y + by * sy, x + (bx + w) * sx, y + (by + h) * sy);
        };
        for (int n = 0; list && n < count; n++) {
            one(list + static_cast<uint32_t>(n) * gg::kBoxSize);
        }
        if (extra) {
            one(extra);
        }
    }
    bool CanHit(Naomi &naomi, uint32_t object) {
        bool out = false;
        Boxes(naomi, object, [&](uint32_t kind, float, float, float, float) { out = out || kind == gg::kBoxAttack; });
        return out;
    }
    // Everything the characters have thrown
    template <typename Fn>
    void EachOther(Naomi &naomi, Fn &&fn) {
        const uint32_t first = Pointer(naomi, gg::kOthers);
        for (uint32_t n = 0; first && n < gg::kOthersMost; n++) {
            const uint32_t object = first + n * gg::kObjectSize;
            if (Word(naomi, object + gg::kObjectFlags) & gg::kObjectLive) {
                fn(object);
            }
        }
    }

    // Frame data: what both sides did in the last frame
    void FramesFrame(Naomi &naomi) {
        using Frames = training::Frames;
        bool busy[2], active[2], stunned[2], hit[2], frozen[2], air[2], held[2] = {};
        for (int side = 0; side < 2; side++) {
            const Frames::Doing doing = Doing(naomi, side);
            const uint32_t age = (Of<uint16_t>(naomi, side, gg::kState) << 16) | Of<uint16_t>(naomi, side, gg::kStateFrame);
            hit[side] = doing == Frames::kHitStun;
            stunned[side] = hit[side] || doing == Frames::kGuardStun;
            frozen[side] = age == g_ageBefore[side];
            busy[side] = doing == Frames::kStartup;
            active[side] = busy[side] && CanHit(naomi, Fighter(naomi, side));
            air[side] = doing == Frames::kAir;
            g_ageBefore[side] = age;
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }

    // "Played by the game": the game's own computer player on player 2's side for as long as the row says so
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on) {
        const uint32_t at = Record(1) + gg::kComputerPlays;
        if (Two().Does(on) == training::kPlayedByGame) {
            if (!Read<uint8_t>(naomi, at)) {
                Write<uint8_t>(naomi, at, gg::kComputerPlaysIt);
                g_computerGiven = true;
            }
        } else if (g_computerGiven) {
            Write<uint8_t>(naomi, at, 0);
            g_computerGiven = false;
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
            view.onRight = OnRight(naomi, 1);
            view.x = static_cast<float>(Of<int32_t>(naomi, 1, gg::kPosX)) / 100.0f;
            view.oneX = static_cast<float>(Of<int32_t>(naomi, 0, gg::kPosX)) / 100.0f;
            view.y = static_cast<float>(-Of<int32_t>(naomi, 1, gg::kPosY)) / 100.0f;
            view.move = Of<uint16_t>(naomi, 1, gg::kState);
            view.juggled = view.doing == training::Frames::kHitStun && Of<int32_t>(naomi, 1, gg::kPosY) < 0;
            // (from the frame player 1's attack begins to a moment after it ends, and while something thrown is out)
            const bool attacks = Doing(naomi, 0) == training::Frames::kStartup;
            const auto attack = Of<uint16_t>(naomi, 0, gg::kAttack);
            bool shot = false;
            EachOther(naomi, [&](uint32_t object) { shot = shot || CanHit(naomi, object); });
            g_guardFor = attacks || shot ? 6 : std::max(g_guardFor - 1, 0);
            view.attackInRange = guards(on) && g_guardFor > 0;
            // (as the attack needs: its own word says it may not be guarded crouching)
            view.guardStanding = attacks && attack && !(attack & gg::kGuardedCrouching);
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (!fight) {
            return;
        }
        ComputerFrame(naomi, on);
        // An answer with a button, as its stun ends
        if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), !view.onRight, kReversalButtons)) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
        }
    }

    const char *CharacterName(Naomi &naomi, int side) {
        const uint32_t number = Read<uint16_t>(naomi, gg::kCharacters + 2 * static_cast<uint32_t>(side));
        return number < std::size(gg::kCharacterNames) ? gg::kCharacterNames[number] : "?";
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on, bool fight) {
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.19f}, {0.19f}};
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
        if (on[kGauges] && fight) {
            for (int side = 0; side < 2; side++) {
                char tension[32], burst[32];
                snprintf(tension, sizeof(tension), "tension %d %%", Read<int32_t>(naomi, Record(side) + gg::kTension) * 100 / gg::kTensionFull);
                snprintf(burst, sizeof(burst), "burst %d %%", Read<uint16_t>(naomi, Record(side) + gg::kBurst) * 100 / gg::kBurstFull);
                for (const char *text : {tension, burst}) {
                    lines.push_back({side == 0 ? 0.03f : 0.97f, columns[side].Take(1), side == 0 ? -1 : 1, text});
                }
            }
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], fight && LooksLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, gg::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] != 0));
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
                    start.input = training::Notation(naomi.mie.inputs.player[n], LooksLeft(naomi, n), gg::kButtonNames);
                    start.air = Of<int32_t>(naomi, n, gg::kPosY) < 0;
                    start.id = Of<uint16_t>(naomi, n, gg::kState);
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
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Read<uint16_t>(naomi, gg::kClock) <= 60) {
                Write<uint16_t>(naomi, gg::kClock, gg::kClockFull);
            }
        }
        for (int side = 0; side < 2; side++) {
            const uint32_t record = Record(side);
            if (on[kInfiniteHealth]) {
                // Health full again at once, or once a side has not been hit for a moment; until then it is held above
                // what a hit takes, so that nobody is knocked out
                constexpr uint16_t kLeast = gg::kHealthFull / 2;
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
                const uint16_t health = full ? gg::kHealthFull : std::max(static_cast<uint16_t>(Health(naomi, side)), kLeast);
                Write<uint16_t>(naomi, record + gg::kHealth, health);
                Write<uint16_t>(naomi, record + gg::kShownHealth, std::max(Read<uint16_t>(naomi, record + gg::kShownHealth), health));
                g_combos.Refilled(side, health);
            }
            if (on[kTensionRefills]) {
                Write<int32_t>(naomi, record + gg::kTension, gg::kTensionFull);
            }
            if (on[kBurstRefills]) {
                Write<uint16_t>(naomi, record + gg::kBurst, gg::kBurstFull);
            }
            g_healthBefore[side] = Health(naomi, side);
        }
    }

    // The hit boxes, with the picture they belong to (runtime/shown_boxes.h)
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row boxesOn("boxes");
        static ShownBoxes picture(1);
        std::vector<HudBox> boxes;
        if (boxesOn(on) && Fighter(naomi, 0)) {
            const auto part = [&](uint32_t at) { return static_cast<float>(Read<int32_t>(naomi, at)) / 100.0f; };
            const float left = part(gg::kViewLeft), top = part(gg::kViewTop) - gg::kViewDrawnAbove / 100.0f, width = part(gg::kViewWidth), height = part(gg::kViewHeight);
            const auto add = [&](uint32_t object, unsigned attack) {
                Boxes(naomi, object, [&](uint32_t is, float x0, float y0, float x1, float y1) {
                    if (is != gg::kBoxAttack && is != gg::kBoxHurt) {
                        return;
                    }
                    HudBox box{(x0 - left) / width, (y0 - top) / height, (x1 - left) / width, (y1 - top) / height};
                    if (width > 0 && height > 0 && training::StyleBox(on, is == gg::kBoxAttack ? attack : training::kBoxHurt, box)) {
                        boxes.push_back(box);
                    }
                });
            };
            for (int side = 0; side < gg::kSides; side++) {
                if (const uint32_t fighter = Fighter(naomi, side)) {
                    add(fighter, training::kBoxAttack);
                }
            }
            EachOther(naomi, [&](uint32_t object) { add(object, training::kBoxShot); });
        }
        picture.Frame(naomi, std::move(boxes));
    }

    // Training sessions (runtime/session.h)
    bool Selecting(Naomi &naomi) {
        const uint32_t clock = Word(naomi, gg::kSelectClock);
        return PlayersIn(naomi) == 3 && !Read<uint8_t>(naomi, gg::kRoundPhase) && clock && clock <= gg::kSelectClockFull &&
               Word(naomi, gg::kSelectStep) < 13;
    }
    bool Chosen(Naomi &naomi, int player) {
        return Word(naomi, gg::kSideDone + 4 * static_cast<uint32_t>(player)) == 0xFFFFFFFFu;
    }
    // Start over's places: where the round began, or in a corner a step apart, both looking at each other; the camera with them
    void Place(Naomi &naomi, int where, bool swapped) {
        int32_t x[2] = {-14400, 14400};
        if (where == 1) {
            x[0] = -gg::kCorner;
            x[1] = -gg::kCorner + gg::kCornerApart;
        } else if (where == 2) {
            x[0] = gg::kCorner - gg::kCornerApart;
            x[1] = gg::kCorner;
        }
        const auto width = Read<int32_t>(naomi, gg::kViewWidth);
        const int32_t middle = where == 1 ? -gg::kStageEdge + width / 2 : where == 2 ? gg::kStageEdge - width / 2 : 0;
        Write<int32_t>(naomi, gg::kViewMiddle, middle);
        Write<int32_t>(naomi, gg::kViewLeft, middle - width / 2);
        for (int side = 0; side < 2; side++) {
            const bool left = (side == 0) != swapped;
            const uint32_t fighter = Fighter(naomi, side);
            Write<int32_t>(naomi, fighter + gg::kPosX, x[left ? 0 : 1]);
            Write<uint8_t>(naomi, fighter + gg::kLooksRight, left ? 1 : 0);
            Write<int32_t>(naomi, gg::kViewFollows + 4 * static_cast<uint32_t>(side), x[left ? 0 : 1]);
        }
    }
    // The stages by their numbers (ggisuka.h)
    constexpr const char *kStageNames[] = {"May Beach",  "Colony", "Kingdom Cemetery", "England",                "Hells Forest",
                                           "Pirate Fort", "Paris",  "China",            "Wilderness Gravemarker", "Antarctica"};
    int g_stage = 0; // (the Stage row in a session; 0: the game's choice)
    bool SetStage(SH4 &c, void *) {
        if (g_stage > 0 && session::On() && c.Read16(gg::kSetStage) == (gg::kSetStageCode & 0xFFFF) && c.Read16(gg::kSetStage + 2) == (gg::kSetStageCode >> 16)) {
            c.R[4] = static_cast<uint32_t>(g_stage);
        }
        return false; // (the game's routine runs, with that)
    }
    // The Board page: each setting as the board has it (the first choice) or as chosen, held where the game reads it; the
    // board's own is put back when "As the board is set" is chosen again
    struct BoardSetting {
        Feature row;
        uint32_t at;
        int bytes; // (1, 2 for the same value twice, or 4 for a word)
    };
    constexpr BoardSetting kBoardSettings[] = {{kBoardDifficulty, gg::kSetDifficulty, 2},
                                               {kBoardTime, gg::kSetTime, 1},
                                               {kBoardDuelEnd, gg::kSetDuelEnd, 4},
                                               {kBoardBlood, gg::kSetWhiteBlood, 4}};
    std::array<int, std::size(kBoardSettings)> g_own{-1, -1, -1, -1};
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (Read<uint8_t>(naomi, gg::kSetSecond) != 60) {
            return; // (not taken yet)
        }
        for (size_t n = 0; n < std::size(kBoardSettings); n++) {
            const BoardSetting &setting = kBoardSettings[n];
            const auto put = [&](int value) {
                if (setting.bytes == 4) {
                    Write<uint32_t>(naomi, setting.at, static_cast<uint32_t>(value));
                    return;
                }
                for (int i = 0; i < setting.bytes; i++) {
                    Write<uint8_t>(naomi, setting.at + static_cast<uint32_t>(i), static_cast<uint8_t>(value));
                }
            };
            if (const int choice = on[setting.row]; choice > 0) {
                if (g_own[n] < 0) {
                    g_own[n] = Read<uint8_t>(naomi, setting.at);
                }
                put(choice - 1);
            } else if (g_own[n] >= 0) {
                put(g_own[n]);
                g_own[n] = -1;
            }
        }
    }

    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(gg::kSetStage, SetStage, nullptr);
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        static training::Carried<training::Frames, training::Combos, training::Reversal, training::InputHistory, std::array<int, 2>,
                                 std::array<int, 2>, std::array<uint32_t, 2>, std::array<bool, 2>, int, bool>
            carried;
        static const training::Row stage(session::kStage);
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_inputs, g_healthBefore, g_sinceHurt, g_ageBefore, g_wasHit, g_guardFor,
                      g_computerGiven);
        g_stage = stage(on);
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
        BoardFrame(naomi, on);
        // Free play, and a session on its way to the fight: every side's credits kept up
        if (on[kFreePlay] || session::On()) {
            for (uint32_t side = 0; side < static_cast<uint32_t>(gg::kSides); side++) {
                const uint32_t coins = gg::kCoins + side * gg::kCoinsSize;
                Write<uint16_t>(naomi, coins + gg::kCoinsCredits, 9);
                Write<uint16_t>(naomi, coins + gg::kCoinsCount, 9);
                Write<uint8_t>(naomi, coins + gg::kCoinsMayStart, 1);
            }
        }
        // A session's select screen does not run out of time
        if (session::On() && Selecting(naomi)) {
            Write<uint32_t>(naomi, gg::kSelectClock, gg::kSelectClockFull);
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
            s.stage = gg::kStage;
            s.stageNames.assign(std::begin(kStageNames), std::end(kStageNames));
            for (uint8_t n = 1; n <= std::size(kStageNames); n++) {
                s.stageNumbers.push_back(n);
            }
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    // Online sets: a match (of one round) fought between two people, and once it is decided who still stands
    int MatchResult(Naomi &naomi) {
        const uint8_t phase = Read<uint8_t>(naomi, gg::kRoundPhase);
        if (!Versus(naomi) || phase < gg::kPhaseFought || phase > gg::kPhaseOver) {
            return -1;
        }
        const int standing = Read<uint8_t>(naomi, gg::kStanding) & 3;
        return phase == gg::kPhaseFought ? 0 : standing ? standing : 3;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time",
             "The round's clock stays at 180. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best. A full bar is 420.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Infinite tension", "Both players' tension gauge kept full.", 0, {}},
            {"burst_refill", session::kPage, "Infinite burst", "Both players' burst gauge kept full.", 0, {}},
            {"gauges", session::kPage, "Tension and burst", "What each player's tension and burst gauges hold, in per cent.", 0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Grey: in the air.",
             0, {}},
            {"board_difficulty", "Board", "Difficulty", "DIFFICULTY in the game's test menu. Default: Normal.", 0,
             {"As the board is set", "Beginner", "Easy", "Normal", "Hard", "Maniac"}},
            {"board_time_limit", "Board", "Time limit", "TIME LIMIT: the seconds of a round, from the next one on. Default: 180.", 0,
             {"As the board is set", "99", "120", "180", "200"}},
            {"board_duel_end", "Board", "Duel end", "DUEL END in the game's test menu. Default: off.", 0, {"As the board is set", "Off", "On"}},
            {"board_blood", "Board", "Blood color", "BLOOD COLOR in the game's test menu. Default: red.", 0,
             {"As the board is set", "Red", "White"}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot,
                             "Where fighters can be hit, and where attacks and projectiles land. Throws don't use boxes.");
        g.pictureWaits = g.listsWait = true;
        g.beforeFrame = BeforeFrame;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            Write<uint8_t>(naomi, Record(side) + gg::kComputerPlays, 0);
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
