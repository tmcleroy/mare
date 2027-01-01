// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Bloody Roar: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it (tools/probe). The players' records are in the CPU's own scratch memory, not in RAM.
#include "beast_boxes.h"

#include "../../../runtime/fight/training.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace mare {

namespace {
    // RAM's addresses, without the segment's bits
    constexpr uint32_t kWon = 0x3B05B6; // (two bytes) the rounds each has won
    constexpr uint32_t kSteps = 0x3A6BEC;       // 16 bits: goes on by one with each step
    constexpr uint32_t kCredits = 0x3B8568;
    constexpr uint32_t kIn[2] = {0x3E9488, 0x3E948C};     // 1: a person plays it (0x3A6BE4 counts its plays, and is kept in the EEPROM)
    constexpr uint32_t kBase[2] = {0x3EF458, 0x3EF598};   // where its motion started:
    constexpr uint32_t kBaseFacing = 0xD8;      // which way it faces: a turn is 0x1000, 0x400 is along the stage
    constexpr uint32_t kBaseX = 0xDC, kBaseZ = 0xE0;
    constexpr uint32_t kBody[2] = {0x3E5AE4, 0x3E6B24};
    constexpr uint32_t kBodyX = 0x18;
    // The scratch memory's
    constexpr uint32_t kShown = 0x39E3FC;       // 1, and 0x10 on, while a fight is on the screen, the demo's too, from before its first round to after its last
    constexpr uint32_t kRound = 0x8E;           // 4 while a round is fought (1 and 2 before, 5 and on after it)
    constexpr uint32_t kClock = 0x90;           // 16 bits: the frames left
    constexpr uint32_t kChoice[2] = {0xB1, 0xB3}; // bit 0 once the player has a character
    constexpr uint32_t kPlayer1 = 0xF4, kPlayerSize = 0xE8;
    // A player's record (16 bits each)
    constexpr uint32_t kComputer = 0x01;        // (a byte) 1: the computer steers it
    constexpr uint32_t kSwing = 0x22;           // the lower byte: which of its attacks can hit, 0xFF none
    constexpr uint32_t kStands = 0x50, kDoes = 0x54, kSide = 0x74;
    constexpr uint32_t kActs = 0x52;            // (the upper half of what it stands as)
    constexpr uint32_t kMoved = 0x90;           // how far the motion has taken it from where it started
    constexpr uint32_t kDamage = 0xA2;          // -1 once it is out
    constexpr uint32_t kBackShown = 0xA4;
    constexpr uint32_t kGauge = 0xC8;
    constexpr int kHealthFull = 150, kGaugeFull = 0x4AFF;

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at];
    }
    uint32_t Ram32(const Board &b, uint32_t at) {
        uint32_t v;
        std::memcpy(&v, &b.Ram()[at], 4);
        return v;
    }
    void SetRam32(Board &b, uint32_t at, uint32_t v) {
        std::memcpy(&b.Ram()[at], &v, 4);
    }
    int Ram16(const Board &b, uint32_t at) {
        int16_t v;
        std::memcpy(&v, &b.Ram()[at], 2);
        return v;
    }
    void SetRam16(Board &b, uint32_t at, int value) {
        const auto v = static_cast<int16_t>(value);
        std::memcpy(&b.Ram()[at], &v, 2);
    }
    int Scratch(const Board &b, int player, uint32_t at) {
        int16_t v;
        std::memcpy(&v, &b.Scratch()[kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize + at], 2);
        return v;
    }
    void SetScratch(Board &b, int player, uint32_t at, int value) {
        const auto v = static_cast<int16_t>(value);
        std::memcpy(&b.Scratch()[kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize + at], &v, 2);
    }
    int Health(const Board &b, int player) {
        const int damage = Scratch(b, player, kDamage);
        return damage < 0 ? 0 : std::max(0, kHealthFull - damage);
    }

    bool Chosen(const Board &b, int player) {
        return b.Scratch()[kChoice[player]] & 1;
    }

    bool Fought(const Board &b) {
        return b.Scratch()[kRound] == 4;
    }

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        if (Ram8(b, kIn[0]) != 1) {
            return P::Elsewhere;
        }
        if (!Chosen(b, 0) || !Chosen(b, 1)) {
            return P::Choosing;
        }
        if (Ram8(b, kIn[1]) != 1) {
            return P::Elsewhere;
        }
        return Fought(b) && Health(b, 0) > 0 && Health(b, 1) > 0 ? P::Fighting : P::Round;
    }

    fight::Player Player(const Board &b, int n) {
        const int stands = Scratch(b, n, kStands), acts = Scratch(b, n, kActs), does = Scratch(b, n, kDoes);
        fight::Player p;
        if (acts & 0x10) {
            p.control = fight::Player::Held;
        } else if (stands & 0x8000 || (acts & 0x806) != 0) { // (reels, flies, lies or rises)
            p.control = fight::Player::Hit;
        } else if (acts & 0x1000 || (does & 0x7000) == 0x3000) { // (the second: its last frame)
            p.control = fight::Player::Guarding;
        }
        p.canAct = p.control == fight::Player::Own && acts == 0 && does & 0x4001 && !(does & 0x80);
        p.airborne = (stands & 0x7800) != 0;
        p.attackOut = (Scratch(b, n, kSwing) & 0xFF) != 0xFF || (does & 0x14) != 0; // (0x4, 0x10: it lands now, a hit or guarded, and is over)
        p.facingLeft = (Scratch(b, n, kSide) & 0x200) != 0;
        p.x = Ram16(b, kBody[n] + kBodyX);
        p.health = Health(b, n);
        return p;
    }

    void SetHealth(Board &b, int player, int health) {
        SetScratch(b, player, kDamage, kHealthFull - health);
        if (health == kHealthFull) {
            SetScratch(b, player, kBackShown, 0);
        }
    }

    // Along the stage's middle, turned to one another: a fight goes round
    void SetX(Board &b, int player, int x) {
        SetRam16(b, kBase[player] + kBaseX, x - Scratch(b, player, kMoved));
        SetRam16(b, kBase[player] + kBaseZ, 0 - Scratch(b, player, kMoved + 4));
        SetRam16(b, kBase[player] + kBaseFacing, player ? 0xFC00 : 0x400);
    }

    // Someone who stands still guards by themselves in this game, except low. Where a hit is judged the game loads what the one it
    // lands on does. For a dummy that guards it goes from there to the end of what it asks of one who can: whether this attack
    // can be guarded at all. For one that does not, "can it guard" is no
    constexpr uint32_t kJudged = 0x330BF0;
    constexpr uint32_t kAsk[3] = {0x8E030054, 0x3C024000, 0x34422000}, kCan = 0x00621024; // lw v1, 84(s0); v0 = 0x40002000; and v0, v1, v0
    constexpr uint32_t kGuards = 0x080CC356, kNothing = 0x0000A821, kCannot = 0x00001021; // j 330D58; move s5, zero; move v0, zero

    void Guard(Board &b, bool on, bool session) {
        const uint32_t first = Ram32(b, kJudged), can = Ram32(b, kJudged + 12);
        if ((first != kAsk[0] && first != kGuards) || Ram32(b, kJudged + 8) != kAsk[2] || (can != kCan && can != kCannot)) {
            return; // (not the program expected there: left alone)
        }
        bool guards = false, cannot = false;
        if (session && Fought(b) && Scratch(b, 0, kActs) & 0x8000 && !(Scratch(b, 1, kActs) & 0x8000)) {
            const fight::Player two = Player(b, 1);
            const bool free = two.control == fight::Player::Own || two.control == fight::Player::Guarding;
            guards = on && free && !two.airborne;
            cannot = !guards;
        }
        const uint32_t says[2] = {guards ? kGuards : kAsk[0], guards ? kNothing : kAsk[1]}, says3 = cannot ? kCannot : kCan;
        if (first != says[0] || can != says3) {
            SetRam32(b, kJudged, says[0]);
            SetRam32(b, kJudged + 4, says[1]);
            SetRam32(b, kJudged + 12, says3);
        }
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        game.drawLines = -1;
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            const auto now = Phase(b);
            // (the computer's side never chooses)
            return Ram8(b, kIn[0]) != 1 || Ram8(b, kIn[1]) == 1 ? now
                   : Fought(b) && Health(b, 0) > 0 && Health(b, 1) > 0 ? P::Fighting : !Chosen(b, 0) ? P::Choosing : P::Round;
        };
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = Chosen;
        d.secondIn = 140;
        d.bothIn = 175;
        d.player = Player;
        d.step = [](const Board &b) { return static_cast<uint32_t>(Ram16(b, kSteps) & 0xFFFF); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, kWon + static_cast<uint32_t>(n)); };
        d.person = [](Board &b, int n) { b.Scratch()[kPlayer1 + static_cast<uint32_t>(n) * kPlayerSize + kComputer] = 0; };
        d.people = [](const Board &b) { return Ram8(b, kIn[0]) == 1 && Ram8(b, kIn[1]) == 1; };
        d.healthFull = kHealthFull;
        d.healthLeast = 60;
        d.setHealth = SetHealth;
        d.setClock = [](Board &b, int seconds) {
            const auto frames = static_cast<uint16_t>(seconds * 60 + 1); // (one goes before it is shown)
            std::memcpy(&b.Scratch()[kClock], &frames, 2);
        };
        d.clockFull = 60;
        d.fillGauge = [](Board &b, int n) { SetScratch(b, n, kGauge, kGaugeFull); };
        d.gaugeName = "beast gauge";
        d.setX = SetX;
        d.startX[0] = -256;
        d.startX[1] = 256;
        d.corners = true;
        d.stageLeft = -1450;
        d.stageRight = 1450;
        d.cornerApart = 256;
        d.guard = Guard;
        // (no throwEscape: nothing pressed gets out of a throw in this one)
        const char *const names[6] = {"P", "K", "B", "", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) {
            constexpr beast::Places kPlaces = {0xF4, 0xE8, 0x24, 28, 9, 34, 0, 0, 0, 84, 0x14, false, 80, 0x2000000, 160, 120};
            beast::Boxes(b, kPlaces, out);
        };
        // (not by health: against the computer a fighter goes on with more damage than the 150 two players have)
        d.fights = [](const Board &b) { return Fought(b) || (Ram8(b, kIn[0]) != 1 && Ram8(b, kIn[1]) != 1 && Ram8(b, kShown) == 1 && Ram8(b, kShown + 0x10) == 1); };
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
