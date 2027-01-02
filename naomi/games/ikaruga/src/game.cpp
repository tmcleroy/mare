// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Ikaruga: the game's features (games/ikaruga/PROGRESS.md)
#include "ikaruga.h"
#include "../../../recomp-common/menu_turn.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/box_rows.h"
#include "../../../runtime/game.h"
#include "../../../runtime/soundtrack.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace naomicomp {

namespace {
    namespace ik = ikaruga;

    enum Feature { kFreePlay, kStraightToTitle, kInfiniteShips, kGaugeFull, kUnhittable, kKeepChain, kStartChapter,
                   kHitBoxes, kChainReadout, kInputDisplay, kScreen, kScanlineDirection, kBoardDifficulty, kBoardExtend, kBoardStock,
                   kStraightToBoss, kMenuOrientation };

    // (the input display's names for the board's buttons 1 to 6)
    const char *const kButtonNames[6] = {"S", "P", "R", "4", "5", "6"};

    training::InputHistory g_inputs;
    int g_startChapter = 0; // (the Start at chapter choice, for the scene loop's native call: 0 the game's own)
    bool g_unhittableWas = false;
    bool g_keepChain = false;
    // Straight to the boss: wanted (the switch), and under way (a game begun from the mode select, run on unseen by the
    // program, Game::runOn, until its chapter's boss is held for: AtScriptHold), with its frames so far
    bool g_toBossWanted = false, g_toBoss = false;
    uint32_t g_toBossFrames = 0;
    constexpr uint32_t kToBossMost = 40000; // (frames: the longest chapter's boss comes at about 13,000)

