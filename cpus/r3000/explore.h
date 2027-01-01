// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// What to translate: while a game runs (in a build with R3000_WATCH), every instruction run for the first time is where a look
// at the program begins, along every branch and into every routine it calls, then on through the routines behind those. What is found
// at one time goes together (a batch), as the program may load other code to the same place later. translators/r3000/translate.py
// reads the file.
#pragma once

#include "r3000.h"

#include <cstdio>
#include <unordered_set>
#include <vector>

namespace mare {

class R3000Explorer {
public:
    void Ran(uint32_t pc, uint32_t op, const R3000 &cpu);
    // Now and then between frames: what ran since, in a routine that no longer stands as it was found (a program puts words of its own
    // into the BIOS's, or loads another that has most of them in common), is looked at again
    void Sweep(const R3000 &cpu);
    // A line a batch: R (reached by what ran) or G (guessed), then runs of ADDRESS:WORD,WORD...
    bool Write(const char *path) const;
    size_t Found() const { return m_seen.size(); }

private:
    struct Batch {
        bool sure;
        std::vector<std::pair<uint32_t, uint32_t>> code;
    };
    void Look(const R3000 &cpu, uint32_t from, bool sure);
    void LookFrom(const R3000 &cpu, uint32_t from);
    std::vector<uint32_t> m_last; // by word of RAM, then of ROM: the instruction last run there, 1's complement (0: none)
    std::unordered_set<uint64_t> m_seen;
    std::vector<Batch> m_batches;
    std::vector<uint32_t> m_behind, m_ran; // (m_ran: where instructions ran since the last sweep)
};

} // namespace mare
