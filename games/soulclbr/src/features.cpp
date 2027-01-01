// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Soulcalibur: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps things
// was found by running it (tools/probe). Whether an attack can hit now is what the game's own hit check goes by, so the frame data
// is the game's and not a table's.
#include "../../../runtime/fight/training.h"
#include "../../../runtime/hit_boxes.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace mare {

namespace {
    // RAM's addresses, without the segment's bits
    constexpr uint32_t kWon = 0xAF8; // the rounds won
    constexpr uint32_t kCredits = 0x3C46C0;
    constexpr uint32_t kScreen = 0x11077C;     // 2 the character choice, 4 the stage's, 0 a fight (and what comes before the choice)
    constexpr uint32_t kRound = 0x3A2BE0;      // 1 while a round is fought (0 before it, 17 on after it, 4 before a match, others in the demonstrations)
    constexpr uint32_t kSteps = 0x3A2BE4;      // goes on by one with each step, from 0 at each change of the one before
    constexpr uint32_t kClock = 0x3A2BEC;      // the time left, 0xC8000 a second: the round ends when it does
    constexpr uint32_t kClockShown = 0x3A2BF0; // the seconds left, 0x10000 each, worked out of it
    constexpr uint32_t kChosen = 0x3C3B98;     // 16 bits a player: (at the character choice) 1 once chosen
    constexpr uint32_t kPlayer1 = 0x1115C0, kPlayerSize = 0x1B1C;
    // A player's record
    constexpr uint32_t kComputer = 0x14;       // 1: the computer plays it
    constexpr uint32_t kOnRight = 0x28C;       // 16 bits: 1 for the one on the screen's right
    constexpr uint32_t kPressed = 0x111;       // the buttons last pressed: 1 G, 4 B, 8 A
    constexpr uint32_t kReaction = 0x338;      // 16 bits: the move's number, 0x1000 and more for what was done to someone
    constexpr uint32_t kMove = 0x33C;          // the same without that; 0 free, whatever is still shown
    constexpr uint32_t kControl = 0x350;       // bit 7: another move can start
    constexpr uint32_t kBody = 0x9FC;          // bit 5: in the air; bit 6: guards; bits 10 and 11: lying down, one way up or the other
    constexpr uint32_t kKind = 0xA1C;          // 0x1000 a jump, from before it leaves the ground (and reeling from a guarded hit)
    constexpr uint32_t kAttack = 0xAA4;        // 1 an attack that is to come, 2 one that can hit now, less than 0 once it has hit or gone by
    constexpr uint32_t kHealth = 0xB08;        // a point is 0x1000
    constexpr uint32_t kDue = 0xB78;           // what a hit took, which comes off the health with the next step
    constexpr uint32_t kComing = 0xD50;        // the other's kAttack as the hit check found it: 2 also on the frame the attack hits
    constexpr uint32_t kReached = 0xD44;       // what the attack on its way to them is: bit 7 a throw
    constexpr uint32_t kHeading[] = {0xBB4, 0xBB8}, kHeadingFine = 0xBA8; // a turn is 0x1000 (and 0x10000000); 0x400 is along the stage
    constexpr uint32_t kX = 0xBD8, kZ = 0xBE0; // a unit is 0x1000 (0xBDC: the height)
    // The moves done to someone: staggered though they guarded, getting up, caught by a throw (or hit, which is told from it by the
    // attack), and thrown or a throw broken (or reeling from a guarded hit, which is told from it by the body)
    constexpr int kStaggers = 0x1030, kRises = 0x1040, kRisen = 0x1060, kCaught = 0x10DA, kThrown = 0x1200;

