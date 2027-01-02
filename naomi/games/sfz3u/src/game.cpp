// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Street Fighter Zero 3 Upper: the game's features (games/sfz3u/PROGRESS.md), from what sfz3u.h knows of its RAM:
// free play; the training mode (sessions, the readouts, the dummy, hit boxes) as Capcom vs. SNK 2's (games/cvs2)
#include "sfz3u.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <utility>

namespace naomicomp {

namespace {
    namespace sf = sfz3u;

    // (the features written here; the dummy's and the Hit boxes page's rows follow them, found by name)
    enum Feature { kFreePlay, kInfiniteTime, kClockRuns, kDamage, kStunGuard, kInputDisplay, kFrameData, kFrameLog, kFrameMeter, kInfiniteHealth, kInfiniteMeter, kGuardRefill };

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Frames g_frames;
    training::MoveLog g_moves;
    training::Reversal g_reversal;
    constexpr int kReversalButtons[4] = {1, 3, 4, 6}; // LP HP LK HK
    constexpr uint16_t kLP = 0x200, kMP = 0x100, kHP = 0x80, kLK = 0x40, kMK = 0x20;
    // The CPU difficulty row's levels (the record's 0-31, sfz3u.h kComputerLevel), for its 1 to 8
    constexpr uint8_t kComputerLevels[8] = {0, 4, 9, 13, 18, 22, 27, 31};
    // The Gets up row's quick rise: two kicks pressed while the dummy falls (Alpha 3's, 029884 there: two kicks at
    // once, falling; checked here: knocked down by a Shoryuken, the dummy rolled as it landed and could act 20 frames
    // sooner, 81 frames from the hit against 101; after a sweep the game took no quick rise)
    constexpr uint16_t kTwoKicks = kLK | kMK;
    // What player 1's attacks look like to the guard, as each frame left it, by the board's frame number (so that frames run
    // again, as rollback runs them, start from the state the frame before them left, not from a later one's)
    struct GuardState {
        int guardFor = 0; // (the frames something may still be coming for)
        uint16_t pressedLast = 0;
    };
    GuardState g_guard[64];
    bool g_computerGiven = false; // ("Played by the game" gave player 2's side to the computer: given back when it is chosen no more)
    std::array<bool, 2> g_wasHit{};
    uint16_t g_held[2] = {};  // (what the game was told the frame before: what a move seen now began with)
    std::array<int, 2> g_sinceHurt{};  // (Health refills: frames since each side was last hit)