    uint8_t &Byte(Naomi &naomi, uint32_t address) {
        return *naomi.RamWrite(address, 1);
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy
    // (ikaruga.h, kSettings); the board's own memory and what its test menu shows are not changed, and the board's
    // own is put back when "As the board is set" is chosen again
    struct BoardSetting {
        uint32_t at;
        std::vector<uint8_t> values; // (the byte for each choice after the first)
    };
    const BoardSetting kBoardSettings[3] = {
        {ik::kSetDifficulty, {3, 0, 1, 2}},
        {ik::kSetExtend, {0, 1, 2, 3}},
        {ik::kSetStock, {1, 2, 3, 4, 5, 6, 7, 8, 9}},
    };
    int16_t g_boardOwn[3] = {-1, -1, -1};
    void BoardFrame(Naomi &naomi, const std::vector<int> &values) {
        // (only once the game has its settings: the block's first bytes are 00 01, the board's memory read)
        if (Byte(naomi, ik::kSettings + 1) != 1) {
            return;
        }
        for (int n = 0; n < 3; n++) {
            const size_t index = static_cast<size_t>(kBoardDifficulty + n);
            const int choice = index < values.size() ? values[index] : 0;
            uint8_t &now = Byte(naomi, kBoardSettings[n].at);
            if (choice > 0 && static_cast<size_t>(choice) <= kBoardSettings[n].values.size()) {
                if (g_boardOwn[n] < 0) {
                    g_boardOwn[n] = now;
                }
                now = kBoardSettings[n].values[static_cast<size_t>(choice) - 1];
            } else if (g_boardOwn[n] >= 0) {
                now = static_cast<uint8_t>(g_boardOwn[n]);
                g_boardOwn[n] = -1;
            }
        }
    }

    uint32_t Read32(Naomi &naomi, uint32_t address) {
        uint32_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    void Write32(Naomi &naomi, uint32_t address, uint32_t v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }

    // A player's record (0: none), and whether the player is in the game (coming in, playing or hit)
    uint32_t Record(Naomi &naomi, int player) {
        const uint32_t at = Read32(naomi, ik::kRecords + 4 * static_cast<uint32_t>(player));
        if ((at & 0x1FFFFFFFu) < 0x0C000000u || (at & 0x1FFFFFFFu) >= 0x0E000000u || Byte(naomi, at + ik::kRecordNumber) != player) {
            return 0;
        }
        return at;
    }
    uint16_t Read16(Naomi &naomi, uint32_t address) {
        uint16_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 2);
        return v;
    }
    float ReadFloat(Naomi &naomi, uint32_t address) {
        float v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }
    bool InRam(uint32_t address) {
        const uint32_t a = address & 0x1FFFFFFFu;
        return a >= 0x0C000000u && a < 0x0E000000u;
    }

    bool InGame(Naomi &naomi, uint32_t record) {
        const uint8_t state = record ? Byte(naomi, record + ik::kRecordState) : 0;
        return state == ik::kStateComing || state == ik::kStatePlaying || state == ik::kStateHit;
    }

    // Start at chapter: as the dispatcher is to start the mode select's next scene (chapter 1's), the chosen chapter's
    // instead
    bool AtSceneStart(SH4 &, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        uint8_t &next = Byte(naomi, ik::kNextScene);
        if (Byte(naomi, ik::kScene) == ik::kSceneModeSelect && next == ik::kSceneChapterOne) {
            g_toBoss = g_toBossWanted;
            g_toBossFrames = 0;
        }
        if (g_startChapter > 1 && Byte(naomi, ik::kScene) == ik::kSceneModeSelect && next == ik::kSceneChapterOne) {
            next = static_cast<uint8_t>(ik::kSceneChapterOne + g_startChapter - 1);
        }
        return false;
    }

    // Keep the chain: as a kill is counted, one of the other colour in the middle of three finds no three begun (the
    // status put to none first), so it begins its own and the chain goes on. Nothing kept outside the board's memory
    bool AtChainKill(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        const uint32_t player = cpu.R[4] & 0xFF, colour = cpu.R[5] & 0xFF;
        if (g_keepChain && player < 2 && (colour == 1 || colour == 2)) {
            uint8_t &status = Byte(naomi, ik::kChainStatus + player);
            const uint32_t now = status >> 4, count = status & 0x0F;
            if (now != 0 && now != colour && count != 3) {
                status = 0;
            }
        }
        return false;
    }

    // Straight to the boss: a chapter's script holding for its boss (op 2 at the boss's place) is there
    bool AtScriptHold(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (g_toBoss) {
            const uint32_t at = Read32(naomi, cpu.R[4] + 4);
            for (uint32_t boss : ik::kBossHolds) {
                if (at == boss) {
                    g_toBoss = false;
                }
            }
        }
        return false;
    }
    // The custom soundtrack: the commands the game sends its sound driver (16 bytes each, from the block the transfer's
    // descriptor names), slot 0's being its music: a stop, then a play of the song by its number
    bool AtSoundSend(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        const uint32_t from = Read32(naomi, cpu.R[4] + ik::kSendFrom) & 0x1FFFFFFFu, length = Read32(naomi, cpu.R[4] + ik::kSendLength);
        for (uint32_t at = 0; at + 16 <= length && at < 0x1000; at += 16) {
            const uint32_t word = Read32(naomi, (from + at) | 0x8C000000u);
            if (((word >> 8) & 0xFF) != 0xFF || ((word >> 16) & 0xFF) != ik::kMusicSlot) {
                continue;
            }
            if ((word & 0xFF) == ik::kSoundStop) {
                TheSoundtrack().Asked(-1, naomi.frame);
            } else if ((word & 0xFF) == ik::kSoundPlay) {
                TheSoundtrack().Asked(static_cast<int32_t>(Read32(naomi, (from + at + 4) | 0x8C000000u) & 0xFFFF), naomi.frame);
            }
        }
        return false;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(ik::kSoundSend, AtSoundSend, &naomi);
        naomi.cpu.SetNativeCall(ik::kScriptHold, AtScriptHold, &naomi);
        g_toBoss = false;
        naomi.cpu.SetNativeCall(ik::kSceneStart, AtSceneStart, &naomi);
        naomi.cpu.SetNativeCall(ik::kChainKill, AtChainKill, &naomi);
    }

    // The Counters gadget's lines: the chain readout's, a counter a line, for each player in the game ("P2" before the
    // second's where both are)
    std::string Counters(Naomi &naomi) {
        std::string out;
        const bool both = InGame(naomi, Record(naomi, 0)) && InGame(naomi, Record(naomi, 1));
        for (int player = 0; player < 2; player++) {
            if (!InGame(naomi, Record(naomi, player))) {
                continue;
            }
            const uint32_t two = 2 * static_cast<uint32_t>(player);
            const std::string who = both ? (player ? "P2 " : "P1 ") : "";
            out += (out.empty() ? "" : "\n") + who + "CHAIN " + std::to_string(Read16(naomi, ik::kChain + two)) + "\n" + who + "MAX " +
                   std::to_string(Read16(naomi, ik::kMaxChain + two)) + "\n" + who + "ALL " + std::to_string(Read16(naomi, ik::kChains + two)) +
                   "\n" + who + "ENERGY " + std::to_string(Byte(naomi, ik::kGauge + static_cast<uint32_t>(player)));
        }
        return out;
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto value = [&](Feature f) { return static_cast<size_t>(f) < values.size() ? values[f] : 0; };
        auto on = [&](Feature f) { return value(f) != 0; };
        // Free play: the credits kept up (two players can join)
        if (on(kFreePlay) && Read32(naomi, ik::kCredits) < 2) {
            Write32(naomi, ik::kCredits, 9);
        }
        // Straight to the title: the boot's brightness screen (the scene before the attract loop) taken past with
        // Start, as its own words say: pressed and let go by turns, by the board's frame (so rollback and the practice
        // point find it as it was); the game then goes to its title
        if (on(kStraightToTitle) && Byte(naomi, ik::kScene) == ik::kSceneBoot && (naomi.frame / 6) % 2 == 0) {
            naomi.mie.inputs.player[0] |= 0x8000;
        }
        BoardFrame(naomi, values);
        g_startChapter = value(kStartChapter) ? value(kStartChapter) + 1 : 0;
        g_toBossWanted = on(kStraightToBoss);
        if (g_toBoss && (++g_toBossFrames > kToBossMost || Byte(naomi, ik::kScene) < ik::kSceneModeSelect)) {
            g_toBoss = false; // (not found in time, or the game over)
        }
        const bool shielded = on(kUnhittable) || g_toBoss;
        for (int player = 0; player < 2; player++) {
            const uint32_t record = Record(naomi, player);
            if (!InGame(naomi, record)) {
                continue;
            }
            // Infinite ships: the stock kept at the start's two (a ship lost comes back as the next is taken)
            if (on(kInfiniteShips) && Byte(naomi, ik::kStock + player) < ik::kStockStart) {
                Byte(naomi, ik::kStock + player) = ik::kStockStart;
            }
            // Release gauge full: all twelve boxes, so every release is a full one
            if (on(kGaugeFull)) {
                Byte(naomi, ik::kGauge + player) = ik::kGaugeFull;
            }
            // Can't be hit: the record's first flag byte's bit, which the playing state's test reads (and the game
            // leaves alone in play); taken off again when the switch is
            uint8_t &flags = Byte(naomi, record);
            if (shielded) {
                flags |= ik::kUnhittable;
            } else if (g_unhittableWas) {
                flags &= static_cast<uint8_t>(~ik::kUnhittable);
            }
        }
        g_unhittableWas = shielded;
        g_keepChain = on(kKeepChain);
        std::vector<HudLine> lines;
        // The chain readout: each player in the game's chain, the most in a row and the chapter's in all, and the
        // release gauge as the energy absorbed (of 120), under the game's own chain status
        if (on(kChainReadout)) {
            for (int player = 0; player < 2; player++) {
                if (!InGame(naomi, Record(naomi, player))) {
                    continue;
                }
                const uint32_t two = 2 * static_cast<uint32_t>(player);
                char text[96];
                snprintf(text, sizeof text, "CHAIN %u  MAX %u  ALL %u  ENERGY %u", Read16(naomi, ik::kChain + two),
                         Read16(naomi, ik::kMaxChain + two), Read16(naomi, ik::kChains + two),
                         Byte(naomi, ik::kGauge + static_cast<uint32_t>(player)));
                HudLine line;
                line.x = player == 0 ? 0.01f : 0.99f;
                line.align = player == 0 ? -1 : 1;
                line.y = 0.125f;
                line.text = text;
                line.small = true;
                lines.push_back(line);
            }
        }
        if (on(kInputDisplay)) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], false);
                g_inputs.Hud(player, kButtonNames, lines);
            }
        } else {
            g_inputs.Clear();
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }
    // (the picture is two frames behind the bodies' places: the ship moved by the stick, its place against the picture)
    ShownBoxes g_picture(1);

    // The kinds of box, and the Hit boxes page's row for each (its first choice the color it has here)
    enum BoxKind : size_t { kBoxShip, kBoxField, kBoxBullet, kBoxBody, kBoxShot, kBoxTarget };
    constexpr boxes::Kind kBoxKinds[] = {
        {"hit_box_ship", "Player", "The only part of your ship that can be hit.", boxes::kYellow, 255, 255, 0},
        {"hit_box_field", "Absorbing field", "Where your ship absorbs bullets. By polarity: light blue for white, red for black.", boxes::kAsDrawn, 0, 0, 0, "By polarity"},
        {"hit_box_bullet", "Enemy bullets", "What each bullet hits with. By polarity: light blue for white, red for black.", boxes::kAsDrawn, 0, 0, 0, "By polarity"},
        {"hit_box_body", "Enemies", "What the enemies hit you with. By polarity: light blue for white, red for black.", boxes::kAsDrawn, 0, 0, 0, "By polarity"},
        {"hit_box_shot", "Player shots", "What your shots hit with. Shown with Everything.", boxes::kYellow, 255, 230, 0},
        {"hit_box_target", "Where enemies are hit", "Where your shots hurt the enemies. Shown with Everything.", boxes::kGreen, 60, 255, 60},
    };
    boxes::Colors g_boxColors(kBoxKinds);

    // Hit boxes: each body's sphere as the hit tests have it (ikaruga.h), drawn where the play is shown. The ship's core
    // in yellow, its absorbing field in its colour; the bullets and enemies that can hit it in their colour (white,
    // black as red); with Everything too the ship's shots (yellow) and where the enemies are hit (green)
    void AfterFrame(Naomi &naomi, const std::vector<int> &values) {
        const int choice = static_cast<size_t>(kHitBoxes) < values.size() ? values[kHitBoxes] : 0;
        if (choice == 0) {
            g_picture.Clear();
            return;
        }
        g_boxColors.Read(values);
        std::vector<HudBox> boxes;
        const auto colourOf = [&](uint32_t target, uint8_t &r, uint8_t &g, uint8_t &b) {
            const bool black = InRam(target) && (Byte(naomi, target + 2) & 3) == 2;
            r = black ? 255 : 170;
            g = black ? 70 : 225;
            b = black ? 70 : 255;
        };
        // (`target`: the body a color of its polarity is for)
        const auto circle = [&](BoxKind kind, float x, float y, float radius, bool fill, uint32_t target = 0) {
            HudBox box;
            colourOf(target, box.r, box.g, box.b);
            if (!g_boxColors.Put(kind, box)) {
                return;
            }
            const float s = ik::kShownScale;
            const float cx = 240.0f + s * x, cy = 320.0f - s * y, half = std::max(s * radius, 1.5f);
            box.left = (cx - half) / ik::kShownWidth;
            box.right = (cx + half) / ik::kShownWidth;
            box.top = (cy - half) / ik::kShownHeight;
            box.bottom = (cy + half) / ik::kShownHeight;
            box.fill = fill ? 255 : 0;
            box.round = true;
            boxes.push_back(box);
        };
        // (a list's bodies: the sphere each hits with, or is hit in)
        const auto each = [&](ik::BodyList list, bool hitsWith, auto &&draw) {
            uint32_t body = Read32(naomi, ik::kBodies + 8 * static_cast<uint32_t>(list));
            for (int n = 0; n < 512 && InRam(body); n++, body = Read32(naomi, body + 24)) {
                if (Byte(naomi, body + (hitsWith ? 4 : 5)) == 0) {
                    continue;
                }
                const uint32_t first = hitsWith ? 8 : 16;
                uint32_t sphere = Read32(naomi, body + first);
                if (sphere == 0) {
                    sphere = Read32(naomi, body + first + 4);
                }
                if (!InRam(sphere)) {
                    continue;
                }
                draw(Read32(naomi, body), ReadFloat(naomi, sphere), ReadFloat(naomi, sphere + 4), ReadFloat(naomi, sphere + 12));
            }
        };
        if (choice == 2) {
            each(ik::kShots, true, [&](uint32_t, float x, float y, float radius) { circle(kBoxShot, x, y, radius, false); });
            each(ik::kEnemies, false, [&](uint32_t, float x, float y, float radius) { circle(kBoxTarget, x, y, radius, false); });
        }
        each(ik::kFields, true, [&](uint32_t target, float x, float y, float radius) { circle(kBoxField, x, y, radius, false, target); });
        each(ik::kEnemies, true, [&](uint32_t target, float x, float y, float radius) { circle(kBoxBody, x, y, radius, false, target); });
        each(ik::kBullets, true, [&](uint32_t target, float x, float y, float radius) { circle(kBoxBullet, x, y, radius, true, target); });
        // (the cores last, over the rest: from the list, or for a ship that can't be hit, which puts none in, from
        // its record, where the game puts it: a quarter above the ship's place, 0.625 across)
        bool anyCore = false;
        each(ik::kCores, false, [&](uint32_t, float x, float y, float radius) {
            anyCore = true;
            circle(kBoxShip, x, y, radius, true);
        });
        if (!anyCore) {
            for (int player = 0; player < 2; player++) {
                const uint32_t record = Record(naomi, player);
                if (record && Byte(naomi, record + ik::kRecordState) == ik::kStatePlaying) {
                    circle(kBoxShip, ReadFloat(naomi, record + ik::kRecordX), ReadFloat(naomi, record + ik::kRecordY) + 0.25f, 0.625f, true);
                }
            }
        }
        g_picture.Frame(naomi, std::move(boxes));
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the brightness screen at start-up. Off: as the board does.",
             recomp::kFeatureEnhanced, {}},
            {"infinite_ships", session::kPage, "Infinite ships",
             "You always have two ships left, so the game never ends.", 0, {}},
            {"gauge_full", session::kPage, "Release gauge full",
             "The release gauge stays at all twelve boxes, so every release (button 3) is a full one.", 0, {}},
            {"unhittable", session::kPage, "Can't be hit",
             "Nothing hurts the ship: bullets and enemies pass through it.",
             0, {}},
            {"keep_chain", session::kPage, "Keep the chain",
             "Hitting the wrong colour doesn't end your chain: it starts the next three.",
             0, {}},
            {"start_chapter", session::kPage, "Start at chapter",
             "New games start at this chapter. The trial game only has 1 and 2.", 0,
             {"1", "2", "3", "4", "5"}},
            {"hit_boxes", session::kBoxPage, "Show hit boxes",
             "Everything adds your shots and where they hit the enemies.",
             0, {"Off", "What hits the ship", "Everything"}},
            {"chain_readout", session::kPage, "Chain readout",
             "Each player's chain, best chain, chapter total, and energy absorbed (of 120).",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. S shot, P polarity, R release.",
             0, {}},
            // (read by the program, port/main.cpp: the picture's turn; the shader's lines are the toolkit's Scanline direction)
            {"screen", "Display", "Rotate screen",
             "Turns the game and its menu, for a screen on its side. With CRT output on, the game is always on its side.",
             recomp::kFeatureLauncher, {"Upright", "Turned right", "Turned left"}},
            {"board_difficulty", "Board", "Difficulty",
             "DIFFICULTY in the game's test menu: user select (the player chooses), easy, normal or hard.", 0,
             {"As the board is set", "User select", "Easy", "Normal", "Hard"}},
            {"board_extend", "Board", "Extend", "EXTEND: the scores that give an extra ship (none, or type 1 to 3).", 0,
             {"As the board is set", "None", "Type 1", "Type 2", "Type 3"}},
            {"board_stock", "Board", "Player stock", "PLAYER STOCK: the ships a game starts with. Default: 3.", 0,
             {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8", "9"}},
            {"straight_to_boss", session::kPage, "Straight to the boss",
             "New games skip to the boss. Practice point is set there if it's on.",
             0, {}},
            // (read by the program: the menu and the readouts turned with the picture)
            {"menu_orientation", "Display", recomp::turn::kTitle, recomp::turn::kDescription, 0, recomp::turn::Choices(),
             {"off", "upright", "right", "upside_down", "left"}, {"off"}},
        };
        boxes::AddRows(g.features, kBoxKinds);
        g.beforeFrame = BeforeFrame;
        g.afterFrame = AfterFrame;
        // (the input lag readout: player 1 playing, the stick to the right moving the ship)
        g.playing = [](Naomi &naomi) {
            const uint32_t record = Record(naomi, 0);
            return record && Byte(naomi, record + ik::kRecordState) == ik::kStatePlaying;
        };
        g.lagPress = 0x0400;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 2;
        g.runOn = [](Naomi &) { return g_toBoss; };
        // (the custom soundtrack: the songs as the game asks its driver for them, src/ikaruga.h; the numbers not heard
        // yet listed too, so that a playlist plays in place of every song)
        g.songs = {
            {0x07, "title", "The title and the attract show"},
            {0x02, "chapter_1", "Chapter 1, Ideal (from the mode select)"},
            {0x04, "chapter_2", "Chapter 2, Trial"},
            {0x06, "chapter_3", "Chapter 3, Faith"},
            {0x0B, "chapter_4", "Chapter 4, Reality"},
            {0x08, "chapter_5", "Chapter 5, Metempsychosis"},
            {0x03, "boss", "The boss of chapters 1, 3 and 4"},
            {0x05, "boss_2", "The boss of chapter 2"},
            {0x09, "boss_5", "The boss of chapter 5"},
        };
        for (uint16_t n = 0; n < 0x10; n++) {
            if (std::none_of(g.songs.begin(), g.songs.end(), [n](const Song &s) { return s.number == n; })) {
                g.songs.push_back({n, "", "Not heard in the game yet"});
            }
        }
        g.musicVoices = ik::kMusicVoices;
        // (attract mode: the credits the board kept emptied, or the title waits for Start)
        g.attractFrame = [](Naomi &naomi) { Write32(naomi, ik::kCredits, 0); };
        g.onBoard = OnBoard;
        g.counters = Counters;
        return g;
    }();
    return game;
}

} // namespace naomicomp
