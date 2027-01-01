// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Rival Schools: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it (tools/probe).
#include "../../../runtime/fight/training.h"

#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0x8EBC2; // (two bytes) the rounds each has won
    constexpr uint32_t kPeople = 0x1F6302; // the players in: a bit each
    constexpr uint32_t kControls = 0x1F6301; // whose controls are read: a bit each
    constexpr uint32_t kComputer = 0x8ED08, kComputerNext = 0x84; // a byte each: 1 the computer steers it, 0 a person
    constexpr uint32_t kRound = 0x1F6480;    // a fight's part: 1 and 2 before it, 3 the round begins, 4 the fighting, 5 it is over
    constexpr uint32_t kWhere = 0x1F6482;    // with no part yet, 2: the choice of characters
    constexpr uint32_t kChoice = 0x1F6400, kChoiceSize = 0x40; // each player's: 1 once both its characters are chosen
    constexpr uint32_t kCredits = 0x1F67C8;
    constexpr uint32_t kSteps = 0x1F60E0;    // changes with each step
    constexpr uint32_t kClock = 0x8EBD4;     // seconds left
    constexpr uint32_t kGuards = 0x8E7EA;    // 16 bits, only used by the code Guard changes: not 0, player 2 guards
    constexpr uint32_t kPlayer1 = 0x8EE10, kPlayerSize = 0x400;
    // A player's record
    constexpr uint32_t kDoing = 0x4;    // free, acting, on the way up, reeling, caught...
    constexpr uint32_t kHeading = 0x4A; // 16 bits, 4096 a turn: 0 looks to the right
    constexpr uint32_t kX = 0x50;       // 16 bits of fraction, from the middle between the players
    constexpr uint32_t kToOther = 0x216; // 16 bits: the heading the other is at, as of the frame before
    constexpr uint32_t kMotion = 0x134; // 16 bits
    constexpr uint32_t kHealth = 0x142; // 16 bits: 200 full
    constexpr uint32_t kStance = 0x168; // 0 stands, 1 crouches, 2 in the air, 3 down
    constexpr uint32_t kTurned = 0x175; // 1: on the right of the picture
    constexpr uint32_t kFlags = 0x178;
    constexpr uint32_t kFreeze = 0x24F;   // the frames a hit stops it for
    constexpr uint32_t kAttack = 0x326;   // 1 an attack begins, 2 it can hit
    constexpr uint32_t kContact = 0x327;  // 1 on the frame a hit lands
    constexpr uint32_t kVigor = 0x358;    // 16 bits: 256 a level, nine
    enum Doing : uint8_t { kFree = 0, kActs = 1, kGetsUp = 2, kReels = 7, kCaught = 11 };
    enum Flags : uint32_t { kAttacks = 0x1, kThrows = 0x20, kGuarded = 0x800, kRecovers = 0x400000 };
    constexpr uint16_t kLands = 0x6E;

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at];
    }
    uint16_t Ram16(const Board &b, uint32_t at) {
        return static_cast<uint16_t>(b.Ram()[at] | b.Ram()[at + 1] << 8);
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
        const uint8_t part = Ram8(b, kRound);
        return part == 4 ? P::Fighting : part ? P::Round : Ram8(b, kWhere) == 2 ? P::Choosing : P::Elsewhere;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n), flags = Ram32(b, at + kFlags);
        const uint8_t doing = Ram8(b, at + kDoing), stance = Ram8(b, at + kStance);
        const bool attacks = (flags & (kAttacks | kThrows | kRecovers)) != 0, contact = Ram8(b, at + kContact) != 0;
        fight::Player p;
        p.control = doing == kCaught                    ? fight::Player::Held :
                    doing == kReels && (flags & kGuarded) ? fight::Player::Guarding :
                    doing == kReels || doing == kGetsUp ? fight::Player::Hit :
                                                          fight::Player::Own;
        // (walking, running and crouching are "acting" too, and can become anything)
        p.airborne = doing == kActs && !attacks && (stance == 2 || Ram16(b, at + kMotion) == kLands);
        p.canAct = doing == kFree || (doing == kActs && !attacks && !p.airborne);
        p.attackOut = doing == kActs && (Ram8(b, at + kAttack) == 2 || contact);
        p.frozen = Ram8(b, at + kFreeze) != 0 && !contact;
        // (the stage turns under the players: only which side of the picture each is on means anything)
        p.facingLeft = (Ram8(b, at + kTurned) & 1) != 0;
        p.x = p.facingLeft ? 1 : 0;
        p.health = Ram16(b, at + kHealth);
        return p;
    }

    // Where a hit is judged the game has a dummy of its own, switched off: it guards at the height the attack needs, for a while
    // after a hit. Its test is changed to player 2 alone, for as long as kGuards says
    constexpr struct {
        uint32_t at, was, is;
    } kPatches[] = {{0x4F3EC, 0x30420004, 0x3C028009},  // v0 = player 2's record
                    {0x4F3F0, 0x10400031, 0x2442F210},
                    {0x4F3F8, 0x3C028009, 0x1482002F},  // bne a0, v0 (the player hit is not that one): the usual way
                    {0x4F3FC, 0x9042EBE2, 0x00000000},
                    {0x4F404, 0x1040002C, 0x08013D0D},  // j: to the look at kGuards
                    {0x4F450, 0x10400017, 0x10400019}}; // beq (it is 0): the usual way
    void Guard(Board &b, bool on, bool session) {
        for (const auto &patch : kPatches) {
            const uint32_t now = Ram32(b, patch.at);
            if (now != patch.was && now != patch.is) {
                return; // (not the program expected there: left alone)
            }
        }
        for (const auto &patch : kPatches) {
            SetRam32(b, patch.at, session ? patch.is : patch.was);
        }
        const uint8_t doing = Ram8(b, At(1) + kDoing);
        const bool able = doing == kFree || doing == kReels || (doing == kActs && !(Ram32(b, At(1) + kFlags) & (kAttacks | kThrows | kRecovers)));
        SetRam16(b, kGuards, on && able ? 2 : 0);
    }

    // What the game's own tests compare: upright cylinders, by how far apart their middles are across the ground and in height. A fighter has eight,
    // all of its character's one size, each about a joint; an attack has up to two, from its character's lists; a projectile too
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kRam = 0x1FFFFF, kJoints = 0x80, kJointAt = 0x74;        // (each joint's object; its place in the world)
        constexpr uint32_t kSizes = 0x32C, kStrikes = 8, kBody = 12;                // (the character's: lists for its attacks, and its body's size)
        constexpr uint32_t kStrikeJoint = 0x236, kStrikeSize = 0x237;               // (four bits each of its two)
        constexpr uint32_t kCannotBeHit = 0x350, kPartsOff = 0x364, kHasHit = 0x40000;
        constexpr uint32_t kBodyJoints = 0x37F9C, kPartsLists = 0x37FBC, kProjectiles = 0x8EBB8, kCamera = 0x1F6220;
        constexpr float kFar = 768, kMiddleX = 256, kMiddleY = 240, kTall = 1.25f; // (the camera has what is upright so much higher)
        const auto word = [&](uint32_t at) { return Ram32(b, at & kRam); };
        const auto half = [&](uint32_t at) { return static_cast<float>(static_cast<int16_t>(Ram16(b, at & kRam))); };
        const auto whole = [&](uint32_t at) { return static_cast<float>(static_cast<int32_t>(word(at))); };
        const auto show = [&](const float (&at)[3], uint32_t size, HitBox::Kind kind) {
            float seen[3];
            for (uint32_t row = 0; row < 3; row++) {
                seen[row] = whole(kCamera + 20 + 4 * row);
                for (uint32_t i = 0; i < 3; i++) {
                    seen[row] += half(kCamera + 6 * row + 2 * i) * at[i] / 4096;
                }
            }
            const float wide = half(size), up = half(size + 2) * kTall, down = half(size + 4) * kTall;
            if (seen[2] >= 1 && wide > 0) {
                const float scale = kFar / seen[2];
                out.push_back({kMiddleX + (seen[0] - wide) * scale, kMiddleY + (seen[1] - up) * scale, kMiddleX + (seen[0] + wide) * scale,
                               kMiddleY + (seen[1] + down) * scale, kind});
            }
        };
        const auto joint = [&](uint32_t player, uint32_t which, uint32_t size, HitBox::Kind kind) {
            if (const uint32_t object = word(player + kJoints + 4 * which); object >> 24 == 0x80) {
                show({whole(object + kJointAt), whole(object + kJointAt + 4), whole(object + kJointAt + 8)}, size, kind);
            }
        };
        for (int n = 0; n < 2; n++) {
            const uint32_t player = At(n), sizes = word(player + kSizes), flags = word(player + kFlags);
            if (sizes >> 24 != 0x80) {
                continue;
            }
            const uint32_t off = word(kPartsLists + 4u * Ram8(b, player + kPartsOff));
            for (uint32_t i = 0; i < 8 && !Ram16(b, player + kCannotBeHit) && off >> 24 == 0x80; i++) {
                if (!Ram8(b, (off & kRam) + i)) {
                    joint(player, Ram8(b, kBodyJoints + i), word(sizes + kBody), HitBox::Hurt);
                }
            }
            // (one that has hit is over for the game at once, and many hit on their first frame: it stays while that hit holds the two still)
            const bool can = Ram8(b, player + kAttack) == 2 && !(flags & kHasHit);
            const bool has = Ram8(b, player + kDoing) == kActs && (flags & kAttacks) && (Ram8(b, player + kContact) || Ram8(b, player + kFreeze));
            for (uint32_t i = 0; i < 2 && (can || has); i++) {
                const uint32_t which = Ram8(b, player + kStrikeJoint) >> 4 * i & 15, size = Ram8(b, player + kStrikeSize) >> 4 * i & 15;
                if (which != 15) {
                    joint(player, which, word(word(sizes + kStrikes) + 4 * which) + 8 * size, HitBox::Strike);
                }
            }
        }
        uint32_t at = word(kProjectiles);
        for (int n = 0; n < 32 && at >> 24 == 0x80; n++, at = word(at + 16)) {
            const uint32_t shot = at & kRam, sizes = word(At(Ram8(b, shot + 114) & 1) + kSizes);
            for (uint32_t i = 0; i < 2 && Ram8(b, shot) && Ram8(b, shot + 108) == 2 && !Ram8(b, shot + 109) && sizes >> 24 == 0x80; i++) {
                const uint32_t which = Ram8(b, shot + 98) >> 4 * i & 15, size = Ram8(b, shot + 99) >> 4 * i & 15;
                if (which != 15) {
                    show({half(shot + 54), half(shot + 58), half(shot + 62)}, word(word(sizes + kStrikes) + 4 * (which + 16)) + 8 * size, HitBox::Strike);
                }
            }
        }
    }

    Game Make() {
        Game game;
        fight::Description d;
        d.phase = Phase;
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = [](const Board &b, int n) { return Ram8(b, kChoice + static_cast<uint32_t>(n) * kChoiceSize) == 1; };
        d.secondIn = 80; // (the screen opens first)
        d.bothIn = 130;
        d.player = Player;
        d.step = [](const Board &b) { return Ram32(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, kWon + static_cast<uint32_t>(n)); };
        d.people = [](const Board &b) { return Ram8(b, kPeople) == 3; };
        d.person = [](Board &b, int n) {
            b.Ram()[kComputer + static_cast<uint32_t>(n) * kComputerNext] = 0;
            b.Ram()[kControls] |= static_cast<uint8_t>(1 << n);
        };
        d.computer = [](Board &b, int n) {
            b.Ram()[kComputer + static_cast<uint32_t>(n) * kComputerNext] = 1;
            b.Ram()[kControls] &= static_cast<uint8_t>(~(1 << n));
        };
        d.healthFull = 200;
        d.healthLeast = 60;
        d.setHealth = [](Board &b, int n, int health) { SetRam16(b, At(n) + kHealth, health); };
        d.setClock = [](Board &b, int seconds) { b.Ram()[kClock] = static_cast<uint8_t>(seconds); };
        d.fillGauge = [](Board &b, int n) { SetRam16(b, At(n) + kVigor, 9 * 256); };
        d.gaugeName = "burning vigor gauge";
        // (turned to the middle as well: someone left with their back to the other is not on the other side for the game)
        d.setX = [](Board &b, int n, int x) {
            SetRam32(b, At(n) + kX, static_cast<uint32_t>(x) << 16);
            SetRam16(b, At(n) + kHeading, x > 0 ? 0x800 : 0);
            SetRam16(b, At(n) + kToOther, x > 0 ? 0x800 : 0); // (what a move begun on the first frame turns to)
        };
        d.corners = false;
        d.startX[0] = -1024;
        d.startX[1] = 1024;
        d.closeApart = 900;
        d.farApart = 5200;
        d.guard = Guard;
        // (a throw's own command)
        d.throwEscape = [](const Board &, int frame, uint32_t, uint32_t) { return frame < 4 ? static_cast<uint32_t>(kInButton1 | kInButton2) : 0u; };
        const char *const names[6] = {"LP", "HP", "LK", "HK", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = HitBoxes;
        // (not in the show, whose fights are pictures with no bars: these say the same in its titles)
        d.fights = [](const Board &b) { return Ram8(b, kPeople) != 0 && Phase(b) == fight::Description::Phase::Fighting; };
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
