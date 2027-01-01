// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Soul Edge: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps things was
// found by running it (tools/probe). Whether an attack can hit now is what the game's own hit check goes by, so the frame data is
// the game's and not a table's. (All ten can be chosen from the start in this revision.)
#include "../../../runtime/fight/training.h"
#include "../../../runtime/hit_boxes.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace mare {

namespace {
    // RAM's addresses, without the segment's bits
    constexpr uint32_t kWon = 0x3740; // the rounds won
    constexpr uint32_t kCoins = 0x395A84;    // those not used yet: a player costs three
    constexpr uint32_t kScreen = 0x121C94;   // 15 the character choice, 11 a match
    constexpr uint32_t kComputer = 0x34FC;   // (in a player's record) not 0: the computer plays it
    constexpr uint32_t kOver = 0x121D2C;     // 1 from a round's knock-out to the next (0x121FAC is 0 then too, but also in every other frame of a busy fight)
    constexpr uint32_t kAnnounced = 0x1214C0; // 1 while a round is announced
    constexpr uint32_t kSteps = 0x10A15C;    // goes on by one with each step
    constexpr uint32_t kHundredths = 0x121A98; // the clock goes on, from 0, by these: a hundredth of a second is 0x10000
    constexpr uint32_t kPlayer1 = 0x310328, kPlayerSize = 0x3E08;
    // A player's record, 32 bits each
    constexpr uint32_t kUnchosen = 0x34FC;   // (at the character choice) -1 until they have chosen
    constexpr uint32_t kState = 0x3538;      // what they do, by bits:
    constexpr uint32_t kFree = 0x4000, kUpright = 0x8000, kAttacks = 0x1000, kGuards = 0x800, kJumps = 0x200;
    constexpr uint32_t kBreaks = 0x9055;     // the whole of it: gets out of a throw
    constexpr uint32_t kHits = 0x38BC;       // 1 while its attack can hit
    constexpr uint32_t kHealth = 0x398C;     // a point is 0x10000
    constexpr uint32_t kBody = 0x3B7E; // 16 bits: the way the body is turned, along which a step goes
    // Where they are, will be and were; then the two ends of the path their bodies took, which the game keeps from crossing
    constexpr uint32_t kX[] = {0x3B84, 0x3B94, 0x3BA4, 0x3BF0, 0x3BFC}, kZ[] = {0x3B8C, 0x3B9C, 0x3BAC, 0x3BF8, 0x3C04};
    constexpr uint32_t kHeadingFine = 0x3BB4; // a turn is 0x1000 (and 0x10000000); 0x400 is along the stage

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

