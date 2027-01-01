// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The scripted hands of the checks that play a game (playthrough.cpp, lag.cpp): random presses, and, for a fighting game
// (PLAYTHROUGH_FIGHTS: what its training session knows of it, runtime/fight/training.h), one that wins.
#pragma once

#include "../../../runtime/game.h"
#include "../../../runtime/inputs.h"

#include <cstdint>
#include <cstdio>

#ifdef PLAYTHROUGH_FIGHTS
#include "../../../runtime/fight/training.h"
#endif

namespace mare {

struct Hand {
    uint64_t seed = 1;
    uint32_t toward = 0;

    uint64_t Random(uint64_t what, uint64_t at) const {
        uint64_t x = seed * 0x9E3779B97F4A7C15ull + what * 0xBF58476D1CE4E5B9ull + at;
        x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
        x = (x ^ x >> 27) * 0x94D049BB133111EBull;
        return x ^ x >> 31;
    }
    // The stick held one way for a sixth of a second or so, `toward` every other time; the first button tapped or held, for four seconds at
    // a time (a charged shot, a lock-on), the others now and then
    uint32_t At(uint64_t f, uint64_t who) const {
        constexpr uint32_t kWays[9] = {0, kInUp, kInDown, kInLeft, kInRight, kInUp | kInLeft, kInUp | kInRight, kInDown | kInLeft, kInDown | kInRight};
        const uint64_t way = Random(who, f / 11), press = Random(who + 1, f / 240), other = Random(who + 2, f / 9);
        uint32_t bits = toward && (way >> 8 & 1) ? toward : kWays[way % 9];
        const uint64_t mode = press % 4;
        if (mode == 0 ? f % 60 < 45 : mode == 1 ? f % 240 < 200 : f % 6 < 3) {
            bits |= kInButton1;
        }
        bits |= (other & 7) == 0 ? kInButton2 : 0u;
        bits |= (other >> 3 & 7) == 0 ? kInButton3 : 0u;
        bits |= (other >> 6 & 15) == 0 ? kInButton4 : 0u;
        return bits;
    }
};

#ifdef PLAYTHROUGH_FIGHTS
using Phase = fight::Description::Phase;

// Plays a fighting game through: which presses, whose health, and what there is to tell
struct Fighter {
    const Hand &hand;
    int winAfter = 10; // seconds
    uint64_t turns = 0;
    Phase phase = Phase::Elsewhere;
    uint64_t since = 0, foughtFor = 0, lastFought = 0, rounds = 0, games = 0, choosing = 0;
    bool over = false;    // (a minute and a half without a fight: what is fought from here on is a demonstration, until the next choice)
    bool picture = false; // (this frame is worth one)

    // What is held in frame f; and the healths are put where they are to be
    void Before(Board &board, uint64_t f) {
        const fight::Description &d = fight::Described();
        const Phase now = d.alone ? d.alone(board) : d.phase(board);
        picture = false;
        if (now != phase) {
            if (now == Phase::Fighting) {
                rounds++;
                foughtFor = 0;
                picture = true;
                printf("%llu: round %llu, %d to %d\n", static_cast<unsigned long long>(f), static_cast<unsigned long long>(rounds), d.player(board, 0).health,
                       d.player(board, 1).health);
            } else if (now == Phase::Choosing) {
                over = false;
                lastFought = f;
                games++;
                choosing = f;
                printf("%llu: the character choice, %llu\n", static_cast<unsigned long long>(f), static_cast<unsigned long long>(games));
            } else if (now == Phase::Elsewhere) {
                printf("%llu: elsewhere\n", static_cast<unsigned long long>(f));
            }
            phase = now;
            since = f;
        }
        const uint64_t in = f - since;
        over = over || f - lastFought > 90 * 60;
        if (now == Phase::Fighting) {
            lastFought = over ? lastFought : f;
            foughtFor++;
            if (winAfter) {
                d.setHealth(board, 0, d.healthFull);
                if (foughtFor > static_cast<uint64_t>(winAfter) * 60 && d.player(board, 1).health > 1) {
                    d.setHealth(board, 1, 1);
                }
            }
        } else if (now == Phase::Choosing) {
            picture = in % 240 == 120;
        } else {
            picture = in % 300 == 150;
        }
        uint32_t bits = 0;
        const uint64_t turn = in % 420;
        if (now == Phase::Fighting) {
            // (to the other fighter half of the time; a quarter circle and a button now and then, which random presses seldom give)
            const uint32_t to = d.player(board, 0).facingLeft ? kInLeft : kInRight;
            const uint64_t part = f / 24, move = hand.Random(20, part), step = f % 24;
            bits = hand.At(f, 10);
            if (move % 4 == 0) {
                bits &= ~static_cast<uint32_t>(kInUp | kInDown | kInLeft | kInRight);
                const uint32_t back = to == kInLeft ? kInRight : kInLeft, side = (move >> 8 & 1) ? to : back;
                bits |= step < 4 ? kInDown : step < 8 ? kInDown | side : step < 14 ? side : 0u;
                bits |= step >= 9 && step < 14 ? kInButton1 << (move >> 12 & 3) : 0u;
            } else if (move % 4 < 3) {
                bits = (bits & ~static_cast<uint32_t>(kInLeft | kInRight)) | to;
            }
            bits |= (move >> 20 & 7) == 0 ? kInButton5 : 0u;
            bits |= (move >> 23 & 7) == 0 ? kInButton6 : 0u;
        } else if (now == Phase::Choosing) {
            const uint64_t step = (f - choosing) / 24, held = (f - choosing) % 24, moves = turns + games - 1;
            if (step >= 3 && step < 3 + moves) {
                constexpr uint32_t kSteps[5] = {kInRight, kInRight, kInDown, kInRight, kInUp};
                bits = held < 5 ? kSteps[(step - 3) % 5] : 0u;
            } else if (step >= 3) {
                bits = held < 5 ? kInButton1 << (step / 4 % 4) : 0u;
            }
        } else if (now == Phase::Elsewhere && (!games || !winAfter || f - lastFought > 3 * 3600)) {
            board.system = turn < 6 || (turn >= 40 && turn < 46) ? kSysCoin1 : turn >= 80 && turn < 86 ? kSysStart1 : 0u;
            bits = turn >= 200 && turn % 60 < 6 ? kInButton1 : 0u;
        } else if (now == Phase::Elsewhere && games % 2 == 0 && f - lastFought > 60 * 60) { // (a name to enter, after every other game)
            const uint64_t way = hand.Random(30, f / 20) % 6;
            bits = f % 20 < 6 ? (way < 2 ? kInRight : way == 2 ? kInUp : way == 3 ? kInDown : kInButton1) : 0u;
        }
        board.inputs[0] = bits;
    }
};
#endif

} // namespace mare
