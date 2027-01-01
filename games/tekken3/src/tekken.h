// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// What the two Tekken games of System 12 have in common, which is nearly all a training session asks of them: the same records
// and the same data for each move, at other addresses (Layout). When a move may be followed by another is read from the move's
// own data, so the frame data is the game's and not a table's.
#pragma once

#include "../../../runtime/fight/training.h"
#include "../../../runtime/inputs.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <span>

namespace mare::tekken {

// RAM's addresses, without the segment's bits
struct Layout {
    uint32_t steps;       // 16 bits: goes on by one with each step
    uint32_t credits;
    uint32_t screen;      // `choice` the character choice, the next ones on the way from it, `match` a match
    int choice, match;
    uint32_t playing;     // 5 at a player's character choice, 4 in their matches
    uint32_t round;       // 1 while a round is fought (0 before, 2 and on after it)
    uint32_t clock;       // 16 bits: the frames left
    int second, shown;    // how many of them the clock shown counts as one, and how many more the full clock is set to
    uint32_t onRight;     // 16 bits a player: 1 for the one on the screen's right
    uint32_t chosen[2];   // (at the character choice) 2 once a player has chosen
    uint32_t player1, playerSize;
    uint32_t fields;      // a record's fields from its move on
    uint32_t followSize;  // a follow-up's
    uint16_t noButtons;   // the buttons of a list's last follow-up
    int standing, crouching; // the moves that are none
    int reactions;        // from here on, the moves of someone hit (and throws, which are a state of their own)
    int broken[2];        // the moves of a throw broken, both players' (the lowest three bits aside)
    int tagging, taggingEnd; // the moves of a partner taking over
    int escape;           // what a held player's follow-up asks for: this the left punch, and by 0x100 more the right one, both
    uint32_t steered;     // a record's: who steers it
    uint32_t guards;      // the instruction that takes over what a move guards
    uint32_t releases;    // the timetable of who can be chosen
    std::span<const uint16_t> days; // ... as the game has it
    int firstKind, endKind; // ... what its first entry and its end are
};

template <typename T> T Get(const Board &b, uint32_t at) {
    T v;
    std::memcpy(&v, &b.Ram()[at & 0x3FFFFF], sizeof v);
    return v;
}
template <typename T> void Set(Board &b, uint32_t at, T v) {
    std::memcpy(&b.Ram()[at & 0x3FFFFF], &v, sizeof v);
}

template <const Layout &L> struct Tekken {
    // A player's record
    static constexpr uint32_t kFacing = 0x2;     // 16 bits: a turn is 0x10000, 0x4000 is along the stage
    static constexpr uint32_t kX = 0x8, kZ = 0x10; // 32 bits each (0xC: the height)
    static constexpr uint32_t kMove = L.fields;  // where its move's data is
    static constexpr uint32_t kMoveFrame = L.fields + 0x4; // 16 bits, from 1
    // 16 bits, the lower byte: 1 low, 2 middle, 4 high, 8 a throw; 2 as well for a jump's start
    static constexpr uint32_t kState = L.fields + 0x1C;
    // 16 bits: 0x100 while it guards or falls and at a reel's beginning; 1 more: thrown
    static constexpr uint32_t kHurt = L.fields + 0x36;
    static constexpr uint32_t kMoveNumber = L.fields + 0x50; // 16 bits
    enum : int { kBusy = 1, kGuards = 2, kStands = 3, kGuardsLow = 5, kCrouches = 6, kDown = 7, kDownToo = 8, kFloats = 9, kInAir = 12 }; // the state's upper byte
    // A move's data
    static constexpr uint32_t kFollows = 0xC;    // where its follow-ups are: 16 bits of buttons, 16 of what else it asks, 16 more,
                                                 // 16 the move, and at the end the frame it can start at
    static constexpr uint32_t kFirst = L.fields == 0x3C ? 0x30 : 0x2C, kLast = kFirst + 1; // the frames it can hit in, 0 none

    static constexpr uint32_t At(int player, uint32_t field) {
        return L.player1 + static_cast<uint32_t>(player) * L.playerSize + field;
    }
    static int State(const Board &b, int n) {
        return Get<uint16_t>(b, At(n, kState));
    }
    static bool Lies(int how) { // (on its back or on its front)
        return how == kDown || how == kDownToo;
    }

    struct Follow {
        uint16_t buttons, asks, move;
        uint8_t start;
    };
    // The move's follow-ups, one by one until `take` has what it looks for
    template <typename F> static void Follows(const Board &b, int n, F take) {
        const uint32_t list = Get<uint32_t>(b, Get<uint32_t>(b, At(n, kMove)) + kFollows);
        for (uint32_t i = 0; i < 128; i++) {
            const uint32_t at = list + i * L.followSize;
            const Follow f{Get<uint16_t>(b, at), Get<uint16_t>(b, at + 2), Get<uint16_t>(b, at + 6), Get<uint8_t>(b, at + L.followSize - 1)};
            if (take(f) || (f.buttons == L.noButtons && f.asks == 0)) {
                return;
            }
        }
    }

    static bool Chosen(const Board &b, int player) {
        return Get<uint8_t>(b, L.playing) != 5 || Get<uint8_t>(b, L.screen) > L.choice || Get<uint8_t>(b, L.chosen[player]) == 2;
    }

    static bool Fought(const Board &b) {
        return Get<uint8_t>(b, L.screen) == L.match && Get<uint8_t>(b, L.round) == 1;
    }

    static bool Two(const Board &b) { // (two people: at the choice or in a match)
        const int playing = Get<uint8_t>(b, L.playing);
        return playing == 5 || (playing == 4 && !(Fought(b) && (Computers(b, 0) || Computers(b, 1)))); // (4 against the computer too)
    }
    // Who steers a fighter: 16 bits, 1 player 1, 2 player 2, 4 the computer (boards/zn/checks/person.cpp found it)
    static bool Computers(const Board &b, int n) {
        return Get<uint16_t>(b, At(n, L.steered)) == 4;
    }
    static fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        const int screen = Get<uint8_t>(b, L.screen), playing = Get<uint8_t>(b, L.playing);
        if (playing == 5) {
            return screen == L.choice ? P::Choosing : screen == L.choice + 1 ? P::Round : P::Elsewhere;
        }
        return playing != 4 ? P::Elsewhere : Fought(b) ? P::Fighting : P::Round;
    }

