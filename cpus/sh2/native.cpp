// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Which translated unit is at the program counter (native_code.h).
#include "../../boards/stv/machine.h"

#include <cstdlib>
#include <cstring>

namespace mare::stv::machine {

namespace {
constexpr uint32_t kRamWords = 0x80000, kRomWords = 0x40000; // (of 16 bits: each megabyte of work RAM, the BIOS)
constexpr uint32_t kCart = kRamWords * 2 + kRomWords;
} // namespace

// The units by the kilobyte they reach into, once for the program
struct NativeCode::Places {
    std::vector<std::vector<uint32_t>> at; // (by Place >> 9)
    Places() {
        for (uint32_t i = 0; i < kNativeUnitCount; i++) {
            const uint32_t first = Place(kNativeUnits[i].start);
            if (first == kNowhere) {
                continue;
            }
            const uint32_t last = first + kNativeUnits[i].count - 1;
            if (at.size() <= last >> 9) {
                at.resize((last >> 9) + 1);
            }
            for (uint32_t page = first >> 9; page <= last >> 9; page++) {
                at[page].push_back(i);
            }
        }
    }
    static const Places &All() {
        static const Places all;
        return all;
    }
};

uint32_t NativeCode::Place(uint32_t pc) {
    if (pc >= 0x40000000 || pc & 1) {
        return kNowhere;
    }
    const uint32_t a = pc & 0x07FFFFFF;
    if (a >= 0x06000000) {
        return (a & 0xFFFFF) >> 1;
    }
    if (a >> 20 == 2) {
        return kRamWords + ((a & 0xFFFFF) >> 1);
    }
    if (a < 0x100000) {
        return kRamWords * 2 + ((a & 0x7FFFF) >> 1);
    }
    return a >= 0x02000000 && a < 0x04FFFFF0 ? kCart + ((a - 0x02000000) >> 1) : kNowhere;
}

const NativeUnit *NativeCode::Find(const Machine &machine, uint32_t pc) {
    const uint32_t place = Place(pc);
    if (place < m_unitAt.size()) [[likely]] {
        if (const uint32_t found = m_unitAt[place]; found && m_right[found - 1] == m_age && pc - kNativeUnits[found - 1].start < kNativeUnits[found - 1].count * 2) [[likely]] {
            return &kNativeUnits[found - 1];
        }
    }
    return place == kNowhere || !kNativeUnitCount ? nullptr : Look(machine, pc, place);
}

const NativeUnit *NativeCode::Look(const Machine &machine, uint32_t pc, uint32_t place) {
    const Places &places = Places::All();
    if (m_unitAt.empty()) {
        m_unitAt.assign(places.at.size() << 9, 0);
        m_right.assign(kNativeUnitCount, 0);
        m_none.assign(kCart, 0);
        m_watched.assign(kRamWords, 0); // (long words, of both megabytes)
    }
    if (place >= m_unitAt.size() || (place < kCart && m_none[place] == m_age)) {
        return nullptr;
    }
#ifdef SH2_PART // (to find the unit that goes wrong: only those from NATIVE_FROM to before NATIVE_TO)
    static const char *const low = getenv("NATIVE_FROM"), *const high = getenv("NATIVE_TO");
#endif
    for (const uint32_t i : places.at[place >> 9]) {
        const NativeUnit &unit = kNativeUnits[i];
#ifdef MEMORY_CHECK // (some are left to the interpreter, for places with no unit to be looked up too)
        if (i % 16 == 15) {
            continue;
        }
#endif
#ifdef SH2_PART
        if ((low && i < strtoul(low, nullptr, 0)) || (high && i >= strtoul(high, nullptr, 0))) {
            continue;
        }
#endif
        if (pc - unit.start >= unit.count * 2) {
            continue;
        }
        const uint32_t first = Place(unit.start);
        const uint8_t *const memory = machine.Program(unit.start, unit.count * 2);
        if (!memory || memcmp(memory, unit.words, unit.count * 2)) {
            continue;
        }
        m_right[i] = m_age;
        for (uint32_t n = 0; n < unit.count; n++) {
            m_unitAt[first + n] = i + 1;
        }
        if (first < kRamWords * 2) {
            memset(&m_watched[first >> 1], 1, ((first + unit.count - 1) >> 1) - (first >> 1) + 1);
        }
        return &unit;
    }
    if (place < kCart) {
        m_none[place] = m_age;
        if (place < kRamWords * 2) {
            m_watched[place >> 1] = 1;
        }
    }
    return nullptr;
}

void NativeCode::Written(uint32_t word) {
    const Places &places = Places::All();
    m_watched[word] = 0;
    m_none[word * 2] = m_none[word * 2 + 1] = 0;
    if (word * 2 >> 9 < places.at.size()) {
        for (const uint32_t i : places.at[word * 2 >> 9]) {
            const uint32_t first = Place(kNativeUnits[i].start);
            if (word * 2 + 1 >= first && word * 2 < first + kNativeUnits[i].count) {
                m_right[i] = 0;
            }
        }
    }
    changes++;
    changed();
}

#ifdef SH2_PART
uint32 SH2::Sum() const {
    uint32 sum = 0;
    const auto add = [&sum](const void *from, size_t size) {
        for (size_t i = 0; i < size; i++) {
            sum = (sum ^ static_cast<const uint8 *>(from)[i]) * 0x01000193;
        }
    };
    const uint64 all[] = {SR.u32, PR, MAC.u64, GBR, VBR, m_intrFlags.pending, m_intrFlags.allow, m_delaySlot, m_delaySlot ? m_delaySlotTarget : 0, m_fetched, m_loaded, m_busFree, m_turn, m_productReady, m_refresh, m_dmaRunning};
    add(all, sizeof all);
    add(R.data(), sizeof R);
    add(&m_cache, sizeof m_cache);
    return sum;
}
#endif

bool SH2::RunNative() {
    bool ran = false;
    while (m_cyclesExecuted < m_until || (ran && GoAhead())) {
        // (what Advance looks at before each instruction, and Interpret)
        if (ran && (m_dmaRunning || m_yieldRequest)) {
            break;
        }
        if (m_intrFlags.pending && m_intrFlags.allow && !m_delaySlot) {
            break;
        }
        if (m_ahead && Waits(PC, Peek16(PC), m_delaySlot ? m_delaySlotTarget + 2 : PC + 4)) {
            break;
        }
        const NativeUnit *const unit = m_machine.code.Find(m_machine, PC);
        if (!unit) {
            break;
        }
        const uint64 before = shares.native;
        // (its own DMA takes its turn at every instruction, and an interrupt held off is taken right behind this one)
        const uint64 inside = m_private;
        if (m_intrFlags.pending || m_dmaRunning) {
            m_until = std::min(m_until, m_cyclesExecuted + 1);
            m_private = 0;
        }
        const bool stop = unit->run(*this, (PC - unit->start) | (m_delaySlot ? 1 : 0));
        m_private = inside;
        m_until = m_ahead ? m_private : m_shared;
        ran = ran || shares.native != before;
        if (stop) {
            break;
        }
    }
    return ran;
}

} // namespace mare::stv::machine
