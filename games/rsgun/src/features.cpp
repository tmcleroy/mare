// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Radiant Silvergun: what the game adds to the front end: its practice tools and hit boxes (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // Bytes: the scene on now, and the one that comes after it. 6 is the trial ride before a game, 7 to 11 the stages in the order below, 12 to
    // 15 the attract show's
    constexpr uint32_t kScene = 0x0600EBB0, kNextScene = 0x0600ED70;
    constexpr uint32_t kTrialRide = 6, kFirstStage = 7, kLastStage = 11;
    constexpr uint32_t kShips = 0x06074062; // (bytes: ships left behind the one flying)
    constexpr uint32_t kPlayers = 0x060740F0; // (where each player's ship is kept: 0 while there is none)
    constexpr uint32_t kSkill = 0x06074070; // (what each of a player's three weapons has learnt, long words; then the second's)
    constexpr uint32_t kSafe = 0x90; // (of a ship: frames in which nothing hurts it, as after a new one flies in)
    // What the game tests this frame, all in one place: seven lists, their lengths kept from the frame before at 2C and on
    constexpr uint32_t kTests = 0x060746E8;

    bool Playing(const Board &b) {
        const uint32_t scene = Get(b, kScene, 1);
        return scene >= kFirstStage && scene <= kLastStage && (Get(b, kPlayers, 4) || Get(b, kPlayers + 4, 4));
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t player = 0; player < 2; player++) {
            if (const uint32_t ship = Get(b, kPlayers + 4 * player, 4)) {
                what(player, ship);
            }
        }
    }

    // A new game goes from the trial ride to stage 3; the game itself goes from stage to stage by the same byte (after stage 3 the player chooses)
    void StartStage(Board &b, int choice) {
        const uint32_t next = Get(b, kNextScene, 1);
        const bool on = choice > 0 && Get(b, kScene, 1) == kTrialRide;
        if (on && next >= kFirstStage && next <= kLastStage) {
            Put(b, kNextScene, kFirstStage + static_cast<uint32_t>(choice) - 1, 1);
        }
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t, uint32_t ship) {
            if (Get(b, ship + kSafe, 2) < 2) {
                Put(b, ship + kSafe, 2, 2);
            }
        });
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t player, uint32_t) {
            if (Get(b, kShips + player, 1) < 2) {
                Put(b, kShips + player, 2, 1);
            }
        });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t player, uint32_t) {
            for (uint32_t weapon = 0; weapon < 3; weapon++) {
                Put(b, kSkill + 12 * player + 4 * weapon, 0x0FFFFFFF, 4);
            }
        });
    }

    // Two boxes touch when their middles are no further apart than their two halves together, on both axes. A bullet's own box is not
    // looked at there: it is a point
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        const uint32_t tests = Get(b, kTests, 4);
        if (tests < 0x06000000 || tests >= 0x06100000) {
            return;
        }
        struct List {
            uint32_t length, at, most;
            HitBox::Kind kind;
        };
        constexpr List kLists[] = {
            {0x2E, 0x07C, 60, HitBox::Ground}, {0x30, 0x43C, 16, HitBox::Ground}, {0x34, 0x93C, 128, HitBox::Body}, {0x36, 0x113C, 16, HitBox::Body},
            {0x32, 0x53C, 64, HitBox::Shot},   {0x38, 0x123C, 128, HitBox::Bullet}, {0x2C, 0x03C, 4, HitBox::Ship},
        };
        for (const List &list : kLists) {
            const uint32_t length = std::min(Get(b, tests + list.length, 2), list.most);
            for (uint32_t i = 0; i < length; i++) {
                const uint32_t at = tests + list.at + 16 * i;
                if (list.kind == HitBox::Shot && Get(b, at, 1) == 4) {
                    continue; // (the wide box about the ship itself: nothing is hurt by it)
                }
                const auto word = [&](uint32_t offset) { return static_cast<float>(static_cast<int16_t>(Get(b, at + offset, 2))); };
                const bool point = list.kind == HitBox::Bullet;
                const float x = word(2) + 176, y = word(4) + 112, w = point ? 1 : word(6), h = point ? 1 : word(8);
                out.push_back({x - w, y - h, x + w, y + h, list.kind});
            }
        }
    }

    // The custom soundtrack's songs: the game's sound test numbers (the board's test menu, Each game test, Sound test: Nos.
    // 001-009 are the music, the rest effects). The game copies each tune into its sound driver's bank 0 and plays it
    // as that bank's song 0, so a tune is told by its data (boards/stv/sound_driver.h SongHash); the stages measured
    // with Start at stage, out of harm, played to their ends (6 into the ending); 004 and 006 not heard in play
    constexpr struct {
        uint32_t data;
        uint16_t number;
    } kTunes[] = {
        {0xa8f8e2d1, 1}, {0xb7362ad7, 2}, {0xa3a43ec6, 3}, {0xe5bb1ec0, 4}, {0x203a590d, 5},
        {0x5f445bfe, 6}, {0xb581822e, 7}, {0x9381c515, 8}, {0x2d076ab8, 9},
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
            {1, "stage_3", "Stage 3, where a game begins"},
            {2, "stage_4", "Stage 4"},
            {3, "stage_2", "Stage 2"},
            {4, "no_004", "Sound test No. 004"},
            {5, "boss", "A boss (heard at stage 4's; sound test No. 005)"},
            {6, "no_006", "Sound test No. 006"},
            {7, "stage_5", "Stage 5"},
            {8, "stage_6", "Stage 6"},
            {9, "ending", "The ending and the staff roll (sound test No. 009)"},
        };
        game.musicSong = MusicSong;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game goes to the stage chosen after its trial ride. Off: stage 3, as the board.", StartStage,
             {"Off", "Stage 3", "Stage 2", "Stage 4", "Stage 5", "Stage 6"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship.", OutOfHarm},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"full_power", "Full power", "All the weapons are at their highest level.", FullPower},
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