    template <typename T> T Get(const Board &b, uint32_t at) {
        T v;
        std::memcpy(&v, &b.Ram()[at & 0x3FFFFF], sizeof v);
        return v;
    }
    template <typename T> void Set(Board &b, uint32_t at, T v) {
        std::memcpy(&b.Ram()[at & 0x3FFFFF], &v, sizeof v);
    }
    constexpr uint32_t At(int player, uint32_t field) {
        return kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize + field;
    }
    bool Attacks(const Board &b, int n) {
        const auto attack = Get<int32_t>(b, At(n, kAttack));
        return attack == 1 || attack == 2;
    }
    bool Lies(const Board &b, int n) {
        return (Get<uint32_t>(b, At(n, kBody)) & 0xC00) != 0;
    }

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        const bool one = Get<uint32_t>(b, At(0, kComputer)) == 0, two = Get<uint32_t>(b, At(1, kComputer)) == 0;
        const auto screen = Get<uint32_t>(b, kScreen), round = Get<uint32_t>(b, kRound), steps = Get<uint32_t>(b, kSteps);
        // (between rounds the screen's number is the same: but only at the choice are there no steps, with these for the round)
        if (one && (screen == 2 || screen == 4) && steps == 0 && round == (two ? 4 : 1)) {
            return P::Choosing;
        }
        if (!one || !two) {
            return P::Elsewhere;
        }
        return screen == 0 && round == 1 && steps != 0 ? P::Fighting : P::Round;
    }

    // (the stage is player 2's to choose: in a session that is player 1's controls again)
    bool Chosen(const Board &b, int player) {
        return Get<uint32_t>(b, kScreen) == 4 ? player == 0 : Get<uint16_t>(b, kChosen + static_cast<uint32_t>(player) * 2) != 0;
    }

    fight::Player Player(const Board &b, int n) {
        const int reaction = Get<uint16_t>(b, At(n, kReaction));
        const auto body = Get<uint32_t>(b, At(n, kBody));
        const bool free = (Get<uint32_t>(b, At(n, kControl)) & 0x80) != 0 || Get<uint16_t>(b, At(n, kMove)) == 0;
        fight::Player p;
        p.attackOut = Get<int32_t>(b, At(1 - n, kComing)) == 2;
        p.airborne = reaction < 0x1000 && ((body & 0x20) != 0 || Get<uint16_t>(b, At(n, kKind)) == 0x1000) && !Attacks(b, n);
        p.canAct = free && !p.airborne;
        if (!p.canAct && reaction >= 0x1000 && !(reaction >= kRises && reaction < kRisen)) {
            const bool caught = reaction == kCaught && (Get<uint32_t>(b, At(n, kReached)) & 0x80) != 0;
            p.control = (body & 0x40) != 0 || (reaction >= kStaggers && reaction < kRises) ? fight::Player::Guarding
                        : reaction >= kThrown || caught                                    ? fight::Player::Held
                                                                                           : fight::Player::Hit;
        }
        p.facingLeft = Get<uint16_t>(b, At(n, kOnRight)) != 0;
        p.x = p.facingLeft ? 1 : 0; // (which side is all that is asked, and the camera goes round them)
        p.health = (Get<int32_t>(b, At(n, kHealth)) - Get<int32_t>(b, At(n, kDue))) >> 12;
        return p;
    }

    // Along the stage's middle, turned to one another
    void SetX(Board &b, int player, int x) {
        Set<int32_t>(b, At(player, kX), x * 0x1000);
        Set<int32_t>(b, At(player, kZ), 0);
        const int other = Get<int32_t>(b, At(1 - player, kX)) / 0x1000;
        const bool right = player ? x > other : x > 0;
        const int heading = right ? -0x400 : 0x400;
        for (const uint32_t field : kHeading) {
            Set<int32_t>(b, At(player, field), heading);
        }
        Set<int32_t>(b, At(player, kHeadingFine), heading * 0x10000);
    }

    // Whether an attack is guarded: the game asks if the one it reaches guards (by the button, or by standing still), and if the
    // attack can be guarded standing or crouching (bits 3 and 4). While player 1 attacks and player 2 does not, a dummy that
    // guards does so at either height, and one that does not never does
    struct Change {
        uint32_t at, own, guards, not_;
    };
    constexpr Change kGuards[] = {
        {0x36394, 0x8E230A90, 0x24030001, 0x00001821}, // lw v1, 2704(s1); li v1, 1; move v1, zero
        {0x363F8, 0x34630001, 0x34630001, 0x00000000}, // ori v1, v1, 1
        {0x36678, 0x30820010, 0x30820018, 0x30820010}, // andi v0, a0, 0x10
        {0x3668C, 0x30820008, 0x30820018, 0x30820008}, // andi v0, a0, 0x8
        {0x366AC, 0x30820010, 0x30820018, 0x30820010},
        {0x366C8, 0x30820008, 0x30820018, 0x30820008},
    };

    void Guard(Board &b, bool on, bool session) {
        for (const Change &c : kGuards) {
            const auto now = Get<uint32_t>(b, c.at);
            if (now != c.own && now != c.guards && now != c.not_) {
                return; // (not the program expected there: left alone)
            }
        }
        const bool asked = session && Phase(b) == fight::Description::Phase::Fighting && Attacks(b, 0) && !Attacks(b, 1);
        bool able = false;
        if (asked) {
            const fight::Player two = Player(b, 1);
            able = on && (two.canAct || two.control == fight::Player::Guarding) && !two.airborne && !Lies(b, 1);
        }
        for (const Change &c : kGuards) {
            const uint32_t says = !asked ? c.own : able ? c.guards : c.not_;
            if (Get<uint32_t>(b, c.at) != says) {
                Set<uint32_t>(b, c.at, says);
            }
        }
    }

    // A throw is escaped with the button it was made with beside Guard, pressed once
    uint32_t ThrowEscape(const Board &b, int frame, uint32_t, uint32_t) {
        return frame >= 2 ? 0 : Get<uint8_t>(b, At(0, kPressed)) & 4 ? kInButton2 : kInButton1;
    }

    // The hit test (0x507A4, for both players at once) has 25 things of each player's, a mask of what touches it and where it is.
    // The first sixteen are the body, one ball or two each; an attack hits with some of those (a fist, a foot) and with up to six
    // blades from the 18th on, what a weapon's edge swept since the frame before. The attack says which (a bit each)
    constexpr uint32_t kThings = 0x189C, kUses = 0x1A94, kBodyThings = 16, kBlades = 17, kBladeThings = 6;
    constexpr uint32_t kCamera = 0x3CD188; // a matrix (it also makes the picture's height right), and its place 20 bytes on
    // How the game has the GTE make a picture of what the camera sees, always the same: how far the screen is, and its middle on the
    // board's picture, which begins 9 pixels in and 10 lines down
    constexpr float kFar = 493, kMiddleX = 265, kMiddleY = 120;

    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        struct Seen {
            float x, y, scale; // (scale 0: behind the camera)
        };
        const auto seen = [&](uint32_t at) {
            float to[3];
            for (uint32_t row = 0; row < 3; row++) {
                to[row] = static_cast<float>(Get<int32_t>(b, kCamera + 20 + 4 * row));
                for (uint32_t i = 0; i < 3; i++) {
                    to[row] += static_cast<float>(Get<int16_t>(b, kCamera + 6 * row + 2 * i)) * static_cast<float>(Get<int32_t>(b, at + 4 * i)) / 4096;
                }
            }
            const float scale = to[2] < 16 ? 0 : kFar / to[2];
            return Seen{kMiddleX + to[0] * scale, kMiddleY + to[1] * scale, scale};
        };
        float tall = 0; // (how high a unit is for its width)
        for (uint32_t i = 0; i < 3; i++) {
            const float v = static_cast<float>(Get<int16_t>(b, kCamera + 6 + 2 * i)) / 4096;
            tall += v * v;
        }
        tall = std::sqrt(tall);
        // Where a thing is, and how many parts it has; 0: the fighter has none there
        const auto thing = [&](int n, uint32_t i, uint32_t &parts) {
            const auto at = Get<uint32_t>(b, At(n, kThings + 8 * i + 4));
            parts = at >> 24 == 0x80 ? std::min<uint32_t>(Get<uint16_t>(b, at + 2), 2) : 0;
            return at;
        };
        const auto balls = [&](int n, uint32_t i, HitBox::Kind kind) {
            uint32_t parts;
            const uint32_t at = thing(n, i, parts);
            for (uint32_t part = 0; part < parts; part++) {
                const Seen middle = seen(at + 16 + 28 * part);
                const float wide = static_cast<float>(Get<int16_t>(b, at + 14 + 28 * part)) * middle.scale;
                if (wide > 0) {
                    float round[16][2];
                    for (int k = 0; k < 16; k++) {
                        const float turn = static_cast<float>(k) * 0.392699f;
                        round[k][0] = middle.x + wide * std::cos(turn);
                        round[k][1] = middle.y + wide * tall * std::sin(turn);
                    }
                    out.push_back(hitboxes::Outline(round, 16, kind));
                }
            }
        };
        for (int n = 0; n < 2; n++) {
            for (uint32_t i = 0; i < kBodyThings; i++) {
                balls(n, i, HitBox::Hurt);
            }
        }
        for (int n = 0; n < 2; n++) {
            const auto uses = Get<uint32_t>(b, At(n, kUses));
            if (Get<int32_t>(b, At(1 - n, kComing)) != 2) {
                continue;
            }
            for (uint32_t i = 0; i < kBodyThings; i++) {
                if ((uses >> i & 1) != 0) {
                    balls(n, i, HitBox::Strike);
                }
            }
            for (uint32_t i = 0; i < kBladeThings; i++) {
                uint32_t parts;
                const uint32_t at = thing(n, kBlades + i, parts);
                for (uint32_t part = 0; (uses >> (kBlades + i) & 1) != 0 && part < parts; part++) {
                    float corner[4][2];
                    bool all = true;
                    for (uint32_t k = 0; k < 4; k++) {
                        const Seen p = seen(at + 24 + 80 * part + 16 * k);
                        corner[k][0] = p.x;
                        corner[k][1] = p.y;
                        all = all && p.scale > 0;
                    }
                    if (all) {
                        out.push_back(hitboxes::Outline(corner, 4, HitBox::Strike));
                    }
                }
            }
        }
    }

    // Who can be chosen: ten from the start, and the others as the board counts the days it has been switched on. At each start
    // it goes through a list in RAM (one for Korea, one for elsewhere): from which day, who, what, and more of that, a byte each.
    // With the option on all of it is from the first day: the count itself, which is kept with the scores, is let be
    constexpr uint32_t kReleases[] = {0xD8498, 0xD85C4};
    constexpr uint8_t kFromDay[] = {0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  12, 13,  14,  16,  18,
                                    21, 31, 32, 33, 35, 36, 38, 40, 43, 48, 49, 50, 52, 54, 55, 58, 61, 62, 63, 64, 65, 66,  67,  69,  72,
                                    74, 75, 76, 78, 79, 81, 83, 86, 89, 90, 91, 93, 95, 97, 99, 101, 102, 103, 104, 105, 106, 109, 112, 120};
    static_assert(std::size(kFromDay) == 74);

    void Release(Board &b, bool all) {
        for (const uint32_t list : kReleases) {
            if (Get<uint8_t>(b, list + std::size(kFromDay) * 4) != 0xFF || (Get<uint32_t>(b, list) & 0xFFFFFF00) != 0x00520500) {
                continue; // (not loaded yet)
            }
            for (uint32_t i = 0; i < std::size(kFromDay); i++) {
                const uint8_t day = all ? 0 : kFromDay[i];
                if (Get<uint8_t>(b, list + i * 4) != day) {
                    Set<uint8_t>(b, list + i * 4, day);
                }
            }
        }
    }

    // (after the session's own features and before its own work)
    size_t g_everyone;
    void (*g_session)(Board &board, const std::vector<int> &values);

    Game Make() {
        Game game;
        game.drawsNext = true;
        game.controlsWait = 1;
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            const bool person = Get<uint32_t>(b, At(0, kComputer)) == 0;
            const auto now = Phase(b);
            return now != P::Elsewhere || !person ? now
                   : Get<uint32_t>(b, kScreen) == 0 && Get<uint32_t>(b, kRound) == 1 && Get<uint32_t>(b, kSteps) != 0 ? P::Fighting : P::Elsewhere;
        };
        d.credits = [](const Board &b) { return static_cast<int>(Get<uint8_t>(b, kCredits)); };
        d.chosen = Chosen;
        d.secondIn = 90;
        d.bothIn = 130;
        d.player = Player;
        d.step = [](const Board &b) { return Get<uint32_t>(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Get<uint8_t>(b, At(n, kWon)); };
        d.people = [](const Board &b) { return Get<uint32_t>(b, At(0, kComputer)) == 0 && Get<uint32_t>(b, At(1, kComputer)) == 0; };
        d.person = [](Board &b, int n) { Set<uint32_t>(b, At(n, kComputer), 0); };
        d.healthFull = 240;
        d.healthLeast = 150;
        d.setHealth = [](Board &b, int n, int health) { Set<int32_t>(b, At(n, kHealth), health * 0x1000 + Get<int32_t>(b, At(n, kDue))); };
        d.setClock = [](Board &b, int seconds) {
            Set<uint32_t>(b, kClock, static_cast<uint32_t>(seconds) * 0xC8000);
            Set<uint32_t>(b, kClockShown, static_cast<uint32_t>(seconds) << 16);
        };
        d.clockFull = 40;
        d.setX = SetX;
        d.startX[0] = -1900;
        d.startX[1] = 1900;
        d.corners = false;
        d.closeApart = 1100;
        d.farApart = 5200;
        d.guard = Guard;
        d.throwEscape = ThrowEscape;
        d.hitBoxes = HitBoxes;
        // (not in the show, whose fights are pictures with no bars: these say the same in its titles)
        d.fights = [](const Board &b) { return (Get<uint32_t>(b, At(0, kComputer)) == 0 || Get<uint32_t>(b, At(1, kComputer)) == 0) && Get<uint32_t>(b, kScreen) == 0 && Get<uint32_t>(b, kRound) == 1 && Get<uint32_t>(b, kSteps) != 0; };
        d.pictureLag = 2;
        d.rise = [](const Board &b, int n) -> uint32_t { return Lies(b, n) && Player(b, n).canAct ? kInButton4 : 0; };
        const char *const names[6] = {"A", "B", "K", "G", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        fight::AddTraining(game, d);
        g_everyone = game.features.size();
        game.features.push_back({"every_character", "Game", "Every character",
                                 "Every fighter and stage from the next start. Off: the board opens them over its first 106 days.",
                                 0, {}});
        g_session = game.beforeFrame;
        game.beforeFrame = [](Board &board, const std::vector<int> &values) {
            Release(board, values[g_everyone] != 0);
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
