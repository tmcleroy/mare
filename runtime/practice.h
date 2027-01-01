// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Practice tools for the games that are not fighting games: a new game begun at the stage chosen, and switches (out of harm,
// ships that do not run out, full power...). A game's sources give the few facts of its memory each needs (Description)
// and add them to their Game (AddPractice). The tools that need none (the practice point, rewind, slow motion, frame
// advance) are the front end's own.
//
// Every tool is a function of the board alone, called before each frame: nothing is kept here but the way to "Begin at the
// stage", so rewind, run-ahead and save states need nothing from this. With a tool off the game is as the board has it.
#pragma once

#include "game.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace mare::practice {

struct Tool {
    std::string name, title, words; // (its name in settings.ini)
    void (*apply)(Board &board, int value) = nullptr;
    std::vector<std::string> choices = {}; // (none: off or on)
    // Called off and out of play too (one that changes the program itself, to put it back; or one of a new game's beginning)
    bool always = false;
};

struct Description {
    // A person is playing (not the attract show, the choice of ship, or the game over): the tools are used only then
    bool (*playing)(const Board &board) = nullptr;
    // The first of them the stage's ("start_stage"), if the game has one: "Begin at the stage" is offered with it
    std::vector<Tool> tools;
    // What can hit what, where the game's memory is known (Game::hitBoxes): in play only; the kinds it gives (bits 1 << HitBox::Kind),
    // and how many frames later the picture shows them
    void (*hitBoxes)(const Board &board, std::vector<HitBox> &out) = nullptr;
    unsigned hitKinds = 0;
    int pictureLag = 0;
};

void AddPractice(Game &game, const Description &description);

// For the games' tools: memory, in the board's own order of bytes, at the board's own addresses; 0 where there is none (a pointer
// of the game's that leads nowhere)
inline uint32_t Get(const Board &b, uint32_t at, int bytes) {
    return b.Read(at, bytes);
}
inline void Put(Board &b, uint32_t at, uint32_t v, int bytes) {
    b.Write(at, v, bytes);
}
// A count about to run out put back up to `kept` (one that is 0 is of a player not in the game)
inline void Keep(uint8_t &count, uint8_t kept) {
    if (count && count < kept) {
        count = kept;
    }
}

// The program's own instructions changed while `on`, and put back: each word is `was` in the game (another there: some other
// part of the program is loaded now, and all are left alone); `is` is what it is changed to. Bits of `is` that vary with what
// is chosen are left out of `same`.
struct Patch {
    uint32_t at, was, is, same = 0xFFFFFFFF;
};
void Change(Board &b, const Patch *patches, int count, bool on);
template <int kCount>
void Change(Board &b, const Patch (&patches)[kCount], bool on) {
    Change(b, patches, kCount, on);
}

} // namespace mare::practice
