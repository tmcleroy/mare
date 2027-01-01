// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// What to translate: while a game runs (in a build with SH2_EXPLORE), every instruction run for the first time is where a look at the
// program begins, along every branch and into every routine it calls, then on through the routines behind those. What is found at
// one time goes together (a batch), as the program may load other code to the same place later. translators/sh2/translate.py
// reads the file.
#pragma once

#include "sh2.h"

#include <cstdio>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mare::stv::machine {

class SH2Explorer {
public:
    void Ran(const SH2 &cpu, uint16 op);
    // A line a batch: R (reached by what ran) or G (guessed), then runs of ADDRESS:WORD,WORD...
    bool Write(const char *path) const;
    size_t Found() const { return m_seen.size(); }
    // The instruction set as the translator needs it: a line an opcode
    static bool WriteOpcodes(const char *path);

private:
    struct Batch {
        bool sure;
        std::vector<std::pair<uint32, uint16>> code;
    };
    void Look(const SH2 &cpu, uint32 from, bool sure);
    std::vector<uint32> m_last; // by word of RAM and BIOS: the instruction last run there, + 1
    std::unordered_set<uint64> m_seen;
    std::vector<Batch> m_batches;
    std::vector<uint32> m_behind;
};

} // namespace mare::stv::machine