    // Two punches every other frame, the stick held the way chosen (Alpha 3's recovery in the air)
    uint16_t AirRecovery(int frame, uint16_t way) {
        return static_cast<uint16_t>(way | ((frame & 1) ? 0 : (kLP | kMP)));
    }
    // What the dummy can do here (runtime/dummy.h), and what is pressed for it: Alpha 3's, as cps2recomp's has them
    training::DummyOptions Options() {
        training::DummyOptions o;
        o.guardActions = {{"Alpha counter, punch", [](int frame, uint16_t towards, uint16_t) {
                               return static_cast<uint16_t>((frame / 2) % 2 ? 0 : towards | kMP | kMK);
                           }}};
        o.guardActionsWords = "What player 2 does after guarding. An Alpha counter costs a level: turn on Gauge refills.";
        o.throwTech = [](int frame, uint16_t, uint16_t away) { return static_cast<uint16_t>(away | ((frame & 1) ? (kMP | kHP) : 0)); };
        o.throwTechWords = "Player 2 does a throw's own command while being thrown (a \"tech\", which takes less damage).";
        o.getUp = {"As it falls", "Quick rise"};
        o.getUpWords = "How player 2 gets up: as it falls, or with a quick rise where the game allows one.";
        o.airRecovery = {{"Neutral", [](int frame, uint16_t, uint16_t) { return AirRecovery(frame, 0); }},
                         {"Forward", [](int frame, uint16_t towards, uint16_t) { return AirRecovery(frame, towards); }},
                         {"Back", [](int frame, uint16_t, uint16_t away) { return AirRecovery(frame, away); }}};
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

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
    bool InRam(uint32_t address) {
        return (address >> 24) == 0x8C || (address >> 24) == 0x0C;
    }
    uint8_t Byte(Naomi &naomi, int side, uint32_t field) {
        return *At(naomi, sf::Player(side) + field);
    }
    bool FacingLeft(Naomi &naomi, int side) {
        return Byte(naomi, side, sf::kFacesRight) == 0;
    }

    // A round is being fought: the match's step, its rounds' step, the round's, and a player in (the attract's demonstration has none)
    bool Fighting(Naomi &naomi) {
        return *At(naomi, sf::kGameStep) == sf::kGameMatch && *At(naomi, sf::kMatchStep) == sf::kMatchRounds &&
               *At(naomi, sf::kRoundStep) == sf::kRoundFought && *At(naomi, sf::kPlayersIn) != 0;
    }
    // The match is on (its rounds, their introductions and ends)
    bool InMatch(Naomi &naomi) {
        return *At(naomi, sf::kGameStep) == sf::kGameMatch && *At(naomi, sf::kPlayersIn) != 0;
    }

    // Online sets (Game::matchResult): out of a match -1; in one 0 until the knock-out that ends it, then the side
    // that won (the other side's bit in the match's losers, sfz3u.h), 3 for both (a draw), until the losers are cleared
    int MatchResult(Naomi &naomi) {
        if (*At(naomi, sf::kGameStep) != sf::kGameMatch) {
            return -1;
        }
        switch (*At(naomi, sf::kMatchLosers) & 3) {
        case 1: return 2;
        case 2: return 1;
        case 3: return 3;
        default: return 0;
        }
    }
    // Both sides played by people: both players in, and the computer playing neither
    bool Versus(Naomi &naomi) {
        return (*At(naomi, sf::kPlayersIn) & 3) == 3 && !Byte(naomi, 0, sf::kComputer) && !Byte(naomi, 1, sf::kComputer);
    }

    // The attack row of a player's or a thrown thing's current animation frame (0: none)
    uint32_t AttackRowOf(Naomi &naomi, uint32_t record) {
        const uint32_t does = Read<uint32_t>(naomi, record + sf::kFrameDoes);
        const uint32_t table = Read<uint32_t>(naomi, record + sf::kAttackTable);
        if (!InRam(does) || !InRam(table)) {
            return 0;
        }
        const uint8_t index = *At(naomi, does + sf::kDoesAttack);
        return index ? table + index * sf::kAttackBoxSize : 0;
    }
    uint32_t AttackRow(Naomi &naomi, int side) {
        return AttackRowOf(naomi, sf::Player(side));
    }
    // The thrown things in use with an attack out (fireballs), of either side or one
    template <typename F>
    void ForThrown(Naomi &naomi, F &&each) {
        for (int n = 0; n < sf::kThrownRecords; n++) {
            const uint32_t record = sf::kThrown + static_cast<uint32_t>(n) * sf::kThrownSize;
            if (*At(naomi, record) == 1 && AttackRowOf(naomi, record)) {
                each(record);
            }
        }
    }

    // Both characters' hurt boxes, push boxes and attack boxes, and the thrown things' attacks: the stage's units, the picture's left
    // edge at the camera, the floor kPictureFloor down from the picture's top. The game's picture is Alpha 3's, 384 x 224,
    // in the middle of the board's 640 x 480: as wide as it, each line twice, black above and below (8
    // lines and 24). The floor's line is Alpha 3's too: Ryu and Ken standing, the CPS-2 game's picture laid over this
    // one's with both games' places and cameras known, match to the pixel with it and with no other
    constexpr float kPictureWidth = 384.0f, kBoardLines = 480.0f, kPictureTop = 8.0f, kLine = 2.0f;
    constexpr float kPictureFloor = 239.0f; // (the line that height 0 is on, the camera at its lowest)
    void AddBoxes(Naomi &naomi, const std::vector<int> &on, std::vector<HudBox> &boxes) {
        const float cameraX = Read<int16_t>(naomi, sf::kCameraX), cameraY = Read<int16_t>(naomi, sf::kCameraY);
        auto boxesOf = [&](uint32_t me, bool hurt) {
            const float x = Read<int16_t>(naomi, me + sf::kX), y = Read<int16_t>(naomi, me + sf::kY);
            const float turn = *At(naomi, me + sf::kFacesRight) ? -1.0f : 1.0f;
            auto add = [&](uint32_t at, training::BoxKind kind) {
                const float across = Read<int16_t>(naomi, at), up = Read<int16_t>(naomi, at + 2);
                const float hw = Read<int16_t>(naomi, at + 4), hh = Read<int16_t>(naomi, at + 6);
                if (hw <= 0 || hh <= 0) {
                    return;
                }
                const float cx = x + turn * across - cameraX;
                const float cy = kPictureFloor - (y + up - cameraY);
                HudBox box;
                box.left = (cx - hw) / kPictureWidth, box.top = (kPictureTop + kLine * (cy - hh)) / kBoardLines;
                box.right = (cx + hw) / kPictureWidth, box.bottom = (kPictureTop + kLine * (cy + hh)) / kBoardLines;
                if (training::StyleBox(on, kind, box)) {
                    boxes.push_back(box);
                }
            };
            const uint32_t set = Read<uint32_t>(naomi, me + sf::kBoxSet);
            if (hurt && InRam(set)) {
                for (const uint32_t k : {3u, 0u, 1u, 2u}) { // (the push box under the rest: in a jump it is where the body's is)
                    const uint32_t table = Read<uint32_t>(naomi, me + sf::kBoxTables + 4 * k);
                    const uint8_t index = *At(naomi, set + k);
                    if (InRam(table) && index) {
                        add(table + index * sf::kBoxSize, k == 3 ? training::kBoxPush : training::kBoxHurt);
                    }
                }
            }
            if (const uint32_t row = AttackRowOf(naomi, me)) {
                add(row, hurt ? training::kBoxAttack : training::kBoxShot);
            }
        };
        for (int side = 0; side < 2; side++) {
            boxesOf(sf::Player(side), true);
        }
        ForThrown(naomi, [&](uint32_t record) { boxesOf(record, false); });
    }

    // For the Guards row: whether player 1's attack has to be guarded standing (crouching cannot guard it)
    bool MustStand(Naomi &naomi) {
        const uint32_t row = AttackRow(naomi, 0);
        return row && (*At(naomi, row + sf::kAttackUnguardable) & 0x02);
    }

    // What the frame data goes by, from each side's own state: reeling (from the frame of contact, through the hit's freeze,
    // until it can act) from a hit or a guarded one, in an attack (its attack box out or not), held by a hit's freeze, in a
    // jump, thrown (neither in charge of itself nor reeling, and not the one throwing)
    void CountFrames(Naomi &naomi) {
        bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {}, frozen[2] = {}, air[2] = {}, held[2] = {};
        for (int side = 0; side < 2; side++) {
            const uint8_t control = Byte(naomi, side, sf::kControl);
            frozen[side] = Byte(naomi, side, sf::kHitStop) != 0;
            stunned[side] = control == sf::kControlReeling;
            hit[side] = stunned[side] && Byte(naomi, side, sf::kGuarded) != 0xFF;
            busy[side] = !stunned[side] && Byte(naomi, side, sf::kAction) == sf::kActionAttack;
            active[side] = busy[side] && AttackRow(naomi, side) != 0;
            air[side] = Byte(naomi, side, sf::kAction) == sf::kActionJump;
            held[side] = control != sf::kControlOwn && control != sf::kControlReeling;
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }

    // For the dummy: something of player 1's may be coming from the frame player 1 presses a button (its press reaches the
    // game as late as the dummy's does: holding back once player 1's attack had begun came too late for a standing HP) while
    // player 1 attacks, and while one of player 1's thrown things is out with its attack
    bool Coming(Naomi &naomi) {
        GuardState st = g_guard[(naomi.frame - 1) & 63];
        const uint16_t pressed = naomi.mie.inputs.player[0] & training::kButtons;
        if (pressed & ~st.pressedLast) {
            st.guardFor = 20;
        } else if (Byte(naomi, 0, sf::kAction) == sf::kActionAttack && Byte(naomi, 0, sf::kControl) == sf::kControlOwn) {
            st.guardFor = std::max(st.guardFor, 4);
        } else if (st.guardFor > 0) {
            st.guardFor--;
        }
        st.pressedLast = pressed;
        ForThrown(naomi, [&](uint32_t record) {
            if (*At(naomi, record + sf::kSide) != Byte(naomi, 1, sf::kSide)) {
                st.guardFor = std::max(st.guardFor, 2);
            }
        });
        g_guard[naomi.frame & 63] = st;
        return st.guardFor > 0;
    }

    // Player 2's side in a fight: the computer's or the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row computerLevel("dummy_cpu_level"), guards("dummy_guard"), recovery("dummy_recovery"), button("reversal");
        const bool computer = Two().Does(on) == training::kPlayedByGame;
        if (computer && fight) {
            // The computer plays player 2 (its record's byte the arcade's opponent has), at the level chosen
            if (!Byte(naomi, 1, sf::kComputer)) {
                *At(naomi, sf::Player(1) + sf::kComputer) = 1;
                g_computerGiven = true;
            }
            if (computerLevel(on) > 0) {
                *At(naomi, sf::Player(1) + sf::kComputerLevel) = kComputerLevels[std::min(computerLevel(on), 8) - 1];
            }
        } else if (g_computerGiven && !computer) {
            *At(naomi, sf::Player(1) + sf::kComputer) = 0;
            g_computerGiven = false;
        }
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        const uint8_t kind = fight ? Byte(naomi, 1, sf::kReelKind) : 0;
        const bool reeling = fight && Byte(naomi, 1, sf::kControl) == sf::kControlReeling;
        const bool above = fight && Read<int16_t>(naomi, sf::Player(1) + sf::kY) > sf::kGround;
        if (fight) {
            view.doing = g_frames.Now(1);
            view.onRight = FacingLeft(naomi, 1);
            view.x = Read<int16_t>(naomi, sf::Player(1) + sf::kX);
            view.y = Read<int16_t>(naomi, sf::Player(1) + sf::kY);
            view.stunned = Byte(naomi, 1, sf::kStunned) != 0;
            view.attackInRange = guards(on) && Coming(naomi);
            view.guardStanding = guards(on) && MustStand(naomi);
            // (as Alpha 3 lets a player: hit up into the air, or flying in a knock-down)
            view.juggled = reeling && above && (kind == sf::kReelJuggled || (kind == sf::kReelKnockedDown && Byte(naomi, 1, sf::kActionStep) <= 1));
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        if (recovery(on) && reeling && above) {
            // The dummy, knocked off its feet: two kicks, pressed afresh every other pair of frames while it is in the
            // air, for a quick rise as it lands
            in.player[1] = static_cast<uint16_t>((in.player[1] & ~training::kButtons) | (((naomi.frame / 2) % 2) ? 0 : kTwoKicks));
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
        training::Column columns[2] = {{0.19f}, {0.19f}};
        if (on[kDamage] && fight) {
            for (int side = 0; side < 2; side++) {
                const bool hit = (Byte(naomi, side, sf::kControl) == sf::kControlReeling && Byte(naomi, side, sf::kGuarded) != 0xFF) ||
                                 g_frames.Now(side) == training::Frames::kHeld;
                g_combos.Frame(side, Read<uint16_t>(naomi, sf::Player(side) + sf::kHealth), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kStunGuard] && fight) {
            // Each side's stun (to the dizzy) and guard gauge (to the crush), from its record (sfz3u.h)
            for (int side = 0; side < 2; side++) {
                char stun[24], guarding[24];
                if (Byte(naomi, side, sf::kStunned)) {
                    snprintf(stun, sizeof(stun), "DIZZY");
                } else {
                    snprintf(stun, sizeof(stun), "stun %u / %u", Byte(naomi, side, sf::kStun), Byte(naomi, side, sf::kStunMost));
                }
                const int size = Byte(naomi, side, sf::kGuardSize), taken = Byte(naomi, side, sf::kGuardTaken);
                snprintf(guarding, sizeof(guarding), "guard %d / %d", std::max(size - taken, 0), size);
                // (a line each: side by side, the two players' met in the middle of a 4:3 picture)
                for (const char *text : {stun, guarding}) {
                    lines.push_back({side == 0 ? 0.03f : 0.97f, columns[side].Take(1), side == 0 ? -1 : 1, text});
                }
            }
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], FacingLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.30f);
                columns[player].y = y;
                g_inputs.Hud(player, sf::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] && fight));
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
                    const uint8_t id = Byte(naomi, n, sf::kCharacter);
                    start.character = id < std::size(sf::kCharacterNames) ? sf::kCharacterNames[id] : std::to_string(id);
                    start.input = training::Notation(g_held[n], FacingLeft(naomi, n), sf::kButtonNames);
                    start.air = Read<int16_t>(naomi, sf::Player(n) + sf::kY) > sf::kGround;
                    start.id = Read<uint32_t>(naomi, sf::Player(n) + sf::kFrame);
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

    // The clock, the gauges and the health: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on, bool fight) {
        if (on[kInfiniteTime] && fight) {
            // (in a training session the clock may run: from 99 again at its last second, so nobody loses on time)
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || *At(naomi, sf::kClock) <= 1) {
                *At(naomi, sf::kClock) = sf::kClockFull;
            }
        }
        for (int side = 0; side < 2 && fight; side++) {
            if (on[kInfiniteMeter]) {
                Write<uint16_t>(naomi, sf::Player(side) + sf::kGauge, sf::kGaugeFull);
            }
            if (on[kGuardRefill]) {
                // Nothing taken off the guard gauge (so no guard crush)
                *At(naomi, sf::Player(side) + sf::kGuardTaken) = 0;
            }
        }
        if (!on[kInfiniteHealth] || !InMatch(naomi)) {
            return;
        }
        // Health full again at once, or once a side has not been hit for a moment; until then it is held above what one hit
        // takes, so that nobody is knocked out
        constexpr uint16_t kLeast = 100;
        for (int side = 0; side < 2; side++) {
            g_sinceHurt[side] = Byte(naomi, side, sf::kControl) != sf::kControlOwn ? 0 : std::min(g_sinceHurt[side] + 1, training::kRefillAfter);
            uint16_t health = Read<uint16_t>(naomi, sf::Player(side) + sf::kHealth);
            const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
            health = full ? sf::kHealthFull : std::max(health, kLeast);
            Write<uint16_t>(naomi, sf::Player(side) + sf::kHealth, health);
            g_combos.Refilled(side, health);
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static training::Carried<training::Frames, training::Combos, training::Reversal, bool, std::array<bool, 2>, std::array<int, 2>> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_reversal, g_computerGiven, g_wasHit, g_sinceHurt);
        const bool fight = Fighting(naomi);
        if (training::RoundAgain()) {
            g_frames.Clear();
            g_combos.Clear();
            Two().Afresh();
        }
        if (fight) {
            CountFrames(naomi);
        } else {
            g_frames.Clear();
        }
        DummyFrame(naomi, on, fight);
        Readouts(naomi, on, fight);
        Refills(naomi, on, fight);
        if (on[kFreePlay] && *At(naomi, sf::kCredits) < 2) {
            // Free play: the credits kept up (two players can join)
            *At(naomi, sf::kCredits) = 9;
        }
    }

