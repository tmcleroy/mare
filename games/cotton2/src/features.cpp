// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Cotton 2: what the game adds to the front end: its practice tools and hit boxes (runtime/practice.h).
#include "../../../boards/stv/success_hits.h"
#include "../../../runtime/practice.h"

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // The game is one program that stays (06010000) and one a scene, read from the cartridge by name to 0606C000: 3 to 9 the seven
    // stages (ST1.BIN to ST7.BIN), 10 to 17 the story between them (VS0.BIN...), 18 the ranking. Each scene's own variables are at other
    // places than the last one's, so the players are found through the collision library's lists, which stay.
    constexpr uint32_t kNextScene = 0x0603E308, kNextName = 0x0603E30C; // (a byte; its name's address, 0 once it is read)
    constexpr uint32_t kScene = 0x0604EA32;                             // (a byte: the scene on now)
    constexpr uint32_t kStageName = 0x06036898, kNameSize = 8;          // ("ST1.BIN", and the others behind it)
    constexpr uint32_t kShow = 0x0604E530;                              // (a byte: the attract mode's play, where nothing hurts either)
    constexpr uint32_t kFirstStage = 3, kLastStage = 9;
    constexpr uint32_t kHits = 0x06047344;
    constexpr uint32_t kCamera = 0x06047B00; // (where the picture looks: boards/stv/success_hits.h. It goes up and down with the players)
    enum List { kPlayers = 0, kMagic = 2, kShots = 3, kEnemies = 6, kBullets = 8 };
    // Of a player: life and the most there is, words; frames in which nothing hurts, words; the shot's level, 0 to 4, a long word
    constexpr uint32_t kLife = 0x170, kMostLife = 0x172, kSafe = 0xDC0, kSafeToo = 0xDC4, kLevel = 0xDA0, kMostLevel = 4;
    // What the screen shows of a player is an object's of its own, at the same place in every stage, the second player's kSecond further:
    // +4 bit 5: there; +8: its variables. The life bar's: how long it is, the life it stands for, how long it is when full, how long it is
    // drawn, how long what trails behind it is to be, and frames to that one's next step (0: still). The level's: its picture, LV1's and those behind it
    constexpr uint32_t kNumber = 0x4E6; // (of a player, a byte: 0 or 1)
    constexpr uint32_t kLifeBar = 0x060DC24C, kLevelSign = 0x060DC354, kSecond = 0x18C;
    constexpr uint32_t kBar = 0x118, kBarLife = 0x11A, kBarFull = 0x11C, kBarDrawn = 0x126, kTrailTo = 0x12C, kTrailWait = 0x120, kSignPicture = 0x4A, kLevel1Picture = 156;

    template <typename Do>
    void EachPlayer(const Board &b, Do what) {
        stv::SuccessHits(b, kHits, kCamera).EachOwner(kPlayers, [&](uint32_t player) {
            if (const uint32_t most = Get(b, player + kMostLife, 2); most && most < 0x100) {
                what(player);
            }
        });
    }
    // (0: not on the screen)
    uint32_t Shown(const Board &b, uint32_t object, uint32_t player) {
        object += Get(b, player + kNumber, 1) ? kSecond : 0;
        return Get(b, object, 4) && Get(b, object + 4, 4) & 0x20 ? Get(b, object + 8, 4) : 0;
    }
    bool Playing(const Board &b) {
        const uint32_t scene = Get(b, kScene, 1);
        bool in = false;
        if (scene >= kFirstStage && scene <= kLastStage && !Get(b, kShow, 1)) {
            EachPlayer(b, [&](uint32_t) { in = true; });
        }
        return in;
    }

    // A new game goes from the opening story to stage 1's program, asked for by name: another stage's is as good
    void StartStage(Board &b, int choice) {
        if (choice > 1 && Get(b, kNextScene, 1) == kFirstStage && Get(b, kNextName, 4) == kStageName && !Get(b, kShow, 1)) {
            const uint32_t stage = static_cast<uint32_t>(choice) - 1;
            Put(b, kNextScene, kFirstStage + stage, 1);
            Put(b, kNextName, kStageName + kNameSize * stage, 4);
        }
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) {
            for (const uint32_t safe : {kSafe, kSafeToo}) {
                if (Get(b, player + safe, 2) < 2) {
                    Put(b, player + safe, 2, 2);
                }
            }
        });
    }
    // (below nothing: she is falling already)
    void EndlessLife(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) {
            const uint32_t life = Get(b, player + kLife, 2), most = Get(b, player + kMostLife, 2);
            if (life && life < most) {
                Put(b, player + kLife, most, 2);
                if (const uint32_t bar = Shown(b, kLifeBar, player)) {
                    for (const uint32_t length : {kBar, kBarDrawn, kTrailTo}) {
                        Put(b, bar + length, Get(b, bar + kBarFull, 2), 2);
                    }
                    Put(b, bar + kBarLife, most, 2);
                    Put(b, bar + kTrailWait, 1, 2);
                }
            }
        });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) {
            Put(b, player + kLevel, kMostLevel, 4);
            if (const uint32_t sign = Shown(b, kLevelSign, player)) {
                Put(b, sign + kSignPicture, kLevel1Picture + kMostLevel, 2);
            }
        });
    }

    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        const stv::SuccessHits hits(b, kHits, kCamera);
        hits.Add(kEnemies, HitBox::Body, out);
        hits.Add(kMagic, HitBox::Shot, out);
        hits.Add(kShots, HitBox::Shot, out);
        hits.Add(kBullets, HitBox::Bullet, out);
        hits.Add(kPlayers, HitBox::Ship, out);
    }

    // The custom soundtrack's songs. The game copies each tune into its sound driver's bank 0 and plays it as that bank's song 0,
    // so a tune is told by its data (boards/stv/sound_driver.h SongHash). All 25 are in the cart ROMs as such banks, whole (a bank
    // of one song at a 16-byte boundary, its sequence starting 01 E0): numbered here 1 to 6 as first heard, then by stage (each
    // stage played with Start at stage, MARE_MUSIC_LOG=1); 24 and 25 were not heard. A tune not listed still counts as music
    // (frontend/main.cpp: a playlist plays on for it)
    constexpr struct {
        uint32_t data;
        uint16_t number;
    } kTunes[] = {
        {0x822c3539, 1},
        {0x448f86c5, 2},
        {0x26b59d97, 3},
        {0x411bebe8, 4},
        {0xc49b1d28, 5},
        {0x3300866b, 6},
        {0x27a2214f, 7},
        {0x8fd8b106, 8},
        {0x25e3d00b, 9},
        {0xdbfeb494, 10},
        {0x54ce0236, 11},
        {0x5016894a, 12},
        {0xa70cdbc5, 13},
        {0xeb8871d9, 14},
        {0xf4e3404d, 15},
        {0x68d7a393, 16},
        {0xb08c958b, 17},
        {0x31fc352b, 18},
        {0x782e4280, 19},
        {0x6dc6775c, 20},
        {0xa433b39a, 21},
        {0x90b59d93, 22},
        {0x54e695ac, 23},
        {0x9bee4e77, 24},
        {0x3e82a908, 25},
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
        game.controlsWait = 2;
        game.songs = {
            {1, "story", "The story: the opening, and in the ending"},
            {2, "stage_1", "Stage 1"},
            {3, "continue", "Continue?"},
            {4, "game_over", "Game over"},
            {5, "ranking", "The ranking"},
            {6, "title", "The title"},
            {7, "stage_1_boss", "Stage 1's boss"},
            {8, "boss_beaten", "A boss beaten"},
            {9, "bonus", "The bonus points"},
            {10, "talk", "The talk between stages"},
            {11, "talk_2", "The talk between stages, the other tune"},
            {12, "stage_2", "Stage 2"},
            {13, "stage_2_boss", "Stage 2's second tune (its boss, as in stage 1)"},
            {14, "stage_3", "Stage 3"},
            {15, "stage_3_boss", "Stage 3's second tune (its boss, as in stage 1)"},
            {16, "stage_4", "Stage 4"},
            {17, "stage_4_boss", "Stage 4's second tune (its boss, as in stage 1)"},
            {18, "stage_5", "Stage 5"},
            {19, "stage_5_boss", "Stage 5's second tune (its boss, as in stage 1)"},
            {20, "stage_6", "Stage 6"},
            {21, "stage_6_boss", "Stage 6's second tune (its boss, as in stage 1), and in the ending"},
            {22, "stage_7", "Stage 7"},
            {23, "ending", "The ending: Congratulations"},
            {24, "song_24", "In the ROM, not heard yet"},
            {25, "song_25", "In the ROM, not heard yet"},
        };
        game.musicSong = MusicSong;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game goes to the stage chosen after the opening story. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt you.", OutOfHarm},
            {"endless_life", "Life never runs out", "Hits still land, but life is put back at once.", EndlessLife},
            {"full_power", "Full power", "The shot is always at its highest level.", FullPower},
        };
        d.hitBoxes = HitBoxes;
        d.hitKinds = 1u << HitBox::Ship | 1u << HitBox::Bullet | 1u << HitBox::Body | 1u << HitBox::Shot;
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
