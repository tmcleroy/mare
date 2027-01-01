// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Sonic Wings Limited: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Get;

    // The players' records, in the CPU's own memory: the ships left besides the one flown (0xFF: not in the game), the shot's
    // power and the most it can be, bombs, and frames out of harm
    enum : uint32_t { kPlayer = 0x3C, kEach = 0x6C, kPowerMost = 0x15, kPower = 0x16, kBombs = 0x25, kSafe = 0x2A };
    constexpr uint32_t kDemo = 0x6C;      // (there too: the attract show's recorded controls; 0 while a person plays)
    constexpr uint32_t kPlace = 0x40;     // (there too: where player 1's plane is; 0 before the first game or show)
    constexpr uint32_t kStage = 0xAF39C;  // 0 the first; -1 until a game's first stage begins, which adds one

    bool Playing(const Board &b) {
        const uint8_t *s = b.Scratch();
        return (s[kPlace] | s[kPlace + 1]) && (s[kPlayer] != 0xFF || s[kPlayer + kEach] != 0xFF) && !(s[kDemo] | s[kDemo + 1] | s[kDemo + 2] | s[kDemo + 3]);
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t n = 0; n < 2; n++) {
            uint8_t *player = b.Scratch() + kPlayer + n * kEach;
            if (player[0] != 0xFF) {
                what(player);
            }
        }
    }
    // (the attract show's game sets its own stage)
    void StartStage(Board &b, int stage) {
        if (stage > 1 && b.Ram()[kStage] == 0xFF && b.Scratch()[kPlayer] == 0xFF && b.Scratch()[kPlayer + kEach] == 0xFF) {
            b.Ram()[kStage] = static_cast<uint8_t>(stage - 2);
        }
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [](uint8_t *player) { player[kSafe] = 1; });
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [](uint8_t *player) { player[0] = std::max<uint8_t>(player[0], 1); });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [](uint8_t *player) { player[kBombs] = std::max<uint8_t>(player[kBombs], 2); });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [](uint8_t *player) { player[kPower] = player[kPowerMost]; });
    }

    // What can hit what: rectangles about each thing's place, in lists of the game's own by kind (the ships', the bullets', the
    // enemies'...). The game's x runs up the upright picture's side and its picture lies as the board's does.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kFlags = 0x6C, kCount = 0x72, kSort = 0x76, kPlace = 0x4C, kBoxes = 0x30, kRam = 0x3FFFFF;
        struct List {
            uint32_t at;
            HitBox::Kind kind;
        };
        constexpr List kLists[] = {
            {0xF0FE8, HitBox::Ground}, {0xF0FF0, HitBox::Ground}, {0xF0FE0, HitBox::Body}, {0xF0FD0, HitBox::Shot}, {0xF0FCC, HitBox::Bullet}, {0xF0FC0, HitBox::Ship},
        };
        const auto half = [&](uint32_t at) { return static_cast<int>(static_cast<int16_t>(Get(b, at, 2))); };
        for (const List &list : kLists) {
            const uint32_t head = Get(b, list.at, 4);
            if (head >> 24 != 0x80) {
                continue;
            }
            uint32_t at = Get(b, (head & kRam) + 4, 4);
            for (int n = 0; n < 512 && at >> 24 == 0x80; n++, at = Get(b, at, 4)) {
                at &= kRam;
                const bool ours = list.kind == HitBox::Ship || list.kind == HitBox::Shot;
                const int count = static_cast<int8_t>(Get(b, at + kCount, 1));
                const uint32_t boxes = Get(b, at + kBoxes, 4) & kRam;
                if ((Get(b, at + 0x1C, 4) & 2) || count <= 0 || count > 32 || !boxes || (!ours && ((Get(b, at + kFlags, 4) & 5) || Get(b, at + kSort, 1) != 16))) {
                    continue;
                }
                for (int i = 0; i < count; i++) {
                    const uint32_t box = boxes + 8 * static_cast<uint32_t>(i);
                    const float x = static_cast<float>(160 + half(at + kPlace + 2) + half(box)), y = static_cast<float>(120 + half(at + kPlace) + half(box + 4));
                    out.push_back({x, y, x + static_cast<float>(half(box + 2)), y + static_cast<float>(half(box + 6)), list.kind});
                }
            }
        }
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "New games start at this stage. Which place it is depends on the pilot.", StartStage, {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the plane.", OutOfHarm},
            {"endless_ships", "Planes never run out", "The last plane is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "There are always two left.", EndlessBombs},
            {"full_power", "Full power", "The shot is always as strong as this pilot's gets.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body | 1u << HitBox::Shot | 1u << HitBox::Ground;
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
