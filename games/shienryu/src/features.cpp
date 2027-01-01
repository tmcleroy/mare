// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Shienryu: what the game adds to the front end: its practice tools and hit boxes (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // Each player's: a word or a long word of the first's, and the second's behind it
    constexpr uint32_t kShips = 0x060ACB88, kBombs = 0x060ACB90, kPower = 0x060ACB78, kIn = 0x060ACB74; // (kIn: the second's is before it)
    constexpr uint32_t kGame = 0x060ACBE0; // 1 in a game a person began, 0 in the attract show
    constexpr uint32_t kStage = 0x060ACBE8, kPart = 0x060ACBEC, kLoop = 0x060ACBE4, kWay = 0x060E4560;
    // What moves: records of one size, the two ships' last
    constexpr uint32_t kThings = 0x060B39EC, kThing = 0x6C, kOthers = 382, kShip = kThings + kOthers * kThing;
    constexpr uint32_t kHits = 0x18, kBox = 0x1A; // (hits left; edges down the picture, then across)

    bool In(const Board &b, uint32_t player) {
        return Get(b, kIn - 4 * player, 4) != 0;
    }
    bool Playing(const Board &b) {
        return Get(b, kGame, 4) == 1 && Get(b, kWay, 4) && (In(b, 0) || In(b, 1));
    }
    template <typename Do>
    void EachPlayer(Board &b, Do what) {
        for (uint32_t player = 0; player < 2; player++) {
            if (In(b, player)) {
                what(player);
            }
        }
    }

    // A new game's first stage: the program clears the number and has that stage's pictures read at once, so the number it reads them by
    // is the one chosen; the number itself is put right before the stage begins
    void StartStage(Board &b, int choice) {
        const int stage = choice - 1; // (the game's own numbers begin at 0)
        const practice::Patch patch[] = {{0x06020778, 0x6482D347, 0xE400D347u | static_cast<uint32_t>(stage & 0xFF) << 16, 0xFF00FFFF}};
        const bool fresh = Get(b, kStage, 4) == 0 && Get(b, kPart, 4) == 0 && Get(b, kLoop, 4) == 0;
        const bool started = Get(b, kGame, 4) == 1 && Get(b, kWay, 4) == 0;
        // (a new game's ships are counted with the one about to fly, and it has no bombs yet)
        const bool begins = started && fresh && ((Get(b, kShips, 2) && !Get(b, kBombs, 2)) || (Get(b, kShips + 2, 2) && !Get(b, kBombs + 2, 2)));
        practice::Change(b, patch, stage > 0 && !Playing(b));
        if (begins && stage > 0) {
            Put(b, kStage, static_cast<uint32_t>(stage), 4);
        }
    }
    // (the shield the game gives has one hit more than none, and its own look: this is one that does not wear out)
    void OutOfHarm(Board &b, int on) {
        constexpr uint32_t kMany = 0x400, kNone = 1;
        EachPlayer(b, [&](uint32_t player) {
            const uint32_t at = kShip + player * kThing + kHits, hits = Get(b, at, 2);
            if (on && Playing(b) && hits && hits < 0x8000) {
                Put(b, at, kMany, 2);
            } else if (!on && hits > kMany / 2 && hits <= kMany) {
                Put(b, at, kNone, 2);
            }
        });
    }
    // (a count that is 0 is of the last ship, still flying)
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) {
            if (Get(b, kShips + 2 * player, 2) < 2) {
                Put(b, kShips + 2 * player, 2, 2);
            }
        });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) {
            if (Get(b, kBombs + 2 * player, 2) < 3) {
                Put(b, kBombs + 2 * player, 3, 2);
            }
        });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) { Put(b, kPower + 4 * player, 3, 4); });
    }

    // What can hit what. The game tests two records' rectangles against each other while both have hits left. Which are tested against the
    // ships is by kind: each kind's code asks for it or does not.
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        for (uint32_t i = 0; i < kOthers + 2; i++) {
            const uint32_t at = kThings + i * kThing, sort = Get(b, at, 2);
            const auto half = [&](uint32_t offset) { return static_cast<int16_t>(Get(b, at + offset, 2)); };
            const bool ship = i >= kOthers;
            if (!sort || (ship ? !In(b, i - kOthers) : half(kHits) <= 0)) {
                continue;
            }
            const int down0 = half(kBox), down1 = half(kBox + 2), across0 = half(kBox + 4), across1 = half(kBox + 6);
            if (!down0 && !down1 && !across0 && !across1) {
                continue;
            }
            HitBox::Kind kind = HitBox::Ship;
            if (!ship) {
                const bool bullet = (sort >= 0x10 && sort <= 0x15) || (sort >= 0x20 && sort <= 0x29 && sort != 0x24 && sort != 0x27) || sort == 0x2D;
                const bool body = (sort >= 0x40 && sort <= 0x43) || sort == 0x48 || sort == 0x49 || (sort >= 0x4B && sort <= 0x4D) || sort == 0x4F || sort == 0x5D;
                kind = bullet ? HitBox::Bullet : body ? HitBox::Body : HitBox::Ground;
            }
            // (a bullet is a point)
            const float more = down0 == down1 && across0 == across1 ? 1.0f : 0.0f;
            out.push_back({static_cast<float>(std::min(across0, across1)) - more, static_cast<float>(std::min(down0, down1)) - more,
                           static_cast<float>(std::max(across0, across1)) + more, static_cast<float>(std::max(down0, down1)) + more, kind});
        }
    }

    // The custom soundtrack's songs: the sound driver's bank 0, by number (25 songs; bank 1 holds the effects:
    // boards/stv/sound_driver.h). Named where it was seen what plays them: each stage
    // played with Start at stage, out of harm, to its end
    Game Make() {
        Game game;
        game.songs = {
            {0, "stage_start", "As a game starts and between stages"},
            {1, "stage_1", "Stage 1"},
            {2, "stage_4", "Stage 4"},
            {3, "stage_6", "Stage 6"},
            {4, "stage_2", "Stage 2"},
            {5, "stage_7", "Stage 7"},
            {6, "stage_3", "Stage 3"},
            {7, "stage_5", "Stage 5"},
            {8, "song_08", "Song 08"},
            {9, "song_09", "Song 09"},
            {10, "song_10", "Song 10"},
            {11, "song_11", "Song 11"},
            {12, "song_12", "Song 12"},
            {13, "game_over", "Game over"},
            {14, "stage_clear", "A stage cleared"},
            {15, "name_entry", "Name entry"},
            {16, "stage_4_later", "Stage 4, its later part"},
            {17, "song_17", "Song 17"},
            {18, "stage_5_late", "Stage 5's second tune, late in it (its boss, probably)"},
            {19, "stage_3_late", "Stage 3's second tune, late in it (its boss, probably)"},
            {20, "stage_6_late", "Stage 6's second tune, late in it (its boss, probably)"},
            {21, "boss", "A boss: stage 2's and stage 7's"},
            {22, "boss_2", "A boss: stage 4's; stage 8 begins with it"},
            {23, "stage_8_late", "Stage 8's second tune (its boss, probably)"},
            {24, "title", "The title"},
        };
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game begins at the stage chosen. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7", "Stage 8"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt the ship. (It wears the shield's silver.)", OutOfHarm, {}, true},
            {"endless_ships", "Ships never run out", "The last ship is never the last: the game does not end for want of one.", EndlessShips},
            {"endless_bombs", "Bombs never run out", "There are always three bombs.", EndlessBombs},
            {"full_power", "Full power", "The weapon is always at its strongest.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body | 1u << HitBox::Ground;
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
