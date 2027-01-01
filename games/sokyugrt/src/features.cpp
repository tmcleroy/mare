// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Soukyugurentai: what the game adds to the front end: its practice tools and hit boxes (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // What the program is at: a byte (6: a game), and its step in it, the next byte (0 and 1: before a stage is made ready); the
    // stage, 0 to 5 (6 is the lesson in how to play, 7 the take-off)
    constexpr uint32_t kMain = 0x0608DA80, kStep = kMain + 1, kStage = 0x0608DB98;
    constexpr uint32_t kInGame = 6;
    constexpr uint32_t kModes = 0x060BD9A2; // (a word; 80: it plays by itself, the attract mode)
    // A byte a player: 0 out of the game, 1 coming in, 2 flying; ships left; bombs; the shot's level, 0 to 5. And the level's
    // own entry of kLevelTable, an address in two places, a long word a player
    constexpr uint32_t kState = 0x060BD9C0, kShips = 0x060BDA28, kBombs = 0x060BDA2A, kLevel = 0x060BD9F2;
    constexpr uint32_t kLevelIs = 0x060BD9FC, kLevelIsToo = 0x060BDA04, kLevelTable = 0x0606F4B0;
    constexpr uint32_t kFlying = 2, kStartShips = 2, kStartBombs = 3, kMostLevel = 5;
    // Everything that moves is an object, C0 bytes, the two players' first. +0: there, a byte; +4: its program; +1C: its place on the
    // screen from the middle, two words; +34: its place in the world, x, y, z in 16.16; +60: its scale, 100 as it is; +8E: its shape,
    // a word; +91: what it touches, a byte; a player's +9A: frames in which nothing hurts, a byte
    constexpr uint32_t kObjects = 0x0607C440, kObjectsEnd = 0x0608DA00, kObjectSize = 0xC0;
    constexpr uint32_t kSafe = 0x9A;
    // The shapes: 8 bytes each: +0 its kind, +1 how many, +4 their addresses: 80 boxes (x, y, z of two corners), C0 cubes (x, y, z of
    // the middle, and the edge)
    constexpr uint32_t kShapes = 0x06064E20;
    // The boxes of the ships and their shots, made anew each frame in one of two lists (kList: which one is being made): 20 bytes
    // each: +0 what it touches, +4 its object, +8 x, y, z of two corners in the world
    constexpr uint32_t kBoxes = 0x060CA248, kBoxesSize = 0x1000, kList = 0x060CC248, kCounts = 0x060CC250;
    constexpr uint32_t kShip = 0xA5, kShot = 0x36; // (a ship's and a shot's: two things touch when they have a bit in common)

    bool InRam(uint32_t at) {
        return at >> 20 == 0x060;
    }
    uint32_t Object(uint32_t player) {
        return kObjects + player * kObjectSize;
    }
    template <typename Do>
    void EachPlayer(const Board &b, Do what) {
        for (uint32_t i = 0; i < 2; i++) {
            if (Get(b, kState + i, 1) == kFlying) {
                what(i);
            }
        }
    }
    bool Playing(const Board &b) {
        const uint32_t one = Get(b, kState, 1), two = Get(b, kState + 1, 1);
        // (at power on the board's own test leaves other things here: hence what a state can be)
        return Get(b, kMain, 1) == kInGame && !(Get(b, kModes, 2) & 0x80) && (one || two) && one <= kFlying && two <= kFlying;
    }

    // A new game sets the first stage, then makes it ready
    void StartStage(Board &b, int choice) {
        if (choice > 1 && Get(b, kMain, 1) == kInGame && Get(b, kStep, 1) < 2 && !Get(b, kStage, 4) && !(Get(b, kModes, 2) & 0x80)) {
            Put(b, kStage, static_cast<uint32_t>(choice) - 1, 4);
            // (with Slowdown off the first stage's making ready has begun within the same frame: begun again, for this one)
            Put(b, kStep, 0, 1);
        }
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t i) {
            if (Get(b, Object(i) + kSafe, 1) < 2) {
                Put(b, Object(i) + kSafe, 2, 1);
            }
        });
    }
    // (never fewer than a game starts with: more, once won, stay)
    void AtLeast(Board &b, uint32_t at, uint32_t count) {
        if (Get(b, at, 1) < count) {
            Put(b, at, count, 1);
        }
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t i) { AtLeast(b, kShips + i, kStartShips); });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t i) { AtLeast(b, kBombs + i, kStartBombs); });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t i) {
            const uint32_t entry = Get(b, kLevelTable + 4 * kMostLevel, 4);
            if (InRam(entry)) {
                Put(b, kLevel + i, kMostLevel, 1);
                Put(b, kLevelIs + 4 * i, entry, 4);
                Put(b, kLevelIsToo + 4 * i, entry, 4);
            }
        });
    }

    float Fixed(const Board &b, uint32_t at) {
        return static_cast<float>(static_cast<int32_t>(Get(b, at, 4))) / 65536;
    }
    float Short(const Board &b, uint32_t at) {
        return static_cast<float>(static_cast<int16_t>(Get(b, at, 2)));
    }
    // A box in the object's own measure (from its place in the world), where the object is on the screen; only what is as high as
    // the ships are (the ground and what comes up from it touch nothing)
    void Add(const Board &b, uint32_t object, const float (&corner)[6], HitBox::Kind kind, std::vector<HitBox> &out) {
        const float z = Fixed(b, object + 0x3C), kHeight = 16;
        if (std::max(corner[2], corner[5]) + z <= -kHeight || std::min(corner[2], corner[5]) + z >= kHeight) {
            return;
        }
        const float x = Short(b, object + 0x1C) + MARE_SCREEN_WIDTH / 2, y = Short(b, object + 0x1E) + MARE_SCREEN_HEIGHT / 2;
        const float scale = Short(b, object + 0x60) / 256;
        out.push_back({x + std::min(corner[0], corner[3]) * scale, y + std::min(corner[1], corner[4]) * scale, x + std::max(corner[0], corner[3]) * scale,
                       y + std::max(corner[1], corner[4]) * scale, kind});
    }
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        // (the list made last: by the end of a frame the other one is begun, or not yet)
        const uint32_t which = Get(b, kList, 4) & 1;
        const uint32_t list = Get(b, kCounts + 4 * which, 4) ? which : which ^ 1;
        for (uint32_t i = 0; i < std::min<uint32_t>(Get(b, kCounts + 4 * list, 4), kBoxesSize / 0x20); i++) {
            const uint32_t at = kBoxes + list * kBoxesSize + i * 0x20, touches = Get(b, at, 1), o = Get(b, at + 4, 4);
            if ((touches != kShip && touches != kShot) || !InRam(o)) {
                continue;
            }
            float corner[6];
            for (uint32_t j = 0; j < 6; j++) {
                corner[j] = Fixed(b, at + 8 + 4 * j) - Fixed(b, o + 0x34 + 4 * (j % 3));
            }
            Add(b, o, corner, touches == kShip ? HitBox::Ship : HitBox::Shot, out);
        }
        for (uint32_t o = Object(2); o < kObjectsEnd; o += kObjectSize) {
            // (the ships' shots are objects too: theirs are the boxes above)
            const uint32_t touches = Get(b, o + 0x91, 1);
            if (!Get(b, o, 1) || !InRam(Get(b, o + 4, 4)) || !(touches & kShip) || (touches & kShot) == kShot) {
                continue;
            }
            const uint32_t shape = kShapes + 8 * Get(b, o + 0x8E, 2), kind = Get(b, shape, 1), count = Get(b, shape + 1, 1), list = Get(b, shape + 4, 4);
            if ((kind != 0x80 && kind != 0xC0) || count > 16 || !InRam(list)) {
                continue;
            }
            for (uint32_t i = 0; i < count; i++) {
                const uint32_t at = Get(b, list + 4 * i, 4);
                if (!InRam(at)) {
                    break;
                }
                float corner[6];
                for (uint32_t j = 0; j < 6; j++) {
                    corner[j] = kind == 0x80 ? Fixed(b, at + 4 * j) : Fixed(b, at + 4 * (j % 3)) + (j < 3 ? -0.5f : 0.5f) * Fixed(b, at + 12);
                }
                Add(b, o, corner, touches & kShot ? HitBox::Body : HitBox::Bullet, out);
            }
        }
    }

    // The custom soundtrack's songs. The music is on the sound driver's control 7 (game.cfg's music_control), out of its bank 2, which
    // the game loads for each scene: a stage's tune is the bank's song 0, its boss's song 1. So a tune is told by its data
    // (boards/stv/sound_driver.h SongHash). All 22 are in the cart ROMs; each name is where the tune was heard in whole plays
    // (MARE_MUSIC_LOG=1). Two of its effects are asked for on control 7 too, before a boss: bank 0's song 2, which ends the tune, and the alarm
    constexpr struct {
        uint32_t data;
        uint16_t number;
    } kTunes[] = {
        {0x18af56a8, 1},
        {0x63979237, 2},
        {0x32d18400, 3},
        {0x8667855b, 4},
        {0x24e79012, 5},
        {0x3f90ffb5, 6},
        {0x253d5fc6, 7},
        {0x0f5ab6bc, 8},
        {0x9f27fc9d, 9},
        {0x57e03312, 10},
        {0x56595b20, 11},
        {0xf88c9345, 12},
        {0xff23238c, 13},
        {0xb5eff44e, 14},
        {0xe1b07186, 15},
        {0xe1577df0, 16},
        {0x9903e631, 17},
        {0x7ed747d5, 18},
        {0xc3040471, 19},
        {0x722da21d, 20},
        {0x5e981a2e, 21},
        {0x5b916038, 22},
    };
    int MusicSong(const naomicomp::MusicAsk &ask) {
        for (const auto &tune : kTunes) {
            if (tune.data == ask.data) {
                return tune.number;
            }
        }
        return -1;
    }

    Game Make() {
        Game game;
        game.songs = {
            {1, "opening", "The opening"},
            {2, "ship_select", "Choosing the ship, and the take-off"},
            {3, "stage_1", "Stage 1"},
            {4, "stage_1_boss", "Stage 1's boss"},
            {5, "stage_2", "Stage 2"},
            {6, "stage_2_boss", "Stage 2's boss"},
            {7, "stage_3", "Stage 3"},
            {8, "stage_3_boss", "Stage 3's boss"},
            {9, "stage_4", "Stage 4"},
            {10, "stage_4_boss", "Stage 4's boss"},
            {11, "stage_5", "Stage 5"},
            {12, "stage_5_boss", "Stage 5's boss"},
            {13, "stage_6", "Stage 6"},
            {14, "stage_6_first_boss", "Stage 6's first boss"},
            {15, "stage_6_second_boss", "Stage 6's second boss"},
            {16, "last_boss", "The last boss"},
            {17, "ending", "The ending"},
            {18, "song_18", "In the ROM, not heard yet"},
            {19, "song_19", "In the ROM, not heard yet"},
            {20, "song_20", "In the ROM, not heard yet"},
            {21, "song_21", "In the ROM, not heard yet"},
            {22, "song_22", "In the ROM, not heard yet"},
        };
        game.musicSong = MusicSong;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game goes to the stage chosen after the take-off. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "There are always three bombs.", EndlessBombs},
            {"full_power", "Full power", "The shot is always at its highest level.", FullPower},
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
