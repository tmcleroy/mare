// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Street Fighter EX2 Plus: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game
// keeps things was found by running it (tools/probe).
#include "../../../runtime/fight/training.h"

#include "../../../runtime/inputs.h"
#include "../../sfexp/src/ex_boxes.h"

#include <algorithm>
#include <cstring>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0x2AE5BE; // (two bytes) the rounds each has won
    constexpr uint32_t kPerson = 0x15C4; // not 0: a person plays it
    constexpr uint32_t kGame = 0x2AE5B0;         // +0: 0 before a fight, 1 in one; +1 its part: 4 the choice of character, or the fight
    constexpr uint32_t kClock = kGame + 0xC;     // seconds left
    constexpr uint32_t kCredits = kGame + 0x86;
    constexpr uint32_t kSteps = 0x2AE0D8;        // goes on by one with each step
    constexpr uint32_t kPlayer1 = 0x2B5100, kPlayerSize = 0x1804;
    // A player's record
    constexpr uint32_t kX = 0x10;       // 16 bits of fraction
    constexpr uint32_t kFlags = 0x70;   // 0x80 faces left; 0x08000000 the attack can hit
    constexpr uint8_t kByComputer = 0x2; // (of the flags: the computer steers it)
    constexpr uint32_t kFrozen = 0x75;  // not 0 as it is stopped by a hit
    constexpr uint32_t kMoveFrame = 0x1DC; // a move's frames so far, standing still while it is stopped
    constexpr uint32_t kGuards = 0x176B; // not 0: guards by itself, at the height each attack needs (for the computer's player)
    constexpr uint32_t kState = 0x17A6; // what it is doing: a number, with kStateAllows' word for each
    constexpr uint32_t kHealth = 0x17A8, kGauge = 0x17A9; // bytes: 200 full (255: knocked out); 50 a level, three
    constexpr uint32_t kChosen = 0x17B6; // not 0 once this player has chosen a character
    constexpr uint32_t kStateAllows = 0x272C04; // bit 0: free to start anything
    enum State : uint8_t { kJumpStarts = 6, kLands = 12, kNearGuard = 20, kGuarding = 22, kGuardingToo = 23, kThrows = 24, kThrowing = 25, kFallen = 26, kCaught = 29 };

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at];
    }
    uint32_t Ram32(const Board &b, uint32_t at) {
        uint32_t v;
        std::memcpy(&v, &b.Ram()[at], 4);
        return v;
    }
    void SetRam32(Board &b, uint32_t at, uint32_t v) {
        std::memcpy(&b.Ram()[at], &v, 4);
    }
    uint32_t At(int player) {
        return kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize;
    }

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        const uint8_t where = Ram8(b, kGame), part = Ram8(b, kGame + 1);
        if (where == 0) {
            return part == 4 ? P::Choosing : P::Elsewhere;
        }
        if (where != 1) {
            return P::Elsewhere;
        }
        return part == 4 && Ram8(b, kGame + 2) == 0 ? P::Fighting : part >= 3 && part <= 5 ? P::Round : P::Elsewhere;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n);
        const uint8_t state = Ram8(b, at + kState);
        const uint32_t flags = Ram32(b, at + kFlags);
        fight::Player p;
        p.control = state == kCaught                              ? fight::Player::Held :
                    state == kGuarding || state == kGuardingToo ? fight::Player::Guarding :
                    state >= kFallen                              ? fight::Player::Hit :
                                                                    fight::Player::Own;
        p.canAct = state == kNearGuard || (state < 0x24 && (Ram8(b, kStateAllows + state * 2u) & 1));
        p.airborne = state >= kJumpStarts && state <= kLands;
        p.attackOut = (flags & 0x08000000) != 0;
        p.frozen = Ram8(b, at + kFrozen) != 0;
        p.moveFrame = Ram8(b, at + kMoveFrame);
        p.facingLeft = (flags & 0x80) != 0;
        p.x = static_cast<int32_t>(Ram32(b, at + kX)) >> 16;
        const uint8_t health = Ram8(b, at + kHealth);
        p.health = health > 200 ? 0 : health;
        return p;
    }

    // The game guards for the computer's player, now and then or, with kGuards, always. Its test for the computer's player
    // is taken out, and the chance with it, so that kGuards alone decides, whoever plays
    constexpr struct {
        uint32_t at, was, is;
    } kPatches[] = {{0x21A754, 0x14430027, 0x00000000},  // bne v0, v1 (not the computer's): nothing
                    {0x21A78C, 0x1440000D, 0x1000000D}}; // bne v0, zero (no chance taken): always
    void Guard(Board &b, bool on, bool session) {
        for (const auto &patch : kPatches) {
            const uint32_t now = Ram32(b, patch.at);
            if (now == (session ? patch.was : patch.is)) {
                SetRam32(b, patch.at, session ? patch.is : patch.was);
            } else if (now != (session ? patch.is : patch.was)) {
                return; // (not the program expected there: left alone)
            }
        }
        b.Ram()[At(1) + kGuards] = on ? 1 : 0;
    }

    // (where the hit tests read, ex_boxes.h)
    constexpr ex::Places kBoxes = {
        .player1 = kPlayer1, .playerSize = kPlayerSize, .bones = 0x248, .bone = 216, .moveFrame = kMoveFrame, .state = kState,
        .falls = 0x17AB, .fallsYet = 0x17AC, .cannotBeHit = 0x17AE, .spent = 0x17B3, .groups = 0x26E070,
        .bodies = 0x2B4B80, .attacks = 0x2B4BD0, .extras = 0x2B4BE0, .camera = 0x2A55B4, .projectiles = 0x2C4230, .projectile = 8408,
        .projectileFlags = 196, .projectileRadius = 194, .projectileSecond = 198,
    };

    Game Make() {
        Game game;
        fight::Description d;
        d.phase = Phase;
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = [](const Board &b, int n) { return Ram8(b, At(n) + kChosen) != 0; };
        d.player = Player;
        d.step = [](const Board &b) { return Ram32(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, kWon + static_cast<uint32_t>(n)); };
        d.people = [](const Board &b) { return Ram8(b, kPlayer1 + kPerson) && Ram8(b, kPlayer1 + kPlayerSize + kPerson); };
        d.person = [](Board &b, int n) { b.Ram()[At(n) + kFlags] &= static_cast<uint8_t>(~kByComputer); };
        d.healthFull = 200;
        d.healthLeast = 60;
        d.setHealth = [](Board &b, int n, int health) { b.Ram()[At(n) + kHealth] = static_cast<uint8_t>(health); };
        d.setClock = [](Board &b, int seconds) { b.Ram()[kClock] = static_cast<uint8_t>(seconds); };
        d.fillGauge = [](Board &b, int n) { b.Ram()[At(n) + kGauge] = 150; };
        d.gaugeName = "super combo gauge";
        d.setX = [](Board &b, int n, int x) { SetRam32(b, At(n) + kX, static_cast<uint32_t>(x) << 16); };
        d.stageLeft = -1440;
        d.stageRight = 1440;
        d.cornerApart = 220;
        d.startX[0] = -352;
        d.startX[1] = 352;
        d.guard = Guard;
        // (a throw's own command, on the frames after being caught)
        d.throwEscape = [](const Board &, int frame, uint32_t towards, uint32_t) { return frame < 6 ? towards | kInButton2 : 0u; };
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) { ex::HitBoxes(b, kBoxes, out); };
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
