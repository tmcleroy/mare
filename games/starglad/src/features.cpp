// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Star Gladiator: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it (tools/probe).
#include "../../plsmaswd/src/sword_boxes.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0x273FB5; // (two bytes) the rounds each has won
    constexpr uint32_t kPerson[2] = {0x27456A, 0x274AFA}; // 1: a person plays it
    constexpr uint32_t kSteps = 0x267A2F;    // the clock's step within a second, 0 to 29, even with seconds held in training
    constexpr uint32_t kClock = 0x267A27;    // seconds left
    constexpr uint32_t kCredits = 0x274DAC;
    constexpr uint32_t kChosen = 0x274E14;   // a byte each: not 0 once its character is chosen
    constexpr uint32_t kChoosing = 0x274E1F; // not 0 while the choice of characters is on
    constexpr uint32_t kStopped = 0x267A29;  // 1 while the clock does not run: before a round
    constexpr uint32_t kSwings = 0x288A6C, kSwingSize = 0x60; // each player's: 1 a swing begins, 2 it can hit
    constexpr uint32_t kPlayer1 = 0x27416C, kPlayerSize = 0x590;
    // A player's record
    constexpr uint32_t kDoing = 0x4;        // free, attacking or walking, crouching, jumping, guarding, reeling, caught...
    constexpr uint32_t kX = 0x5C, kZ = 0x64; // 16 bits of fraction, from the ring's middle
    constexpr uint32_t kMotions = 0x16C;    // which of its moves: 1 the common ones, 3 its attacks, 4 its specials, 5 throws, 6 reels
    constexpr uint32_t kTouched = 0x235;    // not 0 for the step another's attack lands on it: 2 a hit, 4 guarded
    constexpr uint32_t kReaction = 0x2B6;   // how it reels: 0 from a guarded attack
    constexpr uint32_t kHealth = 0x28C, kHealthShown = 0x28E; // 16 bits: 200 full
    constexpr uint32_t kComputer = 0x388;   // 1: the computer steers it, 0 a person
    enum Doing : uint8_t { kJumps = 5, kReels = 7, kThrows = 8, kCaught = 11 };
    constexpr uint8_t kCommon = 1;

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at];
    }
    int16_t Ram16(const Board &b, uint32_t at) {
        return static_cast<int16_t>(b.Ram()[at] | b.Ram()[at + 1] << 8);
    }
    uint32_t Ram32(const Board &b, uint32_t at) {
        uint32_t v;
        std::memcpy(&v, &b.Ram()[at], 4);
        return v;
    }
    void SetRam16(Board &b, uint32_t at, int v) {
        b.Ram()[at] = static_cast<uint8_t>(v);
        b.Ram()[at + 1] = static_cast<uint8_t>(v >> 8);
    }
    void SetRam32(Board &b, uint32_t at, uint32_t v) {
        std::memcpy(&b.Ram()[at], &v, 4);
    }
    uint32_t At(int player) {
        return kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize;
    }

    bool Fought(const Board &b) {
        return !Ram8(b, kChoosing) && !Ram8(b, kStopped) && Ram16(b, At(0) + kHealth) > 0 && Ram16(b, At(1) + kHealth) > 0 && Ram8(b, kClock);
    }
    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        if (Ram8(b, kChoosing)) {
            return P::Choosing;
        }
        if (!Ram8(b, kChosen) || !Ram8(b, kChosen + 1)) {
            return P::Elsewhere;
        }
        const bool both = Ram16(b, At(0) + kHealth) > 0 && Ram16(b, At(1) + kHealth) > 0;
        return !Ram8(b, kStopped) && both && Ram8(b, kClock) ? P::Fighting : P::Round;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n);
        const uint8_t doing = Ram8(b, at + kDoing), motions = Ram8(b, at + kMotions);
        const bool lands = Ram8(b, At(1 - n) + kTouched) != 0;
        fight::Player p;
        p.control = doing == kCaught ? fight::Player::Held :
                    doing != kReels  ? fight::Player::Own :
                    Ram8(b, at + kReaction) ? fight::Player::Hit :
                                              fight::Player::Guarding;
        p.airborne = doing == kJumps && motions == kCommon;
        p.canAct = motions == kCommon && doing != kJumps && doing != kReels && doing != kThrows && doing != kCaught;
        // (a swing that lands is over at once: that frame it did hit)
        p.attackOut = lands || Ram8(b, kSwings + static_cast<uint32_t>(n) * kSwingSize) == 2;
        // (the ring turns under the players: only which side of the picture each is on means anything)
        p.facingLeft = static_cast<int32_t>(Ram32(b, at + kX)) > static_cast<int32_t>(Ram32(b, At(1 - n) + kX));
        p.x = p.facingLeft ? 1 : 0;
        p.health = std::max<int>(Ram16(b, at + kHealth), 0);
        return p;
    }

    // Its guard button guards everything, but a low attack has to be guarded low and some others standing. Where a guard is judged
    // the game compares those two with the attack's height; for a dummy these instructions fail only an attack that is both,
    // which nothing guards
    constexpr uint32_t kJudged = 0x1C82F4, kJudgeSize = 8;
    constexpr uint32_t kOwn[kJudgeSize] = {
        0x14C20006, // bne a2, v0, 1C8310: not crouching
        0x00000000, //
        0x90A202A9, // lbu v0, 681(a1): the attack's height, 0x40 low, 0x80 not to be guarded low
        0x00000000, //
        0x30420080, // andi v0, v0, 0x80
        0x1440000C, // bne v0, zero, 1C833C: a hit
        0x00000000, //
        0x8E02021C, // lw v0, 540(s0)
    };
    constexpr uint32_t kOurs[kJudgeSize] = {
        0x90A202A9, // lbu v0, 681(a1)
        0x00000000, //
        0x304200C0, // andi v0, v0, 0xC0
        0x384200C0, // xori v0, v0, 0xC0
        0x1040000D, // beq v0, zero, 1C833C
        0x00000000, //
        0x10000009, // b 1C8334: guarded
        0x2404FFFF, // li a0, -1
    };

    void Guard(Board &b, bool on, bool session) {
        const uint32_t is = Ram32(b, kJudged);
        if (Ram32(b, kJudged + kJudgeSize * 4) != 0x00000000 || Ram32(b, kJudged + kJudgeSize * 4 + 4) != 0x14400006 ||
            (is != kOwn[0] && is != kOurs[0])) {
            return; // (not the program expected there: left alone)
        }
        // (only while player 1 attacks and player 2 does not: player 1 guards as anyone)
        const bool ours = session && on && Ram8(b, kSwings) != 0 && Ram8(b, kSwings + kSwingSize) == 0;
        if (is != (ours ? kOurs[0] : kOwn[0])) {
            for (uint32_t i = 0; i < kJudgeSize; i++) {
                SetRam32(b, kJudged + i * 4, (ours ? kOurs : kOwn)[i]);
            }
        }
    }

    constexpr sword::Places kBoxes = {kPlayer1, kPlayerSize, kSwings, kSwingSize, 0x21E734, 0x261D7C, 0x2AE, 0x314, 0x231, kTouched,
                                      [](uint8_t touched) { return touched != 0; }, 0, 2, false};

    Game Make() {
        Game game;
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) { // (the computer's side never chooses; in the show both are the computer's)
            const bool played = !Ram8(b, At(0) + kComputer) || !Ram8(b, At(1) + kComputer);
            return played && Fought(b) ? fight::Description::Phase::Fighting : Phase(b);
        };
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = [](const Board &b, int n) { return Ram8(b, kChosen + static_cast<uint32_t>(n)) != 0; };
        d.secondIn = 60; // (the screen opens first)
        d.bothIn = 110;
        d.player = Player;
        d.step = [](const Board &b) { return static_cast<uint32_t>(Ram8(b, kSteps)); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, kWon + static_cast<uint32_t>(n)); };
        d.people = [](const Board &b) { return Ram8(b, kPerson[0]) && Ram8(b, kPerson[1]); };
        d.person = [](Board &b, int n) { b.Ram()[At(n) + kComputer] = 0; };
        d.healthFull = 200;
        d.healthLeast = 60;
        d.setHealth = [](Board &b, int n, int health) {
            SetRam16(b, At(n) + kHealth, health);
            SetRam16(b, At(n) + kHealthShown, health);
        };
        d.setClock = [](Board &b, int seconds) { b.Ram()[kClock] = static_cast<uint8_t>(seconds); };
        d.clockFull = 50;
        d.setX = [](Board &b, int n, int x) {
            SetRam32(b, At(n) + kX, static_cast<uint32_t>(x) << 16);
            SetRam32(b, At(n) + kZ, 0);
        };
        d.corners = false;
        d.startX[0] = -519;
        d.startX[1] = 519;
        d.closeApart = 340;
        d.farApart = 1800;
        d.guardButton = kInButton3;
        d.guard = Guard;
        // (no throwEscape: the game has none once a throw has hold)
        const char *const names[6] = {"A", "B", "G", "K", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) { sword::HitBoxes(b, kBoxes, out); };
        d.fights = Fought;
        d.pictureLag = 4;
        fight::AddTraining(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
