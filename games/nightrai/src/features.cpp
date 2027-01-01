// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Night Raid: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>
#include <iterator>

namespace mare {

namespace {
    using practice::Change;
    using practice::Get;
    using practice::Keep;
    using practice::Put;

    // The players' records: bombs and the ships left
    enum : uint32_t { kPlayer = 0x2F2A68, kEach = 0x18, kBombs = 0x44, kShips = 0x4C };
    constexpr uint32_t kScene = 0x2F2B04; // 6 a person's game; 5 the attract show's, 3 and 8 screens

    bool Playing(const Board &b) {
        return Get(b, kScene, 4) == 6;
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t at : {kPlayer + 0u, kPlayer + kEach}) {
            if (Get(b, at + kShips, 4)) {
                what(at);
            }
        }
    }
    // As the game's scene is begun its stage is read from a word (lhu a2): a number is put there instead, 0 the first
    void StartStage(Board &b, int stage) {
        const practice::Patch first[] = {{0x529F0, 0x9786089C, 0x24060000 | static_cast<uint32_t>(stage > 1 ? stage - 1 : 0), 0xFFFF0000}};
        Change(b, first, stage > 1 && Get(b, kScene, 4) != 6);
    }
    // The branch past the hit, taken always
    void OutOfHarm(Board &b, int on) {
        const practice::Patch hit[] = {{0x45E08, 0x105400B2, 0x100000B2}};
        Change(b, hit, on && Playing(b));
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Keep(b.Ram()[at + kShips], 2); });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Put(b, at + kBombs, std::max(Get(b, at + kBombs, 4), 2u), 4); });
    }

    // What can hit what: what hurts and the ships' shots are points, put into a grid of the game's own; a ship asks the grid for those
    // in its rectangle. It does so every second frame, and empties the grid for the frame between: there the last are given again.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kGrid = 0x9A88C, kField = 0x1A8, kInField = 0x2C, kShipSort = 0x80014464, kCore = 0x158, kRam = 0x3FFFFF, kRow = 256;
        static std::vector<HitBox> last;
        static uint64_t lastFrame = 0;
        const auto pixel = [&](uint32_t at) { return static_cast<float>(static_cast<int32_t>(Get(b, at, 4))) / 4096.0f; };
        std::vector<HitBox> points;
        for (uint32_t i = 0; i < kRow; i++) {
            uint32_t at = Get(b, kGrid + 4 * i, 4);
            for (int n = 0; n < 512 && at >> 24 == 0x80; n++, at = Get(b, at & kRam, 4)) {
                const uint32_t point = Get(b, (at & kRam) + 4, 4) & kRam, kind = Get(b, point + 4, 2);
                if (kind <= 2) { // (5 to 7: things to be picked up)
                    const float x = pixel(point + 8), y = pixel(point + 12);
                    points.push_back({x - 1, y - 1, x + 1, y + 1, kind ? HitBox::Shot : HitBox::Bullet});
                }
            }
        }
        if (!points.empty() || lastFrame + 1 != b.frame) {
            last = points;
            lastFrame = b.frame;
        }
        out.insert(out.end(), last.begin(), last.end());
        // (the CPU's own memory says where the field's record is, and that where the two ships' are)
        uint32_t field = 0;
        for (uint32_t i = 0; i < 4; i++) {
            field |= static_cast<uint32_t>(b.Scratch()[kField + i]) << (8 * i);
        }
        for (uint32_t i = 0; i < 2 && field >> 24 == 0x80; i++) {
            const uint32_t ship = Get(b, (field & kRam) + kInField + 4 * i, 4);
            if (ship >> 24 == 0x80 && Get(b, ship & kRam, 4) == kShipSort) {
                const uint32_t core = (ship & kRam) + kCore;
                const float x = pixel(core), y = pixel(core + 4);
                out.push_back({x, y, x + pixel(core + 8), y + pixel(core + 12), HitBox::Ship});
            }
        }
        // The enemies: a ring of objects, one of the program's lists of them. Each asks the grid for the ships' shots in its rectangle, from a
        // routine named in the table of its class: that says where in the object the rectangle is. Too deep in the picture none can be
        // hit. A ship asks for points only, so these never touch it.
        constexpr uint32_t kRings = 0xB0C6C, kEnemies = 7 * 4, kNext = 4, kAsks = 0x24, kDepth = 0x84, kFieldDepth = 0x48;
        constexpr uint32_t kUsual[] = {0x800392FC, 0x80068924, 0x8006B014, 0x8006D57C, 0x800723E4, 0x800754CC, 0x80079968}, kOther = 0x8003A26C;
        const auto number = [&](uint32_t at) { return static_cast<int32_t>(Get(b, at, 4)); };
        const uint32_t rings = Get(b, kRings, 4), ring = rings >> 24 == 0x80 ? Get(b, (rings & kRam) + kEnemies, 4) : 0;
        if (ring >> 24 != 0x80 || field >> 24 != 0x80) {
            return;
        }
        uint32_t at = Get(b, (ring & kRam) + kNext, 4);
        for (int n = 0; n < 256 && at != ring && at >> 24 == 0x80; n++, at = Get(b, (at & kRam) + kNext, 4)) {
            const uint32_t enemy = at & kRam, asks = Get(b, (Get(b, enemy, 4) & kRam) + kAsks, 4);
            uint32_t box = 0;
            if (std::find(std::begin(kUsual), std::end(kUsual), asks) != std::end(kUsual)) {
                const bool gone = number(enemy + 0x150) < 0 && number(enemy + 0x158) <= 0;
                if (!gone && Get(b, enemy + 0x170, 4) && number(enemy + kDepth) - number((field & kRam) + kFieldDepth) < 1500) {
                    box = enemy + 0x174;
                }
            } else if (asks == kOther && !(number(enemy + 0x158) < 0 && number(enemy + 0x15C) <= 0)) {
                box = enemy + 0x160;
            }
            if (box) {
                const float x = pixel(box), y = pixel(box + 4);
                out.push_back({x, y, x + pixel(box + 8), y + pixel(box + 12), HitBox::Ground});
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
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm,
             {}, true},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "There are always two left.", EndlessBombs},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Ground | 1u << HitBox::Shot;
        d.pictureLag = 1;
        practice::AddPractice(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
