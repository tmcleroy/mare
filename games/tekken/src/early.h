// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// What the two Tekken games of System 11 have in common for a training session: the same record for a player and the same data for
// each move, a little apart (Layout). They are the grandparents of System 12's (games/tekken3/src/tekken.h), whose records say
// more. When a move may be followed by another is read from the game's own list for that move, and when it can hit from the
// move's own data, so the frame data is the game's and not a table's.
#pragma once

#include "../../../runtime/fight/training.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace mare::early {

template <typename T> T Get(const Board &b, uint32_t at) {
    T v;
    std::memcpy(&v, &b.Ram()[at & 0x3FFFFF], sizeof v);
    return v;
}
template <typename T> void Set(Board &b, uint32_t at, T v) {
    std::memcpy(&b.Ram()[at & 0x3FFFFF], &v, sizeof v);
}

// RAM's addresses, without the segment's bits
struct Layout {
    uint32_t steps;     // 16 bits: goes on by one with each step
    uint32_t clock;     // 16 bits: the frames left, 60 a second
    uint32_t onRight;   // 16 bits a player: 1 for the one on the screen's right
    uint32_t chosen[2]; // 8 bits, at the character choice: 1 choosing, 2 on once chosen
    uint32_t player1, playerSize;
    // A record's fields, 16 bits but for the first
    uint32_t move;      // where its move's data is
    uint32_t frame;     // its count, from 1
    uint32_t state;     // bits 0 and 1: its move guards low, high; bit 6: on the floor, falling or thrown
    uint32_t guards;    // what they guard: bit 0 low, bit 1 high
    uint32_t kind;      // what the move is, below
    uint32_t health;    // 32 bits, a point is 0x10000
    int attacks, grabs, reacts; // `kind` of an attack, of a throw being tried, of a hit or guarded one
    uint32_t follows;   // a table of the lists of what can follow, by the move's number; 0: the move itself has its list
    uint32_t followSize, followMove, followStart; // an entry's; where in it the move and the first frame it can start at are
    int standing, crouching; // the moves that are none
    uint32_t first, last; // a move's: the frames it can hit in, 0 none
};

