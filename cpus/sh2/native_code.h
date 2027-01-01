// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The games' own code, translated: translators/sh2/translate.py writes a C++ function for each routine of a program (a unit), in terms
// of native.h, and those are what runs. Here: which there are, and which one is for what the memory holds now.
//
// A program may load another over itself, so each unit has its words, and runs only while the memory holds them. They are compared when
// it is first come to, and again after a write to any of them (Note) or once a frame (Renew: a game's features write between
// frames). Code no unit is for is interpreted; SH2::shares says how much.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace mare::stv::machine {

class SH2;
class Machine;

struct NativeUnit {
    uint32_t start;        // its first instruction, as the program calls it (the bits that say cached or not too)
    uint32_t count;        // instructions
    const uint16_t *words; // what they are, in the memory's order of bytes
    // Runs from an instruction (`entry`: its number * 2, + 1 in a delay slot) as long as the CPU may (SH2::GoAhead), or as far as it goes. True: nothing
    // was run, the instruction is the interpreter's
    bool (*run)(SH2 &cpu, uint32_t entry);
};
extern const NativeUnit *const kNativeUnits;
extern const size_t kNativeUnitCount;

class NativeCode {
public:
    static bool Any() { return kNativeUnitCount != 0; }
    // A write to work RAM (the high megabyte, then the low)
    void Note(uint32_t offset) {
        if (!m_watched.empty() && m_watched[offset >> 2]) [[unlikely]] {
            Written(offset >> 2);
        }
    }
    // Whether that write would matter to code that ran
    bool Watched(uint32_t offset) const { return !m_watched.empty() && m_watched[offset >> 2]; }
    void Renew() { m_age++; }
    // The unit for the instruction at `pc`; null: none
    const NativeUnit *Find(const Machine &machine, uint32_t pc);
    // Changes when a unit's words were written to: one that runs may be another now
    uint64_t changes = 0;
    std::function<void()> changed; // (told of it)

private:
    struct Places;
    static constexpr uint32_t kNowhere = UINT32_MAX;
    static uint32_t Place(uint32_t pc);
    const NativeUnit *Look(const Machine &machine, uint32_t pc, uint32_t place);
    void Written(uint32_t word);

#ifdef MEMORY_CHECK // (as after hours of play: a mark of an age taken for a number is then far outside)
    uint32_t m_age = 1 << 20;
#else
    uint32_t m_age = 1;
#endif
    std::vector<uint8_t> m_watched; // by long word of work RAM: a unit that was right, or a place that had none, is there
    std::vector<uint32_t> m_unitAt; // by instruction (Place): the unit, + 1
    std::vector<uint32_t> m_right;  // by unit: the age it was last found right at (0: written to since)
    std::vector<uint32_t> m_none;   // by instruction: the age none was found at
};

} // namespace mare::stv::machine
