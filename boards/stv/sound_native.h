// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The games' sound drivers, translated: translators/m68k/translate.py writes a C++ function for each stretch of one (a unit), as the
// SH-2s' code is (cpus/sh2/native_code.h). A unit runs only while the sound RAM holds the words it was made from.
#pragma once

#include "sound_m68k_ops.h"

#include <cstddef>
#include <vector>

namespace mare::stv::sound {

struct SoundUnit {
    uint32_t start, count; // its first address, and how many words
    const uint16_t *words; // in the memory's order of bytes
    const char *shape;     // by word: 'i' where an instruction begins, '?' for one the driver writes over: read as it runs
    // Runs from a word on until `limit` cycles, or as far as it goes
    void (*run)(M68K &cpu, uint32_t limit, uint32_t entry);
};
extern const SoundUnit *const kSoundUnits;
extern const size_t kSoundUnitCount;

class SoundCode {
public:
    explicit SoundCode(const uint8_t *ram)
        : m_ram(ram) {}
    // The unit for the instruction at `pc`; null: none
    const SoundUnit *Find(uint32_t pc) {
        if (kSoundUnitCount && pc < kRam && !(pc & 1)) [[likely]] {
            if (m_unitAt.empty()) {
                m_unitAt.assign(kRam / 2, 0);
                m_watched.assign(kRam / 4, 0);
                m_right.assign(kSoundUnitCount, 0);
            }
            const uint32_t found = m_unitAt[pc >> 1];
            if (found & 1) { // (none, at an age that may be past: no unit's number)
                return found == (m_age << 1 | 1) ? nullptr : Look(pc);
            }
            return found && m_right[(found >> 1) - 1] == m_age ? &kSoundUnits[(found >> 1) - 1] : Look(pc);
        }
        return nullptr;
    }
    // A write to the sound RAM; and everything may be another (once a frame, and with a state)
    void Note(uint32_t address) {
        if (!m_watched.empty() && m_watched[address >> 2]) [[unlikely]] {
            Written(address >> 2);
        }
    }
    void Renew() { m_age = (m_age + 1) & 0x3FFFFFFF; }
    uint32_t changes = 0; // units found to be written over

private:
    static constexpr uint32_t kRam = 0x80000;
    const SoundUnit *Look(uint32_t pc);
    void Written(uint32_t place);
    bool Same(const SoundUnit &unit) const;
    const uint8_t *const m_ram;
#ifdef MEMORY_CHECK // (as after hours of play: a mark of an age taken for a number is then far outside)
    uint32_t m_age = 1 << 20;
#else
    uint32_t m_age = 1;
#endif
    std::vector<uint32_t> m_unitAt; // by word: the unit, + 1, * 2; or the age none was found at, * 2 + 1
    std::vector<uint32_t> m_right;  // by unit: the age it was last found right at
    std::vector<uint8_t> m_watched; // by long word
};

// What the units are written in terms of
struct SoundRun {
    M68K &c;
    const uint32_t limit, changes;
    SoundRun(M68K &cpu, uint32_t end)
        : c(cpu), limit(end), changes(cpu.m_code.changes) {}
    bool Stop() const { return c.m_cycles >= limit || c.m_interruptLevel > c.interruptMask || c.m_interruptLevel == 7 || c.stopped || c.m_code.changes != changes; }
    template <uint16_t kOp, uint16_t... kMore> [[gnu::always_inline]] void Do() {
        static constexpr uint16_t more[] = {kMore..., 0};
        c.pc += 2;
        c.Execute<kOp>(kOp, more);
        c.native++;
    }
    // One with further words that the driver itself writes over: they are read from the RAM
    template <uint16_t kOp> [[gnu::always_inline]] void Live() {
        c.pc += 2;
        c.Execute<kOp, true>(kOp, nullptr);
        c.native++;
    }
};

} // namespace mare::stv::sound