    // The boxes of the step the picture on the screen shows
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row shown("boxes");
        static ShownBoxes picture(2);
        if (!shown(on)) {
            picture.Clear();
            return;
        }
        std::vector<HudBox> boxes;
        if (InMatch(naomi)) {
            AddBoxes(naomi, on, boxes);
        }
        picture.Frame(naomi, std::move(boxes));
    }

    // Training sessions (runtime/session.h)
    bool Selecting(Naomi &naomi) {
        return *At(naomi, sf::kGameStep) == sf::kGameChoosing && (Byte(naomi, 0, sf::kChoices) & sf::kChoosing);
    }
    bool Choosing(Naomi &naomi) {
        return Selecting(naomi) && *At(naomi, sf::kPlayersIn) == 3;
    }
    bool Chosen(Naomi &naomi, int player) {
        return (Byte(naomi, player, sf::kChoices) & sf::kAllChosen) == sf::kAllChosen;
    }
    // The players where the round began or in a corner, sides swapped or not, and the camera with them
    void Place(Naomi &naomi, int where, bool swapped) {
        int16_t x[2] = {Read<int16_t>(naomi, sf::Player(0) + sf::kX), Read<int16_t>(naomi, sf::Player(1) + sf::kX)};
        constexpr int16_t kApart = 70, kFromWall = 16;
        int16_t camera = Read<int16_t>(naomi, sf::kCameraX);
        if (where == 1) {
            x[0] = sf::kStageLeft + kFromWall;
            x[1] = static_cast<int16_t>(sf::kStageLeft + kFromWall + kApart);
            camera = sf::kCameraLeft;
        } else if (where == 2) {
            x[0] = static_cast<int16_t>(sf::kStageRight - kFromWall - kApart);
            x[1] = sf::kStageRight - kFromWall;
            camera = sf::kCameraRight;
        }
        if (swapped) {
            std::swap(x[0], x[1]);
        }
        for (int n = 0; n < 2; n++) {
            Write<int16_t>(naomi, sf::Player(n) + sf::kX, x[n]);
            Write<uint16_t>(naomi, sf::Player(n) + sf::kXFraction, 0);
        }
        if (where) {
            for (uint32_t copy : sf::kCameraCopies) {
                Write<int16_t>(naomi, copy, camera);
            }
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = sf::kCredits;
            s.playersIn = sf::kPlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.alwaysOn = {"infinite_health", "infinite_time"};
            s.stage = sf::kStageNext;
            s.stageNames.assign(std::begin(sf::kStageNames), std::end(sf::kStageNames));
            s.stageNumbers.assign(std::begin(sf::kStageNumbers), std::end(sf::kStageNumbers));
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
            {"infinite_time", session::kPage, "Infinite time", "The round's clock stays at 99. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the round's best.",
             0, {}},
            {"stun_guard", session::kPage, "Stun and guard readout",
             "Under each bar: the stun taken against what stuns, and the guard gauge.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.",
             0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Purple: thrown. Grey: in the air.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Gauge refills", "Both players' super combo gauge kept full, in every ism.", 0, {}},
            {"guard_refill", session::kPage, "Infinite guard gauge", "Both players' guard gauge kept full, so nobody's guard is crushed.", 0, {}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush,
                             "Blue: where a player can be hit. Red: attacks. Orange: projectiles. Green: bodies.");
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        g.afterFrame = AfterFrame;
        g.session = &Session();
        g.model = &sf::Viewer();
        g.colours = &sf::Colours();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            *At(naomi, sf::Player(side) + sf::kComputer) = 0;
            return true;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
