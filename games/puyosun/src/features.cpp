// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Puyo Puyo Sun: what the game adds to the front end: its practice tools (runtime/practice.h).
#include "../../../runtime/practice.h"

#include <algorithm>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;

    // The game's own record: 1 in a one-player game; who sits at each side, a long word each (the top bit: the computer plays it), the course chosen (0 easy,
    // 1 normal, 2 hard) and the stage, from 1
    constexpr uint32_t kPlayers = 0x060AA784, kWho = 0x060AA78C, kCourse = 0x060AA79C, kStage = 0x060AA7A0;
    constexpr uint32_t kLast[] = {3, 13, 8}; // (each course's last stage; normal and hard have a hidden one more)
    // The two sides' records: which pairs they are given (an address, 0 when no match is on), and the nuisance Puyo to come: those
    // over the field and those just sent
    constexpr uint32_t kSide = 0x060A8C80, kEach = 0x420, kPairs = 0x20, kWaiting = 0x26, kSent = 0x2A;
    // The pairs, made anew for each match: 128 of two bytes, a colour each, with three colours, with four and with five
    constexpr uint32_t kTables = 0x060A9D1C, kTableSize = 0x100;
    enum : uint32_t { kRed = 1, kYellow, kPurple, kBlue, kGreen };

    bool InMatch(const Board &b, uint32_t side) {
        const uint32_t at = Get(b, kSide + side * kEach + kPairs, 4);
        return at >= kTables && at < kTables + 3 * kTableSize;
    }
    bool Person(const Board &b, uint32_t side) {
        return InMatch(b, side) && !(Get(b, kWho + 4 * side, 4) >> 31);
    }
    bool Playing(const Board &b) {
        return Person(b, 0) || Person(b, 1);
    }
    template <typename Do>
    void EachPerson(const Board &b, Do what) {
        for (uint32_t side = 0; side < 2; side++) {
            if (Person(b, side)) {
                what(kSide + side * kEach);
            }
        }
    }

    // From a game's start until its course is confirmed, when the opponent is chosen by the stage (who sits at the sides is not known
    // before that, and stays known from then on)
    void StartStage(Board &b, int choice) {
        const uint32_t course = Get(b, kCourse, 4);
        if (choice > 0 && course <= 2 && Get(b, kPlayers, 4) == 1 && !Get(b, kWho, 4) && !Get(b, kWho + 4, 4)) {
            Put(b, kStage, std::min(static_cast<uint32_t>(choice), kLast[course]), 4);
        }
    }

    constexpr uint8_t kColours[][2] = {{0, 0}, {kRed, kRed}, {kYellow, kYellow}, {kPurple, kPurple}, {kBlue, kBlue}, {kGreen, kGreen},
                                       {kRed, kYellow}, {kRed, kPurple}, {kRed, kBlue}, {kRed, kGreen}, {kYellow, kPurple}, {kYellow, kBlue},
                                       {kYellow, kGreen}, {kPurple, kBlue}, {kPurple, kGreen}, {kBlue, kGreen}};
    // The players at the controls get a table the computer's side does not use, with one pair all through it; back at "Random" they
    // share the computer's again, or have the one with four colours
    void NextPair(Board &b, int pair) {
        uint32_t computers = 0;
        for (uint32_t side = 0; side < 2; side++) {
            if (InMatch(b, side) && !Person(b, side)) {
                computers = Get(b, kSide + side * kEach + kPairs, 4);
            }
        }
        if (!Playing(b)) {
            return;
        }
        if (pair) {
            const uint32_t table = computers == kTables + 2 * kTableSize ? kTables : kTables + 2 * kTableSize;
            for (uint32_t i = 0; i < kTableSize; i++) {
                Put(b, table + i, kColours[pair][i & 1], 1);
            }
            EachPerson(b, [&](uint32_t at) { Put(b, at + kPairs, table, 4); });
            return;
        }
        EachPerson(b, [&](uint32_t at) {
            const uint32_t table = Get(b, at + kPairs, 4), first = Get(b, table, 2);
            for (uint32_t i = 2; i < kTableSize; i += 2) {
                if (Get(b, table + i, 2) != first) {
                    return; // (the game's own)
                }
            }
            Put(b, at + kPairs, computers ? computers : kTables + kTableSize, 4);
        });
    }
    void NoNuisance(Board &b, int) {
        EachPerson(b, [&](uint32_t at) {
            Put(b, at + kWaiting, 0, 2);
            Put(b, at + kSent, 0, 2);
        });
    }

    Game Make() {
        Game game;
        practice::Description d;
        d.playing = Playing;
        d.tools = {
            {"start_stage", "Start at stage",
             "A new game against the computer begins at this stage, or at the last of the course where it has fewer (easy 3, hard 8). Off: the first, as the board.",
             StartStage,
             {"Off", "Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7", "Stage 8", "Stage 9", "Stage 10", "Stage 11", "Stage 12", "Stage 13"},
             true},
            {"next_piece", "Next pair", "The next pair is always the one chosen: change it as you go to build a chain. Random: the game's own.", NextPair,
             {"Random", "Red, red", "Yellow, yellow", "Purple, purple", "Blue, blue", "Green, green", "Red, yellow", "Red, purple", "Red, blue", "Red, green",
              "Yellow, purple", "Yellow, blue", "Yellow, green", "Purple, blue", "Purple, green", "Blue, green"},
             true},
            {"no_nuisance", "No nuisance Puyo", "What the other side sends never falls on your field.", NoNuisance},
        };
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
