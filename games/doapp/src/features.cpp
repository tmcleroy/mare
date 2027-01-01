// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Dead or Alive ++: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it (tools/probe).
#include "../../../runtime/fight/training.h"
#include "../../../runtime/hit_boxes.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0x3; // the rounds won
    constexpr uint32_t kSeconds = 0x8CA99, kSixtieths = 0x1211E8; // the clock: seconds left, and the 60ths of the next gone
    constexpr uint32_t kMatch = 0x95494;    // 1 from a match's first round to its end, the demos' too
    constexpr uint32_t kCredits = 0x95A37;
    constexpr uint32_t kSteps = 0x1210B4;   // goes on by one with each step
    constexpr uint32_t kFought = 0x1211F0;  // 1 while a round is fought
    constexpr uint32_t kPlayer1 = 0x96340, kPlayerSize = 0x60;
    // A player's record
    constexpr uint32_t kIn = 0x0;      // 1: a person plays it
    constexpr uint32_t kX = 0x4;       // 32 bits
    constexpr uint32_t kHealth = 0x20; // 16 bits: 240 full
    constexpr uint32_t kChosen = 0x2D; // (while characters are chosen) 1 once it has its own
    constexpr uint32_t kMotion = 0x2C; // 16 bits: from 0x2000 what is done to it, below that what it does
    constexpr uint32_t kDoing = 0x33;
    constexpr uint32_t kSwing = 0x39;  // its attack: 0 before it can hit, 1 it can, 2 after
    constexpr uint32_t kHeight = 0x4C; // its attack's: 1 high, 2 middle, 3 low
    enum Doing : uint8_t {
        kFree, kJumps, kAttacksInAir, kAttacks, kThrows, kHolds, kHoldEnds, kGuards, kReelsLow, kReels, kThrown, kCountered, kLies,
        kRises, // (from the ground; and after a throw that caught nobody)
        kHitsLying,
    };
    constexpr int kHealthFull = 240;

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at];
    }
    uint16_t Ram16(const Board &b, uint32_t at) {
        return static_cast<uint16_t>(Ram8(b, at) | Ram8(b, at + 1) << 8);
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
    int Health(const Board &b, int player) {
        return Ram8(b, At(player) + kHealth) | Ram8(b, At(player) + kHealth + 1) << 8;
    }

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        const bool in[2] = {Ram8(b, At(0) + kIn) == 1, Ram8(b, At(1) + kIn) == 1};
        if (!Ram8(b, kMatch)) {
            const bool chosen = Ram8(b, At(0) + kChosen) == 1 && Ram8(b, At(1) + kChosen) == 1;
            return in[0] && !chosen ? P::Choosing : P::Elsewhere;
        }
        if (!in[0] || !in[1]) {
            return P::Elsewhere;
        }
        return Ram8(b, kFought) == 1 && Health(b, 0) > 0 && Health(b, 1) > 0 ? P::Fighting : P::Round;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n);
        const uint8_t doing = Ram8(b, at + kDoing);
        fight::Player p;
        switch (doing) {
        case kGuards: p.control = fight::Player::Guarding; break;
        case kReelsLow:
        case kReels:
        case kLies: p.control = fight::Player::Hit; break;
        case kRises: p.control = Ram8(b, at + kMotion + 1) & 0x20 ? fight::Player::Hit : fight::Player::Own; break;
        case kThrown:
        case kCountered: p.control = fight::Player::Held; break;
        default: break;
        }
        p.canAct = doing == kFree;
        p.airborne = doing == kJumps;
        p.attackOut = (doing == kAttacks || doing == kAttacksInAir || doing == kHitsLying) && Ram8(b, at + kSwing) == 1;
        p.x = static_cast<int32_t>(Ram32(b, at + kX));
        p.facingLeft = p.x > static_cast<int32_t>(Ram32(b, At(1 - n) + kX));
        p.health = Health(b, n);
        return p;
    }

    // Where a hit is judged the game loads how the one it lands on guards (0 not, 1 standing, 2 crouching) in two places, for one
    // who stands and one who crouches. While player 1 attacks and player 2 is free they say what that attack needs instead
    struct Load {
        uint32_t at, own, says; // the game's instruction, and one that gives its register a number
    };
    constexpr Load kLoads[2] = {{0xE10F4, 0x92850040, 0x24050000}, {0xE137C, 0x92830040, 0x24030000}};

    void Guard(Board &b, bool on, bool session) {
        const uint8_t one = Ram8(b, At(0) + kDoing), two = Ram8(b, At(1) + kDoing);
        const bool now = on && session && (one == kAttacks || one == kAttacksInAir) && (two == kFree || two == kGuards);
        const uint32_t how = Ram8(b, At(0) + kHeight) == 3 ? 2 : 1;
        for (const Load &load : kLoads) {
            const uint32_t is = Ram32(b, load.at);
            if (is != load.own && (is & ~3u) != load.says) {
                return; // (not the program expected there: left alone)
            }
            SetRam32(b, load.at, now ? load.says | how : load.own);
        }
    }

    // An attack is balls on some of 15 parts of the body, tried against 16 parts of the other's, each left out, a ball, or a ball drawn out
    // from one joint to another (0xE7660). Which parts, and how large, is read as the game reads it: a character's flags are in the order for
    // one that faces right, and a list says what each part is called when it faces the other way
    constexpr uint32_t kPartNames = 0x121B98; // where each player's list is
    constexpr uint32_t kIsHit = 0x951B0, kHits = 0x951F8;               // 2 bytes a part, 32 and 30 a player
    constexpr uint32_t kBalls = 0x8C7A8, kBallReach = 0x95380;          // the middles, 12 bytes each, and the reaches, 32 bits each
    constexpr uint32_t kLimbs = 0x95FD8, kLimbReach = 0x94EB0;          // (24: both ends)
    constexpr uint32_t kFists = 0x8C930, kFistReach = 0x95418;
    constexpr uint32_t kSpent = 0x95124, kTouched = 0x3D;               // a byte a player: its attack has hit; in the record: it did just now
    constexpr uint32_t kCamera = 0x4E7F8; // nine 16-bit numbers, 4096 one, what is upright 1.25 as high; then where the world's middle is
    struct View {
        uint64_t frame = 0;
        float m[3][3], t[3];
    };
    struct Point {
        float x, y, scale; // (scale 0: behind the camera)
    };
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        // The bodies' picture comes a frame after they were so, the camera's two: the one of the frame before is used
        static View last;
        View now;
        now.frame = b.frame;
        for (uint32_t row = 0; row < 3; row++) {
            for (uint32_t i = 0; i < 3; i++) {
                now.m[row][i] = static_cast<float>(static_cast<int16_t>(Ram16(b, kCamera + 6 * row + 2 * i))) / 4096;
            }
            now.t[row] = static_cast<float>(static_cast<int32_t>(Ram32(b, kCamera + 20 + 4 * row)));
        }
        const View view = last.frame + 1 == b.frame ? last : now;
        last = now;
        const auto seen = [&](uint32_t at) {
            constexpr float kFar = 600, kMiddleX = 256, kMiddleY = 240;
            const float v[3] = {static_cast<float>(static_cast<int32_t>(Ram32(b, at))), -static_cast<float>(static_cast<int32_t>(Ram32(b, at + 4))),
                                static_cast<float>(static_cast<int32_t>(Ram32(b, at + 8)))};
            float s[3];
            for (int row = 0; row < 3; row++) {
                s[row] = view.m[row][0] * v[0] + view.m[row][1] * v[1] + view.m[row][2] * v[2] + view.t[row];
            }
            const float scale = s[2] < 200 ? 0 : kFar / s[2];
            return Point{kMiddleX + s[0] * scale, kMiddleY + s[1] * scale, scale};
        };
        constexpr float kUpright = 1.25f;
        const auto ball = [&](uint32_t at, uint32_t reach, HitBox::Kind kind) {
            const Point p = seen(at);
            const float x = static_cast<float>(Ram32(b, reach)) * p.scale, y = x * kUpright;
            if (x > 0) {
                out.push_back({p.x - x, p.y - y, p.x + x, p.y + y, kind, true});
            }
        };
        for (uint32_t n = 0; n < 2; n++) {
            const uint32_t names = Ram32(b, kPartNames + 4 * n) & 0x3FFFFF;
            if (!names || names > 0x3FFFE0) {
                return; // (no fight has been)
            }
            for (uint32_t part = 0; part < 16; part++) {
                const uint8_t is = Ram8(b, kIsHit + 32 * n + 2 * Ram8(b, names + part));
                if (is == 1) {
                    ball(kBalls + 192 * n + 12 * part, kBallReach + 64 * n + 4 * part, HitBox::Hurt);
                } else if (is == 3) {
                    const Point ends[2] = {seen(kLimbs + 384 * n + 24 * part), seen(kLimbs + 384 * n + 24 * part + 12)};
                    const float reach = static_cast<float>(Ram32(b, kLimbReach + 64 * n + 4 * part));
                    if (ends[0].scale <= 0 || ends[1].scale <= 0) {
                        continue;
                    }
                    float round[16][2];
                    for (int c = 0; c < 16; c++) {
                        const Point &end = ends[c % 2];
                        const float turn = static_cast<float>(c / 2) * 3.14159265f / 4;
                        round[c][0] = end.x + std::cos(turn) * reach * end.scale;
                        round[c][1] = end.y + std::sin(turn) * reach * end.scale * kUpright;
                    }
                    out.push_back(hitboxes::Outline(round, 16, HitBox::Hurt));
                }
            }
            if (Ram8(b, At(static_cast<int>(n)) + kSwing) != 1 || (Ram8(b, kSpent + n) && !Ram8(b, At(static_cast<int>(n)) + kTouched))) {
                continue;
            }
            for (uint32_t part = 0; part < 15; part++) {
                if (Ram8(b, kHits + 30 * n + 2 * Ram8(b, names + part)) == 1) {
                    ball(kFists + 180 * n + 12 * part, kFistReach + 60 * n + 4 * part, HitBox::Strike);
                }
            }
        }
    }

    Game Make() {
        Game game;
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            if (Ram8(b, At(0) + kIn) != 1 || Ram8(b, At(1) + kIn) == 1) {
                return Phase(b);
            }
            return !Ram8(b, kMatch) ? (Ram8(b, At(0) + kChosen) == 1 ? P::Elsewhere : P::Choosing)
                   : Ram8(b, kFought) == 1 && Health(b, 0) > 0 && Health(b, 1) > 0 ? P::Fighting : P::Round;
        };
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = [](const Board &b, int n) { return Ram8(b, At(n) + kChosen) == 1; };
        d.secondIn = 60;
        d.bothIn = 130;
        d.player = Player;
        d.step = [](const Board &b) { return Ram32(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, At(n) + kWon); };
        d.people = [](const Board &b) { return Ram8(b, At(0) + kIn) == 1 && Ram8(b, At(1) + kIn) == 1; };
        d.person = [](Board &b, int n) { b.Ram()[At(n) + kIn] = 1; };
        d.healthFull = kHealthFull;
        d.healthLeast = 110;
        d.setHealth = [](Board &b, int n, int health) { b.Ram()[At(n) + kHealth] = static_cast<uint8_t>(health); };
        d.setClock = [](Board &b, int seconds) {
            b.Ram()[kSeconds] = static_cast<uint8_t>(seconds);
            b.Ram()[kSixtieths] = 58; // (the next frame shows no hundredths)
        };
        d.clockFull = 40;
        d.setX = [](Board &b, int n, int x) { SetRam32(b, At(n) + kX, static_cast<uint32_t>(x)); };
        d.corners = false; // (the places are counted from a middle that goes along with the fight)
        d.startX[0] = -1000;
        d.startX[1] = 1000;
        d.closeApart = 900;
        d.farApart = 4000;
        d.guard = Guard;
        // Free and Punch, at any time in the throw's first frames
        d.throwEscape = [](const Board &, int frame, uint32_t, uint32_t) -> uint32_t { return frame >= 1 && frame < 5 ? kInButton1 | kInButton2 : 0; };
        const char *const names[6] = {"F", "P", "K", "", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = HitBoxes;
        // (not in the show, whose fights are pictures with no bars: these say the same in its titles)
        d.fights = [](const Board &b) { return (Ram8(b, At(0) + kIn) == 1 || Ram8(b, At(1) + kIn) == 1) && Ram8(b, kMatch) && Ram8(b, kFought) == 1 && Health(b, 0) > 0 && Health(b, 1) > 0; };
        d.pictureLag = 1;
        fight::AddTraining(game, d);
        game.onePicture = true;
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
