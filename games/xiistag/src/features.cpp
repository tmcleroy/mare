// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// XII Stag: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Change;
    using practice::Get;
    using practice::Put;

    // The players' records: the ships left (0xFFFF: not in the game) and bombs; and their ships, with the moments out of harm
    enum : uint32_t { kPlayer = 0x184020, kEach = 0x28, kShips = 4, kBombs = 0x1C, kShip = 0x14FD98, kEachShip = 0x1AC, kSafe = 0x136 };
    constexpr uint32_t kStep = 0x184098; // 0 the attract show, 1 the choice of pilot, 2 on: the game's checkpoints

    bool Playing(const Board &b) {
        return Get(b, kStep, 4) >= 2 && (Get(b, kPlayer + kShips, 2) != 0xFFFF || Get(b, kPlayer + kEach + kShips, 2) != 0xFFFF);
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t n = 0; n < 2; n++) {
            if (Get(b, kPlayer + n * kEach + kShips, 2) != 0xFFFF) {
                what(kPlayer + n * kEach, kShip + n * kEachShip);
            }
        }
    }
    // Each stage is a routine of the program's, and a new game starts the first one's, by its address in two places (lui, addiu)
    constexpr uint32_t kStages[] = {0x8005FC1C, 0x80079238, 0x8007E394, 0x8006FD94, 0x80085618, 0x80088DF0};
    void StartStage(Board &b, int stage) {
        const uint32_t routine = kStages[stage > 1 ? stage - 1 : 0];
        const uint32_t high = 0x3C040000 | ((routine + 0x8000) >> 16), low = 0x24840000 | (routine & 0xFFFF);
        const practice::Patch first[] = {
            {0x2C204, 0x3C048006, high, 0xFFFF0000}, {0x2C20C, 0x2484FC1C, low, 0xFFFF0000},
            {0x2C380, 0x3C048006, high, 0xFFFF0000}, {0x2C388, 0x2484FC1C, low, 0xFFFF0000}};
        Change(b, first, stage > 1);
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t, uint32_t ship) { Put(b, ship + kSafe, 2, 2); });
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t at, uint32_t) { Put(b, at + kShips, std::max(Get(b, at + kShips, 2), 1u), 2); });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t at, uint32_t) { Put(b, at + kBombs, std::max(Get(b, at + kBombs, 2), 2u), 2); });
    }
    // The shot is as strong as there are sorts of thing picked up, of ten (a word each), and no stronger than with five
    void FullPower(Board &b, int) {
        constexpr uint32_t kFirst = 8, kLast = 0x1A;
        EachPlayer(b, [&](uint32_t at, uint32_t) {
            int have = 0;
            for (uint32_t i = kFirst; i <= kLast; i += 2) {
                have += Get(b, at + i, 2) != 0;
            }
            for (uint32_t i = kLast; i >= kFirst && have < 5; i -= 2) {
                if (!Get(b, at + i, 2)) {
                    Put(b, at + i, 1, 2);
                    have++;
                }
            }
        });
    }

    // What can hit what: the ship is a point, and everything else has rectangles about its own place: a bullet or a shot one, an
    // enemy as many as its list says. The field is wider than the picture, which follows the ship across it.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kEnemies = 0x14FD98, kBullets = 0x15B220, kShots = 0x168900, kOne = 0x1AC, kAcross = 0xC4C4A;
        constexpr uint32_t kFlags = 8, kX = 0x15E, kY = 0x162, kBoxes = 0x1A0;
        const auto half = [&](uint32_t at) { return static_cast<int>(static_cast<int16_t>(Get(b, at, 2))); };
        const int across = half(kAcross);
        // (the board's own picture lies on its side: its x is the upright picture's y from the foot)
        const auto add = [&](HitBox::Kind kind, int x0, int y0, int x1, int y1) {
            out.push_back({320.0f - static_cast<float>(y1 + 1), static_cast<float>(x0 - across), 320.0f - static_cast<float>(y0),
                           static_cast<float>(x1 + 1 - across), kind});
        };
        const auto each = [&](HitBox::Kind kind, uint32_t first, int count, uint32_t wanted, uint32_t orWanted) {
            for (int i = 0; i < count; i++) {
                const uint32_t at = first + kOne * static_cast<uint32_t>(i), flags = Get(b, at + kFlags, 4), list = Get(b, at + kBoxes, 4);
                if (!Get(b, at, 2) || ((flags & wanted) != wanted && (flags & orWanted) != orWanted) || list >> 24 != 0x80) {
                    continue;
                }
                const uint32_t boxes = list & 0x3FFFFF;
                const int x = half(at + kX), y = half(at + kY), n = kind == HitBox::Body ? std::min(half(boxes), 32) : 1;
                for (int k = 0; k < n; k++) {
                    const uint32_t box = boxes + 2 + 8 * static_cast<uint32_t>(k);
                    add(kind, x + half(box), y + half(box + 4), x + half(box + 2), y + half(box + 6));
                }
            }
        };
        each(HitBox::Body, kEnemies, 96, 0x28000001, 0x30000001);
        each(HitBox::Shot, kShots, 74, 1, 1);
        each(HitBox::Bullet, kBullets, 128, 0x40000001, 0x40000001);
        for (uint32_t ship : {kShip + 0u, kShip + kEachShip}) {
            if (Get(b, ship, 2)) {
                add(HitBox::Ship, half(ship + kX), half(ship + kY), half(ship + kX), half(ship + kY));
            }
        }
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game begins at the stage chosen. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "There are always two left.", EndlessBombs},
            {"full_power", "Full power", "The shot is always at its strongest.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body | 1u << HitBox::Shot;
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
