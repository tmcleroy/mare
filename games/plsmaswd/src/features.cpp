// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Plasma Sword: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it (tools/probe).
#include "sword_boxes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0x307969; // (two bytes) the rounds each has won
    constexpr uint32_t kPeople = 0x2FB223; // the players in: a bit each
    constexpr uint32_t kSteps = 0x2C7BC0;    // goes on by one with each step
    constexpr uint32_t kClock = 0x2FB1EB;    // seconds left
    constexpr uint32_t kGauge = 0x307980;    // 16 bits each player: 144 a level
    constexpr uint32_t kLevel = 0x307988;    // a byte each: the gauge's levels
    constexpr uint32_t kCredits = 0x30C7B0;
    constexpr uint32_t kChosen = 0x30C808;   // a byte each: not 0 once its character is chosen
    constexpr uint32_t kChoosing = 0x30C811; // not 0 while the choice of characters is on
    constexpr uint32_t kRound = 0x30CA8C;    // 0 before a round, 1 it is called, 2 fought (and after it, until the next); 0 in the demos
    constexpr uint32_t kSwings = 0x3206A0, kSwingSize = 0x78; // each player's: 1 a swing begins, 2 it can hit
    constexpr uint32_t kPlayer1 = 0x307DC0, kPlayerSize = 0x768;
    // A player's record
    constexpr uint32_t kDoing = 0x4;        // free, attacking or walking, crouching, jumping, reeling, caught...
    constexpr uint32_t kX = 0x5C, kZ = 0x64; // 16 bits of fraction, from the middle between the players; Z is not 0 after a sidestep
    constexpr uint32_t kMotions = 0x16C;    // which of its moves: 1 the common ones, 3 its attacks, 4 its specials, 5 throws
    constexpr uint32_t kTouched = 0x239;    // 1 on the frame another's attack lands on it, hit or guarded
    constexpr uint32_t kReaction = 0x2C2;   // how it reels: 0 from a guarded attack
    constexpr uint32_t kHealth = 0x294, kHealthShown = 0x296; // 16 bits: 200 full
    constexpr uint32_t kComputer = 0x3AC;   // 1: the computer steers it, 0 a person
    constexpr uint32_t kFreeze = 0x580;     // the frames a hit stops it for
    enum Doing : uint8_t { kJumps = 5, kReels = 7, kThrows = 8, kCaught = 11 };
    constexpr uint8_t kCommon = 1;
    constexpr int kLevelFull = 144, kLevels = 3;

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
        return !Ram8(b, kChoosing) && Ram8(b, kRound) == 2 && Ram16(b, At(0) + kHealth) > 0 && Ram16(b, At(1) + kHealth) > 0 && Ram8(b, kClock);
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
        return Ram8(b, kRound) == 2 && both && Ram8(b, kClock) ? P::Fighting : P::Round;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n);
        const uint8_t doing = Ram8(b, at + kDoing), motions = Ram8(b, at + kMotions);
        const bool lands = Ram8(b, At(1 - n) + kTouched) == 1;
        fight::Player p;
        p.control = doing == kCaught ? fight::Player::Held :
                    doing != kReels  ? fight::Player::Own :
                    Ram8(b, at + kReaction) ? fight::Player::Hit :
                                              fight::Player::Guarding;
        p.airborne = doing == kJumps && motions == kCommon;
        p.canAct = motions == kCommon && doing != kJumps && doing != kReels && doing != kThrows && doing != kCaught;
        // (a swing that lands is over at once: that frame it did hit)
        p.attackOut = lands || Ram8(b, kSwings + static_cast<uint32_t>(n) * kSwingSize) == 2;
        p.frozen = Ram8(b, at + kFreeze) != 0 && !lands;
        // (the ring turns under the players: only which side of the picture each is on means anything)
        p.facingLeft = static_cast<int32_t>(Ram32(b, at + kX)) > static_cast<int32_t>(Ram32(b, At(1 - n) + kX));
        p.x = p.facingLeft ? 1 : 0;
        p.health = std::max<int>(Ram16(b, at + kHealth), 0);
        return p;
    }

    // Where a hit is judged the game first asks whether the one it lands on is free to guard (kAsk: 0 or 1 it is, 2 it isn't), and
    // then whether it holds back, and down or not as the attack needs. The two calls are led through a few instructions of ours,
    // which for player 2 answer the second question by the attack itself. They lie where the game has a routine's body it never
    // runs (its first instructions jump to the same routine in the protection's ROM)
    constexpr uint32_t kAsk = 0x267248, kUnused = 0x268004, kOurs = kUnused + 0x10, kOurSize = 24;
    constexpr uint32_t Call(uint32_t to) {
        return 0x0C000000 | to >> 2;
    }
    struct Judge {
        uint32_t call;   // where the game asks
        uint32_t attack; // where the attack's height is, from s3
    };
    constexpr Judge kJudges[2] = {{0x267058, 0x2B1}, {0x266984, 0x3}}; // a player's own attack; a thing it threw

    void Guard(Board &b, bool on, bool session) {
        if (Ram32(b, kUnused) != 0x3C011FB8 || Ram32(b, kUnused + 8) != 0x00200008) {
            return; // (not the program expected there: left alone)
        }
        for (uint32_t n = 0; n < 2; n++) {
            const uint32_t ours = kOurs + n * kOurSize * 4, now = Ram32(b, kJudges[n].call);
            if (now != Call(kAsk) && now != Call(ours)) {
                return;
            }
            if (!on || !session) {
                SetRam32(b, kJudges[n].call, Call(kAsk));
                continue;
            }
            const uint32_t code[kOurSize] = {
                0x27BDFFE8,                       // addiu sp, sp, -24
                0xAFBF0010,                       // sw ra, 16(sp)
                Call(kAsk),                       // v0 = the game's own answer
                0x00000000,                       //
                0x8FBF0010,                       // lw ra, 16(sp)
                0x27BD0018,                       // addiu sp, sp, 24
                0x3C038031,                       // v1 = player 2's record
                0x24638528,                       //
                0x1603000D,                       // not the one hit (s0): done
                0x2C430002,                       // v1 = free to guard
                0x1060000B,                       // not: done
                0x92640000 | kJudges[n].attack,   // a0 = the attack's height: 0x40 low, 0x80 high
                0x960301F8,                       // v1 = what the one hit holds
                0x34638000,                       // back
                0x30850040,                       // low:
                0x10A00002,                       //
                0x30850080,                       // (high:)
                0x34634000,                       // with down
                0x10A00002,                       //
                0x00000000,                       //
                0x3063BFFF,                       // high: without
                0xA60301F8,                       //
                0x03E00008,                       // jr ra
                0x00000000,
            };
            std::memcpy(&b.Ram()[ours], code, sizeof code);
            SetRam32(b, kJudges[n].call, Call(ours));
        }
    }

    // (what they are: sword_boxes.h). A projectile is an upright cylinder (0x276598)
    constexpr sword::Places kBoxes = {kPlayer1, kPlayerSize, kSwings, kSwingSize, 0x2AD544, 0x2F5578, 0x2B6, 0x338, 0x235, kTouched,
                                      [](uint8_t touched) { return touched == 1; }, kFreeze, 1, true};
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kProjectiles = 0x307C70;
        sword::HitBoxes(b, kBoxes, out);
        const sword::detail::Turn camera = sword::detail::Placed(b, kBoxes.camera);
        // The projectiles: one each at the most
        uint32_t before = 0;
        for (uint32_t i = 0; i < 2; i++) {
            const uint32_t shot = sword::detail::Link(b, kProjectiles + 4 * i);
            if (!shot || shot == before || !Ram8(b, shot) || !Ram8(b, shot + 0x145)) {
                continue;
            }
            before = shot;
            const float x = Ram16(b, shot + 94), y = static_cast<float>(Ram16(b, shot + 98)) + Ram16(b, shot + 272), z = Ram16(b, shot + 102);
            const float tall = Ram16(b, shot + 274), wide = Ram16(b, shot + 276);
            // (as wide as it is from the side the camera is at)
            const float length = std::max(std::hypot(camera.m[0], camera.m[2]), 0.01f), ax = camera.m[0] / length * wide, az = camera.m[2] / length * wide;
            const sword::detail::V3 corners[4] = {{{x - ax, y, z - az}}, {{x + ax, y, z + az}}, {{x + ax, y - tall, z + az}}, {{x - ax, y - tall, z - az}}};
            sword::detail::Show(camera, out, corners, 4, HitBox::Strike);
        }
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        game.drawLines = -1;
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
        d.step = [](const Board &b) { return Ram32(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, kWon + static_cast<uint32_t>(n)); };
        d.people = [](const Board &b) { return Ram8(b, kPeople) == 3; };
        d.person = [](Board &b, int n) { b.Ram()[At(n) + kComputer] = 0; };
        d.healthFull = 200;
        d.healthLeast = 60;
        d.setHealth = [](Board &b, int n, int health) {
            SetRam16(b, At(n) + kHealth, health);
            SetRam16(b, At(n) + kHealthShown, health);
        };
        d.setClock = [](Board &b, int seconds) { b.Ram()[kClock] = static_cast<uint8_t>(seconds); };
        d.clockFull = 90;
        d.fillGauge = [](Board &b, int n) {
            b.Ram()[kLevel + static_cast<uint32_t>(n)] = kLevels;
            SetRam16(b, kGauge + static_cast<uint32_t>(n) * 2, kLevelFull);
        };
        d.gaugeName = "plasma gauge";
        d.setX = [](Board &b, int n, int x) {
            SetRam32(b, At(n) + kX, static_cast<uint32_t>(x) << 16);
            SetRam32(b, At(n) + kZ, 0);
        };
        d.corners = false;
        d.startX[0] = -519;
        d.startX[1] = 519;
        d.closeApart = 340;
        d.farApart = 1800;
        d.guard = Guard;
        // (no throwEscape: the game has none once a throw has hold)
        const char *const names[6] = {"A", "B", "K", "S", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = HitBoxes;
        d.fights = Fought;
        d.pictureLag = 2;
        fight::AddTraining(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
