// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// RayCrisis: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>
#include <iterator>

namespace mare {

namespace {
    using practice::Change;
    using practice::Get;
    using practice::Keep;
    using practice::Put;

    // The players' ships: the first word is the routine that flies it (0: none); the special attack's gauge, the ships left, and
    // the shot's and the laser's power
    enum : uint32_t { kPlayer = 0x1E66F0, kEach = 0x22258, kSpecial = 0xCA6, kShips = 0x2A93, kShot = 0x2A98, kLaser = 0x2A9C };
    constexpr uint32_t kFirstStage = 0x1A64B4; // the stage a new game begins at: 0 on the board, for the first
    constexpr uint32_t kShow = 0x1A64B6;       // 1 while the attract show plays
    constexpr uint32_t kStage = 0x1A64CE;      // 1 the first

    bool Playing(const Board &b) {
        return !b.Ram()[kShow] && Get(b, kStage, 2) && (Get(b, kPlayer, 4) || Get(b, kPlayer + kEach, 4));
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t at : {kPlayer + 0u, kPlayer + kEach}) {
            if (Get(b, at, 4)) {
                what(at);
            }
        }
    }
    // (the stage's loading compares the two, so it is left as it is until the game is past that stage)
    void StartStage(Board &b, int stage) {
        const uint32_t set = Get(b, kFirstStage, 2);
        if (stage > 1 && !b.Ram()[kShow] && !Playing(b)) {
            Put(b, kFirstStage, static_cast<uint32_t>(stage), 2);
        } else if (set && (b.Ram()[kShow] || Get(b, kStage, 2) > set)) {
            Put(b, kFirstStage, 0, 2);
        }
    }
    // The branch past the hit, taken always
    void OutOfHarm(Board &b, int on) {
        const practice::Patch hit[] = {{0x86E38, 0x10400076, 0x10000076}};
        Change(b, hit, on && Playing(b));
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Keep(b.Ram()[at + kShips], 2); });
    }
    void FullSpecial(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Put(b, at + kSpecial, 16, 2); });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) {
            b.Ram()[at + kShot] = 6;
            b.Ram()[at + kLaser] = 8;
        });
    }

    // What can hit what, of the bullets: each is a point, and the ship a rectangle in the plane they fly in. A record says by the
    // routine that moves it what it is, and which of the game's two matrices, both in the CPU's own memory, takes it to the picture.
    // Lasers are tested by code of their own and are not shown.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kThere = 0x1B4740, kRecords = 0x1B4840, kRecord = 256, kMoved = 0x177F08, kLens = 176;
        constexpr uint32_t kRectangle = 0xC64, kCanBeHit = 0x2A91; // (in a player's record)
        constexpr uint32_t kBullets[] = {0x800C277C, 0x800C2F70, 0x800C4A28, 0x800C5768, 0x800C6554, 0x800C6EC0,
                                         0x800C73BC, 0x800C7B08, 0x800D4FC0, 0x800D51F0, 0x801170C4};
        const auto word = [&](uint32_t at) { return static_cast<int32_t>(Get(b, at, 4)); };
        const auto own = [&](uint32_t at, uint32_t bytes) {
            uint32_t v = 0;
            for (uint32_t i = 0; i < bytes; i++) {
                v |= static_cast<uint32_t>(b.Scratch()[at + i]) << (8 * i);
            }
            return bytes == 2 ? static_cast<int32_t>(static_cast<int16_t>(v)) : static_cast<int32_t>(v);
        };
        const auto show = [&](int32_t x, int32_t y, int32_t z, bool other, float &across, float &down) {
            const uint32_t matrix = other ? 0x40 : 0x20;
            const int32_t place[] = {x >> 5, y >> 5, z >> 5};
            float at[3];
            for (uint32_t row = 0; row < 3; row++) {
                at[row] = static_cast<float>(other ? word(kMoved + 20 + 4 * row) : own(matrix + 20 + 4 * row, 4));
                for (uint32_t i = 0; i < 3; i++) {
                    const int32_t from = place[i] + (other ? own(matrix + 20 + 4 * i, 4) : 0);
                    at[row] += static_cast<float>(own(matrix + 6 * row + 2 * i, 2)) * static_cast<float>(from) / 4096;
                }
            }
            across = 160 + at[0] * kLens / at[2];
            down = 120 + at[1] * kLens / at[2];
            return at[2] > 16; // (nearer than that the game draws nothing)
        };
        for (uint32_t i = 0; i < 256; i++) {
            const uint32_t at = kRecords + kRecord * i, there = Get(b, kThere + i, 1);
            float x, y;
            if (there && there < 128 && std::count(std::begin(kBullets), std::end(kBullets), Get(b, at, 4)) &&
                show(word(at + 0x10), word(at + 0x14), word(at + 0x18), Get(b, at + 0x93, 1) & 1, x, y)) {
                out.push_back({x - 1, y - 1, x + 1, y + 1, HitBox::Bullet});
            }
        }
        const auto rectangle = [&](int32_t left, int32_t right, int32_t top, int32_t bottom, HitBox::Kind kind) { // (in the plane the ships fly in)
            HitBox box{1e9f, 1e9f, -1e9f, -1e9f, kind};
            for (uint32_t corner = 0; corner < 4; corner++) {
                float x, y;
                if (!show(corner & 1 ? right : left, corner & 2 ? bottom : top, 0, false, x, y)) {
                    return;
                }
                box.x0 = std::min(box.x0, x), box.x1 = std::max(box.x1, x);
                box.y0 = std::min(box.y0, y), box.y1 = std::max(box.y1, y);
            }
            out.push_back(box);
        };
        for (const uint32_t player : {kPlayer + 0u, kPlayer + kEach}) {
            if (!Get(b, player, 4) || !Get(b, player + kCanBeHit, 1)) {
                continue;
            }
            const int32_t right = word(player + kRectangle), bottom = word(player + kRectangle + 4);
            const int32_t left = right - word(player + kRectangle + 8), top = bottom - word(player + kRectangle + 12);
            rectangle(left, right, top, bottom, HitBox::Ship);
        }
        // What of the enemies can be hit or flown into is put in a list anew each frame, in seven sorts: a box, a circle, and five made of the
        // object's own surfaces (most of the last stage's), which are not shown
        constexpr uint32_t kList = 0x1E4970, kListSize = 0x800, kListEnd = 0x1E5174, kRam = 0x3FFFFF, kNotShot = 0x20, kNotTouched = 0x40;
        constexpr uint32_t kSizes[] = {4, 24, 4, 16, 4, 4, 4}; // (of each sort in the list)
        const uint32_t end = Get(b, kListEnd, 4) & kRam;
        for (uint32_t at = kList; at < end && end <= kList + kListSize;) {
            const uint32_t what = Get(b, at, 4) & kRam, sort = Get(b, what, 1), flags = Get(b, what + 1, 1);
            if (!what || sort >= std::size(kSizes)) {
                break;
            }
            at += kSizes[sort];
            if (sort > 1 || (flags & kNotShot && flags & kNotTouched)) {
                continue;
            }
            int32_t left = word(what + 8), top = word(what + 12), right = left + word(what + 20), bottom = top + word(what + 24);
            if (sort == 1) {
                const uint32_t middle = Get(b, what + 8, 4) & kRam;
                const int32_t radius = word(what + 12);
                left = word(middle) - radius, right = word(middle) + radius, top = word(middle + 4) - radius, bottom = word(middle + 4) + radius;
            }
            const size_t was = out.size();
            rectangle(left, right, top, bottom, flags & kNotTouched ? HitBox::Ground : HitBox::Body);
            if (sort == 1 && out.size() > was) {
                out.back().round = true;
            }
        }
        // The players' shots
        constexpr uint32_t kShots = 0x10C44, kShotRecords = 0x10C78, kShotRecord = 0x11C, kMostShots = 50; // (in a player's record)
        for (const uint32_t player : {kPlayer + 0u, kPlayer + kEach}) {
            for (uint32_t i = 0; i < kMostShots && Get(b, player, 4); i++) {
                const uint32_t shot = player + kShotRecords + kShotRecord * i, there = Get(b, player + kShots + i, 1);
                if (there && there < 128 && !Get(b, shot + 48, 1) && !(Get(b, shot + 49, 1) & 3)) {
                    const int32_t right = word(shot + 68), bottom = word(shot + 52);
                    rectangle(right - word(shot + 64), right, bottom - word(shot + 56), bottom, HitBox::Shot);
                }
            }
        }
    }

    Game Make() {
        Game game;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game begins at the stage chosen. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm,
             {}, true},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"full_gauge", "Special attack ready", "The special attack's gauge is always full.", FullSpecial},
            {"full_power", "Full power", "The shot and the laser are always at their strongest.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body | 1u << HitBox::Ground | 1u << HitBox::Shot;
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
