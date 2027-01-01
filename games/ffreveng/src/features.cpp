// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Final Fight Revenge: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it, and the hit boxes and the guard in its own tests (06024C70, 0602485C).
#include "../../../runtime/fight/training.h"
#include "../../../runtime/hit_boxes.h"
#include "../../../runtime/inputs.h"
#include "../../../runtime/practice.h"

#include <algorithm>
#include <iterator>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;
    using P = fight::Description::Phase;

    constexpr uint32_t kCredits = 0x06000740;                        // (the BIOS's count)
    constexpr uint32_t kScreen = 0x06049F53, kPart = 0x06049F55;     // bytes: the screen on, and the part of it
    enum Screen : uint32_t { kFirstStage = 1, kChoice = 8, kLastStage = 13 }; // (a fight: the stage, which goes by player 2's character; the demos' too)
    enum Part : uint32_t { kReady = 2, kFought = 3, kOver = 4 };
    constexpr uint32_t kSteps = 0x06049F7A;                          // 16 bits: goes on by one with each step
    constexpr uint32_t kChosen = 0x06084ABC;                         // a byte each: 1 once a character is chosen
    constexpr uint32_t kMode = 0x0608484E;                           // a byte: 0x20 once player 1 is asked for Normal or Turbo, 0x40 once that is chosen
    constexpr uint32_t kClock = 0x0605B193;                          // a byte: seconds left
    constexpr uint32_t kPlayer1 = 0x0605B1EC, kPlayerSize = 0x3EC;
    // A player's record
    constexpr uint32_t kPerson = 0x01;                               // a byte: 1 while a person plays it (0: the computer, and both in the demos)
    constexpr uint32_t kState = 0x13, kMove = 0x1C, kPose = 0x1D, kPoseLeft = 0x1A; // bytes: what it can do, its move, which of its poses and for how long yet
    enum State : uint32_t { kReels = 0x08, kGuards = 0x20, kAttacks = 0x40, kFree = 0x80 };
    constexpr uint32_t kJump = 0x1C, kLand = 0x1F;                   // (moves: from leaving the ground to standing again)
    constexpr uint32_t kX = 0x20, kY = 0x24, kZ = 0x28;              // 16 bits of fraction; up is less
    constexpr uint32_t kWhere = 0x45;                                // a byte: 1 off the ground
    constexpr uint32_t kForwardX = 0x4C, kForwardZ = 0x50;           // the way it faces, 16 bits of fraction
    constexpr uint32_t kHealth = 0x88, kHealthShown = 0x8A, kHealthKept = 0x8E;
    constexpr uint32_t kAttack = 0xAC, kAttackHit = 0x0C, kGuardedHow = 3; // its move's table, in that its hit, and in that a byte: the stance that guards it
    enum Stance : uint32_t { kEither = 0, kStanding = 1, kCrouching = 2, kNone = 3 };
    constexpr uint32_t kBoxes = 0xC0, kBoxesFrom = 0x244;            // its pose's boxes, and what their places count from
    constexpr uint32_t kCanHit = 0xC9;                               // a byte: 1 while its attack can hit
    constexpr uint32_t kLanded = 0x27C;                              // a byte: steps yet that a hit holds the two still
    constexpr uint32_t kLevels = 0x39A;                              // a byte: the full levels of its gauge (+398: the next one, of 48)
    constexpr uint32_t kRoundsWon = 0x3A3;                           // five bytes: how it won a round of the match, 0 not yet
    constexpr uint32_t kCamera = 0x060390C0;                         // from the stage to the camera: three rows of four, 16 bits of fraction
    constexpr int kHealthFull = 0x8F, kLevelsMost = 3;

    uint32_t At(int player) {
        return kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize;
    }
    float Fixed(const Board &b, uint32_t at) {
        return static_cast<float>(static_cast<int32_t>(Get(b, at, 4))) / 65536;
    }
    bool OnStage(const Board &b) {
        const uint32_t screen = Get(b, kScreen, 1);
        return screen >= kFirstStage && screen <= kLastStage && screen != kChoice;
    }
    bool TwoFight(const Board &b) {
        return OnStage(b) && Get(b, At(0) + kPerson, 1) == 1 && Get(b, At(1) + kPerson, 1) == 1;
    }

    // A round being fought, whoever plays it: the computer too, and the demo
    bool Fights(const Board &b) {
        return OnStage(b) && Get(b, kPart, 1) == kFought && Get(b, At(0) + kHealth, 2) && Get(b, At(1) + kHealth, 2);
    }

    bool AloneFight(const Board &b) { // (with the computer: not the demo's, 3)
        const uint32_t screen = Get(b, kScreen, 1);
        return screen == 1 || screen == 9 || screen == 12;
    }

    P PhaseOf(const Board &b, bool two) {
        if (Get(b, kScreen, 1) == kChoice) {
            return P::Choosing;
        }
        const uint32_t part = Get(b, kPart, 1);
        if (!(two ? TwoFight(b) : AloneFight(b)) || part < kReady || part > kOver) {
            return P::Elsewhere;
        }
        return Fights(b) ? P::Fighting : P::Round;
    }
    P Phase(const Board &b) {
        return PhaseOf(b, true);
    }
    // The hit its move makes (0: none)
    uint32_t Hit(const Board &b, int n) {
        const uint32_t move = Get(b, At(n) + kAttack, 4);
        return move ? Get(b, move + kAttackHit, 4) : 0;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n), state = Get(b, at + kState, 1), move = Get(b, at + kMove, 1), landed = Get(b, at + kLanded, 1);
        fight::Player p;
        // (both have no state in a throw: the one with a hit makes it)
        p.control = state & kReels ? fight::Player::Hit : (state & kGuards) && !(state & kFree) ? fight::Player::Guarding
                  : !state && !Hit(b, n)                                                         ? fight::Player::Held
                                                                                                 : fight::Player::Own;
        const bool own = p.control == fight::Player::Own, attacks = state & kAttacks;
        p.airborne = own && !attacks && state && (Get(b, at + kWhere, 1) == 1 || (move >= kJump && move <= kLand));
        p.canAct = own && (state & kFree) && !attacks && !p.airborne;
        p.attackOut = own && (Get(b, at + kCanHit, 1) || landed > 1);
        p.frozen = landed == 1;
        p.moveFrame = static_cast<int>(Get(b, at + kPose, 1) << 8 | (0xFF - Get(b, at + kPoseLeft, 1)));
        p.facingLeft = Fixed(b, kCamera) * Fixed(b, at + kForwardX) + Fixed(b, kCamera + 8) * Fixed(b, at + kForwardZ) < 0;
        p.x = static_cast<int16_t>(Get(b, at + kX, 2));
        p.health = static_cast<int>(Get(b, at + kHealth, 2));
        return p;
    }

    // What player 2 holds to guard what player 1 does now
    uint32_t GuardHolds(const Board &b) {
        const uint32_t hit = Hit(b, 0), how = hit ? Get(b, hit + kGuardedHow, 1) & ~4u : kEither;
        return (Player(b, 1).facingLeft ? kInRight : kInLeft) | (how == kCrouching ? kInDown : 0);
    }

    // A pose's boxes are blocks in the fighter's own space (from the side, from above, from behind; to), as wide to either side: drawn
    // where the block's middle, seen from the side, is on the picture
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kHurtMost = 3, kStrike = 4;
        constexpr float kFar = 480, kMiddleX = 176, kMiddleY = 112;
        float camera[3][4];
        for (uint32_t i = 0; i < 12; i++) {
            camera[i / 4][i % 4] = Fixed(b, kCamera + 4 * i);
        }
        for (int n = 0; n < 2; n++) {
            const uint32_t at = At(n), boxes = Get(b, at + kBoxes, 4), from = Get(b, at + kBoxesFrom, 4);
            const float x = Fixed(b, at + kX), y = Fixed(b, at + kY), z = Fixed(b, at + kZ), forwardX = Fixed(b, at + kForwardX), forwardZ = Fixed(b, at + kForwardZ);
            const auto draw = [&](uint32_t box, HitBox::Kind kind) {
                const auto word = [&](uint32_t i) { return static_cast<float>(static_cast<int16_t>(Get(b, from + box + 2 * i, 2))); };
                const float ends[4][2] = {{word(2), word(1)}, {word(5), word(1)}, {word(5), word(4)}, {word(2), word(4)}}; // (forward, up)
                float corners[4][2];
                for (int c = 0; c < 4; c++) {
                    const float place[4] = {x + forwardX * ends[c][0], y + ends[c][1], z + forwardZ * ends[c][0], 1};
                    float seen[3] = {};
                    for (int row = 0; row < 3; row++) {
                        for (int i = 0; i < 4; i++) {
                            seen[row] += camera[row][i] * place[i];
                        }
                    }
                    if (seen[2] < 16) { // (behind the camera)
                        return;
                    }
                    corners[c][0] = kMiddleX + seen[0] * kFar / seen[2];
                    corners[c][1] = kMiddleY + seen[1] * kFar / seen[2];
                }
                out.push_back(hitboxes::Outline(corners, 4, kind));
            };
            if (!boxes) {
                continue;
            }
            for (uint32_t i = 0; i < kHurtMost; i++) {
                const uint32_t box = Get(b, boxes + 4 * i, 4);
                if (!box) {
                    break;
                }
                draw(box, HitBox::Hurt);
            }
            const uint32_t strike = Get(b, boxes + 4 * kStrike, 4);
            if (strike && Get(b, at + kCanHit, 1)) {
                draw(strike, HitBox::Strike);
            }
        }
    }

    Game Make() {
        Game game;
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) { return PhaseOf(b, false); };
        d.credits = [](const Board &b) { return static_cast<int>(Get(b, kCredits, 1)); };
        d.chosen = [](const Board &b, int n) { return Get(b, kChosen + static_cast<uint32_t>(n), 1) == 1 && (n || (Get(b, kMode, 1) & 0x40)); };
        d.player = Player;
        d.step = [](const Board &b) { return Get(b, kSteps, 2); };
        d.roundsWon = [](const Board &b, int n) {
            int won = 0;
            for (uint32_t i = 0; i < 5; i++) {
                won += Get(b, At(n) + kRoundsWon + i, 1) != 0;
            }
            return won;
        };
        d.secondIn = 60, d.bothIn = 120; // (it is still loading before: at 20 frames the Start is lost)
        d.people = TwoFight;
        d.person = [](Board &b, int n) { Put(b, At(n) + kPerson, 1, 1); };
        d.healthFull = kHealthFull;
        d.healthLeast = 70;
        d.setHealth = [](Board &b, int n, int health) {
            for (const uint32_t at : {kHealth, kHealthShown, kHealthKept}) {
                Put(b, At(n) + at, static_cast<uint32_t>(health), 2);
            }
        };
        d.setClock = [](Board &b, int seconds) { Put(b, kClock, static_cast<uint32_t>(seconds), 1); };
        d.fillGauge = [](Board &b, int n) { Put(b, At(n) + kLevels, kLevelsMost, 1); };
        d.setX = [](Board &b, int n, int x) {
            Put(b, At(n) + kX, static_cast<uint32_t>(x) << 16, 4);
            Put(b, At(n) + kZ, 0, 4);
        };
        d.startX[0] = -480;
        d.startX[1] = 480;
        d.stageLeft = -3075;
        d.stageRight = 3075;
        d.cornerApart = 300;
        d.guardHolds = GuardHolds;
        const char *const names[6] = {"LP", "HP", "S", "LK", "HK", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = HitBoxes;
        d.fights = Fights;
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