    // (the number of players at 0x121E00 is 2 only in the first game two play: not once a loser has come back in)
    bool Two(const Board &b) {
        return Get<uint8_t>(b, At(0, kComputer)) == 0 && Get<uint8_t>(b, At(1, kComputer)) == 0;
    }
    // A round is being fought (in a match)
    bool Live(const Board &b) {
        return Get<uint32_t>(b, kOver) == 0 && Get<uint32_t>(b, kAnnounced) == 0;
    }
    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        const auto screen = Get<uint32_t>(b, kScreen);
        if (screen == 15) {
            return P::Choosing;
        }
        if (screen != 11 || !Two(b)) {
            return P::Elsewhere;
        }
        return Live(b) ? P::Fighting : P::Round;
    }

    uint32_t State(const Board &b, int n) {
        return Get<uint32_t>(b, At(n, kState)) & 0xFFFF;
    }
    // Stands and can do nothing while the other does something to them (or while the other gets out of their throw)
    bool Thrown(const Board &b, int n) {
        const uint32_t other = State(b, 1 - n);
        return (State(b, n) & (kUpright | kFree | kAttacks | kGuards | kJumps)) == kUpright && (other & kAttacks) && other != kBreaks;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t state = State(b, n);
        fight::Player p;
        p.airborne = (state & kJumps) && !(state & kAttacks);
        p.canAct = (state & kFree) && !(state & kAttacks) && !p.airborne;
        p.attackOut = (state & kAttacks) && Get<uint32_t>(b, At(n, kHits)) == 1 && !Thrown(b, 1 - n);
        if (state == kBreaks) {
            p.control = fight::Player::Guarding;
        } else if (!p.canAct && !(state & (kAttacks | kJumps))) {
            p.control = Thrown(b, n) ? fight::Player::Held : state & (kGuards | kUpright) ? fight::Player::Guarding : fight::Player::Hit;
        }
        p.x = Get<int32_t>(b, At(n, kX[0]));
        p.facingLeft = p.x > Get<int32_t>(b, At(1 - n, kX[0]));
        p.health = Get<int32_t>(b, At(n, kHealth)) >> 16;
        return p;
    }

    // Along the stage's middle, turned to one another
    void SetX(Board &b, int player, int x) {
        for (const uint32_t field : kX) {
            Set<int32_t>(b, At(player, field), x);
        }
        for (const uint32_t field : kZ) {
            Set<int32_t>(b, At(player, field), 0);
        }
        const int other = Get<int32_t>(b, At(1 - player, kX[0]));
        const int heading = (player ? x > other : x > 0) ? 0xC00 : 0x400;
        Set<int32_t>(b, At(player, kHeadingFine), heading << 16);
        Set<int16_t>(b, At(player, kBody), static_cast<int16_t>(heading));
    }

    // What an attack does to someone: the game asks if they guard, and for one that must be guarded standing, or crouching, if they
    // crouch. While player 1 attacks and player 2 does not, a dummy that guards does so at any height, and one that does not never does
    struct Change {
        uint32_t at, own, guards, not_;
    };
    constexpr Change kGuarding[] = {
        {0x28CE8, 0x8E023898, 0x24020001, 0x00001021}, // lw v0, 14488(s0); li v0, 1; move v0, zero
        {0x28D40, 0x8E023858, 0x00001021, 0x8E023858}, // lw v0, 14424(s0): a high one
        {0x28D60, 0x8E023858, 0x00001021, 0x8E023858}, // ... a middle one
        {0x28D90, 0x8E023858, 0x24020001, 0x8E023858}, // ... a low one
    };

    void Guard(Board &b, bool on, bool session) {
        for (const Change &c : kGuarding) {
            const auto now = Get<uint32_t>(b, c.at);
            if (now != c.own && now != c.guards && now != c.not_) {
                return; // (not the program expected there: left alone)
            }
        }
        const auto attacks = [&](int n) { return (State(b, n) & kAttacks) != 0; };
        const bool asked = session && Phase(b) == fight::Description::Phase::Fighting && attacks(0) && !attacks(1);
        bool able = false;
        if (asked) {
            const fight::Player two = Player(b, 1);
            able = on && (two.canAct || two.control == fight::Player::Guarding) && (State(b, 1) & kUpright);
        }
        for (const Change &c : kGuarding) {
            const uint32_t says = !asked ? c.own : able ? c.guards : c.not_;
            if (Get<uint32_t>(b, c.at) != says) {
                Set<uint32_t>(b, c.at, says);
            }
        }
    }

    // The hit test (0x217C0) has a list of each player's parts, 124 bytes each: balls that are the body, and blades (a weapon, a leg
    // from the knee down), each what an edge swept since the step before, by its four corners. An attack says which parts it hits
    // with (a bit each, one bit for two of them with some fighters). A part can be hit only while it says so. Against a blade a
    // ball is the cube around it, and only against another ball is it round: the cube is what is drawn
    constexpr uint32_t kParts = 0x2ABC, kPartSize = 124, kLastPart = 0x34C8, kUses = 0x36A4;
    constexpr uint32_t kCamera = 0x121AC0;     // where the camera's record is: a matrix 44 bytes on, its place 64 on
    constexpr uint32_t kFar = 0x38814C;        // how far away the picture is

    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        const auto camera = Get<uint32_t>(b, kCamera);
        if (camera >> 24 != 0x80) {
            return;
        }
        const auto far = static_cast<float>(Get<int32_t>(b, kFar));
        // Where a place is in the picture, whose pixels are twice as high as they are wide; no: behind the camera
        const auto seen = [&](const float (&at)[3], float (&to)[2]) {
            float v[3];
            for (uint32_t row = 0; row < 3; row++) {
                v[row] = 0;
                for (uint32_t i = 0; i < 3; i++) {
                    v[row] += static_cast<float>(Get<int16_t>(b, camera + 44 + 6 * row + 2 * i)) / 4096 *
                              (at[i] - static_cast<float>(Get<int32_t>(b, camera + 64 + 4 * i)));
                }
            }
            if (v[2] < 16) {
                return false;
            }
            to[0] = 320 + v[0] * far / v[2];
            to[1] = 120 + v[1] * far / v[2] / 2;
            return true;
        };
        const auto place = [&](uint32_t at, float (&to)[3]) {
            for (uint32_t i = 0; i < 3; i++) {
                to[i] = static_cast<float>(Get<int32_t>(b, at + 4 * i));
            }
        };
        const auto show = [&](uint32_t part, HitBox::Kind kind) {
            float points[8][2], at[3];
            const bool blade = (Get<uint16_t>(b, part + 6) & 1) != 0;
            const auto half = static_cast<float>(Get<int32_t>(b, part + 108));
            for (uint32_t i = 0; i < (blade ? 4u : 8u); i++) {
                place(part + 40 + (blade ? 16 * i : 0), at);
                if (!blade) {
                    for (uint32_t k = 0; k < 3; k++) {
                        at[k] += (i >> k & 1) != 0 ? half : -half;
                    }
                }
                if (!seen(at, points[i])) {
                    return;
                }
            }
            out.push_back(hitboxes::Outline(points, blade ? 4 : 8, kind));
        };
        const auto parts = [&](int n) { return static_cast<uint32_t>(std::clamp(Get<int32_t>(b, At(n, kLastPart)) + 1, 0, 24)); };
        for (int n = 0; n < 2; n++) {
            for (uint32_t i = 0; i < parts(n); i++) {
                const uint32_t part = At(n, kParts + kPartSize * i);
                if (Get<uint16_t>(b, part + 104) == 1 && Get<uint16_t>(b, part + 6) == 0) {
                    show(part, HitBox::Hurt);
                }
            }
        }
        for (int n = 0; n < 2; n++) {
            for (uint32_t i = 0; Get<uint32_t>(b, At(n, kHits)) == 1 && i < parts(n); i++) {
                const uint32_t part = At(n, kParts + kPartSize * i);
                if ((Get<uint32_t>(b, part + 12) & Get<uint32_t>(b, At(n, kUses))) != 0) {
                    show(part, HitBox::Strike);
                }
            }
        }
    }

    Game Make() {
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            const auto now = Phase(b);
            if (Get<uint32_t>(b, kScreen) != 11 || now != P::Elsewhere || Get<uint8_t>(b, At(0, kComputer)) != 0) {
                return now;
            }
            return Live(b) ? P::Fighting : P::Round;
        };
        d.credits = [](const Board &b) { return Get<uint8_t>(b, kCoins) / 3; };
        d.chosen = [](const Board &b, int n) { return Get<uint32_t>(b, At(n, kUnchosen)) != 0xFFFFFFFF; };
        d.secondIn = 60;
        d.bothIn = 100;
        d.player = Player;
        d.step = [](const Board &b) { return Get<uint32_t>(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Get<uint8_t>(b, At(n, kWon)); };
        d.people = [](const Board &b) { return Two(b); };
        d.person = [](Board &b, int n) { Set<uint8_t>(b, At(n, kComputer), 0); };
        d.healthFull = 240;
        d.healthLeast = 150;
        d.setHealth = [](Board &b, int n, int health) { Set<int32_t>(b, At(n, kHealth), health << 16); };
        d.setClock = [](Board &b, int) {
            if (Get<uint32_t>(b, kAnnounced) == 0) { // (a round's announcement goes by the same count)
                Set<uint32_t>(b, kHundredths, 0);
            }
        };
        d.clockFull = 40;
        d.setX = SetX;
        d.startX[0] = -1536;
        d.startX[1] = 1536;
        d.corners = false;
        d.closeApart = 1200;
        d.farApart = 5200;
        d.hitBoxes = HitBoxes;
        d.fights = [](const Board &b) { return Get<uint32_t>(b, kScreen) == 11 && Live(b); };
        d.pictureLag = 4;
        d.guard = Guard;
        // A throw is escaped with A and Guard, whichever it was made with
        d.throwEscape = [](const Board &, int frame, uint32_t, uint32_t) -> uint32_t { return frame < 4 ? kInButton1 | kInButton4 : 0; };
        const char *const names[6] = {"A", "B", "K", "G", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        Game game;
        game.controlsWait = 1;
        fight::AddTraining(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
