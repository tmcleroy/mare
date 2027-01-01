// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Bloody Roar 2: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps
// things was found by running it (tools/probe). The players' records are in the CPU's own scratch memory, not in RAM.
#include "../../bldyroar/src/beast_boxes.h"

#include "../../../runtime/fight/training.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace mare {

namespace {
    // RAM's addresses, without the segment's bits
    constexpr uint32_t kSteps = 0x36D4E8;       // 16 bits: goes on by one with each step
    constexpr uint32_t kShown = 0x36C118;       // 1, and 2 at 0x10 on, while a fight is on the screen, the demo's too, from before its first round to after its last
    constexpr uint32_t kFought = 0x36FF00;      // 1 while a round is fought (0 before and between, 2 when one is over)
    constexpr uint32_t kCredits = 0x3AFA18;
    constexpr uint32_t kIn[2] = {0x3B0F70, 0x3B0F74};     // 1: a person plays it (0x36D4E0 counts its plays, and is kept in the EEPROM)
    constexpr uint32_t kBase[2] = {0x3B05A8, 0x3B06C0};   // where its motion started:
    constexpr uint32_t kBaseFacing = 0xD0;      // which way it faces: a turn is 0x1000, 0x400 is along the stage
    constexpr uint32_t kBaseX = 0xD4, kBaseZ = 0xD8;
    constexpr uint32_t kBody[2] = {0x39B998, 0x39CA78};
    constexpr uint32_t kBodyX = 0x18;
    // The scratch memory's
    constexpr uint32_t kClock = 0x94;           // 16 bits: the frames left
    constexpr uint32_t kChoice[2] = {0xB5, 0xB7}; // bit 0 once the player has a character
    constexpr uint32_t kPlayer1 = 0xE0, kPlayerSize = 0x104;
    // A player's record (32 bits each, damage and gauge 16)
    constexpr uint32_t kComputer = 0x01;        // (a byte) 1: the computer steers it
    constexpr uint32_t kStands = 0x58, kDoes = 0x5C, kStrikes = 0x6C, kSide = 0x7C;
    constexpr uint32_t kActs = 0x5A;            // (the upper half of what it stands as)
    constexpr uint32_t kMoved = 0x9A;           // how far the motion has taken it from where it started
    constexpr uint32_t kBack = 0xAA;            // of the damage, what comes back by itself
    constexpr uint32_t kDamage = 0xAC;
    constexpr uint32_t kBackShown = 0xAE;
    constexpr uint32_t kGauge = 0xD6;
    constexpr int kHealthFull = 150, kGaugeFull = 0x3BFF;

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
        return damage < 0 ? 0 : std::max(0, kHealthFull - damage); // (-1 once it is out, a frame before the round is over)
    }

    bool Chosen(const Board &b, int player) {
        return b.Scratch()[kChoice[player]] & 1;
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
        return Ram8(b, kFought) == 1 && Health(b, 0) > 0 && Health(b, 1) > 0 ? P::Fighting : P::Round;
    }

    fight::Player Player(const Board &b, int n) {
        const int stands = Scratch(b, n, kStands), acts = Scratch(b, n, kActs), does = Scratch(b, n, kDoes);
        fight::Player p;
        if (acts & 0x10) {
            p.control = fight::Player::Held;
        } else if (stands & 0x8000 || (acts & 0x806) != 0) { // (reels, flies, lies or rises)
            p.control = fight::Player::Hit;
        } else if (acts & 0x1000) {
            p.control = fight::Player::Guarding;
        }
        p.canAct = p.control == fight::Player::Own && acts == 0 && does & 0x4001 && !(does & 0x80);
        p.airborne = (stands & 0x7800) != 0;
        p.attackOut = (Scratch(b, n, kStrikes) & 0x800) != 0;
        p.facingLeft = (Scratch(b, n, kSide) & 0x200) != 0;
        p.x = Ram16(b, kBody[n] + kBodyX);
        p.health = Health(b, n);
        return p;
    }

    void SetHealth(Board &b, int player, int health) {
        SetScratch(b, player, kDamage, kHealthFull - health);
        if (health == kHealthFull) {
            SetScratch(b, player, kBack, 0);
            SetScratch(b, player, kBackShown, 0);
        }
    }

    // Along the stage's middle, turned to one another: a fight goes round
    void SetX(Board &b, int player, int x) {
        SetRam16(b, kBase[player] + kBaseX, x - Scratch(b, player, kMoved));
        SetRam16(b, kBase[player] + kBaseZ, 0 - Scratch(b, player, kMoved + 4));
        SetRam16(b, kBase[player] + kBaseFacing, player ? 0xFC00 : 0x400);
    }

    // Someone who stands still guards by themselves in this game, except low. Where a hit is judged the game loads whether the one
    // it lands on can guard; jumps there instead go to what follows for one who does, and for one who does not. So a dummy that
    // guards guards everything that can be, and one that does not gets hit
    constexpr uint32_t kJudged = 0x2E8754;
    constexpr uint32_t kOwnLoad = 0x8E23005C, kGuards = 0x080BA209, kDoesNot = 0x080BA213; // lw v1, 92(s1); j 2E8824; j 2E884C

    void Guard(Board &b, bool on, bool session) {
        const uint32_t is = Ram32(b, kJudged);
        if (is != kOwnLoad && is != kGuards && is != kDoesNot) {
            return; // (not the program expected there: left alone)
        }
        uint32_t says = kOwnLoad;
        if (session && Ram8(b, kFought) == 1 && Scratch(b, 0, kActs) & 0x8000 && !(Scratch(b, 1, kActs) & 0x8000)) {
            const fight::Player two = Player(b, 1);
            const bool free = two.control == fight::Player::Own || two.control == fight::Player::Guarding;
            says = on && free && !two.airborne ? kGuards : kDoesNot;
        }
        if (is != says) {
            SetRam32(b, kJudged, says);
        }
    }

    Game Make() {
        Game game;
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            const auto now = Phase(b);
            // (the computer's side never chooses)
            return Ram8(b, kIn[0]) != 1 || Ram8(b, kIn[1]) == 1 ? now
                   : Ram8(b, kFought) == 1 && Health(b, 0) > 0 && Health(b, 1) > 0 ? P::Fighting : !Chosen(b, 0) ? P::Choosing : P::Round;
        };
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = Chosen;
        d.secondIn = 140;
        d.bothIn = 175;
        d.player = Player;
        d.step = [](const Board &b) { return static_cast<uint32_t>(Ram16(b, kSteps) & 0xFFFF); };
        // (the last round is not added to the rounds it shows: a loser is out at once, and so whoever is still in has won)
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, kIn[n]) == 1 && Ram8(b, kIn[1 - n]) != 1 ? 1 : 0; };
        d.person = [](Board &b, int n) { b.Scratch()[kPlayer1 + static_cast<uint32_t>(n) * kPlayerSize + kComputer] = 0; };
        d.people = [](const Board &b) { return Ram8(b, kIn[0]) == 1 && Ram8(b, kIn[1]) == 1; };
        d.roundsAlways = true;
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
        d.stageLeft = -1390;
        d.stageRight = 1390;
        d.cornerApart = 256;
        d.guard = Guard;
        // Punch and Kick, in the throw's first frames
        d.throwEscape = [](const Board &, int frame, uint32_t, uint32_t) -> uint32_t { return frame >= 1 && frame < 4 ? kInButton1 | kInButton2 : 0; };
        const char *const names[6] = {"P", "K", "B", "G", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = [](const Board &b, std::vector<HitBox> &out) {
            constexpr beast::Places kPlaces = {0xE0, 0x104, 0x28, 32, 10, 38, 64, 108, 0x800, 92, 0x6000000, true, 0, 0, 256, 240};
            beast::Boxes(b, kPlaces, out);
        };
        // (not by health: against the computer a fighter goes on with more damage than the 150 two players have)
        d.fights = [](const Board &b) { return Ram8(b, kFought) == 1 || (Ram8(b, kIn[0]) != 1 && Ram8(b, kIn[1]) != 1 && Ram8(b, kShown) == 1 && Ram8(b, kShown + 0x10) == 2); };
        d.pictureLag = 1;
        fight::AddTraining(game, d);
        game.onePicture = true;
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
