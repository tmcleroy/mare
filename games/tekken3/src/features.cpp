// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Tekken 3: what the game adds to the front end, its training session (runtime/fight/training.h, tekken.h). Where the game keeps
// things was found by running it (tools/probe).
#include "tekken.h"
#include "tekken_boxes.h"

namespace mare {

namespace {
    using namespace tekken;

    // (ten can be chosen from the start, and eight more from day 34 to day 105)
    constexpr uint16_t kDays[] = {0, 30, 34, 44, 44, 48, 58, 58, 61, 68, 68, 73, 73, 73, 76, 83, 83, 88, 88, 95, 95, 100, 100, 105, 105, 110, 110, 115, 120};
    constexpr Layout kLayout = {
        .steps = 0x21FD88,
        .credits = 0x21F804,
        .screen = 0x21FD64,
        .choice = 3,
        .match = 7,
        .playing = 0x21FD20,
        .round = 0x21F0C0,
        .clock = 0x21FB8C,
        .second = 60,
        .shown = 0,
        .onRight = 0x21F6C0,
        .chosen = {0x2C8344, 0x2C83C4},
        .player1 = 0x31E154,
        .playerSize = 0x1AE4,
        .fields = 0x3C,
        .followSize = 12,
        .noButtons = 0xC000,
        .standing = 3,
        .crouching = 0x19,
        .reactions = 0x900,
        .broken = {0xBE0, 0xBE0},
        .tagging = 0,
        .taggingEnd = 0,
        .escape = 0x3A00,
        .steered = 0x34A,
        .guards = 0x1A07B4,
        .releases = 0x1FF648,
        .days = kDays,
        .firstKind = 3,
        .endKind = 5,
    };
    using T = Tekken<kLayout>;
    constexpr uint32_t kHealth = 0x33C; // 32 bits, a point is 0x10000

    Game Make() {
        fight::Description d;
        d.player = [](const Board &b, int n) {
            fight::Player p = T::Player(b, n);
            p.health = Get<int32_t>(b, T::At(n, kHealth)) >> 16;
            return p;
        };
        d.roundsWon = [](const Board &b, int n) -> int { return Get<uint8_t>(b, T::At(n, 0x34)); };
        d.people = [](const Board &b) { return T::Two(b); };
        d.healthFull = 125;
        d.healthLeast = 100;
        d.setHealth = [](Board &b, int n, int health) { Set<int32_t>(b, T::At(n, kHealth), health << 16); };
        d.clockFull = 40;
        const char *const names[6] = {"LP", "RP", "LK", "RK", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) {
            static constexpr BoxPlaces kBoxes = {.player1 = kLayout.player1, .playerSize = kLayout.playerSize, .count = 0xB3, .lines = 0xF4, .body = 0x154,
                                                 .bodies = 14, .camera = 0x36EBFC, .far = 0, .farAt = 0x21FAF4, .move = 0x44, .kind = 0x32, .bolts = {0x2C6C70, 0x2C77B0},
                                                 .boltCounts = {0x21FC44, 0x21FC48}, .fighter = 0};
            HitBoxes(b, kBoxes, out);
        };
        d.pictureLag = 2;
        return T::Make(d, "All eighteen fighters, from the next coin or Start. Off: the arcade opens them over 105 days.");
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
