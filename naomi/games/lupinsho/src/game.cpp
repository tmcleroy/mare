// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Lupin the Third: The Shooting: the game's features, and its cabinet's guns (runtime/gun_cabinet.h, games/lupinsho/PROGRESS.md)
#include "lupinsho.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"
#include "../../../runtime/gun_cabinet.h"

#include <algorithm>
#include <cstring>

namespace naomicomp {

namespace {
    namespace l = lupinsho;

    enum Feature { kFreePlay, kStraightToTitle, kSight, kSightSize, kGunSensitivity, kGunGyro, kBoardDifficulty, kBoardLife, kInfiniteHearts, kInfiniteBullets };

    uint32_t Read32(Naomi &naomi, uint32_t address) {
        uint32_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    void Write32(Naomi &naomi, uint32_t address, uint32_t v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }

    float ReadFloat(Naomi &naomi, uint32_t address) {
        float v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    void WriteFloat(Naomi &naomi, uint32_t address, float v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }

    int Value(const std::vector<int> &values, Feature f) {
        return static_cast<size_t>(f) < values.size() ? values[f] : 0;
    }

    // A gun's channel for a place in the picture, by the game's own adjustment turned round: the shot then lands where the
    // player points, whatever the board's memory holds (to the channel's step, three pixels across, as on the board).
    // Before the settings are read (all zeros) the whole channel over the picture
    struct Adjusted {
        Naomi &naomi;
        uint16_t operator()(int player, int down, int at) const {
            const uint8_t *six = &naomi.ram[(l::kGunAdjust + l::kGunAdjustSize * static_cast<uint32_t>(player)) & (SH4::kRamSize - 1)];
            const int low = six[2 * down], high = six[2 * down + 1], middle = six[4 + down], half = down ? 240 : 320;
            const int span = at >= half ? high - middle : middle - low, from = at - half;
            if (span == 0) {
                return gun_cabinet::PictureWide{}(player, down, at);
            }
            const int step = from * span, near = (step + ((step < 0) ? -half / 2 : half / 2)) / half;
            return static_cast<uint16_t>(std::clamp(middle + near, 0, 255) << 8);
        }
    };

    bool GameThere(Naomi &naomi) {
        return Read32(naomi, l::kCode) == l::kCodeThere;
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy of the
    // board's memory; the board's own memory (what the test menu saves) is not changed, and the game's own value is put
    // back when "As the board is set" is chosen again (as games/hotd2's)
    struct BoardSetting {
        Feature feature;
        uint32_t at;
        int least, most; // (the lowest value, the second choice, and the highest)
    };
    constexpr BoardSetting kBoard[2] = {{kBoardDifficulty, l::kDifficulty, 1, 8}, {kBoardLife, l::kLife, 3, 8}};
    int16_t g_boardOwn[2] = {-1, -1}, g_boardPut[2] = {-1, -1};
    void BoardFrame(Naomi &naomi, const std::vector<int> &values) {
        for (int n = 0; n < 2; n++) {
            const BoardSetting &b = kBoard[n];
            const uint8_t was = naomi.ram[b.at & (SH4::kRamSize - 1)];
            if (was < b.least || was > b.most) {
                return; // (not read from the board yet)
            }
            const int choice = Value(values, b.feature);
            if (choice > 0 && choice <= b.most - b.least + 1) {
                const int put = b.least + choice - 1;
                if (g_boardPut[n] < 0 || was != g_boardPut[n]) {
                    g_boardOwn[n] = was;
                }
                if (was != put) {
                    *naomi.RamWrite(b.at, 1) = static_cast<uint8_t>(put);
                }
                g_boardPut[n] = static_cast<int16_t>(put);
            } else if (g_boardPut[n] >= 0) {
                if (was == g_boardPut[n] && g_boardOwn[n] >= 0) {
                    *naomi.RamWrite(b.at, 1) = static_cast<uint8_t>(g_boardOwn[n]);
                }
                g_boardOwn[n] = g_boardPut[n] = -1;
            }
        }
    }

    // The credits: Free play, and Straight to the title. That cuts the script's waits short as the board starts (the warning
    // and the logos), and has a credit come in as the show's first film begins, which brings the title on at once, as a
    // coin there does; with no free play the credit is taken back as soon as the title is on its way
    void CreditsFrame(Naomi &naomi, bool freePlay, bool straight) {
        const uint32_t credits = Read32(naomi, l::kCredits);
        if (straight && naomi.frame < 1500) {
            const float showing = ReadFloat(naomi, l::kShowing);
            if (showing != l::kAttract && showing != l::kGame && credits == 0) {
                if (const uint32_t wait = Read32(naomi, l::kScriptWait); wait > 1 && wait <= 600) {
                    Write32(naomi, l::kScriptWait, 1);
                }
                return; // (the credits at 0 until the film, so that one coming in is seen)
            }
            if (showing == l::kAttract && credits == 0) {
                Write32(naomi, l::kCredits, freePlay ? 9 : 1);
                return;
            }
            if (showing == l::kTitle && credits == 1 && !freePlay) {
                Write32(naomi, l::kCredits, 0);
                return;
            }
        }
        if (freePlay && credits < 2) { // (two players can join)
            Write32(naomi, l::kCredits, 9);
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        gun_cabinet::Guns(naomi.mie.inputs, Adjusted{naomi});
        if (!GameThere(naomi)) {
            return;
        }
        BoardFrame(naomi, values);
        for (uint32_t p = 0; p < 2; p++) {
            // (a player's hearts kept at 3 once a game has given them some: none is no game, or the continue screen)
            const float hearts = ReadFloat(naomi, l::kHearts + 4 * p);
            if (Value(values, kInfiniteHearts) && hearts > 0 && hearts < 3) {
                WriteFloat(naomi, l::kHearts + 4 * p, 3);
            }
            // (the gun kept loaded with what it holds: no reloading needed; a reload still works)
            const float most = ReadFloat(naomi, l::kMagazine + 4 * p);
            if (Value(values, kInfiniteBullets) && hearts > 0 && most > 0 && ReadFloat(naomi, l::kBullets + 4 * p) < most) {
                WriteFloat(naomi, l::kBullets + 4 * p, most);
            }
        }
        CreditsFrame(naomi, Value(values, kFreePlay) != 0, Value(values, kStraightToTitle) != 0);
    }

    bool Playing(Naomi &naomi) {
        return GameThere(naomi) && ReadFloat(naomi, l::kShowing) == l::kGame &&
               (ReadFloat(naomi, l::kHearts) > 0 || ReadFloat(naomi, l::kHearts + 4) > 0);
    }

    void AfterFrame(Naomi &naomi, const std::vector<int> &values) {
        gun_cabinet::Sights(naomi, Value(values, kSight), Value(values, kSightSize),
                            GameThere(naomi) && ReadFloat(naomi, l::kHearts + 4) > 0);
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the warning, the logos and the opening film at start-up. Off: as the board does.", recomp::kFeatureEnhanced, {}},
            {"sight", "Game", "Crosshair",
             "Shows where each gun points. Red: player 1. Blue: player 2. Fades three seconds after you stop.",
             recomp::kFeatureEnhanced, {"Off", "Cross and ring", "Small cross"}},
            {"sight_size", "Game", "Crosshair size",
             "How large the crosshair is on the picture, the same at every resolution.", 0,
             {"Medium", "Large", "Extra large", "Small"}, {"medium", "large", "xlarge", "small"}},
            {"gun_sensitivity", "Game", "Aim sensitivity",
             "How fast the sticks, the D-pad and the gyro move the sight. 5: the usual speed.", recomp::kFeatureSlider | recomp::kFeatureMiddle,
             {"10", "9", "8", "7", "6", "5", "4", "3", "2", "1", "0"}},
            {"gun_gyro", "Game", "Aim with the gyro",
             "Turning a pad with a gyro (Steam Deck, DualSense, Switch Pro) moves its player's sight.", 0, {}},
            {"board_difficulty", "Board", "Game difficulty",
             "GAME DIFFICULTY in the game's test menu, 1 the easiest. Default: 4.", 0,
             {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8"}},
            {"board_life", "Board", "Hearts",
             "LIFE in the game's test menu: the hearts a game begins with. Default: 3.", 0,
             {"As the board is set", "3", "4", "5", "6", "7", "8"}},
            {"infinite_hearts", "Cheats", "Infinite hearts",
             "A player's hearts never run out: no continue screen.", 0, {}},
            {"infinite_bullets", "Cheats", "Infinite bullets",
             "The gun never runs dry, so there is no need to reload.", 0, {}},
        };
        g.wideDescription = "16:9 in play and its scenes: more of each place shown. The guns still shoot only within the board's "
                            "own picture, in the middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1; // (the trigger, which the game reads every other frame; the title takes Start two sooner)
        g.afterFrame = AfterFrame;
        g.playing = Playing;
        g.lagPress = gun_cabinet::kTrigger;
        return g;
    }();
    return game;
}

} // namespace naomicomp