    // (all but the health, which the two games keep differently)
    static fight::Player Player(const Board &b, int n) {
        const int state = State(b, n), how = state >> 8, hurt = Get<uint16_t>(b, At(n, kHurt)), frame = Get<uint16_t>(b, At(n, kMoveFrame));
        const uint32_t move = Get<uint32_t>(b, At(n, kMove));
        const int first = Get<uint8_t>(b, move + kFirst), last = Get<uint8_t>(b, move + kLast), number = Get<uint16_t>(b, At(n, kMoveNumber));
        fight::Player p;
        bool freed = false; // (its move is not over, and another can start)
        Follows(b, n, [&](const Follow &f) {
            if (f.buttons != L.noButtons || f.asks != 0) {
                return false;
            }
            freed = (f.move == L.standing || f.move == L.crouching) && f.start != 0 && frame >= f.start;
            return true;
        });
        if (how == kStands || how == kCrouches || freed) {
            p.canAct = true;
        } else if (Lies(how) && !(hurt & 0x100)) {
            p.canAct = true; // (on the floor, for as long as they like)
        } else {
            p.canAct = false;
            if (((hurt & 0x101) == 0x101 && Lies(how)) || number / 8 == L.broken[0] / 8 || number / 8 == L.broken[1] / 8) {
                p.control = fight::Player::Held;
            } else if (how == kGuards || how == kGuardsLow) {
                p.control = hurt & 0x100 ? fight::Player::Guarding : fight::Player::Own;
                p.canAct = !(hurt & 0x100); // (backing away)
            } else if (number >= L.tagging && number < L.taggingEnd) {
                // (neither here nor there)
            } else if (hurt & 0x100 || how == kFloats || Lies(how) || ((state & 0xFF) == 0 && number >= L.reactions)) {
                p.control = fight::Player::Hit;
            } else if ((state & 0xFF) == 0 && how == kBusy && first == 0) {
                p.canAct = true; // (walks, runs, turns, crouches or rises)
            }
        }
        p.airborne = first == 0 && p.control == fight::Player::Own && !p.canAct && (how == kInAir || (state & 0xFF) == 2);
        p.attackOut = first != 0 && frame - 1 >= first && frame - 1 <= std::max(first, last);
        p.facingLeft = Get<uint16_t>(b, L.onRight + static_cast<uint32_t>(n) * 2) != 0;
        p.x = Get<int32_t>(b, At(n, kX));
        return p;
    }

    // Along the stage's middle, turned to one another: a fight goes round
    static void SetX(Board &b, int player, int x) {
        Set<int32_t>(b, At(player, kX), x);
        Set<int32_t>(b, At(player, kZ), 0);
        const int other = Get<int32_t>(b, At(1 - player, kX));
        const bool right = player ? x > other : x > 0;
        Set<uint16_t>(b, At(player, kFacing), right ? 0xC000 : 0x4000);
    }

