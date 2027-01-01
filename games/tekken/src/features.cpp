// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Tekken: what the game adds to the front end, its training session (runtime/fight/training.h) and its sub-bosses for players.
// Where the game keeps things was found by running it (tools/probe).
#include "../../tekken3/src/tekken_boxes.h"
#include "early.h"

namespace mare {

namespace {
    using namespace early;

    constexpr Layout kLayout = {
        .steps = 0x264884,
        .clock = 0x2648BC,
        .onRight = 0x13FBC4,
        .chosen = {0x1DA620, 0x1DA634},
        .player1 = 0x264920,
        .playerSize = 0x1038,
        .move = 0x28,
        .frame = 0x2C,
        .state = 0x32,
        .guards = 0x36,
        .kind = 0x64,
        .health = 0x1D4,
        .attacks = 1,
        .grabs = 1,
        .reacts = 2,
        .follows = 0x125140,
        .followSize = 20,
        .followMove = 8,
        .followStart = 16,
        .standing = 0xC,
        .crouching = 0x72,
        .first = 0x34,
        .last = 0x36,
    };
    using T = Tekken<kLayout>;
    constexpr uint32_t kScreen = 0x264882;  // 16 bits: 2 the character choice (and what comes before a coin), 3 to 5 on the way, 6 a match
    constexpr uint32_t kTwo = 0x26488A;     // 16 bits: 1 while two play
    constexpr uint32_t kPlays = 0x264900;   // 16 bits, in a match: a bit a player, set for a person
    constexpr uint32_t kRound = 0x26699C;   // 16 bits: 0 while a round is announced, 1 while it is fought, more once it is over
    constexpr uint32_t kCoins = 0x267038;   // those not used yet: a player costs two
    constexpr uint32_t kSteered = 0x1F8;    // (16 bits: 1 player 1 steers it, 2 player 2, 4 the computer; boards/zn/checks/person.cpp found it)
    constexpr int kMiddleX = 3000, kMiddleZ = -3000; // the stage's

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        const int screen = Get<uint16_t>(b, kScreen), one = Get<uint8_t>(b, kLayout.chosen[0]);
        const bool two = Get<uint16_t>(b, kTwo) == 1;
        if (screen == 2) {
            return one >= 1 && one <= (two ? 4 : 3) ? P::Choosing : P::Elsewhere;
        }
        if (!two || screen < 3 || screen > 6) {
            return P::Elsewhere;
        }
        return screen == 6 && Get<uint16_t>(b, kRound) == 1 ? P::Fighting : P::Round;
    }

    void SetX(Board &b, int player, int x) {
        T::SetX(b, player, x);
        Set<int32_t>(b, T::At(player, T::kX), kMiddleX + x);
        Set<int32_t>(b, T::At(player, T::kZ), kMiddleZ);
        if (player == 1) {
            const bool right = kMiddleX + x > Get<int32_t>(b, T::At(0, T::kX));
            Set<uint16_t>(b, T::At(1, T::kFacing), right ? 0xC000 : 0x4000);
        }
    }

    // The board has seventeen fighters in one table and lets a player choose the first eight. Before a match two instructions take
    // over each side's place in the table: the sub-boss's is put there instead when the stick was held down as its rival was
    // chosen, and the last boss's with the stick up. What stands there is part of the game's memory, so it stays with the match
    constexpr uint32_t kPlace[2] = {0x10BD0, 0x10BEC};
    constexpr uint32_t kOwnPlace[2] = {0x00132C00, 0x00152C00}; // sll a1, s3, 16; sll a1, s5, 16
    constexpr uint32_t kThisPlace = 0x3C050000;                 // lui a1, ...
    constexpr uint32_t kCursor[2] = {0x1DA622, 0x1DA636};       // 16 bits: whose picture it is on, from the left
    constexpr uint32_t kStick[2] = {0x2648CC, 0x2648CE};        // 16 bits: the controls as the game took them; 8 up, 4 down
    constexpr int kSubBoss[8] = {16, 13, 8, 10, 15, 11, 12, 14}; // Kunimitsu, Anna, Wang, Lee, Kuma, Prototype Jack, Armor King, Ganryu
    constexpr int kHeihachi = 9;

