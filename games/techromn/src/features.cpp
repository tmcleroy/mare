// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Tech Romancer: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it (tools/probe).
#include "../../../runtime/fight/training.h"
#include "../../../runtime/hit_boxes.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kSteps = 0x54DA4;    // goes on by one with each step
    constexpr uint32_t kPhase = 0x5E070;    // 5 before a fight, 6 it is fought, 2 one is down; 12 and 14 in the demos
    constexpr uint32_t kClock = 0x5E07C;    // seconds left
    constexpr uint32_t kDamage = 0x5E100;   // a byte each: what they have taken for good; and 2 further on a byte each that heals. Out at 144 together
    constexpr uint32_t kLevel = 0x5E116;    // a byte each: the special gauge's levels, 3 the most
    constexpr uint32_t kArmor = 0x5E142;    // a byte each: 100 full
    constexpr uint32_t kIn = 0x5E281;       // the players in: a bit each
    constexpr uint32_t kSteered = 0x05E080; // (a byte a side: 1 the computer steers it; found by checks/person.cpp --find)
    constexpr uint32_t kChoosing = 0x5E292; // 1 while the machines (and their pilots) are chosen
    constexpr uint32_t kCredits = 0x5EE67;  // (for a moment one too many after a coin that makes only half of one)
    constexpr uint32_t kCoins = 0x5EE69;    // every coin so far: two a credit
    constexpr uint32_t kChosen = 0x5EE9E;   // a byte each: 1 once machine and pilot are chosen
    constexpr uint32_t kStageChosen = 0x5EEB3; // (the one who chose last chooses it)
    constexpr uint32_t kPlayer1 = 0x5E5D8, kPlayerSize = 0x400;
    // A player's record
    constexpr uint32_t kX = 0x5C;        // 16 bits of fraction, from the middle between the players
    constexpr uint32_t kScreenX = 0x200; // 16 bits: where it stands on the picture
    constexpr uint32_t kAttack = 0x25C, kAttackOn = 0x260; // its attack, and whether there is one
    constexpr uint32_t kTouched = 0x265; // 1 on the step another's attack lands on it, hit or guarded
    constexpr uint32_t kFreeze = 0x268;  // the steps a hit stops it for
    constexpr uint32_t kFlags = 0x2E0;
    enum Flags : uint32_t {
        kAttacks = 0x1, kJumps = 0x2, kReels = 0x8, kGuards = 0x10, kDashes = 0x20, kLands = 0x40, kDown = 0x80,
        kStopped = 0x1200, // (while the other's strongest attack is announced)
        kStands = 0x4000,
    };
    constexpr uint32_t kMoveFrame = 0x2EC; // 16 bits: the frames of its move so far
    // An attack
    constexpr uint32_t kAttackIn = 0x4; // the steps until it can hit
    constexpr int kDamageFull = 144, kArmorFull = 100, kLevelMost = 3;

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
    uint32_t At(int player) {
        return kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize;
    }
    int Health(const Board &b, int player) {
        const uint32_t at = kDamage + static_cast<uint32_t>(player);
        return std::max(kDamageFull - Ram8(b, at) - Ram8(b, at + 2), 0);
    }

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        if (Ram8(b, kChoosing) == 1 && Ram8(b, kIn)) {
            return P::Choosing;
        }
        const uint8_t phase = Ram8(b, kPhase);
        if (Ram8(b, kIn) == 3 && phase == 0 && Ram8(b, kChosen) && Ram8(b, kChosen + 1) && !Ram8(b, kStageChosen)) {
            return P::Choosing;
        }
        if (Ram8(b, kIn) != 3 || (phase != 5 && phase != 6 && phase != 2)) {
            return P::Elsewhere;
        }
        const bool both = Health(b, 0) && Health(b, 1);
        return phase == 6 && both && Ram8(b, kClock) ? P::Fighting : P::Round;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n), flags = Ram32(b, at + kFlags);
        const bool lands = Ram8(b, At(1 - n) + kTouched) == 1;
        fight::Player p;
        p.control = !(flags & kReels) ? fight::Player::Own : flags & kGuards ? fight::Player::Guarding : fight::Player::Hit;
        p.airborne = (flags & (kJumps | kLands)) && !(flags & (kAttacks | kReels));
        const bool stopped = (flags & kStopped) && !(flags & (kAttacks | kReels));
        p.canAct = stopped || ((flags & (kStands | kDown)) && !(flags & (kAttacks | kJumps | kReels | kDashes | kLands)));
        const uint32_t attack = Ram32(b, at + kAttack) & 0x1FFFFF;
        p.attackOut = lands || (Ram8(b, at + kAttackOn) && attack && Ram8(b, attack + kAttackIn) == 0);
        p.frozen = stopped || (Ram8(b, at + kFreeze) != 0 && !lands);
        p.moveFrame = Ram16(b, at + kMoveFrame);
        p.x = Ram16(b, at + kScreenX);
        p.facingLeft = p.x > Ram16(b, At(1 - n) + kScreenX);
        p.health = Health(b, n);
        return p;
    }

    // What the game's own tests compare (0xABB24). A machine is spheres on its joints, some of them left out in some states (0xACA88). An attack
    // is one of a pool of 72, in the world already: a sphere, a sphere drawn out along a line, or an upright cylinder
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kRam = 0x3FFFFF, kPool = 0x15FA90, kPoolCount = 72, kPoolSize = 64, kCamera = 0x5DE08;
        constexpr uint32_t kModels = 0x119C28, kModelSize = 20, kModelBody = 12;           // (each side's: where its spheres are)
        constexpr uint32_t kSide = 0x194, kJoints = 0xBC, kMatrix = 0x64, kState = 0x1DC, kLeftOut = 0x2A1; // (a player's; a joint's matrix)
        constexpr float kFar = 544, kMiddleX = 256, kMiddleY = 120;
        struct Place {
            float v[3];
        };
        const auto placed = [&](uint32_t matrix, const Place &p) {
            Place to;
            for (uint32_t row = 0; row < 3; row++) {
                to.v[row] = static_cast<float>(static_cast<int32_t>(Ram32(b, matrix + 20 + 4 * row)));
                for (uint32_t i = 0; i < 3; i++) {
                    to.v[row] += static_cast<float>(Ram16(b, matrix + 6 * row + 2 * i)) * p.v[i] / 4096;
                }
            }
            return to;
        };
        const auto halves = [&](uint32_t at) {
            return Place{{static_cast<float>(Ram16(b, at)), static_cast<float>(Ram16(b, at + 2)), static_cast<float>(Ram16(b, at + 4))}};
        };
        // (the picture's lines are 8/5 as tall as its dots are wide: the camera has what is upright so much shorter)
        const float flat = std::hypot(static_cast<float>(Ram16(b, kCamera + 6)), static_cast<float>(Ram16(b, kCamera + 8)), static_cast<float>(Ram16(b, kCamera + 10))) / 4096;
        struct Seen {
            float x, y, scale; // (scale 0: behind the camera)
        };
        const auto seen = [&](const Place &p) {
            const Place at = placed(kCamera, p);
            const float scale = at.v[2] < 16 ? 0 : kFar / at.v[2];
            return Seen{kMiddleX + at.v[0] * scale, kMiddleY + at.v[1] * scale, scale};
        };
        const auto ball = [&](const Place &p, float size, HitBox::Kind kind) {
            const Seen s = seen(p);
            if (s.scale > 0 && size > 0) {
                const float wide = size * s.scale, tall = wide * flat;
                out.push_back({s.x - wide, s.y - tall, s.x + wide, s.y + tall, kind, true});
            }
        };
        for (int n = 0; n < 2; n++) {
            const uint32_t at = At(n);
            uint32_t sphere = Ram32(b, kModels + kModelSize * (Ram8(b, at + kSide) & 1u) + kModelBody);
            if (sphere >> 24 != 0x80) {
                continue;
            }
            sphere &= kRam;
            const uint8_t out1 = Ram8(b, at + kLeftOut) | ((Ram16(b, at + kState) & 3) != 1 ? 1 : 0);
            for (int left = Ram8(b, sphere) + 1; left > 0 && left <= 64;) {
                const uint32_t joint = Ram32(b, at + kJoints + 4u * Ram8(b, sphere + 1));
                for (int more = std::max<int>(Ram8(b, sphere + 2), 1); more > 0; more--, left--, sphere = (sphere + 12) & kRam) {
                    if (joint >> 24 == 0x80 && !(out1 & Ram8(b, sphere + 3))) {
                        ball(placed((joint & kRam) + kMatrix, halves(sphere + 4)), Ram16(b, sphere + 10), HitBox::Hurt);
                    }
                }
            }
        }
        for (uint32_t i = 0; i < kPoolCount; i++) {
            const uint32_t at = kPool + kPoolSize * i, kind = Ram32(b, at + 44);
            // (one that has hit cannot again for a while, or at all: it stays while that hit holds its machine still)
            const bool can = Ram8(b, at + 6) && !Ram8(b, at + 4), has = Ram8(b, at + 7) && Ram8(b, At(Ram8(b, at + 1) & 1) + kFreeze);
            if (!Ram8(b, at) || Ram8(b, at + 28) || Ram8(b, at + 30) || kind >> 24 != 0x80 || !(can || has)) {
                continue;
            }
            const Place from = halves(at + 48);
            const float size = Ram16(b, at + 54);
            const uint8_t shape = Ram8(b, (kind & kRam) + 2);
            if (shape == 0) {
                ball(from, size, HitBox::Strike);
            } else if (shape == 1) {
                const Place way = halves(at + 56);
                const float length = static_cast<float>(static_cast<uint16_t>(Ram16(b, at + 62))) / 1024;
                const Seen ends[2] = {seen(from), seen({{from.v[0] + way.v[0] * length, from.v[1] + way.v[1] * length, from.v[2] + way.v[2] * length}})};
                float round[16][2];
                for (int c = 0; c < 16; c++) {
                    const float turn = static_cast<float>(c / 2) * 3.14159265f / 4, wide = size * ends[c % 2].scale;
                    round[c][0] = ends[c % 2].x + std::cos(turn) * wide;
                    round[c][1] = ends[c % 2].y + std::sin(turn) * wide * flat;
                }
                if (ends[0].scale > 0 && ends[1].scale > 0) {
                    out.push_back(hitboxes::Outline(round, 16, HitBox::Strike));
                }
            } else if (shape == 2) {
                const Seen low = seen(from), high = seen({{from.v[0], from.v[1] - Ram16(b, at + 56), from.v[2]}});
                const float sides[4][2] = {{low.x - size * low.scale, low.y}, {low.x + size * low.scale, low.y},
                                           {high.x + size * high.scale, high.y}, {high.x - size * high.scale, high.y}};
                if (low.scale > 0 && high.scale > 0) {
                    out.push_back(hitboxes::Outline(sides, 4, HitBox::Strike));
                }
            }
        }
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            const uint8_t phase = Ram8(b, kPhase);
            if (Ram8(b, kIn) != 1 || Ram8(b, kChoosing) == 1 || (phase != 5 && phase != 6 && phase != 2)) {
                return Phase(b);
            }
            return phase == 6 && Health(b, 0) && Health(b, 1) && Ram8(b, kClock) ? P::Fighting : P::Round;
        };
        d.credits = [](const Board &b) { return std::min(Ram8(b, kCredits) + 0, Ram8(b, kCoins) / 2); };
        d.chosen = [](const Board &b, int n) { return Ram8(b, n ? kStageChosen : kChosen) != 0; };
        d.secondIn = 80; // (the screen opens first)
        d.bothIn = 120;
        d.player = Player;
        d.step = [](const Board &b) { return Ram32(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, kIn) == 1 << n ? 1 : 0; };
        d.people = [](const Board &b) { return Ram8(b, kIn) == 3; };
        d.person = [](Board &b, int n) { b.Ram()[kSteered + static_cast<uint32_t>(n)] = 0; };
        d.roundsAlways = true; // (one round, and its winner is whoever is still in after it)
        d.healthFull = kDamageFull;
        d.healthLeast = 60;
        d.setHealth = [](Board &b, int n, int health) {
            const uint32_t at = kDamage + static_cast<uint32_t>(n);
            b.Ram()[at] = static_cast<uint8_t>(kDamageFull - health);
            b.Ram()[at + 2] = 0;
        };
        d.setClock = [](Board &b, int seconds) { b.Ram()[kClock] = static_cast<uint8_t>(seconds); };
        d.clockFull = 90;
        d.restore = [](Board &b, int n) { b.Ram()[kArmor + static_cast<uint32_t>(n)] = kArmorFull; };
        d.fillGauge = [](Board &b, int n) { b.Ram()[kLevel + static_cast<uint32_t>(n)] = kLevelMost; };
        d.gaugeName = "special gauge";
        d.setX = [](Board &b, int n, int x) {
            const uint32_t v = static_cast<uint32_t>(x) << 16;
            std::memcpy(&b.Ram()[At(n) + kX], &v, 4);
        };
        d.corners = false;
        d.startX[0] = -2612;
        d.startX[1] = 2612;
        d.closeApart = 900;
        d.farApart = 8000;
        d.guardButton = kInButton4;
        const char *const names[6] = {"A", "B", "J", "G", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = HitBoxes;
        d.fights = [](const Board &b) { return !Ram8(b, kChoosing) && Ram8(b, kPhase) == 6 && Health(b, 0) && Health(b, 1) && Ram8(b, kClock); };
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
