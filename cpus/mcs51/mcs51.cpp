// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "ops.h"
#include "../ops.h"

#include "../../runtime/state.h"

#include <bit>
#include <cstring>

namespace mare {

void Mcs51::Reset() {
    m_native = kMcs51Program.For([this](uint32_t at) { return read_arg8(at); });
    memset(m_sfr, 0, sizeof m_sfr);
    S(kP0) = S(kP1) = S(kP2) = S(kP3) = 0xFF;
    S(kSp) = 7;
    m_pc = 0;
    m_serving = 0;
    m_hold = false;
    m_check = true;
    for (int port = 0; port < 4; port++) {
        m_bus.PortWrite(port, 0xFF);
    }
}

void Mcs51::SetInterrupt(int line, bool low) {
    const uint8_t bit = static_cast<uint8_t>(1 << line);
    const bool was = m_low & bit;
    m_low = static_cast<uint8_t>(low ? m_low | bit : m_low & ~bit);
    const uint8_t edge = line ? 0x04 : 0x01, flag = static_cast<uint8_t>(edge << 1);
    if (!(S(kTcon) & edge)) { // (by its level: the flag is the pin)
        S(kTcon) = static_cast<uint8_t>(low ? S(kTcon) | flag : S(kTcon) & ~flag);
    } else if (low && !was) {
        S(kTcon) |= flag;
    }
    m_check = true;
}

uint8_t Mcs51::Load(uint8_t at, bool latch) {
    if (at < 0x80) {
        return m_ram[at];
    }
    switch (at) {
    case kP0:
    case kP1:
    case kP2:
    case kP3: // (a pin is low when the chip or what is outside pulls it so)
        return latch ? S(at) : S(at) & m_bus.PortRead((at - kP0) >> 4);
    case kPsw: return static_cast<uint8_t>((S(kPsw) & 0xFE) | (std::popcount(S(kAcc)) & 1));
    default: return S(at);
    }
}

void Mcs51::Store(uint8_t at, uint8_t v) {
    if (at < 0x80) {
        m_ram[at] = v;
        return;
    }
    S(at) = v;
    switch (at) {
    case kP0:
    case kP1:
    case kP2:
    case kP3: m_bus.PortWrite((at - kP0) >> 4, v); break;
    case kIe:
    case kIp:
        m_hold = m_check = true;
        break;
    case kTcon:
        for (int line = 0; line < 2; line++) { // (by its level, the flag cannot be written)
            if (!(v >> (line * 2) & 1)) {
                SetInterrupt(line, m_low >> line & 1);
            }
        }
        m_check = true;
        break;
    default: break;
    }
}

bool Mcs51::LoadBit(uint8_t bit, bool latch) {
    return Load(bit < 0x80 ? static_cast<uint8_t>(0x20 + (bit >> 3)) : bit & 0xF8, latch) >> (bit & 7) & 1;
}

void Mcs51::StoreBit(uint8_t bit, bool on) {
    const uint8_t at = bit < 0x80 ? static_cast<uint8_t>(0x20 + (bit >> 3)) : bit & 0xF8, mask = static_cast<uint8_t>(1 << (bit & 7));
    const uint8_t v = Load(at, true);
    Store(at, static_cast<uint8_t>(on ? v | mask : v & ~mask));
}

// An instruction's time, and the two timers in it
void Mcs51::Count(unsigned machineCycles) {
    cycles += machineCycles;
    if (!(S(kTcon) & 0x50)) {
        return;
    }
    const uint8_t modes = S(kTmod);
    for (int t = 0; t < 2; t++) {
        const uint8_t mode = modes >> (t * 4) & 15, run = t ? 0x40 : 0x10;
        if (!(S(kTcon) & run) || mode & 4 || (mode & 8 && m_low >> t & 1)) { // (counting pulses at a pin: none come)
            continue;
        }
        uint8_t &low = S(static_cast<uint8_t>(kTl0 + t)), &high = S(static_cast<uint8_t>(kTh0 + t));
        bool over = false;
        switch (mode & 3) {
        case 0: {
            const unsigned count = (high << 5 | (low & 31)) + machineCycles;
            over = count > 0x1FFF;
            high = static_cast<uint8_t>(count >> 5);
            low = count & 31;
            break;
        }
        case 1: {
            const unsigned count = (high << 8 | low) + machineCycles;
            over = count > 0xFFFF;
            high = static_cast<uint8_t>(count >> 8);
            low = static_cast<uint8_t>(count);
            break;
        }
        case 2: {
            unsigned count = low + machineCycles;
            if (count > 0xFF) {
                over = true;
                count = (count - 0x100) + high;
            }
            low = static_cast<uint8_t>(count);
            break;
        }
        default: unknown++; break; // (two timers of 8 bits: no game here sets it)
        }
        if (over) {
            S(kTcon) |= t ? 0x80 : 0x20;
            m_check = true;
        }
    }
}

bool Mcs51::TakeInterrupt() {
    const uint8_t enabled = S(kIe);
    if (!(enabled & 0x80) || m_serving & 2) {
        return false;
    }
    const uint8_t flags = S(kTcon);
    const uint8_t asks = enabled & static_cast<uint8_t>((flags >> 1 & 1) | (flags >> 4 & 2) | (flags >> 1 & 4) | (flags >> 4 & 8)); // INT0, timer 0, INT1, timer 1
    const uint8_t high = asks & S(kIp), take = high ? high : m_serving ? 0 : asks;
    if (!take) {
        return false;
    }
    const int which = std::countr_zero(take);
    switch (which) { // (its flag goes, but for a pin's that is taken by its level)
    case 0:
    case 2: {
        const uint8_t edge = which ? 0x04 : 0x01;
        if (flags & edge) {
            S(kTcon) &= static_cast<uint8_t>(~(edge << 1));
        }
        break;
    }
    case 1: S(kTcon) &= static_cast<uint8_t>(~0x20); break;
    default: S(kTcon) &= static_cast<uint8_t>(~0x80); break;
    }
    m_serving |= high ? 2 : 1;
    Call(static_cast<uint16_t>(3 + which * 8));
    Count(2);
    return true;
}

void Mcs51::RunTo(uint64_t until) {
    while (cycles < until) {
        if (m_check && !m_hold) {
            m_check = false;
            if (TakeInterrupt()) { // (the chip's own doing, no instruction: counted as neither)
                m_check = true;
                continue;
            }
        }
        m_until = until;
        const uint64_t from = cycles;
        m_hold = false; // (one instruction, with m_check still up, and then the interrupt)
        if (m_native) {
            kMcs51Program.run(*this);
            if (cycles != from) {
                translated += cycles - from;
                continue;
            }
        }
        if (ran && m_pc < romSize) {
            ran[m_pc] = 1;
        }
        One(FromMemory{});
        interpreted += cycles - from;
    }
}

void Mcs51::Serialize(Archive &ar) {
    ar.Mark(0x38303531);
    ar.Pod(cycles);
    ar.Pod(m_pc);
    ar.Pod(m_ram);
    ar.Pod(m_sfr);
    ar.Pod(m_low);
    ar.Pod(m_serving);
    ar.Pod(m_hold);
    ar.Pod(m_check);
}

} // namespace mare
