// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Guardian Force: what the game adds to the front end: its practice tools, hit boxes (runtime/practice.h) and songs. It shares the two
// Cottons' collision library (boards/stv/success_hits.h), but not their scenes: each part of it is a program of its own, loaded
// by number, with everything but kKept cleared.
#include "../../../boards/stv/success_hits.h"
#include "../../../runtime/practice.h"

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // What outlives a change of program. +1: the program on now, a byte: 0 the title, 1 the practice stage, 2 to 8 the stages; +2:
    // the one asked for, 0 none; +4: the attract mode's play
    constexpr uint32_t kKept = 0x0601F000, kNow = kKept + 1, kNext = kKept + 2, kShow = kKept + 4;
    constexpr uint32_t kFirst = 1, kLast = 8;
    // A player's record, the second's kSecond further. +8: experience, 100 a level; +C: tanks left, a byte; +D: bombs, a byte;
    // +F: the level, a byte, always the one its experience makes (it is 2 above the one on the screen)
    constexpr uint32_t kRecord = kKept + 8, kSecond = 0x2C;
    constexpr uint32_t kExperience = 8, kTanks = 0xC, kBombs = 0xD, kLevel = 0xF;
    constexpr uint32_t kStartTanks = 2, kStartBombs = 3, kMostExperience = 1100, kMostLevel = 12;
    constexpr uint32_t kHits = 0x06054F20;
    // Where the picture looks: added to the place of everything that is drawn, x and y in 16.16. The stages are wider than the picture,
    // stage 6 higher, and it goes along with the tanks
    constexpr uint32_t kCamera = 0x0605570C;
    // (a tank's own circle is among the obstacles; a second, larger one in list 0 is for what it picks up. An enemy's body never
    // hurts a tank: only bullets do)
    enum List { kShots = 1, kEnemies = 4, kBullets = 5, kSolid = 15 };
    // Of a tank, from its place: frames in which nothing hurts, a word; its player's record
    constexpr uint32_t kSafe = 0x144, kItsRecord = 0x150;

    bool IsPlayer(const Board &b, uint32_t owner) {
        const uint32_t record = Get(b, owner + kItsRecord, 4);
        return record == kRecord || record == kRecord + kSecond;
    }
    template <typename Do>
    void EachPlayer(const Board &b, Do what) {
        stv::SuccessHits(b, kHits, kCamera).EachOwner(kSolid, [&](uint32_t owner) {
            if (IsPlayer(b, owner)) {
                what(owner, Get(b, owner + kItsRecord, 4));
            }
        });
    }
    bool Playing(const Board &b) {
        const uint32_t now = Get(b, kNow, 1);
        bool in = false;
        if (now >= kFirst && now <= kLast && !Get(b, kShow, 1)) {
            EachPlayer(b, [&](uint32_t, uint32_t) { in = true; });
        }
        return in;
    }

    // The title asks for the practice stage's program: another's number is as good
    void StartStage(Board &b, int choice) {
        if (choice > 1 && !Get(b, kNow, 1) && Get(b, kNext, 1) == kFirst && !Get(b, kShow, 1)) {
            Put(b, kNext, kFirst + static_cast<uint32_t>(choice) - 1, 1);
        }
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t tank, uint32_t) {
            if (Get(b, tank + kSafe, 2) < 2) {
                Put(b, tank + kSafe, 2, 2);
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
        EachPlayer(b, [&](uint32_t, uint32_t record) { AtLeast(b, record + kTanks, kStartTanks); });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t, uint32_t record) { AtLeast(b, record + kBombs, kStartBombs); });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t, uint32_t record) {
            Put(b, record + kExperience, kMostExperience, 4);
            Put(b, record + kLevel, kMostLevel, 1);
        });
    }

    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        const stv::SuccessHits hits(b, kHits, kCamera);
        hits.Add(kEnemies, HitBox::Ground, out);
        hits.Add(kShots, HitBox::Shot, out);
        hits.Add(kBullets, HitBox::Bullet, out);
        hits.AddOf(kSolid, HitBox::Ship, out, [&](uint32_t owner) { return IsPlayer(b, owner); });
    }

    // The custom soundtrack's songs: each is its sound driver's bank 0, song 0, as in Cotton 2, so a tune is told by its data. Continue?
    // is shorter than what is looked at, so the end of the song before it counts too: it is here once for each song a stage has.
    // (One more in the cartridge, 9de53e8e, has not been heard in any play.)
    constexpr struct {
        uint32_t data;
        int number;
    } kTunes[] = {
        {0xa48a7b68, 1},
        {0x3f046031, 2},
        {0xcaad56a8, 3},
        {0x537322ab, 4},
        {0x76883353, 5},
        {0x3ae419b8, 6},
        {0x1506672f, 7},
        {0xbd5053a1, 8},
        {0x046fb277, 9},
        {0x47e9b55c, 10},
        {0xd9c06064, 11},
        {0x8255afd1, 12},
        {0x1857e20e, 13},
        {0x99f6ef58, 14},
        {0x1384f6f7, 15},
        {0x79c5e126, 16},
        {0xede413de, 17},
        {0xfcfb9b64, 18},
        {0x26ea680a, 19},
        {0xb2329b47, 20},
        {0xdb5d5874, 21},
        {0x73398b6a, 22}, {0xefda7b21, 22}, {0x12bbe5c3, 22}, {0x0daa6000, 22},
        {0x2f6be982, 22}, {0x3ddcf1c3, 22}, {0x80a42d6f, 22}, {0x51842c83, 22},
        {0x56cbc360, 22}, {0xb514c740, 22}, {0x6f576713, 22}, {0x61cca1d1, 22},
        {0x047887f8, 22}, {0x9c65f702, 22}, {0x4a933e5f, 22}, {0xf96c082c, 22},
        {0x56ae4f34, 22},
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
            {1, "title", "The title, once a coin is in"},
            {2, "practice", "The practice stage"},
            {3, "practice_boss", "The practice stage's boss"},
            {4, "stage_1", "Stage 1"},
            {5, "stage_1_boss", "Stage 1's boss"},
            {6, "stage_2", "Stage 2"},
            {7, "stage_2_boss", "Stage 2's boss"},
            {8, "stage_3", "Stage 3"},
            {9, "stage_3_boss", "Stage 3's boss"},
            {10, "stage_4", "Stage 4"},
            {11, "stage_4_boss", "Stage 4's boss"},
            {12, "stage_5", "Stage 5"},
            {13, "stage_5_boss", "Stage 5's boss"},
            {14, "stage_6", "Stage 6"},
            {15, "stage_6_second_half", "Stage 6, its second half"},
            {16, "stage_6_boss", "Stage 6's boss"},
            {17, "stage_7", "Stage 7"},
            {18, "stage_7_boss", "Stage 7's boss, the last"},
            {19, "staff", "The ending and the staff"},
            {20, "name", "Writing your name in the ranking"},
            {21, "ranking", "The ranking"},
            {22, "continue", "Continue?"},
        };
        game.musicSong = MusicSong;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game goes straight to this stage. Off: the practice stage, as the board.", StartStage,
             {"Off", "Practice stage", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7"}, true},
            {"out_of_harm", "Out of harm", "No bullet can hurt you: for watching a pattern through, or getting to where you want to set a practice point. A wall that pushes you off the screen still can.", OutOfHarm},
            {"endless_ships", "Tanks never run out", "A tank is still lost when hit, but there are always two more.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "Always three bombs or more. Both turn buttons together fire one.", EndlessBombs},
            {"full_power", "Full power", "Always at level 10, the highest.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Ground | 1u << HitBox::Shot;
        d.pictureLag = 3;
        practice::AddPractice(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
