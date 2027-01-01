// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// RayStorm: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Get;
    using practice::Keep;
    using practice::Put;

    // The players' records: the ships left, the shot's and the laser's power, the special attack's gauge; and one more
    // record each, whose first word says whether the ship can be hit
    enum : uint32_t { kPlayer = 0x213BE0, kEach = 0x2460, kShot = 2, kLaser = 0x16, kSpecial = 0x2F, kSafe = 0x23BC };
    constexpr uint32_t kInPlay = 0x1D01B0;     // 1 once a person has begun a game (their ships gone, it stays)
    constexpr uint32_t kStep = 0x1D02C0;       // 3 as a stage begins, once the stage below has been read
    constexpr uint32_t kScreen = 0x1D02E0;     // 1 a stage, 2 a screen
    constexpr uint32_t kScene = 0x1D0218, kChoosing = 0x8021AEA4; // what draws it, and that of the choice of ships
    constexpr uint32_t kFirstStage = 0x1D019C; // the stage a new game begins at: 0 on the board, for the first

    bool Playing(const Board &b) {
        return Get(b, kInPlay, 2) && Get(b, kScreen, 2) == 1 && (b.Ram()[kPlayer] || b.Ram()[kPlayer + kEach]);
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t n = 0; n < 2; n++) {
            if (b.Ram()[kPlayer + n * kEach]) {
                what(kPlayer + n * kEach);
            }
        }
    }
    // (the attract show's scenes read the same word: it is set while the ships are being chosen, and cleared in play)
    void StartStage(Board &b, int stage) {
        if (Get(b, kScreen, 2) == 2 && Get(b, kScene, 4) == kChoosing) {
            Put(b, kFirstStage, static_cast<uint32_t>(stage), 2);
        } else if (Playing(b) && Get(b, kStep, 2) == 3) {
            Put(b, kFirstStage, 0, 2);
        }
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Put(b, at + kSafe, 2, 2); });
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Keep(b.Ram()[at], 2); });
    }
    void FullSpecial(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { b.Ram()[at + kSpecial] = 16; });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) {
            b.Ram()[at + kShot] = 6;
            b.Ram()[at + kLaser] = 8;
        });
    }

    // What can hit what, of the bullets: each is a point, and the ship a rectangle in the plane they fly in. The game's own matrix takes
    // them to the picture. Lasers are tested by code of their own and are not shown.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kFlying = 0x1D0178, kRectangle = 0x213BB8, kBullets = 0x21BA20, kBullet = 268, kView = 0x24A700;
        const auto half = [&](uint32_t at) { return static_cast<float>(static_cast<int16_t>(Get(b, at, 2))); };
        const auto word = [&](uint32_t at) { return static_cast<int32_t>(Get(b, at, 4)); };
        const auto show = [&](int32_t x, int32_t y, int32_t z, float &across, float &down) {
            float at[3];
            for (uint32_t row = 0; row < 3; row++) {
                const uint32_t m = kView + 6 * row;
                at[row] = (half(m) * static_cast<float>(x >> 5) + half(m + 2) * static_cast<float>(y >> 5) + half(m + 4) * static_cast<float>(z >> 5)) / 4096 +
                          static_cast<float>(word(kView + 20 + 4 * row));
            }
            across = 160 + at[0] * 256 / at[2];
            down = 120 + at[1] * 256 / at[2];
            return at[2] > 128; // (nearer than that the board draws nothing)
        };
        for (uint32_t i = 0; i < 48; i++) {
            const uint32_t at = kBullets + kBullet * i, kind = Get(b, at, 1), sort = kind & 0x7F;
            const bool tested = kind != 0xFF && ((sort >= 1 && sort <= 4 && !(sort == 2 && Get(b, at + 30, 2))) || sort == 6 || sort == 8 || sort == 9 ||
                                                 kind == 15 || kind == 138 || ((sort == 20 || sort == 21) && !Get(b, at + 12, 4)));
            float x, y;
            if (tested && show(word(at + 4), word(at + 8), word(at + 12), x, y)) {
                out.push_back({x - 1, y - 1, x + 1, y + 1, HitBox::Bullet});
            }
        }
        for (uint32_t player = 0; player < 2; player++) {
            const uint32_t at = kRectangle + kEach * player;
            HitBox ship{1e9f, 1e9f, -1e9f, -1e9f, HitBox::Ship};
            bool seen = Get(b, kFlying, 1) >> player & 1;
            for (uint32_t corner = 0; corner < 4 && seen; corner++) {
                float x, y;
                seen = show(word(at + 4 * (corner & 1)), word(at + 8 + 4 * (corner >> 1)), 0, x, y);
                ship.x0 = std::min(ship.x0, x), ship.x1 = std::max(ship.x1, x);
                ship.y0 = std::min(ship.y0, y), ship.y1 = std::max(ship.y1, y);
            }
            if (seen) {
                out.push_back(ship);
            }
        }
        // The enemies as high as the ships fly, which the game lists anew each frame, and the players' shots: rectangles in that same plane, each of the
        // one tested against each of the other. An enemy with the flag can't be flown into
        constexpr uint32_t kEnemies = 0x256528, kEnemiesEnd = 0x1D0304, kMostEnemies = 128, kShots = 0x258F30, kShotsEnd = 0x1D031C, kMostShots = 128, kShotSize = 20;
        constexpr uint32_t kNotTouched = 0x10, kRam = 0x3FFFFF;
        const auto rectangle = [&](uint32_t at, HitBox::Kind kind) {
            HitBox box{1e9f, 1e9f, -1e9f, -1e9f, kind};
            for (uint32_t corner = 0; corner < 4; corner++) {
                float x, y;
                if (!show(static_cast<int32_t>(half(at + 2 * (corner & 1))) * 32, static_cast<int32_t>(half(at + 4 + 2 * (corner >> 1))) * 32, 0, x, y)) {
                    return;
                }
                box.x0 = std::min(box.x0, x), box.x1 = std::max(box.x1, x);
                box.y0 = std::min(box.y0, y), box.y1 = std::max(box.y1, y);
            }
            out.push_back(box);
        };
        const uint32_t enemies = std::min(Get(b, kEnemiesEnd, 4) & kRam, kEnemies + 4 * kMostEnemies), shots = std::min(Get(b, kShotsEnd, 4) & kRam, kShots + kShotSize * kMostShots);
        for (uint32_t at = kEnemies; at < enemies; at += 4) {
            const uint32_t enemy = Get(b, at, 4) & kRam;
            rectangle(enemy + 4, Get(b, enemy + 1, 1) & kNotTouched ? HitBox::Ground : HitBox::Body);
        }
        for (uint32_t at = kShots; at < shots; at += kShotSize) {
            rectangle(at, HitBox::Shot);
        }
    }

    Game Make() {
        Game game;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game begins at the stage chosen. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7", "Stage 8"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm},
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
