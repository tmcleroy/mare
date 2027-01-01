// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE; the idea is cps2recomp's port/first_to.h.
//
// The games two players win from each other online, and a set of them: first to 3, 5 or 10. It is counted from the rounds
// each has won as the game itself keeps them (mare::Versus), and only from frames both players' real controls are known for
// (Netplay::Frame), so both sides and every viewer count alike and no guess is ever counted. It never changes the board.
//
// A game is won when its rounds are put away, by the next game's beginning or by the loser going out, and one player had more of
// them. The same number each is a draw, and counts for nobody. Rounds against the computer don't count: after a game its
// loser must press Start to be back in, whatever the game's memory says of them (some leave them in while CONTINUE? counts down).
#pragma once

#include "../runtime/versus.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace port {

class FirstTo {
public:
    // `choice`: online_first_to's (0 Casual, 1 FT3, 2 FT5, 3 FT10). `counts`: the game says who won (a fighting game)
    void Begin(int choice, bool counts) {
        *this = FirstTo{};
        target = choice == 1 ? 3 : choice == 2 ? 5 : choice == 3 ? 10 : 0;
        counting = counts;
    }
    // From 0-0 again (a rematch): who is in, and the game being played, as they are
    void Restart() {
        score = {};
        winner = -1;
    }
    // The board was made anew (Reset game): the game being played is nobody's
    void Reset() {
        live = false;
        rounds = {};
        out = {true, true};
        pressed = {};
    }
    int Target() const { return target; }
    bool Counting() const { return counting; }
    std::string Format() const { return target ? "FT" + std::to_string(target) : "Casual"; }
    int Score(int side) const { return score[static_cast<size_t>(side & 1)]; }
    int Winner() const { return winner; } // (-1 until the set is won)

    // A frame, in order: what the game says after it, and which players held Start in it. The player who won a game, or -1
    int Confirm(const mare::Versus &now, const bool start[2]) {
        if (!counting) {
            return -1;
        }
        for (size_t n = 0; n < 2; n++) {
            out[n] = out[n] && !start[n];
        }
        const bool two = now.people && !out[0] && !out[1];
        apart = now.people ? 0 : std::min(apart + 1, kApart);
        if (!live) {
            // (from a game's own first round: one two people come to in the middle, a computer's, is not theirs)
            if (two && now.fighting && now.rounds[0] == 0 && now.rounds[1] == 0) {
                live = true;
                rounds = {};
            }
            return -1;
        }
        bool over = apart >= kApart;
        if (now.known) {
            const bool less = now.rounds[0] < rounds[0] || now.rounds[1] < rounds[1];
            for (size_t n = 0; n < 2 && !less; n++) {
                if (now.rounds[n] > rounds[n]) {
                    rounds[n]++;
                    pressed = {};
                }
            }
            over = over || less;
        } // (else between two of the game's screens: where it keeps the rounds may hold anything)
        for (size_t n = 0; n < 2; n++) {
            pressed[n] = pressed[n] || start[n];
        }
        if (!over) {
            return -1;
        }
        live = false;
        const int won = rounds[0] == rounds[1] ? -1 : rounds[0] > rounds[1] ? 0 : 1;
        rounds = {};
        if (won < 0) {
            return -1;
        }
        const auto loser = static_cast<size_t>(1 - won);
        out[loser] = !pressed[loser]; // (or they have gone on already, while the game still showed this one)
        if (winner < 0 && ++score[static_cast<size_t>(won)] == target && target) {
            winner = won;
        }
        return won;
    }

    // All of it as numbers, and back: a viewer who comes in the middle begins from the host's
    static constexpr size_t kSaved = 10;
    std::array<uint8_t, kSaved> Saved() const {
        return {static_cast<uint8_t>(target), static_cast<uint8_t>(winner + 1), static_cast<uint8_t>(score[0]), static_cast<uint8_t>(score[1]),
                static_cast<uint8_t>(rounds[0]), static_cast<uint8_t>(rounds[1]), live, static_cast<uint8_t>((out[0] ? 1 : 0) | (out[1] ? 2 : 0) | (pressed[0] ? 4 : 0) | (pressed[1] ? 8 : 0)), counting,
                static_cast<uint8_t>(apart)};
    }
    void Load(const std::array<uint8_t, kSaved> &v) {
        target = v[0], winner = std::min<int>(v[1], 2) - 1, score = {v[2], v[3]}, rounds = {v[4], v[5]};
        live = v[6] != 0, out = {(v[7] & 1) != 0, (v[7] & 2) != 0}, pressed = {(v[7] & 4) != 0, (v[7] & 8) != 0}, counting = v[8] != 0, apart = v[9];
    }

private:
    // (some games put the players' records back for a few frames between two rounds: only longer than this is somebody out)
    static constexpr int kApart = 60;
    int target = 0, winner = -1, apart = 0;
    bool counting = false, live = false;
    std::array<int, 2> score{}, rounds{};
    std::array<bool, 2> out{true, true}, pressed{}; // (nobody is in until they press Start; and who has since the last round was won)
};

} // namespace port