    // What a player guards is bits 3 (low) and 4 (high) of what its move says, taken over anew each step for both. While player 1
    // attacks and player 2 does not, a dummy that guards has both of them, and one that does not neither
    static constexpr uint32_t kOwn = 0x30420018, kBoth = 0x34020018, kNeither = 0x00001021; // andi v0, v0, 0x18; ori v0, zero, 0x18; move v0, zero

    static void Guard(Board &b, bool on, bool session) {
        const auto now = Get<uint32_t>(b, L.guards);
        if (now != kOwn && now != kBoth && now != kNeither) {
            return; // (not the program expected there: left alone)
        }
        uint32_t says = kOwn;
        if (session && Fought(b) && (State(b, 0) & 0xF) != 0 && (State(b, 1) & 0xF) == 0) {
            const fight::Player two = Player(b, 1);
            const bool able = (two.canAct || two.control == fight::Player::Guarding) && !two.airborne && !Lies(State(b, 1) >> 8);
            says = on && able ? kBoth : kNeither;
        }
        if (now != says) {
            Set<uint32_t>(b, L.guards, says);
        }
    }

    // A throw is escaped with the punch of the side it was made with, or both: the held player's move says which
    static uint32_t ThrowEscape(const Board &b, int frame, uint32_t, uint32_t) {
        uint32_t held = 0;
        if (frame >= 2 && frame < 6) {
            Follows(b, 1, [&](const Follow &f) {
                held = f.asks == L.escape           ? kInButton1
                       : f.asks == L.escape + 0x100 ? kInButton2
                       : f.asks == L.escape + 0x200 ? kInButton1 | kInButton2
                                                    : 0;
                return held != 0;
            });
        }
        return held;
    }

    static uint32_t Rise(const Board &b, int n) {
        return Lies(State(b, n) >> 8) && !(Get<uint16_t>(b, At(n, kHurt)) & 0x100) ? kInUp : 0;
    }

    // Who can be chosen: some from the start, and the others as the board counts the days it has been switched on. At each start
    // and at each coin it goes through a list in RAM: from which day, what (a character shown, or open), and who. With the option
    // on all of it is from the first day: the count itself, which is kept with the scores, is let be
    static void Release(Board &b, bool all) {
        const uint32_t last = L.releases + static_cast<uint32_t>(L.days.size()) * 8;
        if (Get<uint16_t>(b, last) != 0xFFFF || Get<uint16_t>(b, last + 2) != L.endKind || Get<uint16_t>(b, L.releases + 2) != L.firstKind) {
            return; // (not loaded yet)
        }
        for (uint32_t i = 0; i < L.days.size(); i++) {
            const uint16_t day = all ? 0 : L.days[i];
            if (Get<uint16_t>(b, L.releases + i * 8) != day) {
                Set<uint16_t>(b, L.releases + i * 8, day);
            }
        }
    }

    // (after the session's own features and before its own work)
    static inline size_t everyone;
    static inline void (*session)(Board &board, const std::vector<int> &values);

    // What the game has, but for the health and the clock's length: `d` has those already
    static Game Make(fight::Description d, const char *everyoneText) {
        d.phase = Phase;
        d.fights = Fought;
        d.person = [](Board &b, int n) { Set<uint16_t>(b, At(n, L.steered), static_cast<uint16_t>(n + 1)); };
        d.alone = [](const Board &b) { return Fought(b) ? fight::Description::Phase::Fighting : Phase(b); };
        d.credits = [](const Board &b) { return static_cast<int>(Get<uint8_t>(b, L.credits)); };
        d.chosen = Chosen;
        d.secondIn = 60;
        d.bothIn = 100;
        d.step = [](const Board &b) { return static_cast<uint32_t>(Get<uint16_t>(b, L.steps)); };
        d.setClock = [](Board &b, int seconds) { Set<uint16_t>(b, L.clock, static_cast<uint16_t>(seconds * L.second + L.shown)); };
        d.setX = SetX;
        d.startX[0] = -1000;
        d.startX[1] = 1000;
        d.corners = false;
        d.closeApart = 1250;
        d.farApart = 4500;
        d.guard = Guard;
        d.throwEscape = ThrowEscape;
        d.rise = Rise;
        Game game;
        game.drawsNext = true;
        game.controlsWait = 1;
        fight::AddTraining(game, d);
        everyone = game.features.size();
        game.features.push_back({"every_character", "Game", "Every character", everyoneText, 0, {}});
        session = game.beforeFrame;
        game.beforeFrame = [](Board &board, const std::vector<int> &values) {
            Release(board, values[everyone] != 0);
            session(board, values);
        };
        return game;
    }
};

} // namespace mare::tekken
