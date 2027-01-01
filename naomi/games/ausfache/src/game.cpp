// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Akatsuki Blitzkampf Ausf. Achse: the game's features (games/ausfache/PROGRESS.md), from what ausfache.h knows of its RAM:
// free play, the training mode (a session of two players' match, the clock, the health and the gauges kept, the readouts, the
// hit boxes, the dummy) and the board's settings
#include "ausfache.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"
#include "../../../video/wide.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <utility>

namespace naomicomp {

namespace {
    namespace bk = ausfache;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kPowerRefills, kGuardRefills, kGauges,
        kFrameData, kFrameLog, kFrameMeter, kBoardDifficulty, kBoardTime, kBoardRounds, kBoardVersusRounds, kBoardPractice, kBoardChange
    };

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.stuns = false;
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
    std::array<int, 2> g_healthBefore{};  // (the fighter's health the frame before: a drop is a hit)
    std::array<int, 2> g_sinceHurt{};     // (Health refills: frames since each side was last hit)
    std::array<uint32_t, 2> g_ageBefore{}; // (a frame that does not count is a hit's freeze)
    std::array<bool, 2> g_wasHit{};
    int g_guardFor = 0;                   // (the frames something of player 1's may still be coming for)
    uint32_t g_ownPad = 0;                // (player 2's pad, while the game plays it)
    int g_ownLevel = -1;                  // (the computer's own level, while "CPU difficulty" has it)
    constexpr int kReversalButtons[4] = {1, 2, 3, 3};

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

    uint8_t PlayersIn(Naomi &naomi) {
        uint8_t in = 0;
        for (int side = 0; side < 2; side++) {
            in |= static_cast<uint8_t>((Word(naomi, bk::Side(side)) & bk::kIn) ? 1u << side : 0u);
        }
        return in;
    }
    bool Versus(Naomi &naomi) {
        return PlayersIn(naomi) == 3;
    }
    // A side's fighter (0: none). The computer's is not in its side's entry: it is the other's opponent
    uint32_t Fighter(Naomi &naomi, int side) {
        if (Word(naomi, bk::kScene) != bk::kSceneMatch) {
            return 0;
        }
        if (const uint32_t mine = Pointer(naomi, bk::Side(side) + bk::kFighter)) {
            return mine;
        }
        const uint32_t other = Pointer(naomi, bk::Side(1 - side) + bk::kFighter);
        return other ? Pointer(naomi, other + bk::kOpponent) : 0;
    }
    bool InMatch(Naomi &naomi) {
        return Fighter(naomi, 0) && Fighter(naomi, 1);
    }
    // A round is being fought: the players have their controls and it is not decided
    bool Fighting(Naomi &naomi) {
        const uint32_t round = Word(naomi, bk::kRound);
        return InMatch(naomi) && (round & bk::kRoundFought) && !(round & bk::kRoundDecided);
    }

    template <typename T>
    T Of(Naomi &naomi, int side, uint32_t field) {
        return Read<T>(naomi, Fighter(naomi, side) + field);
    }
    int Health(Naomi &naomi, int side) {
        return Fighter(naomi, side) ? std::max<int>(Of<int32_t>(naomi, side, bk::kHealth), 0) : 0;
    }
    // Which way a player looks: left when it stands right of the other
    bool LooksLeft(Naomi &naomi, int side) {
        const float me = Of<float>(naomi, side, bk::kPosX), other = Of<float>(naomi, 1 - side, bk::kPosX);
        return me == other ? side == 1 : me > other;
    }

