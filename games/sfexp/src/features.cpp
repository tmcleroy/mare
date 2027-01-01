// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Street Fighter EX Plus: what the game adds to the front end, its training session (runtime/fight/training.h). The program
// is Street Fighter EX2 Plus's ancestor and keeps the same things, at places of its own, found by running it (tools/probe).
#include "../../../runtime/fight/training.h"

#include "../../../runtime/inputs.h"
#include "ex_boxes.h"

#include <cstring>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0x31D5CE; // (two bytes) the rounds each has won
    constexpr uint32_t kPerson = 0x1288; // not 0: a person plays it
    constexpr uint32_t kGame = 0x31D5C0;     // +0: 0 before a fight, 1 in one; +1 its part: 1 the choice of character, 4 the fight
    constexpr uint32_t kClock = kGame + 0xC; // seconds left
    constexpr uint32_t kCredits = kGame + 0x56;
    constexpr uint32_t kSteps = 0x31D108;    // goes on by one with each step
    constexpr uint32_t kPlayer1 = 0x323588, kPlayerSize = 0x1474;
    // A player's record
    constexpr uint32_t kX = 0x10;          // 16 bits of fraction
    constexpr uint32_t kHits = 0x5C;       // where its move's hits are listed (0: none left): from which of its frames, for how many
    constexpr uint32_t kFlags = 0x70;      // 0x80 faces left
    constexpr uint8_t kByComputer = 0x2; // (of the flags: the computer steers it)
    constexpr uint32_t kFrozen = 0x73;     // not 0 as it is stopped by a hit
    constexpr uint32_t kMoveFrame = 0x1DA; // 16 bits: a move's frames so far, standing still while it is stopped
    constexpr uint32_t kGuards = 0x141F;   // not 0: guards by itself, at the height each attack needs
    constexpr uint32_t kState = 0x145A;    // what it is doing: a number, with kStateAllows' word for each
    constexpr uint32_t kHealth = 0x145C, kGauge = 0x145D; // bytes: 200 full (255: knocked out); 50 a level, three
    constexpr uint32_t kChosen = 0x1470;   // not 0 once this player has chosen a character
    constexpr uint32_t kSpent = 0x146D;    // not 0: its attack can hit no more
    constexpr uint32_t kStateAllows = 0x228028; // bit 0: free to start anything
    enum State : uint8_t { kJumpStarts = 6, kLands = 12, kNearGuard = 20, kGuarding = 22, kGuardingToo = 23, kThrows = 24, kThrowing = 25, kFallen = 26, kCaught = 29 };

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at & 0x3FFFFF];
    }
    uint32_t Ram32(const Board &b, uint32_t at) {
        uint32_t v;
        std::memcpy(&v, &b.Ram()[at], 4);
        return v;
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

    // The move's hits: three bytes each, 255 after the last. A box is there from the frame after the one named, for the attack
    // is tested before the move goes on
    bool AttackOut(const Board &b, uint32_t at, int frame) {
        uint32_t list = Ram32(b, at + kHits);
        if ((list >> 24) != 0x80 || Ram8(b, at + kSpent)) {
            return false;
        }
        for (int n = 0; n < 16 && Ram8(b, list) != 0xFF; n++, list += 3) {
            const int from = Ram8(b, list);
            if (frame > from && frame <= from + Ram8(b, list + 1)) {
                return true;
            }
        }
        return false;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n);
        const uint8_t state = Ram8(b, at + kState);
        fight::Player p;
        p.control = state == kCaught                              ? fight::Player::Held :
                    state == kGuarding || state == kGuardingToo ? fight::Player::Guarding :
                    state >= kFallen                              ? fight::Player::Hit :
                                                                    fight::Player::Own;
        p.canAct = state == kNearGuard || (state < 0x24 && (Ram8(b, kStateAllows + state * 2u) & 1));
        p.airborne = state >= kJumpStarts && state <= kLands;
        p.moveFrame = Ram8(b, at + kMoveFrame);
        p.attackOut = AttackOut(b, at, p.moveFrame);
        p.frozen = Ram8(b, at + kFrozen) != 0;
        p.facingLeft = (Ram8(b, at + kFlags) & 0x80) != 0;
        p.x = static_cast<int32_t>(Ram32(b, at + kX)) >> 16;
        const uint8_t health = Ram8(b, at + kHealth);
        p.health = health > 200 ? 0 : health;
        return p;
    }

    // (where the hit tests read, ex_boxes.h)
    constexpr ex::Places kBoxes = {
        .player1 = kPlayer1, .playerSize = kPlayerSize, .bones = 0x244, .bone = 184, .moveFrame = kMoveFrame, .state = kState,
        .falls = 0x145F, .fallsYet = 0x1460, .cannotBeHit = 0x1468, .spent = kSpent, .groups = 0x224874,
        .bodies = 0x323384, .attacks = 0x32338C, .extras = 0x323394, .camera = 0x31A7A4, .projectiles = 0x3363BC, .projectile = 4292,
        .projectileFlags = 4289, .projectileRadius = 4288, .projectileSecond = 0,
    };

    // The custom soundtrack's songs: the sound program's numbers (Capcom's QSound driver 2.00 keeps 23 songs, all of
    // them music: the effects and voices are the PlayStation's sound). Named where it was seen what plays them
    Game Make() {
        Game game;
        game.songs = {
            {0, "song_00", "Song 00"},
            {1, "song_01", "Song 01: the attract show, after the opening"},
            {2, "song_02", "Song 02"},
            {3, "song_03", "Song 03"},
            {4, "song_04", "Song 04"},
            {5, "song_05", "Song 05: a fight in the attract show"},
            {6, "song_06", "Song 06: a fight in the attract show"},
            {7, "song_07", "Song 07"},
            {8, "song_08", "Song 08"},
            {9, "song_09", "Song 09: a fight in the attract show"},
            {10, "song_10", "Song 10: a fight: the first opponent's stage in the checks' game"},
            {11, "song_11", "Song 11: a fight in the attract show"},
            {12, "song_12", "Song 12"},
            {13, "song_13", "Song 13"},
            {14, "song_14", "Song 14"},
            {15, "song_15", "Song 15"},
            {16, "opening", "The opening, from the QSound logo"},
            {17, "player_select", "Player select"},
            {18, "song_18", "Song 18"},
            {19, "song_19", "Song 19"},
            {20, "game_over", "Game over"},
            {21, "continue", "Continue?"},
            {22, "song_22", "Song 22"},
        };
        fight::Description d;
        d.phase = Phase;
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = [](const Board &b, int n) { return Ram8(b, At(n) + kChosen) != 0; };
        d.secondIn = 90; // (the screen opens first)
        d.bothIn = 140;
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
        d.setX = [](Board &b, int n, int x) {
            const uint32_t to = static_cast<uint32_t>(x) << 16;
            std::memcpy(&b.Ram()[At(n) + kX], &to, 4);
        };
        d.startX[0] = -352;
        d.startX[1] = 352;
        d.stageLeft = -1440;
        d.stageRight = 1440;
        d.cornerApart = 220;
        d.guard = [](Board &b, bool on, bool) { b.Ram()[At(1) + kGuards] = on ? 1 : 0; };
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