template <const Layout &L> struct Tekken {
    static constexpr uint32_t kFacing = 0x2;         // 16 bits: a turn is 0x10000, 0x4000 is along the stage
    static constexpr uint32_t kX = 0x8, kZ = 0x10;   // 32 bits each (0xC: the height)
    // A move's data
    static constexpr uint32_t kFollows = 0xC, kNumber = 0xA; // where its list is, or its number
    static constexpr uint32_t kAir = 0x1C;           // the frames it is in the air, two of 16 bits; none for an attack

    static constexpr uint32_t At(int player, uint32_t field) {
        return L.player1 + static_cast<uint32_t>(player) * L.playerSize + field;
    }
    static int Field(const Board &b, int n, uint32_t field) {
        return Get<uint16_t>(b, At(n, field));
    }

    struct Own {
        int start = 0;     // the frame from which standing or crouching follows by itself; 0: only at its end
        int others = 0;    // how many other things can follow
    };
    static Own Follows(const Board &b, uint32_t move) {
        const uint32_t list = L.follows ? Get<uint32_t>(b, L.follows + Get<uint16_t>(b, move + kNumber) * 4u) : Get<uint32_t>(b, move + kFollows);
        Own own;
        for (uint32_t i = 0; i < 256; i++) {
            const uint32_t at = list + i * L.followSize;
            if (Get<uint16_t>(b, at) != 0xFFFF) {
                own.others++;
            } else if (Get<uint16_t>(b, at + 2) == 0 && Get<uint16_t>(b, at + 4) == 0) {
                const int to = Get<uint16_t>(b, at + L.followMove);
                own.start = to == L.standing || to == L.crouching ? Get<uint16_t>(b, at + L.followStart) : 0;
                break;
            }
        }
        return own;
    }

    static bool Chosen(const Board &b, int player) {
        return Get<uint8_t>(b, L.chosen[player]) >= 2;
    }

    static fight::Player Player(const Board &b, int n) {
        const int state = Field(b, n, L.state), kind = Field(b, n, L.kind), frame = Field(b, n, L.frame);
        const auto move = Get<uint32_t>(b, At(n, L.move));
        const Own own = Follows(b, move);
        const int first = Get<uint16_t>(b, move + L.first), last = Get<uint16_t>(b, move + L.last);
        const bool freed = own.start > 1 && frame >= own.start; // (its move is not over, and another can start)
        fight::Player p;
        if (state & 0x40) {
            // On the floor there is a choice of ways up; before that, and while falling or held, there is none
            p.canAct = kind != L.reacts && own.others > 1;
            p.control = p.canAct ? fight::Player::Own : kind != L.reacts && own.others == 0 ? fight::Player::Held : fight::Player::Hit;
        } else if (kind == L.reacts) {
            p.canAct = false;
            p.control = state & 3 ? fight::Player::Guarding : fight::Player::Hit;
        } else if (kind == L.attacks || kind == L.grabs) {
            p.canAct = freed;
        } else if (Get<uint32_t>(b, move + kAir) != 0) {
            p.airborne = !freed;
            p.canAct = freed;
        } else {
            p.canAct = own.others > 1 || freed; // (stands, walks, turns or crouches; a throw's own move has nothing to follow it)
        }
        p.attackOut = !p.canAct && p.control == fight::Player::Own && first != 0 && frame - 1 >= first && frame - 1 <= std::max(first, last);
        p.facingLeft = Get<uint16_t>(b, L.onRight + static_cast<uint32_t>(n) * 2) != 0;
        p.x = Get<int32_t>(b, At(n, kX));
        p.health = Get<int32_t>(b, At(n, L.health)) >> 16;
        return p;
    }

    // Along the stage's middle, turned to one another
    static void SetX(Board &b, int player, int x) {
        Set<int32_t>(b, At(player, kX), x);
        Set<int32_t>(b, At(player, kZ), 0);
        const int other = Get<int32_t>(b, At(1 - player, kX));
        const bool right = player ? x > other : x > 0;
        Set<uint16_t>(b, At(player, kFacing), right ? 0xC000 : 0x4000);
    }

    // What a player guards, bit 0 low and bit 1 high, is copied from a move's state as the move begins and stays for the length of
    // it. While player 1 attacks and player 2 does not, a dummy that guards has both, and one that does not neither (in Tekken 2
    // standing still guards); else it has its move's own again
    static void Guard(Board &b, bool on, bool fighting) {
        const auto attacks = [&](int n) {
            const int kind = Field(b, n, L.kind);
            return kind == L.attacks || kind == L.grabs;
        };
        if (!fighting || attacks(1)) {
            return;
        }
        const int state = Field(b, 1, L.state);
        int guards = state & 3;
        if (attacks(0)) {
            const fight::Player two = Player(b, 1);
            guards = on && (two.canAct || two.control == fight::Player::Guarding) && !two.airborne && !(state & 0x40) ? 3 : 0;
        }
        Set<uint16_t>(b, At(1, L.guards), static_cast<uint16_t>(guards));
    }

    // What both have: the rest is the game's own
    static fight::Description Make() {
        fight::Description d;
        d.chosen = Chosen;
        d.player = Player;
        d.secondIn = 60;
        d.bothIn = 100;
        d.step = [](const Board &b) { return static_cast<uint32_t>(Get<uint16_t>(b, L.steps)); };
        d.healthFull = 125;
        d.healthLeast = 100;
        d.setHealth = [](Board &b, int n, int health) { Set<int32_t>(b, At(n, L.health), health << 16); };
        d.setClock = [](Board &b, int seconds) { Set<uint16_t>(b, L.clock, static_cast<uint16_t>(seconds * 60)); };
        d.clockFull = 40;
        d.setX = SetX;
        d.startX[0] = -1000;
        d.startX[1] = 1000;
        d.corners = false;
        d.closeApart = 1300;
        d.farApart = 4500;
        d.rise = [](const Board &b, int n) -> uint32_t { return (Field(b, n, L.state) & 0x40) && Player(b, n).canAct ? kInUp : 0; };
        const char *const names[6] = {"LP", "RP", "LK", "RK", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        return d;
    }
};

} // namespace mare::early
