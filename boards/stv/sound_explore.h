// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// What of a sound driver to translate, found as cpus/sh2/explore.h finds the SH-2s' code: from every instruction run for the first
// time, along the branches and into the routines called. translators/m68k/translate.py reads the file.
#pragma once

#include "sound_m68k.h"

#include <cstdio>
#include <set>
#include <unordered_map>
#include <vector>

namespace mare::stv::sound {

class SoundExplorer {
public:
    explicit SoundExplorer(const uint8_t *ram)
        : m_ram(ram) {}
    void Ran(uint32_t at, uint16_t op, const M68K &cpu);
    // A line a batch: an instruction each, ADDRESS:WORD,WORD...; then those whose further words the driver writes over, ? ADDRESS:WORD
    bool Write(const char *path) const;
    size_t Found() const { return m_found; }

private:
    using Instruction = std::vector<uint16_t>; // (its words)
    uint16_t Word(uint32_t at) const { return static_cast<uint16_t>(m_ram[at & 0x7FFFE] << 8 | m_ram[(at & 0x7FFFE) + 1]); }
    const uint8_t *const m_ram;
    std::unordered_map<uint32_t, Instruction> m_last; // what was found at an address last
    std::vector<std::vector<std::pair<uint32_t, Instruction>>> m_batches;
    std::set<uint64_t> m_live;
    size_t m_found = 0;
};

} // namespace mare::stv::sound
