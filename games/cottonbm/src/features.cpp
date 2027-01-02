// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Cotton Boomerang: what the game adds to the front end: its practice tools, hit boxes (runtime/practice.h) and songs. It is made from
// Cotton 2 (games/cotton2/src/features.cpp): the same collision library and scenes read by name, at other addresses.
#include "../../../boards/stv/success_hits.h"
#include "../../../runtime/practice.h"

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // A scene's program is read from the cartridge by its name: 6 to 12 the stages (ST1.BIN to ST7.BIN), others the choice of
    // characters, the ranking and so on
    constexpr uint32_t kNextScene = 0x0603811C, kNextName = 0x06038120; // (a byte; its name's address, 0 once it is read)
    constexpr uint32_t kScene = 0x060438D6;                             // (a byte: the scene on now)
    constexpr uint32_t kStageName = 0x060356A0, kNameSize = 8;          // ("ST1.BIN", and the others behind it)
    constexpr uint32_t kShow = 0x060438D9;                              // (a byte: the attract mode's play)
    constexpr uint32_t kFirstStage = 6, kLastStage = 12;
    constexpr uint32_t kHits = 0x0603C1B8;
    // Where the picture looks: added to the place of everything that is drawn, x and y in 16.16 (12 down in the stages)
    constexpr uint32_t kCamera = 0x0603E83C;
    enum List { kPlayers = 0, kMagic = 2, kShots = 3, kEnemies = 6, kBullets = 8 };
    // Of a player: which one, a byte; which of the three characters flies, a byte (a change or a loss goes on to the next: 3 is none
    // left); each character's shot level, 0 to 4, words; crystals, 0 to 5, a word; frames in which nothing hurts, a word; the same
    // for what crushes (the ice of stage 4, the blades of stage 6), which does not ask the first
    constexpr uint32_t kNumber = 0x538, kFlying = 0x539, kLevels = 0xDDC, kCrystals = 0xDE8, kSafe = 0xE22, kUncrushed = 0xE1E;
    constexpr uint32_t kCharacters = 3, kMostLevel = 4, kMostCrystals = 5;
    // (The game can count more than one of those frames off in one of ours: with 2 held the count was seen at 0)
    constexpr uint32_t kStaySafe = 8;
    // What the screen shows of a player is an object's of its own, at the same place in every stage, the second player's kSecond further:
    // +4 bit 5: there; +C: its variables. The crystals' row: how many. (The levels' signs, 060CA558 and each F0 further, cannot be
    // written: their picture is loaded by the game when it raises a level itself)
    constexpr uint32_t kCrystalRow = 0x060CA768, kSecond = 0x330, kRowCount = 0xC0;

    template <typename Do>
    void EachPlayer(const Board &b, Do what) {
        stv::SuccessHits(b, kHits).EachOwner(kPlayers, [&](uint32_t player) {
            if (Get(b, player + kNumber, 1) < 2 && Get(b, player + kFlying, 1) < kCharacters) {
                what(player);
            }
        });
    }
    // (0: not on the screen)
    uint32_t Shown(const Board &b, uint32_t object, uint32_t player) {
        object += Get(b, player + kNumber, 1) ? kSecond : 0;
        return Get(b, object + 8, 4) && Get(b, object + 4, 4) & 0x20 ? Get(b, object + 0xC, 4) : 0;
    }
    bool Playing(const Board &b) {
        const uint32_t scene = Get(b, kScene, 1);
        bool in = false;
        if (scene >= kFirstStage && scene <= kLastStage && !Get(b, kShow, 1)) {
            EachPlayer(b, [&](uint32_t) { in = true; });
        }
        return in;
    }

    // A new game goes from the choice of characters to stage 1's program, asked for by name: another stage's is as good
    void StartStage(Board &b, int choice) {
        if (choice > 1 && Get(b, kNextScene, 1) == kFirstStage && Get(b, kNextName, 4) == kStageName && !Get(b, kShow, 1)) {
            const uint32_t stage = static_cast<uint32_t>(choice) - 1;
            Put(b, kNextScene, kFirstStage + stage, 1);
            Put(b, kNextName, kStageName + kNameSize * stage, 4);
        }
    }
    void OutOfHarm(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) {
            for (const uint32_t count : {kSafe, kUncrushed}) {
                if (Get(b, player + count, 2) < kStaySafe) {
                    Put(b, player + count, kStaySafe, 2);
                }
            }
        });
    }
    void EndlessShips(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) { Put(b, player + kFlying, 0, 1); });
    }
    void EndlessBombs(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) {
            Put(b, player + kCrystals, kMostCrystals, 2);
            if (const uint32_t row = Shown(b, kCrystalRow, player)) {
                Put(b, row + kRowCount, kMostCrystals, 2);
            }
        });
    }
    void FullPower(Board &b, int) {
        EachPlayer(b, [&](uint32_t player) {
            for (uint32_t i = 0; i < kCharacters; i++) {
                Put(b, player + kLevels + 2 * i, kMostLevel, 2);
            }
        });
    }

    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        const stv::SuccessHits hits(b, kHits);
        hits.Add(kEnemies, HitBox::Body, out);
        hits.Add(kMagic, HitBox::Shot, out);
        hits.Add(kShots, HitBox::Shot, out);
        hits.Add(kBullets, HitBox::Bullet, out);
        hits.Add(kPlayers, HitBox::Ship, out);
        const float right = static_cast<float>(static_cast<int32_t>(Get(b, kCamera, 4))) / 65536;
        const float down = static_cast<float>(static_cast<int32_t>(Get(b, kCamera + 4, 4))) / 65536;
        for (HitBox &box : out) {
            box.x0 += right, box.x1 += right;
            box.y0 += down, box.y1 += down;
        }
    }

    // The custom soundtrack's songs: each is its sound driver's bank 0, song 0, as in Cotton 2, so a tune is told by its data
    // (boards/stv/sound_driver.h SongHash). All 22 are in the cart ROMs (15 of them Cotton 2's too), and each was heard where its name
    // says (each stage played with Start at stage, MARE_MUSIC_LOG=1)
    constexpr struct {
        uint32_t data;
        uint16_t number;
    } kTunes[] = {
        {0x3300866b, 1},
        {0x36b30f46, 2},
        {0x448f86c5, 3},
        {0x27a2214f, 4},
        {0x5016894a, 5},
        {0xa70cdbc5, 6},
        {0xeb8871d9, 7},
        {0xf4e3404d, 8},
        {0x68d7a393, 9},
        {0xb08c958b, 10},
        {0xffc6231e, 11},
        {0x782e4280, 12},
        {0xecbc86e1, 13},
        {0x190ad65d, 14},
        {0x11d5432b, 15},
        {0x8fd8b106, 16},
        {0x25e3d00b, 17},
        {0x54ce0236, 18},
        {0x3e82a908, 19},
        {0x19461f38, 20},
        {0x411bebe8, 21},
        {0x132421be, 22},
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
            {1, "title", "The title, once a coin is in"},
            {2, "character_select", "Choosing the characters"},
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
            {14, "stage_6_boss", "Stage 6's boss"},
            {15, "stage_7", "Stage 7, the last boss"},
            {16, "boss_beaten", "A boss beaten"},
            {17, "bonus", "The bonus points"},
            {18, "between", "Between stages, and Congratulations"},
            {19, "staff", "The staff"},
            {20, "continue", "Continue?"},
            {21, "game_over", "Game over"},
            {22, "ranking", "The ranking"},
        };
        game.musicSong = MusicSong;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage", "A new game goes to the stage chosen after the characters are. Off: the first, as the board.", StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7"}, true},
            {"out_of_harm", "Out of harm", "Nothing can hurt you.", OutOfHarm},
            {"endless_ships", "Characters never run out", "A character is still lost when hit, but the next one is always there.", EndlessShips},
            {"endless_bombs", "Crystals never run out", "There are always five crystals.", EndlessBombs},
            {"full_power", "Full power", "Every character's shot is always at its highest level. The LV signs catch up when a character is lost.", FullPower},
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