    void SubBosses(Board &b, bool on) {
        const int screen = Get<uint16_t>(b, kScreen), plays = Get<uint16_t>(b, kPlays);
        for (int n = 0; n < 2; n++) {
            const auto now = Get<uint32_t>(b, kPlace[n]);
            if (now != kOwnPlace[n] && (now & 0xFFFF0000) != kThisPlace) {
                return; // (not the program expected there: left alone)
            }
            uint32_t says = now;
            const int chosen = Get<uint8_t>(b, kLayout.chosen[n]);
            if (!on || (screen == 2 && chosen < 2) || (screen > 2 && plays != 0 && !(plays >> n & 1))) {
                says = kOwnPlace[n];
            } else if (screen == 2 && chosen == 2) { // (for one step, as the choice is made)
                const int held = Get<uint16_t>(b, kStick[n]);
                const int at = Get<uint16_t>(b, kCursor[n]) & 7;
                says = held & 4 ? kThisPlace | static_cast<uint32_t>(kSubBoss[at]) : held & 8 ? kThisPlace | kHeihachi : kOwnPlace[n];
            }
            if (now != says) {
                Set<uint32_t>(b, kPlace[n], says);
            }
        }
    }

    // (after the session's own features and before its own work)
    size_t g_subBosses;
    void (*g_session)(Board &board, const std::vector<int> &values);

    Game Make() {
        fight::Description d = T::Make();
        d.phase = Phase;
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            const int screen = Get<uint16_t>(b, kScreen);
            return screen < 3 || screen > 6 ? Phase(b) : screen == 6 && Get<uint16_t>(b, kRound) == 1 ? P::Fighting : P::Round;
        };
        d.roundsWon = [](const Board &b, int n) -> int { return Get<uint8_t>(b, T::At(n, 0x1A)); };
        d.people = [](const Board &b) { return Get<uint16_t>(b, kTwo) == 1; };
        d.person = [](Board &b, int n) { Set<uint16_t>(b, T::At(n, kSteered), static_cast<uint16_t>(n + 1)); };
        d.credits = [](const Board &b) { return Get<uint8_t>(b, kCoins) / 2; };
        d.setX = SetX;
        d.startX[0] = -928;
        d.startX[1] = 928;
        d.guard = [](Board &b, bool on, bool session) { T::Guard(b, on, session && Phase(b) == fight::Description::Phase::Fighting); };
        Game game;
        game.controlsWait = 1;
        game.drawsNext = true;
        game.drawLines = -1;
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) {
            static constexpr tekken::BoxPlaces kBoxes = {.player1 = kLayout.player1, .playerSize = kLayout.playerSize, .count = 0x6E, .lines = 0xC4, .body = 0x124,
                                                 .bodies = 4, .camera = 0x266B68, .far = 955, .farAt = 0, .move = 0, .kind = 0, .bolts = {}, .boltCounts = {}, .fighter = 0};
            tekken::HitBoxes(b, kBoxes, out);
        };
        d.fights = [](const Board &b) { // (2: the demo's, and what else shares its number has no round)
            const auto screen = Get<uint16_t>(b, kScreen);
            return (screen == 6 || screen == 2) && Get<uint16_t>(b, kRound) == 1;
        };
        d.pictureLag = 2;
        fight::AddTraining(game, d); // (no throw of this game's can be escaped)
        g_subBosses = game.features.size();
        game.features.push_back({"sub_bosses", "Game", "Play as the sub-bosses",
                                 "Hold down as you choose a fighter to play as their sub-boss rival, or up for Heihachi.",
                                 0, {}});
        g_session = game.beforeFrame;
        game.beforeFrame = [](Board &board, const std::vector<int> &values) {
            SubBosses(board, values[g_subBosses] != 0);
            g_session(board, values);
        };
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
