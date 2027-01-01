// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Which translated unit is at the program counter (native.h).
#include "native.h"

#include <cstdlib>
#include <utility>

namespace mare {
namespace {
constexpr uint32_t kIsolated = 1u << 16, kCached = 1u << 11;
}

void (*r3000Missed)(const R3000 &cpu, uint32_t start, uint32_t count) = nullptr;

// The units by the kilobyte of RAM they reach into, once for the program
struct R3000::Units {
    std::vector<std::vector<uint32_t>> at; // (by physical address >> 10)
    bool rom = false;
    Units() {
        for (uint32_t i = 0; i < kNativeUnitCount; i++) {
            const uint32_t first = (kNativeUnits[i].start & 0x1FFFFFFF) >> 10, last = ((kNativeUnits[i].start & 0x1FFFFFFF) + kNativeUnits[i].count * 4 - 1) >> 10;
            rom = rom || last >= kRom >> 10;
            if (at.size() <= last) {
                at.resize(last + 1);
            }
            for (uint32_t page = first; page <= last; page++) {
                at[page].push_back(i);
            }
        }
    }
};

bool R3000::HasNative() {
    return kNativeUnitCount != 0;
}

// The unit for the instruction at the program counter, + 1 (0: none is for what the RAM holds there now)
uint32_t R3000::FindUnit(uint32_t physical) {
    static const Units units;
    if (m_unitAt.empty()) {
        m_unitAt.assign((ramMask >> 2) + 1 + (units.rom ? (kRomEnd - kRom) >> 2 : 0), 0);
        m_unitSeen.assign(kNativeUnitCount + 1, 0);
        m_unitWhole.assign(kNativeUnitCount + 1, 0);
        m_noUnit.assign((ramMask >> 2) + 1, 0);
    }
    const bool rom = physical >= kRom;
    const uint32_t none = m_codeAge << 1 | (pc >= 0xA0000000); // (the same words may be run past the cache as well)
    if (rom ? !units.rom : m_noUnit[(physical & ramMask) >> 2] == none) {
        return 0;
    }
    if (physical >> 10 < units.at.size()) {
        for (const uint32_t i : units.at[physical >> 10]) {
            const NativeUnit &unit = kNativeUnits[i];
            const uint32_t start = unit.start & 0x1FFFFFFF;
#ifdef R3000_STEPLOG // (to find the unit that goes wrong: only those from NATIVE_FROM to before NATIVE_TO)
            static const char *const low = getenv("NATIVE_FROM"), *const high = getenv("NATIVE_TO");
            if ((low && i < strtoul(low, nullptr, 0)) || (high && i >= strtoul(high, nullptr, 0))) {
                continue;
            }
#endif
            if (pc - unit.start >= unit.count * 4) {
                continue;
            }
            bool same = true;
            if (rom) {
                for (uint32_t n = 0; n < unit.count && same; n++) {
                    same = m_bus.Fetch(start + n * 4) == unit.words[n];
                }
            } else {
                same = start + unit.count * 4 <= ramMask + 1 && !memcmp(ram + start, unit.words, unit.count * 4);
            }
            if (same) {
                m_unitSeen[i + 1] = m_codeAge;
                if (m_unitWhole[i + 1]) { // (looked at again, as at every frame's start: written there already)
                    return i + 1;
                }
                m_unitWhole[i + 1] = 1;
                const uint32_t first = UnitSlot(start);
                for (uint32_t n = 0; n < unit.count; n++) {
                    if (const uint32_t other = std::exchange(m_unitAt[first + n], i + 1); other != i + 1) {
                        m_unitWhole[other] = 0;
                    }
                    if (!rom) {
                        m_codeNear[(start + n * 4) >> 8 & (sizeof m_codeNear - 1)] = 1;
                    }
                }
                return i + 1;
            }
        }
    }
    if (!rom && r3000Missed && physical >> 10 < units.at.size()) { // (the units that reach here: none has all its words there now)
        for (const uint32_t i : units.at[physical >> 10]) {
            if (pc - kNativeUnits[i].start < kNativeUnits[i].count * 4) {
                r3000Missed(*this, kNativeUnits[i].start, kNativeUnits[i].count);
            }
        }
    }
    if (!rom) {
        m_noUnit[(physical & ramMask) >> 2] = none;
    }
    return 0;
}

// A store near translated code: the units are looked at again if it changed a word of one
[[gnu::noinline]] void R3000::StoredByCode(uint32_t to) {
    const uint32_t at = to & ramMask & ~3u, found = m_unitAt[at >> 2];
    if (found && m_unitSeen[found] == m_codeAge) {
        const NativeUnit &unit = kNativeUnits[found - 1];
        const uint32_t word = (at - (unit.start & 0x1FFFFFFF)) >> 2;
        if (word < unit.count && memcmp(ram + at, unit.words + word, 4)) {
            CodeChanged();
        }
    }
}

// Runs translated code until time is up (false) or the next instruction is Step's (true). `ran`: false when there is none for here
bool R3000::RunNative(bool &ran) {
    ran = false;
    bool step = false;
    while (clock < until && !step) {
        const uint32_t physical = pc & 0x1FFFFFFF;
        const bool rom = physical >= kRom && physical < kRomEnd;
        if (m_load.reg || (pc & 3) || (status & kIsolated) || Interrupted() || (!rom && (physical >= ramWindow || (pc < 0xA0000000 && !(cacheControl & kCached))))) {
            break;
        }
        const uint32_t slot = UnitSlot(physical);
        uint32_t found = slot < m_unitAt.size() ? m_unitAt[slot] : 0;
        if (!found || m_unitSeen[found] != m_codeAge || pc - kNativeUnits[found - 1].start >= kNativeUnits[found - 1].count * 4) {
            found = FindUnit(physical);
            if (!found) {
                break;
            }
        }
        const NativeUnit &unit = kNativeUnits[found - 1];
        step = unit.run(*this, (pc - unit.start) >> 1 | (m_branch ? 1 : 0));
        ran = true;
    }
    return step;
}

} // namespace mare