    training::Frames::Doing Doing(Naomi &naomi, int side) {
        using Frames = training::Frames;
        const uint32_t doing = Of<uint32_t>(naomi, side, bk::kDoing);
        if (doing & bk::kThrown) {
            return Frames::kHeld;
        }
        if (doing & (bk::kReeling | bk::kDown | bk::kGetsUp)) {
            return Frames::kHitStun;
        }
        if (doing & bk::kRepels) {
            return Frames::kStartup;
        }
        if (doing & bk::kGuarding) {
            return Frames::kGuardStun;
        }
        if (doing & bk::kAttacking) {
            return Frames::kStartup;
        }
        return doing & (bk::kInAir | bk::kLanding) ? Frames::kAir : Frames::kFree;
    }
    bool CanHit(Naomi &naomi, uint32_t fighter) {
        return (Word(naomi, fighter + bk::kDoing) & bk::kAttacking) && (Word(naomi, fighter + bk::kDoing2) & bk::kCanHit);
    }
    // Every attack a side has thrown that can hit
    template <typename Fn>
    void EachShot(Naomi &naomi, int side, Fn &&fn) {
        const uint32_t end = bk::kShots + static_cast<uint32_t>(side) * bk::kShotsSize + bk::kShotsEnd;
        uint32_t node = Pointer(naomi, end + bk::kNodeNext);
        for (int n = 0; node && node != end && n < bk::kShotsMost; n++) {
            const uint32_t shot = Pointer(naomi, node);
            if (shot && (Word(naomi, shot + bk::kShotBits) & 1) && Word(naomi, shot + bk::kShotLive) != 0xFFFFFFFFu &&
                Word(naomi, shot + bk::kShotHits) && !Word(naomi, shot + bk::kShotWaits)) {
                fn(shot);
            }
            node = Pointer(naomi, node + bk::kNodeNext);
        }
    }

