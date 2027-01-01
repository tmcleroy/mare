// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// What of a game's programs there is to translate, found while it plays (translators/i960, mb86233 and ops read the files): the
// i960's from every instruction run, along the branches and into the routines called; the TGP's whole program; the 68000's as run.
#pragma once

#include "machine.h"

#include <map>
#include <set>
#include <string>

namespace mare::model2 {
class Explorer {
public:
    explicit Explorer(Machine &machine);
    bool Write(const std::string &prefix);

private:
    void Follow();
    Machine &m_machine;
    std::vector<uint8_t> m_ran = std::vector<uint8_t>(0x240000 / 4);
    std::map<uint32_t, uint64_t> m_elsewhere; // (instructions run outside the ROM, by piece of 4 KB)
    std::set<uint32_t> m_code;
};
} // namespace mare::model2
