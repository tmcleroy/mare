// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Heavy Unit: what the game adds to the front end: its practice tools and hit boxes (runtime/practice.h). Where the game keeps things was
// found by running it. Addresses are Machine::Ram's: the game's Z80's, and 1E000 on for what is inside the Mermaid.
#include "../../../runtime/practice.h"

#include <iterator>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    constexpr uint32_t kPlayer = 0xE109; // 1 or 2: whose turn it is; 0 in the attract show
    constexpr uint32_t kShip = 0xE008;   // what the ship is doing: 1 flying in, 4 ready, 0D to 0E blown up, 0F gone
    constexpr uint32_t kReady = 4, kGone = 15;
    constexpr uint32_t kStage = 0xF0AA, kPassed = 0xF0A9; // the stage, 0 to 4, and how much of its map has gone by
    constexpr uint32_t kScene = 0xE030;  // the scene a new ship begins at: the stage in its high four bits, the part in its low ones
    constexpr uint32_t kShips = 0x1E014; // (a byte a player, kept by the Mermaid: the ship flying and those left)
    constexpr uint32_t kShield = 0xD959; // how many hits the shield still takes (its item adds three)
    constexpr uint32_t kPower = 0xE011;  // the shot's strength, 1 to 4, in the low four bits
    constexpr uint32_t kScore = 0xE180;  // (three bytes a player, eight apart, in BCD, highest first, in tens)

    bool Playing(const Board &b) {
        const uint32_t ship = Get(b, kShip, 1);
        return Get(b, kPlayer, 1) && ship && ship < kGone;
    }

    // The scenes, as the cards before them name them: four parts to a stage, five to the last
    constexpr uint8_t kScenes[] = {0x01, 0x02, 0x03, 0x10, 0x11, 0x12, 0x13, 0x20, 0x21, 0x22, 0x23, 0x30, 0x31, 0x32, 0x33, 0x40, 0x41, 0x42, 0x43, 0x44};

    // A new game loads its first scene at once. So that its first ship is as if lost there, before it has moved: the next one is then
    // brought to the scene chosen, as the game brings every next ship to the scene the last was lost in, and a ship is given back for it
    void StartScene(Board &b, int choice) {
        if (choice <= 0 || choice > static_cast<int>(std::size(kScenes)) || Get(b, kShip, 1) != kReady) {
            return;
        }
        const uint32_t player = Get(b, kPlayer, 1) - 1, ships = kShips + (player & 1);
        if (player > 1 || Get(b, kStage, 1) || Get(b, kScene, 1) || Get(b, kPassed, 1) || Get(b, kScore + 8 * player, 3)) {
            return;
        }
        const uint32_t scene = kScenes[choice - 1];
        Put(b, kStage, scene >> 4, 1);
        Put(b, kScene, scene, 1);
        Put(b, ships, Get(b, ships, 1) + 1, 1);
        Put(b, kShip, kGone, 1);
    }
    void ShieldHolds(Board &b, int) {
        if (!Get(b, kShield, 1)) {
            // (its three sprites, as the item puts them up)
            for (uint32_t sprite = 0xC02C; sprite < 0xC02F; sprite++) {
                const bool first = sprite == 0xC02C;
                Put(b, sprite + 0x300, first ? 0 : 4, 1);
                if (!first) {
                    Put(b, sprite + 0x400, 0, 1);
                    Put(b, sprite + 0x500, 0x10, 1);
                }
                Put(b, sprite + 0x700, 0, 1);
            }
        }
        Put(b, kShield, 9, 1);
    }
    void EndlessShips(Board &b, int) {
        for (uint32_t ships = kShips; ships < kShips + 2; ships++) {
            const uint32_t left = Get(b, ships, 1);
            if (left && left < 3) {
                Put(b, ships, 3, 1);
            }
        }
    }
    void FullPower(Board &b, int) {
        Put(b, kPower, (Get(b, kPower, 1) & 0xF0) | 4, 1);
    }

    // The game's objects are the sprite chip's first ones: each has its place in the sprite RAM itself, what it is in the bytes that the
    // chip does not use, and its box in the game's own RAM, from that place. Two boxes touch when they overlap on both axes
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        const auto box = [&](uint32_t n, uint32_t at, HitBox::Kind kind) {
            const uint32_t x = Get(b, 0xC400 + n, 1) + Get(b, at + n, 1), y = Get(b, 0xC500 + n, 1) + Get(b, at + 0x200 + n, 1);
            const uint32_t right = x + Get(b, at + 0x100 + n, 1), bottom = y + Get(b, at + 0x300 + n, 1);
            if (right < 256 && bottom < 256) { // (a box over the edge of its numbers touches nothing)
                out.push_back({static_cast<float>(x), static_cast<float>(y) - 16, static_cast<float>(right), static_cast<float>(bottom) - 16, kind});
            }
        };
        const auto there = [&](uint32_t n) {
            const uint32_t what = Get(b, 0xC000 + n, 1);
            return what && what != 0xFF && !(Get(b, 0xC300 + n, 1) & 3); // (and not past the screen's edge)
        };
        const auto misses = [&](uint32_t n, uint32_t whom) { return (Get(b, 0xC200 + n, 1) & whom) != 0; };
        constexpr uint32_t kShots = 0x10, kTheShip = 0x20; // (bits of the third byte: whom the object is not tested against)
        for (uint32_t n = 0x50; n < 0x50 + 2 * 0x57; n += 2) {
            const bool shots = !misses(n, kShots), ship = !misses(n, kTheShip) && Get(b, 0xC000 + n, 1) != 8; // (8: taken by the ship that touches it)
            if (there(n) && (shots || ship)) {
                box(n, 0xD400, !ship ? HitBox::Ground : shots ? HitBox::Body : HitBox::Bullet);
            }
        }
        for (uint32_t n = 0x30; n < 0x50; n++) {
            if (there(n) && !misses(n, kTheShip)) {
                box(n, 0xD400, HitBox::Bullet);
            }
        }
        for (uint32_t n = 0; n < 0x20; n++) {
            if (there(n)) {
                box(n, 0xD300, HitBox::Shot);
            }
        }
        box(0x26, 0xD300, HitBox::Ship);
    }

    long long Score(const Board &b) {
        const uint32_t player = Get(b, kPlayer, 1) - 1;
        if (player > 1) {
            return -1;
        }
        const uint32_t at = kScore + 8 * player;
        return 10 * FromBcd(Get(b, at, 1) << 16 | Get(b, at + 1, 1) << 8 | Get(b, at + 2, 1));
    }
    int Stage(const Board &b) {
        return Get(b, kPlayer, 1) ? static_cast<int>(Get(b, kStage, 1)) : -1;
    }

    Game Make() {
        Game game;
        // The custom soundtrack's songs, by the numbers the game asks its sound program for (Machine::Started); the game asked for each
        // where its name says, in plays of the whole game (nobody has listened to them)
        game.songs = {
            {123, "start", "A game begins, and each ship after the first", true},
            {22, "stage_1", "Stage 1"},
            {23, "stage_1_scene_2", "Stage 1, its second part"},
            {26, "stage_1_boss", "Stage 1's boss"},
            {69, "stage_2", "Stage 2"},
            {70, "stage_2_scene_2", "Stage 2, its second part"},
            {71, "stage_2_boss", "Stage 2's boss"},
            {74, "stage_3", "Stage 3"},
            {24, "stage_3_scene_2", "Stage 3, its second part"},
            {76, "stage_3_boss", "Stage 3's boss"},
            {115, "stage_4", "Stage 4"},
            {108, "stage_4_boss", "Stage 4's boss"},
            {100, "stage_5", "Stage 5"},
            {109, "stage_5_boss_nears", "Before stage 5's boss", true},
            {98, "stage_5_boss", "Stage 5's boss"},
            {103, "stage_5_boss_beaten", "Stage 5's boss beaten", true},
            {104, "stage_5_end", "The end of stage 5", true},
            {110, "last_boss", "The last boss"},
            {49, "boss_beaten", "A boss beaten", true},
            {27, "between", "Between stages", true},
            {72, "ending", "Mission complete", true},
            {73, "staff", "The staff"},
            {28, "game_over", "Game over", true},
        };
        game.score = Score;
        game.stage = Stage;
        practice::Description d;
        d.playing = Playing;
        std::vector<std::string> scenes = {"Off"};
        for (const uint8_t scene : kScenes) {
            scenes.push_back("Scene " + std::to_string((scene >> 4) + 1) + "-" + std::to_string((scene & 15) + 1));
        }
        d.tools = {
            {"start_stage", "Start at scene", "A new game goes to the scene chosen, after the card of the first. Off: scene 1-1, as the board.", StartScene, scenes},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship: its shield is up, and no hit wears it out.", ShieldHolds},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"full_power", "Full power", "The shot is at its strongest.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body | 1u << HitBox::Ground | 1u << HitBox::Shot;
        d.pictureLag = 1 + Board::kSpritesLate;
        practice::AddPractice(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
