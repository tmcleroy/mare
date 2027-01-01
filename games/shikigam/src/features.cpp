// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Shikigami no Shiro: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Change;
    using practice::Get;
    using practice::Keep;
    using practice::Put;

    // The players' records: the lives left, the count of moments out of harm, and bombs
    enum : uint32_t { kPlayer = 0x120DD0, kEach = 0xBC, kLives = 0x10, kSafe = 0x5C, kBombs = 0x7A };
    constexpr uint32_t kShow = 0x109E00;  // 1 while the attract show plays
    constexpr uint32_t kStage = 0x109D34; // 0 before the first

    bool Playing(const Board &b) {
        return !Get(b, kShow, 4) && Get(b, kStage, 4) && (Get(b, kPlayer + kLives, 4) || Get(b, kPlayer + kEach + kLives, 4));
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t at : {kPlayer + 0u, kPlayer + kEach}) {
            if (Get(b, at + kLives, 4)) {
                what(at);
            }
        }
    }
    // A new game's first stage is a number in the program (li v0, 1)
    void StartStage(Board &b, int stage) {
        const practice::Patch first[] = {{0x294B8, 0x24020001, 0x24020000 | static_cast<uint32_t>(stage), 0xFFFF0000}};
        Change(b, first, stage > 1 && !Get(b, kShow, 4));
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Put(b, at + kSafe, 2, 4); });
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { Keep(b.Ram()[at + kLives], 2); });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t at) { b.Ram()[at + kBombs] = std::max<uint8_t>(b.Ram()[at + kBombs], 2); });
    }

    // What can hit what: the player is a point, and the enemies and their bullets rectangles about their middles. Two lists of
    // enemies, and a list of swarms of bullets.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kEnemies[] = {0x12A73C, 0x12A79C}, kSwarms = 0x109EB0, kRam = 0x3FFFFF;
        const auto half = [&](uint32_t at) { return static_cast<int>(static_cast<int16_t>(Get(b, at, 2))); };
        const auto fixed = [&](uint32_t at) { return static_cast<int32_t>(Get(b, at, 4)) >> 8; };
        // (the board's own picture lies on its side, and the field begins 8 pixels in)
        const auto add = [&](HitBox::Kind kind, int x, int y, int w, int h) {
            out.push_back({static_cast<float>(320 - (y + h + 1)), static_cast<float>(8 + x - w), static_cast<float>(320 - (y - h)),
                           static_cast<float>(8 + x + w + 1), kind});
        };
        for (const uint32_t first : kEnemies) {
            uint32_t at = Get(b, first, 4);
            for (int n = 0; n < 512 && at >> 24 == 0x80; n++, at = Get(b, at + 4, 4)) {
                at &= kRam;
                if (Get(b, at + 0x28, 2) & 1) {
                    add(HitBox::Body, fixed(at + 0x0C), fixed(at + 0x10), half(at + 0x1C) / 2, half(at + 0x1E) / 2);
                }
            }
        }
        uint32_t at = Get(b, kSwarms, 4);
        for (int n = 0; n < 512 && at >> 24 == 0x80; n++, at = Get(b, at, 4)) {
            at &= kRam;
            const uint32_t count = Get(b, at + 0x1E, 2) & 1 ? std::min(Get(b, at + 0x20, 4), 1024u) : 0;
            for (uint32_t i = 0; i < count; i++) {
                const uint32_t bullet = at + 0x28 + 0x14 * i;
                add(HitBox::Bullet, half(bullet), half(bullet + 2), half(bullet + 4) / 2, half(bullet + 6) / 2);
            }
        }
        for (uint32_t player : {kPlayer + 0u, kPlayer + kEach}) {
            if (Get(b, player + 0x14, 4)) {
                add(HitBox::Ship, fixed(player + 8), fixed(player + 0x0C), 0, 0);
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
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt you.", OutOfHarm},
            {"endless_ships", "Lives never run out", "The last life is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "There are always two left.", EndlessBombs},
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
