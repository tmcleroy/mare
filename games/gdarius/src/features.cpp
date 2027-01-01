// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// G-Darius: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace mare {

namespace {
    using practice::Get;

    // The players' records: the ships left (just before it what the ship is doing: 0, not in the game), frames out of harm; and
    // what each has collected
    enum : uint32_t { kPlayer = 0x15924E, kEach = 0x70C, kSafe = 4, kShot = 0x53B, kBomb = 0x56B, kArm = 0x58B, kArmLeft = 0x58C, kBalls = 0x58D };
    constexpr uint32_t kInPlay = 0x101804; // 1 from a person's Start to the end of their game

    bool Playing(const Board &b) {
        return Get(b, kInPlay, 4) != 0;
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t n = 0; n < 2; n++) {
            if (b.Ram()[kPlayer + n * kEach - 1]) {
                what(kPlayer + n * kEach);
            }
        }
    }
    // Where a game is made ready (a coin is in) its zone and how far on that is (1 to 5) are both set to 1, from one register:
    // set to the zone chosen instead, as the game's own hidden choice of zone does
    void StartZone(Board &b, int zone) {
        static constexpr uint8_t kDepth[] = {1, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5};
        const practice::Patch patches[] = {
            {0x70E18, 0x8C42193C, 0x8C42193C},                                                       // lw v0 (the record)
            {0x70E1C, 0x00000000, 0x24110000u | static_cast<uint32_t>(zone), 0xFFFF0000},            // li s1, zone
            {0x70E20, 0xAC510038, 0xAC510038},                                                       // sw s1 (the zone)
            {0x70E24, 0xAC51003C, 0x24110000u | static_cast<uint32_t>(kDepth[zone]), 0xFFFF0000},    // li s1, how far on
            {0x70E28, 0xAC400040, 0xAC51003C},                                                       // sw s1
            {0x70E30, 0x00000000, 0xAC400040}};                                                      // sw zero (it was above)
        practice::Change(b, patches, zone > 0);
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { b.Ram()[at + kSafe] = 2; });
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { b.Ram()[at] = std::max<uint8_t>(b.Ram()[at], 1); });
    }
    void EndlessBalls(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { b.Ram()[at + kBalls] = std::max<uint8_t>(b.Ram()[at + kBalls], 3); });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) {
            b.Ram()[at + kShot] = 6;
            b.Ram()[at + kBomb] = 3;
        });
    }

    // What can hit what. All that can has the same record: a word that says whether it is there (its bit 3: not to be hit), how many
    // spheres it is made of, and each sphere's place before the camera and its radius. The ground's are boxes. Two touch if they do
    // in depth too: what is too near or too far to touch a ship is left out.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kShip = 0x1590E0, kEnemies = 0x17FDB0, kEnemy = 556, kBullets = 0x14CAC0, kBullet = 396;
        constexpr uint32_t kGround = 0x15B898, kPiece = 348, kStage = 0x101834, kRam = 0x3FFFFF;
        constexpr uint32_t kCount = 0x86, kSpheres = 0x8C, kSphere = 12;
        const auto word = [&](uint32_t at) { return static_cast<float>(static_cast<int16_t>(Get(b, at, 2))); };
        const uint32_t player = Get(b, kShip, 4) ? kShip : kShip + kEach; // (both fly at one depth)
        const float depth = word(player + kSpheres + 8), reach = word(player + kSpheres + 4);
        const auto add = [&](HitBox::Kind kind, uint32_t record, bool ground) {
            const uint32_t there = Get(b, record, 4);
            const uint32_t count = there && !(there & 8) ? std::min(Get(b, record + kCount, 2), 32u) : 0;
            for (uint32_t i = 0; i < count; i++) {
                const uint32_t at = record + kSpheres + kSphere * i;
                const float wide = word(at + 4), high = ground ? word(at + 6) : wide, z = word(at + 8);
                if (wide <= 0 || z <= 0 || (!ground && std::abs(z - depth) > wide + reach)) {
                    continue;
                }
                const float scale = 256.0f / z, x = 160 + word(at) * scale, y = 119.5f + word(at + 2) * scale;
                HitBox box{x - wide * scale, y - high * scale, x + wide * scale, y + high * scale, kind};
                box.round = !ground;
                out.push_back(box);
            }
        };
        if (const uint32_t stage = Get(b, kStage, 4); stage >> 24 == 0x80) {
            if (const uint32_t range = Get(b, (stage & kRam) + 204, 4); range >> 24 == 0x80) {
                const uint32_t first = Get(b, (range & kRam) + 2, 2), last = Get(b, (range & kRam) + 4, 2);
                for (uint32_t i = first; i <= last && i < first + 64 && kGround + kPiece * (i + 1) < kRam; i++) {
                    add(HitBox::Body, kGround + kPiece * i, true);
                }
            }
        }
        for (uint32_t i = 0; i < 40; i++) {
            const uint32_t enemy = kEnemies + 48 * i, parts = Get(b, enemy + 8, 4);
            const uint32_t count = Get(b, enemy, 2) && parts >> 24 == 0x80 ? std::min(Get(b, enemy + 12, 2), 32u) : 0;
            for (uint32_t part = 0; part < count; part++) {
                add(HitBox::Body, (parts & kRam) + kEnemy * part, false);
            }
        }
        for (uint32_t i = 0; i < 128; i++) {
            add(HitBox::Bullet, kBullets + kBullet * i, false);
        }
        add(HitBox::Ship, kShip, false);
        add(HitBox::Ship, kShip + kEach, false);
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at zone", "A new game begins at the zone chosen. For the next coin put in. Off: Alpha, as the board.", StartZone,
             {"Off", "Alpha", "Beta", "Gamma", "Delta", "Epsilon", "Zeta", "Eta", "Theta", "Iota", "Kappa", "Lambda", "Mu", "Nu", "Xi", "Omicron"},
             true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Capture balls stay", "There are always three left.", EndlessBalls},
            {"full_power", "Full power", "The shot and the bombs are always at their strongest, whichever they are.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body;
        d.pictureLag = 2;
        practice::AddPractice(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
