// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Fighting Layer: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game
// keeps things was found by running it (tools/probe): much as Street Fighter EX2 Plus, the same makers' game of the same year, does.
#include "../../../runtime/fight/training.h"

#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0x335432; // (two bytes) the rounds each has won
    constexpr uint32_t kPerson = 0x1970; // not 0: a person plays it
    constexpr uint32_t kGame = 0x335420;         // +0: 0 before a fight, 1 in one; +1 its part: 1 the choice of character, or 4 the fight
    constexpr uint32_t kClock = kGame + 0x10;    // seconds left
    constexpr uint32_t kChosen = 0x3550BE, kChosenNext = 0x13900; // a byte a player, so far apart: 1 once the character is chosen, whichever
    constexpr uint32_t kCredits = 0x3689CC;
    constexpr uint32_t kSteps = 0x30472C;        // goes on by one with each step
    constexpr uint32_t kPlayer1 = 0x34A100, kPlayerSize = 0x1B7C;
    // A player's record
    constexpr uint32_t kX = 0x10;        // 16 bits of fraction
    constexpr uint32_t kFlags = 0x64;    // 0x80 faces left
    constexpr uint8_t kByComputer = 0x2; // (of the flags: the computer steers it)
    constexpr uint32_t kHitting = 0x66, kFrozen = 0x69; // not 0 as it is stopped by its hit landing, and by being hit
    constexpr uint32_t kAttack = 0x1954; // the attack it is making, until it can no longer hit (0: none); 4 bytes before there, 16
                                         // bits: the move's frame from which it can
    constexpr uint32_t kGuards = 0x1B07; // not 0: guards by itself, at the height each attack needs (for the computer's player)
    constexpr uint32_t kState = 0x1B42;  // what it is doing: a number, with kStateAllows' word for each
    constexpr uint32_t kHealth = 0x1B44, kGauge = 0x1B45; // bytes: 200 full (255: knocked out); 50 a level, three
    constexpr uint32_t kMoveFrame = 0x1B53; // a move's frames so far, standing still while it is stopped
    constexpr uint32_t kStateAllows = 0x2E6D60; // bit 0: free to start anything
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
            return part == 1 ? P::Choosing : P::Elsewhere;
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
        p.frozen = Ram8(b, at + kHitting) != 0 || Ram8(b, at + kFrozen) != 0;
        p.moveFrame = Ram8(b, at + kMoveFrame);
        const uint32_t attack = Ram32(b, at + kAttack) & 0x7FFFFF;
        p.attackOut = attack >= 4 && attack < 0x400000 && p.moveFrame >= Ram8(b, attack - 4);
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
    } kPatches[] = {{0x28F840, 0x1443003A, 0x00000000},  // bne v0, v1 (not the computer's): nothing
                    {0x28F878, 0x1440000D, 0x1000000D}}; // bne v0, zero (no chance taken): always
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

    // The game works out where each sphere is before its hit test and leaves them in RAM. A fighter's own: x, y, z and the radius (16 bits),
    // until a radius of 0. Its attacks': a list for each side, 136 bytes an attack (what it is; how many spheres; the spheres), until one
    // that is nothing. Its projectiles: two a side, of eight spheres each
    constexpr uint32_t kSpheres = 0x17A0, kSide = 0x64, kSpent = 0x1766, kCannotBeHit = 0x1B4A; // (frames left; 1 as it is hit)
    constexpr uint32_t kAttacks = 0x1BE000, kAttackSide = 0x800, kAttackSize = 136;
    constexpr uint32_t kProjectiles = 0x355548, kProjectileSize = 8444, kProjectileSpheres = 8376, kProjectileFlags = 8443;
    constexpr uint32_t kCamera = 0x3303DC; // nine 16-bit numbers, 4096 one (what is upright 0.625 as high), then where the world's middle is
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr float kFar = 800, kMiddleX = 256, kMiddleY = 112; // (as the game sets the GTE)
        const auto half = [&](uint32_t at) { return static_cast<int16_t>(Ram8(b, at) | Ram8(b, at + 1) << 8); };
        const auto show = [&](const float (&at)[3], int radius, HitBox::Kind kind) {
            float seen[3];
            for (uint32_t row = 0; row < 3; row++) {
                seen[row] = static_cast<float>(static_cast<int32_t>(Ram32(b, kCamera + 20 + 4 * row)));
                for (uint32_t i = 0; i < 3; i++) {
                    seen[row] += static_cast<float>(half(kCamera + 6 * row + 2 * i)) * at[i] / 4096;
                }
            }
            if (seen[2] < 1 || radius <= 0) {
                return;
            }
            const float scale = kFar / seen[2], x = kMiddleX + seen[0] * scale, y = kMiddleY + seen[1] * scale;
            const float across = static_cast<float>(radius) * scale, up = across * 0.625f;
            out.push_back({x - across, y - up, x + across, y + up, kind, true});
        };
        const auto sphere = [&](uint32_t at, int radius, HitBox::Kind kind) {
            show({static_cast<float>(static_cast<int32_t>(Ram32(b, at))), static_cast<float>(static_cast<int32_t>(Ram32(b, at + 4))),
                  static_cast<float>(static_cast<int32_t>(Ram32(b, at + 8)))}, radius, kind);
        };
        for (int n = 0; n < 2; n++) {
            const uint32_t at = At(n), side = Ram8(b, at + kSide) & 1;
            for (uint32_t i = 0; i < 24 && Ram8(b, at + kCannotBeHit) < 2; i++) {
                const int radius = half(at + kSpheres + 16 * i + 12);
                if (!radius) {
                    break;
                }
                sphere(at + kSpheres + 16 * i, radius, HitBox::Hurt);
            }
            for (uint32_t i = 0; i < 8 && !(half(at + kSpent) & 0x402); i++) {
                const uint32_t attack = kAttacks + kAttackSide * side + kAttackSize * i, what = Ram32(b, attack);
                if (what >> 24 != 0x80) {
                    break;
                }
                for (uint32_t k = 0; k < std::min<uint32_t>(Ram32(b, attack + 4), 8) && !(Ram8(b, what & 0x3FFFFF) & 1); k++) { // (1: a throw)
                    sphere(attack + 8 + 16 * k, static_cast<int>(Ram32(b, attack + 20 + 16 * k)), HitBox::Strike);
                }
            }
        }
        for (uint32_t i = 0; i < 4; i++) {
            const uint32_t at = kProjectiles + kProjectileSize * i;
            for (uint32_t k = at + kProjectileSpheres; k < at + kProjectileSpheres + 64 && Ram8(b, at) && (Ram8(b, at + kProjectileFlags) & 2); k += 8) {
                if (Ram8(b, k + 7)) {
                    show({static_cast<float>(half(k)), static_cast<float>(half(k + 2)), static_cast<float>(half(k + 4))}, Ram8(b, k + 6), HitBox::Strike);
                }
            }
        }
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        game.drawLines = -1;
        game.controlsWait = 2;
        fight::Description d;
        d.phase = Phase;
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = [](const Board &b, int n) { return Ram8(b, kChosen + static_cast<uint32_t>(n) * kChosenNext) != 0; };
        d.secondIn = 60;
        d.bothIn = 110;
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
        d.stageLeft = -1152;
        d.stageRight = 1152;
        d.cornerApart = 160;
        d.startX[0] = -249;
        d.startX[1] = 249;
        d.guard = Guard;
        // (a throw's own command, on the frames after being caught)
        d.throwEscape = [](const Board &, int frame, uint32_t towards, uint32_t) { return frame < 6 ? towards | kInButton2 : 0u; };
        d.hitBoxes = HitBoxes;
        // (not in the show, whose fights are pictures with no bars: these say the same in its titles)
        d.fights = [](const Board &b) { return (Ram8(b, kPlayer1 + kPerson) || Ram8(b, kPlayer1 + kPlayerSize + kPerson)) && Phase(b) == fight::Description::Phase::Fighting; };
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
