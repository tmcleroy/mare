// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Tekken Tag Tournament: what the game adds to the front end, its training session (runtime/fight/training.h, and what it has in
// common with Tekken 3, tekken.h). Where the game keeps things was found by running it (tools/probe).
#include "../../tekken3/src/tekken.h"
#include "../../tekken3/src/tekken_boxes.h"

namespace mare {

namespace {
    using namespace tekken;

    // (twenty can be chosen from the start, and thirteen more, each shown a week before it opens)
    constexpr uint16_t kDays[] = {7, 14, 14, 21, 21, 28, 28, 31, 35, 35, 42, 42, 49, 49, 56, 56, 63, 63, 70, 70, 77, 77, 84, 84, 91, 91, 98};
    constexpr Layout kLayout = {
        .steps = 0x2435E8,
        .credits = 0x243828,
        .screen = 0x243580,
        .choice = 4,
        .match = 8,
        .playing = 0x24356A,
        .round = 0x242F08,
        .clock = 0x2434E0,
        .second = 70,
        .shown = 69,
        .onRight = 0x2436E0,
        .chosen = {0x354100, 0x354104},
        .player1 = 0x29EEF8,
        .playerSize = 0x1A60,
        .fields = 0xA8,
        .followSize = 14,
        .noButtons = 0x8000,
        .standing = 0x38,
        .crouching = 0x4E,
        .reactions = 0xBD0,
        .broken = {0xF74, 0x1085},
        .tagging = 0x1500,
        .taggingEnd = 0x1510,
        .escape = 0x3D00,
        .steered = 0x3E6,
        .guards = 0x1133EC,
        .releases = 0x195D58,
        .days = kDays,
        .firstKind = 1,
        .endKind = 6,
    };
    using T = Tekken<kLayout>;

    // The health, in 4096ths: the one who fights has it in the record, and both of a side are in three tables, taken over from
    // the record each step. What a tagged-out partner can win back is below what was lost, and is the second table's
    constexpr uint32_t kHealth = 0x3D0, kWinnable = 0x3D4; // (the record's)
    constexpr uint32_t kHealths = 0x3540B8, kWinnables = 0x3540C8, kFulls = 0x3540D8; // player 1's two, player 2's two
    constexpr uint32_t kFights = 0x3540A8; // a player: which of the two fights
    // How strong someone is differs by who it is, so a side's health is told as what the two have lost of this together: a tag
    // then changes nothing
    constexpr int kSide = 140;

    uint32_t Slot(int player, int who) {
        return static_cast<uint32_t>(player * 2 + who) * 4;
    }
    int Fights(const Board &b, int n) {
        return Get<uint32_t>(b, kFights + static_cast<uint32_t>(n) * 4) ? 1 : 0;
    }
    int Full(const Board &b, int n) {
        return Get<int32_t>(b, kFulls + Slot(n, Fights(b, n)));
    }
    int PartnersLoss(const Board &b, int n) {
        const uint32_t slot = Slot(n, 1 - Fights(b, n));
        return std::max(0, Get<int32_t>(b, kFulls + slot) - Get<int32_t>(b, kHealths + slot));
    }
    int Health(const Board &b, int n) {
        const int own = Full(b, n) - Get<int32_t>(b, T::At(n, kHealth));
        return kSide - (own + PartnersLoss(b, n)) / 4096;
    }
    void SetHealth(Board &b, int n, int health) {
        const int now = Full(b, n) - std::max(0, (kSide - health) * 4096 - (health < kSide ? PartnersLoss(b, n) : 0));
        Set<int32_t>(b, T::At(n, kHealth), now);
        Set<int32_t>(b, T::At(n, kWinnable), std::max(now, Get<int32_t>(b, T::At(n, kWinnable))));
        if (health >= kSide) { // (all of it back: the partner's too)
            for (int who = 0; who < 2; who++) {
                const auto all = Get<int32_t>(b, kFulls + Slot(n, who));
                Set<int32_t>(b, kHealths + Slot(n, who), all);
                Set<int32_t>(b, kWinnables + Slot(n, who), all);
            }
        }
    }

    Game Make() {
        fight::Description d;
        d.player = [](const Board &b, int n) {
            fight::Player p = T::Player(b, n);
            p.health = Health(b, n);
            return p;
        };
        d.roundsWon = [](const Board &b, int n) -> int { return Get<uint8_t>(b, T::At(n, 0x46)); };
        d.people = [](const Board &b) { return T::Two(b); };
        d.healthFull = kSide;
        d.healthLeast = 100;
        d.setHealth = SetHealth;
        d.clockFull = 60;
        const char *const names[6] = {"LP", "RP", "LK", "RK", "TAG", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) {
            static constexpr BoxPlaces kBoxes = {.player1 = kLayout.player1, .playerSize = kLayout.playerSize, .count = 0x124, .lines = 0x16C, .body = 0x1CC,
                                                 .bodies = 14, .camera = 0x3A8280, .far = 0, .farAt = 0x2434B8, .move = 0xB0, .kind = 0x28, .bolts = {0x345E90, 0x346AC0},
                                                 .boltCounts = {0x243A50, 0x243A54}, .fighter = 0x1A, .middle = 265}; // (its picture begins 9 to the right)
            HitBoxes(b, kBoxes, out);
        };
        d.pictureLag = 2;
        return T::Make(d, "Everyone from the next coin or start. Off: the board opens them over its first 98 days.");
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
