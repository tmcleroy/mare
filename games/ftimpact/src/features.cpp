// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Fighters' Impact: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it (tools/probe).
#include "../../../runtime/fight/training.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <iterator>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0x3A45D4; // 16 bits a player: the rounds each has won
    constexpr uint32_t kPerson = 0x3648BB; // (two bytes) not 0: a person plays it
    constexpr uint32_t kSteps = 0xD8DD0;     // goes on by one with each step
    constexpr uint32_t kClock = 0x15B3A4;    // 32 bits: the frames left
    constexpr uint32_t kCredits = 0xF9458;
    constexpr uint32_t kMode = 0xF5DEE;      // 5 the choice of characters (9 in between), 4 once player 1 has a character and a style, and on
    constexpr uint32_t kPlayer1 = 0x15B3D8, kPlayerSize = 0xAAC;
    // A player's record (16 bits each)
    constexpr uint32_t kHealth = 0x0E;       // 200 full
    constexpr uint32_t kX = 0x8C4, kZ = 0x8CC; // 16 bits of fraction, from the stage's middle
    constexpr uint32_t kFlags = 0x920;
    constexpr uint32_t kReaction = 0x924;    // 0 none, 1 it jumps, 4 from a guarded attack, 5 a hit; thrown, down and rising
    // (kFlags': it can start something; its attack can hit; it is in a match)
    constexpr int kFree = 0x2, kStrikes = 0x40, kByComputer = 0x4000, kInMatch = 0x8000;
    constexpr int kJumps = 1, kGuarded = 4, kThrown = 9;
    constexpr int kSecond = 60;

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at];
    }
    int Ram16(const Board &b, uint32_t at) {
        return b.Ram()[at] | b.Ram()[at + 1] << 8;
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

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        const uint8_t mode = Ram8(b, kMode);
        if (mode != 4 && mode != 5 && mode != 9) {
            return P::Elsewhere;
        }
        if (!(Ram16(b, At(0) + kFlags) & Ram16(b, At(1) + kFlags) & kInMatch)) {
            return P::Choosing;
        }
        const bool both = Ram16(b, At(0) + kHealth) > 0 && Ram16(b, At(1) + kHealth) > 0;
        const uint32_t clock = Ram32(b, kClock);
        return both && clock > 0 && clock < 60 * kSecond ? P::Fighting : P::Round; // (full: it has not begun)
    }

    // Each player chooses a character and then one of its styles, and then player 2 the stage. Player 1's controls go to player 2
    // once player 1 has a style, and stay there until the match
    bool Chosen(const Board &b, int player) {
        return player == 0 && Ram8(b, kMode) == 4;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n);
        const int reaction = Ram16(b, at + kReaction), flags = Ram16(b, at + kFlags);
        fight::Player p;
        p.control = reaction == 0 || reaction == kJumps ? fight::Player::Own :
                    reaction == kGuarded                ? fight::Player::Guarding :
                    reaction == kThrown                 ? fight::Player::Held :
                                                          fight::Player::Hit;
        p.airborne = reaction == kJumps;
        p.attackOut = (flags & kStrikes) != 0;
        p.canAct = reaction == 0 && flags & kFree;
        // (a fight goes round: only which side of the other each is on means anything)
        p.facingLeft = static_cast<int32_t>(Ram32(b, at + kX)) > static_cast<int32_t>(Ram32(b, At(1 - n) + kX));
        p.x = p.facingLeft ? 1 : 0;
        p.health = Ram16(b, at + kHealth);
        return p;
    }

    // Whoever holds away guards. Where that is asked the game compares what is held with which way away is, and then whether down
    // is held with it. For a dummy these instructions ask instead only whether it is free to, and guard standing or low by where
    // the attack lands and what it needs; or never guard
    constexpr uint32_t kAsk = 0x755AC, kAskSize = 13;
    constexpr uint32_t kOwn[kAskSize] = {
        0x96040926, // lhu a0, 2342(s0): held
        0x9603092E, // lhu v1, 2350(s0): away
        0x00000000, //
        0x00831824, // and v1, a0, v1
        0x10600019, // beq v1, zero, 75624: no guard
        0x00402821, // move a1, v0
        0x96020920, // lhu v0, 2336(s0): free to
        0x00000000, //
        0x30420002, // andi v0, v0, 2
        0x10400014, // beq v0, zero, 75624
        0x00051400, // sll v0, a1, 16 (which way it faces: from here on, whether the other is before it)
        0x00021403, // sra v0, v0, 16
        0x04410002, // bgez v0, 755E8
    };
    constexpr uint32_t kOurs[kAskSize] = {
        0x96020920, // lhu v0, 2336(s0)
        0x8E04001C, // lw a0, 28(s0): the attack
        0x30420002, // andi v0, v0, 2
        0x1040001A, // beq v0, zero, 75624
        0x9603091E, // lhu v1, 2334(s0): where it is hit, a bit each
        0x90840007, // lbu a0, 7(a0): 0x80 goes under a standing guard
        0x306301BE, // andi v1, v1, 0x1BE: what a standing guard covers
        0x1060000E, // beq v1, zero, 75604: guard low
        0x30820080, // andi v0, a0, 0x80
        0x10400010, // beq v0, zero, 75614: guard standing
        0x00000000, //
        0x1000000A, // b 75604
        0x00000000, //
    };
    constexpr uint32_t kBranch = 4, kNever = 0x10000019; // (of the game's own: b 75624)

    void Guard(Board &b, bool on, bool session) {
        const uint32_t first = Ram32(b, kAsk), branch = Ram32(b, kAsk + kBranch * 4);
        const bool own = first == kOwn[0] && (branch == kOwn[kBranch] || branch == kNever);
        if (Ram32(b, kAsk + kAskSize * 4) != 0x00000000 || Ram32(b, kAsk + kAskSize * 4 + 4) != 0x00021023 || (!own && first != kOurs[0])) {
            return; // (not the program expected there: left alone)
        }
        // (only while player 1's attack can hit and player 2's cannot: player 1 guards as anyone)
        const bool judged = session && Ram16(b, At(0) + kFlags) & kStrikes && !(Ram16(b, At(1) + kFlags) & kStrikes);
        const uint32_t *says = judged && on ? kOurs : kOwn;
        const uint32_t saysBranch = judged && !on ? kNever : says[kBranch];
        if (first != says[0] || branch != saysBranch) {
            for (uint32_t i = 0; i < kAskSize; i++) {
                SetRam32(b, kAsk + i * 4, i == kBranch ? saysBranch : says[i]);
            }
        }
    }

    // Every step the game compares each of a fighter's 15 joints with each of the other's (0x97DCC): they touch where the distance squared is no
    // more than two numbers added, one for each joint. So a joint is drawn as a ball of that number's root, and a touch needs a little more than
    // the balls meeting. A move says which joints strike, and hits once; two joints cannot be hit
    constexpr uint32_t kJoints = 0xA8 + 72, kJointSize = 124;
    constexpr uint32_t kReach = 0xD1EA4;                             // 16 bits a joint
    constexpr uint32_t kMove = 36, kMoveStrikes = 96;                // a bit for each joint that strikes; bit 0: it cannot be hit
    constexpr uint32_t kTouched = 0x91E;                             // the other's joints that struck it this step
    constexpr uint16_t kMirrored = 1, kStillHits = 0x80, kLeftOut = 0x240; // (the joints left out of what was hit)
    constexpr uint32_t kEye[3] = {0xF5DD8, 0xF5E20, 0xF6118}, kLooksAt[3] = {0xF5E1C, 0xF6114, 0xF613C};
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr float kFar = 329.7f, kWider = 1.6f, kMiddleX = 256, kMiddleY = 120; // (a view of 40 degrees)
        const auto half = [&](uint32_t at) {
            uint16_t v;
            std::memcpy(&v, &b.Ram()[at & 0x3FFFFE], 2);
            return v;
        };
        const auto word = [&](uint32_t at) {
            int32_t v;
            std::memcpy(&v, &b.Ram()[at & 0x3FFFFC], 4);
            return v;
        };
        float eye[3], ahead[3];
        for (int i = 0; i < 3; i++) {
            eye[i] = static_cast<float>(word(kEye[i]));
            ahead[i] = static_cast<float>(word(kLooksAt[i])) - eye[i];
        }
        const float level = std::hypot(ahead[0], ahead[2]), length = std::hypot(level, ahead[1]);
        if (level < 1) {
            return;
        }
        for (float &a : ahead) {
            a /= length;
        }
        const float across[3] = {-ahead[2] * length / level, 0, ahead[0] * length / level};
        const float up[3] = {across[1] * ahead[2] - across[2] * ahead[1], across[2] * ahead[0] - across[0] * ahead[2], across[0] * ahead[1] - across[1] * ahead[0]};
        for (uint32_t n = 0; n < 2; n++) {
            const uint32_t at = At(static_cast<int>(n));
            const uint16_t flags = half(at + kFlags);
            uint32_t strikes = half(static_cast<uint32_t>(word(at + kMove)) + kMoveStrikes);
            const bool safe = strikes & 1;
            if (flags & kMirrored) {
                strikes = (strikes & 0xF) | (strikes >> 3 & 0x1C70) | (strikes << 3 & 0xE380);
            }
            const bool can = (flags & kStillHits) || half(At(static_cast<int>(1 - n)) + kTouched);
            for (uint32_t joint = 1; joint < 16; joint++) {
                const bool hits = can && (strikes >> joint & 1);
                if (!hits && (safe || (kLeftOut >> joint & 1))) {
                    continue;
                }
                float x = 0, y = 0, z = 0;
                for (uint32_t i = 0; i < 3; i++) {
                    const float from = static_cast<float>(word(at + kJoints + (joint - 1) * kJointSize + 4 * i)) - eye[i];
                    x += from * across[i];
                    y += from * up[i];
                    z += from * ahead[i];
                }
                if (z < 50) {
                    continue;
                }
                const float scale = kFar / z, r = std::sqrt(static_cast<float>(half(kReach + 2 * joint))) * scale;
                x = kMiddleX + x * scale * kWider;
                y = kMiddleY - y * scale;
                out.push_back({x - r * kWider, y - r, x + r * kWider, y + r, hits ? HitBox::Strike : HitBox::Hurt, true});
            }
        }
    }

    size_t g_noiseFix = 0;
    void (*g_session)(Board &board, const std::vector<int> &values) = nullptr; // (the training session's)

    Game Make() {
        Game game;
        fight::Description d;
        d.phase = Phase;
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = Chosen;
        d.secondIn = 60;
        d.bothIn = 110;
        d.player = Player;
        d.step = [](const Board &b) { return Ram32(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram16(b, kWon + static_cast<uint32_t>(n) * 2); };
        d.people = [](const Board &b) { return Ram8(b, kPerson) && Ram8(b, kPerson + 1); };
        d.person = [](Board &b, int n) { b.Ram()[At(n) + kFlags + 1] &= static_cast<uint8_t>(~(kByComputer >> 8)); };
        d.healthFull = 200;
        d.healthLeast = 60;
        d.setHealth = [](Board &b, int n, int health) { SetRam16(b, At(n) + kHealth, health); };
        d.setClock = [](Board &b, int seconds) {
            // (left alone before a round, where it is full: less than that is what says that one is fought)
            if (const uint32_t now = Ram32(b, kClock); now > 0 && now < 60 * kSecond) {
                SetRam32(b, kClock, static_cast<uint32_t>(seconds * kSecond - 1));
            }
        };
        d.clockFull = 60;
        d.setX = [](Board &b, int n, int x) {
            SetRam32(b, At(n) + kX, static_cast<uint32_t>(x) << 16);
            SetRam32(b, At(n) + kZ, 0);
        };
        d.corners = false;
        d.startX[0] = -25;
        d.startX[1] = 25;
        d.closeApart = 24;
        d.farApart = 100;
        d.guard = Guard;
        const char *const names[6] = {"D", "P", "K", "", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = HitBoxes;
        d.fights = [](const Board &b) { return (Ram16(b, At(0) + kFlags) & Ram16(b, At(1) + kFlags) & kInMatch) && Ram16(b, At(0) + kHealth) > 0 && Ram16(b, At(1) + kHealth) > 0 && Ram32(b, kClock) > 0 && Ram32(b, kClock) < 60 * kSecond; };
        d.pictureLag = 2;
        fight::AddTraining(game, d);
        // (a new task gets the stack where a command of the list being drawn still is: docs/ZN.md, "The games' own faults, kept")
        g_noiseFix = game.features.size();
        game.features.push_back({"noise_fix", "Game", "Picture noise fix",
                                 "Stops the noise a coin or Start in the demo can put on the screen.", recomp::kFeatureEnhanced, {}});
        g_session = game.beforeFrame;
        game.beforeFrame = [](Board &board, const std::vector<int> &values) {
            board.z->keepsLists = values[g_noiseFix] != 0;
            g_session(board, values);
        };
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
