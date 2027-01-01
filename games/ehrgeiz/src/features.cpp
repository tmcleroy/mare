// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Ehrgeiz: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps things
// was found by running it (tools/probe).
#include "../../../runtime/fight/training.h"

#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon[2] = {0x1ACA47, 0x1AF7FF}; // the rounds each has won
    constexpr uint32_t kPeople = 0x155610; // the players in: a bit each
    constexpr uint32_t kPart = 0x155618;   // 3 the title, 5 the show's fight, 7 the choice of character and then of stage, 9 a match
    constexpr uint32_t kCharacters = 0x1551ED; // 1 at the choice of character, 0 at the stage's
    constexpr uint32_t kRound = 0x15504C;  // in a match: 4 and 6 before a round, 8 the fight, 10 and 12 after it
    constexpr uint32_t kChosen = 0x1B1678, kChosenSize = 0x44; // 1 once the character is chosen
    constexpr uint32_t kClock = 0x153B50;  // 16 bits: 64 to a second
    constexpr uint32_t kCredits = 0x16DC00;
    constexpr uint32_t kSteps = 0x153B40;  // goes on by one with each step
    constexpr uint32_t kPlayer1 = 0x1ABB00, kPlayerSize = 0x2DB8;
    constexpr uint32_t kSteered = 0x6; // of a player's record: whose controls steer it, 0 player 1's, 1 player 2's, 2 the computer
    // A player's record
    constexpr uint32_t kX = 0x08, kZ = 0x10; // 32 bits: the place on the floor
    constexpr uint32_t kMoveFrame = 0x1A;    // the frames of what it is doing so far
    constexpr uint32_t kDoing = 0x20, kHow = 0x22, kWhy = 0x26; // 16 bits each
    constexpr uint32_t kHealth = 0x140;      // 16 bits: 184 full
    constexpr uint32_t kGauge = 0xF26;       // 16 bits: 184 full
    enum Doing : uint16_t { kBegins = 0x0200, kStartup = 0x0002, kOver = 0x0004, kLow = 0x0008, kBusy = 0x0020, kDashes = 0x0800, kDown = 0x4000 };
    enum How : uint16_t { kGuarded = 2, kMoving = 0x8000 };
    enum Why : uint16_t { kCanHitToo = 0x0008, kReels = 0x0010, kSpecial = 0x0040, kGoes = 0xC000 };

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at];
    }
    uint16_t Ram16(const Board &b, uint32_t at) {
        uint16_t v;
        std::memcpy(&v, &b.Ram()[at], 2);
        return v;
    }
    uint32_t Ram32(const Board &b, uint32_t at) {
        uint32_t v;
        std::memcpy(&v, &b.Ram()[at], 4);
        return v;
    }
    void SetRam16(Board &b, uint32_t at, int v) {
        const uint16_t w = static_cast<uint16_t>(v);
        std::memcpy(&b.Ram()[at], &w, 2);
    }
    void SetRam32(Board &b, uint32_t at, int32_t v) {
        std::memcpy(&b.Ram()[at], &v, 4);
    }
    uint32_t At(int player) {
        return kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize;
    }

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        switch (Ram8(b, kPart)) {
            case 7: return P::Choosing;
            case 9: return Ram8(b, kRound) == 8 ? P::Fighting : P::Round;
            default: return P::Elsewhere;
        }
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n);
        const uint16_t doing = Ram16(b, at + kDoing), how = Ram16(b, at + kHow), why = Ram16(b, at + kWhy);
        const bool reels = (why & kReels) != 0 || (doing & kDown) != 0;
        // (rising from the crouch and the pose a round begins in look like the later parts of an attack: it is one only if it
        // was seen to begin)
        static bool begun[2], bounced[2], wasOut[2];
        static uint8_t frame[2];
        const bool busy = !reels && (doing & kBusy) && !(doing & kDashes) && !(why & kGoes) && !(how & kMoving);
        begun[n] = busy && (begun[n] || (doing & kBegins) || (why & kSpecial));
        const bool attacks = begun[n];
        const bool out = attacks && !(doing & (kStartup | kOver)) && (!(why & kSpecial) || (why & kCanHitToo));
        // (a low attack that was guarded bounces off: another animation, its frames counted from 1 again, that cannot hit)
        const uint8_t now = Ram8(b, at + kMoveFrame);
        bounced[n] = out && (bounced[n] || (wasOut[n] && now < frame[n]));
        wasOut[n] = out && !(why & kSpecial);
        frame[n] = now;
        fight::Player p;
        p.control = !reels ? fight::Player::Own : how == kGuarded ? fight::Player::Guarding : fight::Player::Hit;
        p.canAct = !reels && !attacks;
        // (a special's word shows its hit elsewhere than an ordinary attack's)
        p.attackOut = out && !bounced[n];
        p.moveFrame = now;
        p.x = static_cast<int32_t>(Ram32(b, at + kX));
        p.facingLeft = p.x > static_cast<int32_t>(Ram32(b, At(1 - n) + kX));
        const uint16_t health = Ram16(b, at + kHealth);
        p.health = health > 184 ? 0 : health;
        return p;
    }

    // Standing still guards the attacks that aren't low, and crouching on the fourth button the low ones
    uint32_t GuardHolds(const Board &b) {
        const uint16_t doing = Ram16(b, At(0) + kDoing);
        return (doing & kBusy) && (doing & kLow) ? kInButton4 : 0u;
    }

    // A fighter's body is up to 23 spheres (20, and 3 more for a weapon), worked out before each hit test and left in RAM: x, y, z and
    // the radius, 16 bits each, from a middle between the two. There are two sets, this frame's and the one's before. An attack is
    // some of them, by number, and hits where one goes from its place in the frame before to this one's
    constexpr uint32_t kSpheres = 0x165688, kSet = 416, kEach = 208, kCount = 23;
    constexpr uint32_t kFrames = 0x153B44; // odd or even: which set is this frame's
    constexpr uint32_t kMiddle = 0x3EF798;
    constexpr uint32_t kStrikes = 0x155060, kStriking = 0x16E8C0, kStrikingEach = 104; // how many strike, 32 bits a player, and which
    constexpr uint32_t kCanHit = 0x2590;
    constexpr uint32_t kCamera = 0x1AA6F8; // (0x1AA718 is the same on most stages, but something that turns on others)
    // nine 16-bit numbers, 4096 one, what is upright 1.185 as high; then where the world's middle is
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr float kFar = 512, kMiddleX = 256, kMiddleY = 240, kUpright = 1.185f;
        const auto half = [&](uint32_t at) { return static_cast<float>(static_cast<int16_t>(Ram16(b, at))); };
        const auto word = [&](uint32_t at) {
            int32_t v;
            std::memcpy(&v, &b.Ram()[at], 4);
            return static_cast<float>(v);
        };
        for (int n = 0; n < 2; n++) {
            const uint32_t player = static_cast<uint32_t>(n), first = kSpheres + kSet * (Ram8(b, kFrames) & 1) + kEach * player;
            uint32_t strikes = 0;
            for (uint32_t i = 0; Ram8(b, At(n) + kCanHit) && i < std::min<uint32_t>(Ram8(b, kStrikes + 4 * player), kCount); i++) {
                strikes |= 1u << (Ram8(b, kStriking + kStrikingEach * player + 4 * i) & 31);
            }
            for (uint32_t i = 0; i < kCount; i++) {
                const uint32_t at = first + 8 * i;
                const float radius = half(at + 6);
                float seen[3];
                for (uint32_t row = 0; row < 3; row++) {
                    seen[row] = word(kCamera + 20 + 4 * row);
                    for (uint32_t k = 0; k < 3; k++) {
                        seen[row] += half(kCamera + 6 * row + 2 * k) * (half(at + 2 * k) + word(kMiddle + 4 * k)) / 4096;
                    }
                }
                if (radius <= 0 || seen[2] < 1) {
                    continue;
                }
                const float scale = kFar / seen[2], x = kMiddleX + seen[0] * scale, y = kMiddleY + seen[1] * scale;
                const float across = radius * scale, up = across * kUpright;
                out.push_back({x - across, y - up, x + across, y + up, strikes >> i & 1 ? HitBox::Strike : HitBox::Hurt, true});
            }
        }
    }

    Game Make() {
        Game game;
        game.controlsWait = 1;
        fight::Description d;
        d.phase = Phase;
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        // (the last to choose, player 2 here, then chooses the stage: player 1's controls go on choosing for it)
        d.chosen = [](const Board &b, int n) { return (n == 0 || Ram8(b, kCharacters) == 1) && Ram8(b, kChosen + static_cast<uint32_t>(n) * kChosenSize) == 1; };
        d.secondIn = 90; // (the screen opens first)
        d.bothIn = 170;
        d.player = Player;
        d.step = [](const Board &b) { return Ram32(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, kWon[n]); };
        d.people = [](const Board &b) { return Ram8(b, kPeople) == 3; };
        d.person = [](Board &b, int n) { b.Ram()[At(n) + kSteered] = static_cast<uint8_t>(n); };
        d.healthFull = 184;
        d.healthLeast = 80;
        d.setHealth = [](Board &b, int n, int health) { SetRam16(b, At(n) + kHealth, health); };
        d.clockFull = 45;
        d.setClock = [](Board &b, int seconds) { SetRam16(b, kClock, seconds * 64); };
        d.fillGauge = [](Board &b, int n) { SetRam16(b, At(n) + kGauge, 184); };
        d.gaugeName = "special gauge";
        d.setX = [](Board &b, int n, int x) {
            SetRam32(b, At(n) + kX, x);
            SetRam32(b, At(n) + kZ, 0);
        };
        // (its stages differ in size and shape)
        d.corners = false;
        d.startX[0] = -1160;
        d.startX[1] = 1160;
        d.closeApart = 940;
        d.farApart = 5000;
        d.guardHolds = GuardHolds;
        const char *const names[6] = {"L", "H", "S", "G", "", ""};
        for (int i = 0; i < 6; i++) {
            d.buttons[i] = names[i];
        }
        d.hitBoxes = HitBoxes;
        d.fights = [](const Board &b) { return (Ram8(b, kPart) == 5 || Ram8(b, kPart) == 9) && Ram8(b, kRound) == 8; };
        d.pictureLag = 1;
        fight::AddTraining(game, d);
        game.onePicture = true; // (its fights; the screens between have two)
        game.slowOneFrameLess = true;
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
