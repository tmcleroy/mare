// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Groove on Fight: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it, and the hit boxes in its own test of them (06026180).
#include "../../../runtime/fight/training.h"
#include "../../../runtime/practice.h"

#include <algorithm>
#include <iterator>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;
    using P = fight::Description::Phase;

    constexpr uint32_t kCredits = 0x06000740;                       // (the BIOS's count)
    constexpr uint32_t kChoice = 0x060CA478;                        // a byte: 1 while the characters are chosen (and at times in a round)
    constexpr uint32_t kChosen[2] = {0x060CA37A, 0x060CA17A};       // a byte: 3 a leader to choose, 4 one just chosen, 1 a partner, 2 both chosen
    constexpr uint32_t kPart = 0x060C687A;                          // a byte: the part of the match
    enum Part : uint32_t { kNone = 0, kFought = 5, kWon = 9, kWonShown = 10 }; // (1 to 4 before the fighting; 6, 7 after a knock-out; D, E after the time)
    constexpr uint32_t kPlayedBy = 0x060D1BD0, kPerson = 2;         // 16 bits a player: 2 a person, 3 the computer
    constexpr uint32_t kSteered = 0x060DAD7F, kByPerson = 2;        // a byte a player: 2 a person steers it, 0 the computer
    constexpr uint32_t kSteps = 0x060CA602;                         // 16 bits: goes on by one with each step (every 245 the game stops two frames to copy a background)
    constexpr uint32_t kClock = 0x060D1BAF;                         // a byte: seconds left
    constexpr uint32_t kCameraX = 0x060CA604, kCameraY = 0x060CA608; // 16 bits: the stage's place at the picture's corner
    constexpr int kPictureWide = 320, kCameraMost = 320;
    // A byte a player each: the specials it holds, and the number shown of them. (The gauge itself, 16 bits at 060D2214, is left alone:
    // when it fills, the game makes its fighter burst into flames for a second)
    constexpr uint32_t kSpecials = 0x060D221C, kSpecialsShown = 0x060DAEDE, kSpecialsMost = 3;
    constexpr uint32_t kEntry = 0x060D7C08, kHit = 0x060D7C14;      // a pointer a player: its animation's entry on now, and the hit that makes
    constexpr uint32_t kEntrySize = 10, kEntryHit = 8, kHitSize = 6;

    // The four fighters: the players' leaders, then their partners
    constexpr uint32_t kFighters = 0x060CE7A8, kFighterSize = 0x40;
    constexpr uint32_t kTurn = 0x00, kTurn2 = 0x03, kState = 0x04, kCharacter = 0x0B, kFacing = 0x0E, kX = 0x1C, kY = 0x20, kPose = 0x36;
    enum State : uint32_t {
        kStandMost = 0x07,                       // standing, walking, crouching
        kJump = 0x0C, kLand = 0x1F,              // (from the ground left to standing again)
        kGuard = 0xC0, kGuardLast = 0xD7,        // two rows of twelve, standing and crouching: ready (0), going back (1), held by a guarded hit (2 up)
        kReels = 0x100, kThrown = 0x1A0, kThrownLast = 0x1AF,
    };
    // Their records
    constexpr uint32_t kRecords = 0x060C6678, kRecordSize = 0x80;
    constexpr uint32_t kWinner = 0x11, kStopped = 0x14, kHealth = 0x22, kHealthShown = 0x24, kBar = 0x26, kBarShown = 0x27, kRow = 0x70; // (bit 0 once the match is over; bit 3 while a hit holds both still)

    // How long the life bar is with so much health: 256 bytes a row. (The part still draining only ever gets shorter, until it is as
    // long as the other: health given back without both sends it below nothing, and the bar's drawing over the game's stack)
    constexpr uint32_t kBarLengths = 0x060B37D0, kBarLengthsEach = 256;

    // The boxes: a pose's twelve bytes name four that hit, three of the body and one that pushes
    constexpr uint32_t kPoses = 0x002D5424, kPoseSize = 12, kPosesEach = 700, kStrikes = 4, kBody = 8, kBodyEnd = 11;
    constexpr uint32_t kBoxes = 0x002D0004, kBoxSize = 6, kBoxesEach = 256;

    // Every character has its own full health, by its row in the bars' lengths. The training sees each as the most there is, less what is missing
    constexpr int kHealthMost = 255, kHealthLeast = 199, kHealthARow = 8;

    // The one of a player's two that fights: the partner once the leader is down
    uint32_t Fights(const Board &b, int n) {
        const uint32_t player = static_cast<uint32_t>(n);
        return Get(b, kRecords + player * kRecordSize + kHealth, 2) ? player : player + 2;
    }
    uint32_t Fighter(const Board &b, int n) {
        return kFighters + Fights(b, n) * kFighterSize;
    }
    uint32_t Record(const Board &b, int n) {
        return kRecords + Fights(b, n) * kRecordSize;
    }
    uint32_t Character(const Board &b, int n) {
        return Get(b, Fighter(b, n) + kCharacter, 1) & 15;
    }
    uint32_t Row(const Board &b, int n) {
        return std::min<uint32_t>(Get(b, Record(b, n) + kRow, 1), 7);
    }
    int Missing(const Board &b, int n) { // (of the most there is, by its row)
        return kHealthMost - (kHealthLeast + kHealthARow * static_cast<int>(Row(b, n)));
    }
    uint32_t PoseByte(const Board &b, int n, uint32_t i) {
        return Get(b, kPoses + kPoseSize * (Character(b, n) * kPosesEach + Get(b, Fighter(b, n) + kPose, 2)) + i, 1);
    }

    P Phase(const Board &b) {
        const uint32_t part = Get(b, kPart, 1);
        if (part != kFought && Get(b, kChoice, 1) == 1) { // (in a round the game counts something else there: 1 for a frame or for a second)
            return P::Choosing;
        }
        return part == kNone ? P::Elsewhere : part == kFought ? P::Fighting : P::Round;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = Fighter(b, n), state = Get(b, at + kState, 2);
        fight::Player p;
        const bool guards = state >= kGuard && state <= kGuardLast;
        const uint32_t guard = guards ? (state - kGuard) % 12 : 0;
        p.control = state >= kThrown && state <= kThrownLast ? fight::Player::Held : state >= kReels ? fight::Player::Hit
                  : guard >= 2                               ? fight::Player::Guarding
                                                             : fight::Player::Own;
        const bool own = p.control == fight::Player::Own;
        p.airborne = state >= kJump && state <= kLand;
        p.canAct = own && (state <= kStandMost || guards);
        for (uint32_t i = kStrikes; i < kBody && own; i++) {
            p.attackOut = p.attackOut || PoseByte(b, n, i);
        }
        p.frozen = Get(b, Record(b, n) + kStopped, 1) & 8;
        p.facingLeft = Get(b, at + kFacing, 1) & 0x80;
        p.x = static_cast<int16_t>(Get(b, at + kX, 2));
        p.health = static_cast<int>(Get(b, Record(b, n) + kHealth, 2)) + Missing(b, n);
        return p;
    }

    // What player 2 holds to guard what player 1 does now: the next hit its animation comes to says how (its first three bits: 0 standing,
    // 1 either way, 2 crouching)
    uint32_t GuardHolds(const Board &b) {
        const uint32_t away = Player(b, 1).facingLeft ? kInRight : kInLeft;
        const uint32_t entry = Get(b, kEntry, 4), hit = Get(b, kHit, 4), state = Get(b, Fighter(b, 0) + kState, 2);
        if (!entry || !hit || state <= kLand || state >= kGuard) {
            return away;
        }
        const uint32_t hits = hit - kHitSize * Get(b, entry + kEntryHit, 1);
        for (uint32_t i = 0; i < 12; i++) {
            const uint32_t at = entry + i * kEntrySize, which = Get(b, at + kEntryHit, 1);
            if (which) {
                return away | (Get(b, hits + kHitSize * which, 1) >> 5 == 2 ? kInDown : 0);
            }
            if (!Get(b, at, 2)) {
                break;
            }
        }
        return away;
    }

    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        const float cameraX = static_cast<int16_t>(Get(b, kCameraX, 2)), cameraY = static_cast<int16_t>(Get(b, kCameraY, 2));
        for (int n = 0; n < 2; n++) {
            const uint32_t at = Fighter(b, n);
            const float x = static_cast<float>(static_cast<int16_t>(Get(b, at + kX, 2))) - cameraX;
            const float y = static_cast<float>(static_cast<int16_t>(Get(b, at + kY, 2))) - cameraY;
            const uint32_t turned = Get(b, at + kTurn, 1) ^ Get(b, at + kTurn2, 1) ^ (Get(b, at + kFacing, 1) & 0x80) >> 3;
            for (uint32_t i = kStrikes; i < kBodyEnd; i++) {
                const uint32_t which = PoseByte(b, n, i);
                if (!which) {
                    continue;
                }
                const uint32_t box = kBoxes + kBoxSize * (which + Character(b, n) * kBoxesEach);
                float left = static_cast<int16_t>(Get(b, box, 2));
                const float up = static_cast<int16_t>(Get(b, box + 2, 2));
                const float wide = static_cast<float>(Get(b, box + 4, 1)), high = static_cast<float>(Get(b, box + 5, 1));
                if (turned & 0x10) {
                    left = -left - wide;
                }
                out.push_back({x + left, y + up, x + left + wide, y + up + high, i < kBody ? HitBox::Strike : HitBox::Hurt});
            }
        }
    }

    Game Make() {
        Game game;
        fight::Description d;
        d.phase = Phase;
        d.credits = [](const Board &b) { return static_cast<int>(Get(b, kCredits, 1)); };
        d.chosen = [](const Board &b, int n) { return Get(b, kChosen[n], 1) == 2; };
        d.player = Player;
        d.step = [](const Board &b) { return Get(b, kSteps, 2); };
        // (a match is one fight, two against two)
        d.roundsWon = [](const Board &b, int n) {
            const uint32_t part = Get(b, kPart, 1);
            return (part == kWon || part == kWonShown) && Get(b, kRecords + static_cast<uint32_t>(n) * kRecordSize + kWinner, 1) & 1 ? 1 : 0;
        };
        d.person = [](Board &b, int n) { Put(b, kSteered + static_cast<uint32_t>(n), kByPerson, 1); };
        d.people = [](const Board &b) { return Get(b, kPlayedBy, 2) == kPerson && Get(b, kPlayedBy + 2, 2) == kPerson; };
        d.healthFull = kHealthMost;
        d.healthLeast = 110;
        d.setHealth = [](Board &b, int n, int health) {
            const uint32_t at = Record(b, n), now = static_cast<uint32_t>(std::clamp(health - Missing(b, n), 1, 255));
            const uint32_t length = Get(b, kBarLengths + Row(b, n) * kBarLengthsEach + now, 1);
            for (const uint32_t to : {kHealth, kHealthShown}) {
                Put(b, at + to, now, 2);
            }
            for (const uint32_t to : {kBar, kBarShown}) {
                Put(b, at + to, length, 1);
            }
        };
        d.setClock = [](Board &b, int seconds) { Put(b, kClock, static_cast<uint32_t>(seconds), 1); };
        d.fillGauge = [](Board &b, int n) {
            const uint32_t player = static_cast<uint32_t>(n);
            if (Get(b, kSpecials + player, 1) < kSpecialsMost) {
                Put(b, kSpecials + player, kSpecialsMost, 1);
                Put(b, kSpecialsShown + player, kSpecialsMost, 1);
            }
        };
        // (the picture goes with them: the game keeps both on it, and would push them back)
        d.setX = [](Board &b, int n, int x) {
            Put(b, Fighter(b, n) + kX, static_cast<uint32_t>(x) << 16, 4);
            const int other = static_cast<int16_t>(Get(b, Fighter(b, 1 - n) + kX, 2));
            Put(b, kCameraX, static_cast<uint32_t>(std::clamp((x + other) / 2 - kPictureWide / 2, 0, kCameraMost)) << 16, 4);
        };
        d.startX[0] = 256;
        d.startX[1] = 384;
        d.stageLeft = 32;
        d.stageRight = 608;
        d.cornerApart = 40;
        d.guardHolds = GuardHolds;
        const char *const names[6] = {"LP", "HP", "OH", "LK", "HK", "D"};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = HitBoxes;
        d.pictureLag = 3;
        fight::AddTraining(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