    // Frame data: what both sides' fighters did in the last frame
    void FramesFrame(Naomi &naomi) {
        using Frames = training::Frames;
        bool busy[2], active[2], stunned[2], hit[2], frozen[2], air[2], held[2];
        for (int side = 0; side < 2; side++) {
            const Frames::Doing doing = Doing(naomi, side);
            const uint32_t age = Of<uint32_t>(naomi, side, bk::kAge);
            held[side] = doing == Frames::kHeld;
            hit[side] = held[side] || doing == Frames::kHitStun;
            stunned[side] = hit[side] || doing == Frames::kGuardStun;
            frozen[side] = age == g_ageBefore[side];
            busy[side] = doing == Frames::kStartup;
            active[side] = busy[side] && CanHit(naomi, Fighter(naomi, side));
            air[side] = doing == Frames::kAir;
            g_ageBefore[side] = age;
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }

    // "Played by the game": the game's own computer player on player 2's fighter for as long as the row says so, and its
    // level held where "CPU difficulty" has it (the game's own put back after)
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row level("dummy_cpu_level");
        if (!Versus(naomi)) {
            return;
        }
        const bool computer = Two().Does(on) == training::kPlayedByGame;
        const uint32_t fighter = Fighter(naomi, 1), pad = Word(naomi, fighter + bk::kPad);
        if (computer && pad) {
            g_ownPad = pad;
            Write<uint32_t>(naomi, fighter + bk::kPad, 0);
            Write<uint32_t>(naomi, fighter + bk::kComputer, 1);
        } else if (!computer && !pad && g_ownPad) {
            Write<uint32_t>(naomi, fighter + bk::kPad, g_ownPad);
            Write<uint32_t>(naomi, fighter + bk::kComputer, 0);
        }
        const int chosen = computer ? std::min(level(on), 8) : 0;
        if (chosen) {
            if (g_ownLevel < 0) {
                g_ownLevel = static_cast<int>(Word(naomi, bk::kComputerLevel));
            }
            // (eight choices over the game's five ways of playing)
            Write<uint32_t>(naomi, bk::kComputerLevel, static_cast<uint32_t>(chosen) * (bk::kComputerLevels - 1) / 8);
        } else if (g_ownLevel >= 0) {
            Write<uint32_t>(naomi, bk::kComputerLevel, static_cast<uint32_t>(g_ownLevel));
            g_ownLevel = -1;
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
            const uint32_t one = Of<uint32_t>(naomi, 0, bk::kDoing);
            view.doing = Doing(naomi, 1);
            view.onRight = !LooksLeft(naomi, 0);
            view.x = Of<float>(naomi, 1, bk::kPosX);
            view.oneX = Of<float>(naomi, 0, bk::kPosX);
            view.y = bk::kGround - Of<float>(naomi, 1, bk::kPosY);
            view.move = Of<int32_t>(naomi, 1, bk::kAction);
            // (from the frame player 1's attack begins to a moment after it ends, and while something thrown is out)
            bool shot = false, shotStanding = false;
            EachShot(naomi, 0, [&](uint32_t record) {
                shot = true;
                shotStanding = shotStanding || (Word(naomi, record + bk::kShotIs) & bk::kGuardedStanding);
            });
            g_guardFor = (one & bk::kAttacking) || shot ? 6 : std::max(g_guardFor - 1, 0);
            view.attackInRange = guards(on) && g_guardFor > 0;
            // (as the attack needs, which its record says from its start)
            const uint32_t is = Of<uint32_t>(naomi, 0, bk::kAttackIs);
            view.guardStanding = shotStanding || ((one & bk::kAttacking) && (is & bk::kGuardedStanding));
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
        const uint32_t number = Of<uint32_t>(naomi, side, bk::kCharacter);
        return number < std::size(bk::kCharacterNames) ? bk::kCharacterNames[number] : "?";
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
                char guarding[32], power[32];
                snprintf(guarding, sizeof(guarding), "guard %d / %d", std::max(Of<int32_t>(naomi, side, bk::kGuard), 0), bk::kGuardFull);
                snprintf(power, sizeof(power), "power %d / %d", Of<int32_t>(naomi, side, bk::kPower), bk::kPowerFull);
                for (const char *text : {guarding, power}) {
                    lines.push_back({side == 0 ? 0.03f : 0.97f, columns[side].Take(1), side == 0 ? -1 : 1, text});
                }
            }
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], fight && LooksLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, bk::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] != 0));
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
                    start.input = training::Notation(naomi.mie.inputs.player[n], LooksLeft(naomi, n), bk::kButtonNames);
                    start.air = Of<uint32_t>(naomi, n, bk::kDoing) & bk::kInAir;
                    start.id = static_cast<uint16_t>(Of<uint32_t>(naomi, n, bk::kAction));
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
            const uint32_t setting = std::min<uint32_t>(Word(naomi, bk::kClockSetting), std::size(bk::kRoundTimes) - 1);
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Read<int32_t>(naomi, bk::kClock) <= bk::kClockSecond) {
                Write<int32_t>(naomi, bk::kClock, bk::kRoundTimes[setting] * bk::kClockSecond);
            }
        }
        for (int side = 0; side < 2; side++) {
            const uint32_t fighter = Fighter(naomi, side);
            if (on[kInfiniteHealth]) {
                // Health full again at once, or once a side has not been hit for a moment; until then it is held above
                // what a hit takes, so that nobody is knocked out
                constexpr int32_t kLeast = bk::kHealthFull / 2;
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
                const int32_t health = full ? bk::kHealthFull : std::max(Read<int32_t>(naomi, fighter + bk::kHealth), kLeast);
                Write<int32_t>(naomi, fighter + bk::kHealth, health);
                Write<int32_t>(naomi, fighter + bk::kShownHealth, std::max(Read<int32_t>(naomi, fighter + bk::kShownHealth), health));
                g_combos.Refilled(side, static_cast<unsigned>(health));
            }
            if (on[kPowerRefills]) {
                Write<int32_t>(naomi, fighter + bk::kPower, bk::kPowerFull);
            }
            if (on[kGuardRefills]) {
                Write<int32_t>(naomi, fighter + bk::kGuard, bk::kGuardFull);
            }
            g_healthBefore[side] = Health(naomi, side);
        }
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's own record of
    // them while it runs (ausfache.h; the game reads it at its title and as each match begins); the board's own is put back when
    // "As the board is set" is chosen again
    struct BoardSetting {
        Feature row;
        uint32_t at;
        uint8_t bit; // (0: the whole byte)
    };
    constexpr BoardSetting kBoardSettings[] = {
        {kBoardDifficulty, bk::kSetDifficulty, 0},       {kBoardTime, bk::kSetTime, 0},         {kBoardRounds, bk::kSetCpuRounds, 0},
        {kBoardVersusRounds, bk::kSetVersusRounds, 0},   {kBoardPractice, bk::kSetPractice, 0}, {kBoardChange, bk::kSetSwitches, bk::kSwitchCharacterChange},
    };
    std::array<int, std::size(kBoardSettings)> g_own = [] {
        std::array<int, std::size(kBoardSettings)> own;
        own.fill(-1);
        return own;
    }();
    bool SettingsRead(Naomi &naomi) {
        return Word(naomi, bk::kSettings) == bk::kSettingsMark;
    }
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (!SettingsRead(naomi)) {
            return;
        }
        for (size_t n = 0; n < std::size(kBoardSettings); n++) {
            const BoardSetting &setting = kBoardSettings[n];
            const uint32_t at = bk::kSettings + setting.at;
            const auto now = Read<uint8_t>(naomi, at);
            const auto put = [&](int value) {
                Write<uint8_t>(naomi, at, static_cast<uint8_t>(setting.bit ? (now & ~setting.bit) | (value ? setting.bit : 0) : value));
            };
            if (const int choice = on[setting.row]; choice > 0) {
                if (g_own[n] < 0) {
                    g_own[n] = setting.bit ? (now & setting.bit) != 0 : now;
                }
                put(choice - 1);
            } else if (g_own[n] >= 0) {
                put(g_own[n]);
                g_own[n] = -1;
            }
        }
    }

    // One picture's boxes, where the game has them, into the picture: its records, action and place in it, and its position
    template <typename Fn>
    void Boxes(Naomi &naomi, uint32_t records, uint32_t action, uint32_t frame, float x, float y, bool mirrored, Fn &&fn) {
        const uint32_t actions = records ? Pointer(naomi, records + bk::kActionTable) : 0;
        const uint32_t pictures = records ? Pointer(naomi, records + bk::kPictureTable) : 0;
        const uint32_t actionTable = actions ? Pointer(naomi, actions) : 0, pictureTable = pictures ? Pointer(naomi, pictures) : 0;
        if (!actionTable || !pictureTable) {
            return;
        }
        const uint32_t frames = Pointer(naomi, actionTable + 8 * action);
        if (!frames) {
            return;
        }
        const uint32_t picture = pictureTable + 8 * Word(naomi, frames + bk::kFrameSize * frame);
        const uint32_t boxes = Pointer(naomi, picture), count = std::min(Word(naomi, picture + 4), bk::kBoxesMost);
        x = static_cast<float>(static_cast<int>(x));
        y = static_cast<float>(static_cast<int>(y));
        for (uint32_t n = 0; boxes && n < count; n++) {
            float edge[4];
            for (uint32_t e = 0; e < 4; e++) {
                edge[e] = static_cast<float>(Read<int32_t>(naomi, boxes + n * bk::kBoxSize + 4 * e));
            }
            if (mirrored) {
                edge[0] = -std::exchange(edge[2], -edge[0]);
            }
            fn(Word(naomi, boxes + n * bk::kBoxSize + bk::kBoxIs), x + edge[0], y + edge[1], x + edge[2], y + edge[3]);
        }
    }
    // The hit boxes, with the picture they belong to (runtime/shown_boxes.h)
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row boxesOn("boxes");
        static ShownBoxes picture(1);
        std::vector<HudBox> boxes;
        if (boxesOn(on) && InMatch(naomi)) {
            const float left = Read<float>(naomi, bk::kViewLeft[0]), top = Read<float>(naomi, bk::kViewTop);
            const auto add = [&](unsigned kind, float x0, float y0, float x1, float y1) {
                HudBox box{(x0 - left) / bk::kViewWidth, (y0 - top) / bk::kViewHeight, (x1 - left) / bk::kViewWidth,
                           (y1 - top) / bk::kViewHeight};
                if (training::StyleBox(on, kind, box)) {
                    boxes.push_back(box);
                }
            };
            for (int side = 0; side < 2; side++) {
                const uint32_t fighter = Fighter(naomi, side);
                const bool canHit = CanHit(naomi, fighter);
                Boxes(naomi, Pointer(naomi, fighter + bk::kActions), Word(naomi, fighter + bk::kAction), Word(naomi, fighter + bk::kActionFrame),
                      Read<float>(naomi, fighter + bk::kPosX), Read<float>(naomi, fighter + bk::kPosY), Word(naomi, fighter + bk::kMirrored) != 0,
                      [&](uint32_t is, float x0, float y0, float x1, float y1) {
                          if (is & bk::kIsPush) {
                              add(training::kBoxPush, x0, y0, x1, y1);
                          }
                          if (is & bk::kIsHurt) {
                              add(training::kBoxHurt, x0, y0, x1, y1);
                          }
                          if ((is & bk::kIsAttack) && canHit) {
                              add(training::kBoxAttack, x0, y0, x1, y1);
                          }
                      });
                EachShot(naomi, side, [&](uint32_t shot) {
                    const uint32_t object = Pointer(naomi, shot + bk::kShotObject);
                    const uint32_t places = object ? Pointer(naomi, object + bk::kObjectPlaces) : 0;
                    if (!places) {
                        return;
                    }
                    const uint32_t place = places + Word(naomi, shot + bk::kShotPlace) * bk::kPlaceSize;
                    // (the game tests every box of a thrown attack, whatever it says it is)
                    Boxes(naomi, Pointer(naomi, shot + bk::kShotActions), Word(naomi, shot + bk::kShotAction), Word(naomi, shot + bk::kShotFrame),
                          Read<float>(naomi, place + bk::kPlaceX), Read<float>(naomi, place + bk::kPlaceY),
                          Word(naomi, shot + bk::kShotMirrored) != 0,
                          [&](uint32_t, float x0, float y0, float x1, float y1) { add(training::kBoxShot, x0, y0, x1, y1); });
                });
            }
        }
        picture.Frame(naomi, std::move(boxes));
    }

    // The wide picture: the game's own test of whether a square of its picture is on the screen (ausfache.h), done here with the wide
    // picture's sides, and as much again, for the end of a stage, where the wide picture is moved over to stay on it
    template <int kWhich>
    bool SquareSeenWide(SH4 &c, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (!naomi.nativeVideo.wideOptions.on || Word(naomi, bk::kScene) != bk::kSceneMatch) {
            return false;
        }
        constexpr float kPast = 2 * static_cast<float>(video::kWideSide);
        uint32_t seen = 0;
        for (uint32_t n = 0; n < 4 && !seen; n++) {
            const uint32_t at = c.R[4] + n * bk::kSquareCorner[kWhich];
            const float x = std::bit_cast<float>(c.Read32(at + 4)), y = std::bit_cast<float>(c.Read32(at + 8));
            seen = x >= -kPast && x <= bk::kViewWidth + kPast && y >= 0 && y <= bk::kViewHeight;
        }
        c.R[0] = seen;
        c.PC = c.PR;
        return true;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(bk::kSquareSeen[0], SquareSeenWide<0>, &naomi);
        naomi.cpu.SetNativeCall(bk::kSquareSeen[1], SquareSeenWide<1>, &naomi);
    }

    bool Selecting(Naomi &naomi) {
        return Word(naomi, bk::kScene) == bk::kSceneSelect && Versus(naomi);
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static training::Carried<training::Frames, training::Combos, training::Reversal, training::InputHistory, std::array<int, 2>,
                                 std::array<int, 2>, std::array<uint32_t, 2>, std::array<bool, 2>, int, uint32_t, int>
            carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_inputs, g_healthBefore, g_sinceHurt, g_ageBefore, g_wasHit, g_guardFor,
                      g_ownPad, g_ownLevel);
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

        // Free play: the credits kept up (the BIOS library's count, which the game spends at Start)
        if (on[kFreePlay] && SettingsRead(naomi) && Word(naomi, bk::kCredits) < 2) {
            Write<uint32_t>(naomi, bk::kCredits, 9);
        }
        BoardFrame(naomi, on);
        // A session's select screen does not run out of time
        if (session::On() && Selecting(naomi)) {
            if (const uint32_t script = Pointer(naomi, bk::kSelectScript)) {
                const auto left = Read<int32_t>(naomi, script + bk::kSelectTime);
                if (left > 0 && left < bk::kSelectTimeFull) {
                    Write<int32_t>(naomi, script + bk::kSelectTime, bk::kSelectTimeFull);
                }
            }
        }
    }

    // Training sessions (runtime/session.h)
    bool Chosen(Naomi &naomi, int player) {
        return (Word(naomi, bk::Side(player)) & bk::kChosen) != 0;
    }
    // Start over's places: in the middle as a round begins, or in a corner a step apart
    void Place(Naomi &naomi, int where, bool swapped) {
        constexpr float kEdge = 50, kApart = 150;
        const float view = where == 1 ? 0 : where == 2 ? bk::kStageWidth - bk::kViewWidth : (bk::kStageWidth - bk::kViewWidth) / 2;
        const float left = where == 1 ? kEdge : where == 2 ? bk::kStageWidth - kEdge - kApart : 650, right = where ? left + kApart : 950;
        for (const uint32_t at : bk::kViewLeft) {
            Write<float>(naomi, at, view);
        }
        Write<float>(naomi, bk::kViewRight, view + bk::kViewWidth);
        for (int side = 0; side < 2; side++) {
            Write<float>(naomi, Fighter(naomi, side) + bk::kPosX, (side == 0) != swapped ? left : right);
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = bk::kCredits;
            s.playersInNow = PlayersIn;
            s.choosing = Selecting;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.stage = bk::kStage;
            s.stageNames.assign(std::begin(bk::kStageNames), std::end(bk::kStageNames));
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    // Online sets: a match's result. The loser is out of the game at once (its entry says lost, not in), the winner in
    int MatchResult(Naomi &naomi) {
        const uint32_t scene = Word(naomi, bk::kScene);
        if (scene != bk::kSceneMatch && scene != bk::kSceneWinner) {
            return -1;
        }
        const bool one = Word(naomi, bk::Side(0)) & bk::kLost, two = Word(naomi, bk::Side(1)) & bk::kLost;
        if (one || two) {
            return one && two ? 3 : two ? 1 : 2;
        }
        return Versus(naomi) ? 0 : -1;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time",
             "The round's clock stays at 99. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best. A full bar is 14,400.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both players' power gauge kept at its three stocks.", 0, {}},
            {"guard_refill", session::kPage, "Infinite guard gauge", "Both players' guard gauge kept full.", 0, {}},
            {"guard_power", session::kPage, "Guard and power gauges",
             "What is left of each side's guard gauge, and its power gauge (10,000 a stock), in figures.", 0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Grey: in the air.",
             0, {}},
            {"board_difficulty", "Board", "Difficulty", "GAME DIFFICULTY in the game's test menu: 1 the easiest, 5 the hardest. Default: 3.", 0,
             {"As the board is set", "1", "2", "3", "4", "5"}},
            {"board_play_time", "Board", "Play time",
             "How many seconds a round lasts; its clock still counts from 99. Default: 80.",
             0, {"As the board is set", "60", "70", "80", "90", "99"}},
            {"board_rounds", "Board", "Single rounds", "CPU ROUND: how many rounds win a match against the computer. Default: 2.", 0,
             {"As the board is set", "1", "2", "3", "4", "5"}},
            {"board_versus_rounds", "Board", "Versus rounds", "VS ROUND: how many rounds win a match between two players. Default: 2.", 0,
             {"As the board is set", "1", "2", "3", "4", "5"}},
            {"board_practice_time", "Board", "Practice time",
             "PRACTICE MODE TIME: how many seconds the game's own practice mode lasts. Default: 300.", 0,
             {"As the board is set", "180", "300", "420", "600"}},
            {"board_character_change", "Board", "Versus character change",
             "Lets the winner of a two-player match change character. Default: off.", 0,
             {"As the board is set", "Off", "On"}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush,
                             "Where fighters can be hit, where attacks and projectiles land, and the bodies that keep them apart.");
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        g.beforeFrame = BeforeFrame;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            const uint32_t fighter = Fighter(naomi, side);
            if (fighter) {
                Write<uint32_t>(naomi, fighter + bk::kPad, bk::Pad(side));
                Write<uint32_t>(naomi, fighter + bk::kComputer, 0);
            }
            return fighter != 0;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
