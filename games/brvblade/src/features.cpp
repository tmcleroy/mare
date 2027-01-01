// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Brave Blade: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

namespace mare {

namespace {
    using practice::Get;
    using practice::Keep;
    using practice::Put;

    // The players' records, in the CPU's own memory: what the ship is (0xFF: not in the game), the ships left, the weapon's
    // power, its gauge, and bits of which the top one is "cannot be hit"
    enum : uint32_t { kPlayer = 0x188, kEach = 0x14, kShips = 1, kPower = 2, kGauge = 3, kState = 4 };
    constexpr uint32_t kStage = 0x111;                        // (there too: 0 the first)
    constexpr uint32_t kMode = 0x3A2DB4;                      // 7 while a person plays (6: the attract show's game)
    constexpr uint32_t kSafe = 0x3A33AE, kSafeEach = 0x3C;    // frames the ship stays out of harm for after it appears
    constexpr uint32_t kStagesBegun = 0x39DAD8;               // which stage's title is shown

    bool Playing(const Board &b) {
        return b.Ram()[kMode] == 7;
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t n = 0; n < 2; n++) {
            uint8_t *player = b.Scratch() + kPlayer + n * kEach;
            if (player[0] != 0xFF) {
                what(player, n);
            }
        }
    }
    // A new game takes its first stage from a byte of the program, 0 in the ROMs. The load of that byte is made the stage
    // chosen; the attract show's game does not come this way
    void StartStage(Board &b, int stage) {
        const practice::Patch patches[] = {
            {0x235884, 0x90430254, 0x24030000u | static_cast<uint32_t>(stage > 0 ? stage - 1 : 0), 0xFFFF0000}, // lbu v1: li v1
            {0x235890, 0xA6600046, 0xA6600046},
            {0x235898, 0xA2630111, 0xA2630111}}; // sb v1 (the stage)
        practice::Change(b, patches, stage > 0);
        if (stage > 1 && b.Scratch()[kStage] == stage - 1 && Get(b, kStagesBegun, 4) == 0) {
            Put(b, kStagesBegun, static_cast<uint32_t>(stage - 1), 4);
        }
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint8_t *player, uint32_t n) {
            b.Ram()[kSafe + n * kSafeEach] = 15;
            player[kState] |= 0x80;
        });
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [](uint8_t *player, uint32_t) { Keep(player[kShips], 2); });
    }
    void FullGauge(Board &b, int) {
        EachPlayer(b, [](uint8_t *player, uint32_t) { player[kGauge] = 200; });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [](uint8_t *player, uint32_t) { player[kPower] = 3; });
    }

    // What can hit what: rectangles in a grid of five by five of the game's own, each with a word that says what sort it is. There
    // are two grids, one filled while the other is asked, and each rectangle has a place and a next one for either.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        constexpr uint32_t kWhich = 12, kLoose = 0x3CAA30, kFirst = 0x3CAA40, kSecond = 0x3CAB10, kRam = 0x3FFFFF;
        constexpr uint32_t kShip = 0x420, kHurts = 0x31D0, kNever = 0x422F; // (the words the ship's own test is made with)
        const bool first = b.Scratch()[kWhich] || b.Scratch()[kWhich + 1] || b.Scratch()[kWhich + 2] || b.Scratch()[kWhich + 3];
        const uint32_t place = first ? 0x38 : 0x44, next = first ? 64 : 76;
        const auto pixel = [&](uint32_t at) { return static_cast<int>(static_cast<int16_t>(Get(b, at, 2))); };
        for (uint32_t cell = 0; cell <= 25; cell++) {
            const uint32_t head = cell == 25 ? kLoose + (first ? 0 : 8) : (first ? kFirst : kSecond) + 8 * cell;
            const uint32_t count = std::min(Get(b, head + 4, 2), 256u);
            uint32_t at = Get(b, head, 4);
            for (uint32_t i = 0; i < count && at >> 24 == 0x80; i++, at = Get(b, at + next, 4)) {
                at &= kRam;
                const uint32_t sort = Get(b, at + 0x28, 2);
                const bool ship = sort == kShip;
                if (!(Get(b, at + 0x0A, 2) & 0x8000) || Get(b, at + 0x24, 2) & 0x8000 || (!ship && (!(sort & kHurts) || sort & kNever))) {
                    continue;
                }
                const int x = pixel(at + place), y = pixel(at + place + 2), right = pixel(at + 0x1C);
                out.push_back({static_cast<float>(x + pixel(at + 0x14)), static_cast<float>(y + pixel(at + 0x16)), static_cast<float>(x + right),
                               static_cast<float>(y + pixel(at + 0x1E)),
                               ship ? HitBox::Ship : right <= 3 ? HitBox::Bullet : HitBox::Body}); // (nothing says which are bullets)
            }
        }
    }

    Game Make() {
        Game game;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game begins at the stage chosen. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"full_gauge", "Weapon gauge full", "The gauge of the big weapon is always full.", FullGauge},
            {"full_power", "Full power", "The shot is always at its strongest.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body;
        d.pictureLag = 1;
        practice::AddPractice(game, d);
        game.drawsNext = true;
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
