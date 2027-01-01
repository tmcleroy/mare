// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Tekken 2: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps things was
// found by running it (tools/probe). (Everyone can be chosen from the start in this revision.)
#include "../../tekken/src/early.h"
#include "../../tekken3/src/tekken_boxes.h"

namespace mare {

namespace {
    using namespace early;

    constexpr Layout kLayout = {
        .steps = 0x1C83C8,
        .clock = 0x1C8DC8,
        .onRight = 0x1C8AB4,
        .chosen = {0x29EC28, 0x29EC3C},
        .player1 = 0x3059CC,
        .playerSize = 0x1480,
        .move = 0x3C,
        .frame = 0x40,
        .state = 0x46,
        .guards = 0x4A,
        .kind = 0x7A,
        .health = 0x1F4,
        .attacks = 2,
        .grabs = 3,
        .reacts = 5,
        .follows = 0,
        .followSize = 18,
        .followMove = 10,
        .followStart = 16,
        .standing = 1,
        .crouching = 0x4F,
        .first = 0x36,
        .last = 0x38,
    };
    using T = Tekken<kLayout>;
    constexpr uint32_t kPlaying = 0x1C8658; // 16 bits: 2 demonstrations, 3 a player's character choice, 4 their matches
    constexpr uint32_t kScreen = 0x1C8ED8;  // 16 bits: 2 the character choice, 6 a match
    constexpr uint32_t kRound = 0x1C8D94;   // 16 bits: 0 while a round is announced, 1 while it is fought, more once it is over
    constexpr uint32_t kSteered = 0x220;    // (16 bits: 1 player 1 steers it, 2 player 2, 4 the computer; boards/zn/checks/person.cpp found it)
    constexpr uint32_t kCredits = 0x1C8D80;

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        const int playing = Get<uint16_t>(b, kPlaying), screen = Get<uint16_t>(b, kScreen);
        if (playing == 3) {
            return screen == 2 ? P::Choosing : P::Round;
        }
        if (playing != 4) {
            return P::Elsewhere;
        }
        return screen == 6 && Get<uint16_t>(b, kRound) == 1 ? P::Fighting : P::Round;
    }

    Game Make() {
        fight::Description d = T::Make();
        d.phase = Phase;
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            return Get<uint16_t>(b, kPlaying) == 2 ? P::Elsewhere : Get<uint16_t>(b, kScreen) == 6 && Get<uint16_t>(b, kRound) == 1 ? P::Fighting : Phase(b);
        };
        d.roundsWon = [](const Board &b, int n) -> int { return Get<uint8_t>(b, T::At(n, 0x2E)); };
        d.people = [](const Board &b) {
            // (its matches are 4 against the computer too: once a round is fought, by who steers the two)
            const bool fought = Phase(b) == fight::Description::Phase::Fighting;
            return Get<uint16_t>(b, kPlaying) == 3 || (Get<uint16_t>(b, kPlaying) == 4 && !(fought && (Get<uint16_t>(b, T::At(0, kSteered)) == 4 || Get<uint16_t>(b, T::At(1, kSteered)) == 4)));
        };
        d.person = [](Board &b, int n) { Set<uint16_t>(b, T::At(n, kSteered), static_cast<uint16_t>(n + 1)); };
        d.credits = [](const Board &b) { return static_cast<int>(Get<uint8_t>(b, kCredits)); };
        d.guard = [](Board &b, bool on, bool session) { T::Guard(b, on, session && Phase(b) == fight::Description::Phase::Fighting); };
        d.secondIn = 160; // (from cold the choice loads for a hundred frames before it listens)
        d.bothIn = 200;
        // A throw is escaped with the two buttons it was made with: left punch and kick, or right ones, one pair after the other
        d.throwEscape = [](const Board &, int frame, uint32_t, uint32_t) -> uint32_t {
            return frame < 3 ? kInButton1 | kInButton3 : frame >= 6 && frame < 9 ? kInButton2 | kInButton4 : 0;
        };
        Game game;
        game.drawsNext = true;
        game.controlsWait = 1;
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) {
            static constexpr tekken::BoxPlaces kBoxes = {.player1 = kLayout.player1, .playerSize = kLayout.playerSize, .count = 0x96, .lines = 0xE4, .body = 0x144,
                                                 .bodies = 4, .camera = 0x3086CC, .far = 955, .farAt = 0, .move = 0, .kind = 0, .bolts = {}, .boltCounts = {}, .fighter = 0};
            tekken::HitBoxes(b, kBoxes, out);
        };
        d.fights = [](const Board &b) { // (2: the demo's, and what else shares its number has no round)
            const auto screen = Get<uint16_t>(b, kScreen);
            return (screen == 6 || screen == 2) && Get<uint16_t>(b, kRound) == 1;
        };
        d.pictureLag = 2;
        fight::AddTraining(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
