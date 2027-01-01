// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Online play's rollback (netplay.h): the game kept in memory before each frame, and put back when a frame has to be
// run again with the other player's real controls. What is kept is what a save state keeps (Naomi::Serialize), the
// controls board's inputs (the coin counters: not part of a save state, which the menu's coin would otherwise undo)
// and the training session's state. The vectors are used again frame after frame, so keeping the game is a copy into
// memory already there.
#pragma once

#include "../runtime/state.h"

#include <cstdint>
#include <vector>

namespace naomicomp {

class Naomi;

namespace rollback {

// A state kept for rollback a page at a time: the large memories (main RAM, sound RAM, video memory: 72 of its 73 MB)
// whole, each with its pages' counts as they were (runtime/page_track.h), and everything else as Keep writes it. Kept
// again into the same State, only the pages written since are copied; put back, only the pages written since it was
// kept. A frame changes some 250 KB of them. NAOMICOMP_FULL_STATES=1: every memory copied whole, as before;
// NAOMICOMP_ROLLBACK_VERIFY=1: each kept and put back checked against the whole copy (the first page that differs said
// once: a write to that memory that does not mark its page)
struct State {
    std::vector<uint8_t> data; // (everything but the memories below, in Keep's order)
    struct Memory {
        size_t at = 0;              // (where in `data` its bytes would be)
        uint64_t id = 0;            // (whose: PageTrack::id)
        std::vector<uint8_t> bytes; // (the memory as it was)
        std::vector<uint32_t> gen;  // (its pages' counts then)
    };
    std::vector<Memory> memories;
    bool Empty() const {
        return data.empty();
    }
};
void Keep(Naomi &naomi, State &state);
bool PutBack(Naomi &naomi, const State &state);
// One state made the same as another: the pages that differ copied
void Copy(const State &from, State &to);

// What a State held that the next one kept into it wrote over: the way back to it, for rewind's older states
// (port/state_ring.h). About a megabyte and the pages the frames between them changed
struct Undo {
    std::vector<uint8_t> data; // (State::data as it was)
    struct Memory {
        bool whole = false;          // (another board's memory, or of another size: `was` is all of it)
        State::Memory was;           // (else only its `at` and `id`)
        std::vector<uint32_t> pages; // (the pages written over, their counts, and their bytes one after the other)
        std::vector<uint32_t> gen;
        std::vector<uint8_t> bytes;
    };
    std::vector<Memory> memories;
    size_t Bytes() const;
};
// Keep, and how to have `state` again as it was before this (what `undo` held is replaced, its room used again)
void Keep(Naomi &naomi, State &state, Undo &undo);
// The same from a state of the board kept already: `state` and `undo` as if the board had been kept into them then
void Keep(const State &from, State &state, Undo &undo);
// Whether the board is as `state` has it, to the byte (the pages neither has written since taken as they are)
bool Same(Naomi &naomi, const State &state);
// `state` as it was before that Keep (`undo` is used up)
void Back(State &state, Undo &undo);

// The state as Keep(naomi, data) would have written it (a match replay's first state)
void Whole(const State &state, std::vector<uint8_t> &data);

// The game as it is now, into `data` (whatever it held is replaced)
// (`large`: where its large memories are in it)
void Keep(Naomi &naomi, std::vector<uint8_t> &data, std::vector<Archive::Span> *large = nullptr);
// The game as `data` has it (false: it did not read, and the game is as it was not; rollback's own states always read)
bool PutBack(Naomi &naomi, const std::vector<uint8_t> &data);
// A state from a file, of that version of them (kStateVersion's), put on the board, and `data` as this build writes it. False:
// not one, or its parts are of other sizes; the board is then neither
bool Renew(Naomi &naomi, std::vector<uint8_t> &data, uint32_t version);
// (for the check of it: the board as that older version wrote it)
void KeepAs(Naomi &naomi, std::vector<uint8_t> &data, uint32_t version);

// A hash of the game, the same on every machine for the same game (online play's desync check): main RAM, sound RAM,
// the CPU's registers and the frame
uint32_t Hash(const Naomi &naomi);
// The same of the CPU and a part of the memories (`part` of kHashParts, in turn): a frame's time is not felt by it
constexpr uint32_t kHashParts = 16;
uint32_t HashPart(const Naomi &naomi, uint32_t part);

// The board's memories that keep its settings (the main and the MIE's EEPROMs, the backup RAM), as bytes; and taken
// in (false: they are not this board's sizes, and nothing was changed)
std::vector<uint8_t> BoardMemories(Naomi &naomi);
bool TakeBoardMemories(Naomi &naomi, const std::vector<uint8_t> &memories);

} // namespace rollback
} // namespace naomicomp
