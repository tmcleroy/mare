// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
#include "sound_m68k_ops.h"
#include "sound_native.h"

#include <cstdio>
#include <map>

namespace mare::stv::sound {

uint16_t M68K::SR() const {
    return static_cast<uint16_t>(flagC | (flagV << 1) | (flagZ << 2) | (flagN << 3) | (flagX << 4) | (interruptMask << 8) |
                                 (supervisor << 13) | (trace << 15));
}

void M68K::SetSR(uint16_t value) {
    flagC = value & 1;
    flagV = value & 2;
    flagZ = value & 4;
    flagN = value & 8;
    flagX = value & 16;
    interruptMask = (value >> 8) & 7;
    trace = value & 0x8000;
    const bool super = value & 0x2000;
    if (super != supervisor) {
        std::swap(a[7], otherSP);
        supervisor = super;
    }
}

void M68K::Reset(bool hard) {
    if (hard) {
        for (int i = 0; i < 8; i++) {
            d[i] = a[i] = 0;
        }
        m_interruptLevel = 0;
    }
    a[7] = Read(0, 2);
    otherSP = 0;
    pc = Read(4, 2);
    flagC = flagV = flagZ = flagN = flagX = false;
    supervisor = true;
    trace = false;
    interruptMask = 7;
    stopped = false;
}

// --- memory ---

uint32_t M68K::Read(uint32_t address, unsigned size) {
    switch (size) {
    case 0: return m_bus.Read8(address & 0xFFFFFF);
    case 1: return m_bus.Read16(address & 0xFFFFFE);
    default: {
        const uint32_t high = m_bus.Read16(address & 0xFFFFFE);
        return (high << 16) | m_bus.Read16((address + 2) & 0xFFFFFE);
    }
    }
}
void M68K::Write(uint32_t address, unsigned size, uint32_t value) {
    switch (size) {
    case 0: m_bus.Write8(address & 0xFFFFFF, static_cast<uint8_t>(value)); break;
    case 1: m_bus.Write16(address & 0xFFFFFE, static_cast<uint16_t>(value)); break;
    default:
        m_bus.Write16(address & 0xFFFFFE, static_cast<uint16_t>(value >> 16));
        m_bus.Write16((address + 2) & 0xFFFFFE, static_cast<uint16_t>(value));
        break;
    }
}
uint16_t M68K::Fetch() {
    const uint16_t word = m_bus.Read16(pc & 0xFFFFFE);
    pc += 2;
    return word;
}
uint32_t M68K::Fetch32() {
    const uint32_t high = Fetch();
    return (high << 16) | Fetch();
}
void M68K::Push32(uint32_t value) {
    a[7] -= 4;
    Write(a[7], 2, value);
}
void M68K::Push16(uint16_t value) {
    a[7] -= 2;
    Write(a[7], 1, value);
}
uint32_t M68K::Pop32() {
    const uint32_t value = Read(a[7], 2);
    a[7] += 4;
    return value;
}
uint16_t M68K::Pop16() {
    const uint16_t value = static_cast<uint16_t>(Read(a[7], 1));
    a[7] += 2;
    return value;
}

// --- exceptions ---

void M68K::Exception(unsigned vector, uint32_t returnAddress, int level) {
    const uint16_t before = SR();
    if (!supervisor) {
        std::swap(a[7], otherSP);
        supervisor = true;
    }
    trace = false;
    if (level >= 0) {
        interruptMask = static_cast<uint8_t>(level);
    }
    Push32(returnAddress);
    Push16(before);
    pc = Read(vector * 4, 2);
}

void M68K::Illegal(uint16_t op, uint32_t address) {
    static unsigned reports = 8;
    if (reports) {
        reports--;
        fprintf(stderr, "sound CPU: instruction %04X at %06X is not one this interpreter runs\n", op, address);
    }
    Exception((op >> 12) == 0xA ? 10 : (op >> 12) == 0xF ? 11 : 4, address, -1);
    m_cycles += 34;
}

uint32_t M68K::Step() {
    if (m_interruptLevel == 7 || m_interruptLevel > interruptMask) {
        stopped = false;
        Exception(24 + m_interruptLevel, pc, m_interruptLevel); // (the chip asks for the autovector)
        return 44;
    }
    if (stopped) {
        return 4;
    }
    m_cycles = 0;
#ifdef SH2_EXPLORE
    const uint32_t at = pc;
#endif
    const uint16_t op = Fetch();
    Execute<-1>(op, nullptr);
    interpreted++;
#ifdef SH2_PART // (which instructions are left to the interpreter: at the end, by address)
    static struct Left {
        std::map<uint32_t, uint64_t> at;
        ~Left() {
            for (const auto &[pc, n] : at) {
                fprintf(stderr, "left %05X %llu\n", pc, static_cast<unsigned long long>(n));
            }
        }
    } left;
    left.at[pc]++;
#endif
#ifdef SH2_EXPLORE
    if (explore) {
        explore(at, op);
    }
#endif
    return m_cycles;
}

// Runs from `cycles` until `limit` or a little beyond; the cycles then
uint32_t M68K::Run(uint32_t cycles, uint32_t limit) {
    while (cycles < limit) {
        if (!stopped && m_interruptLevel != 7 && m_interruptLevel <= interruptMask) {
            if (const SoundUnit *const unit = m_code.Find(pc)) {
                m_cycles = cycles;
                unit->run(*this, limit, (pc - unit->start) >> 1);
                if (m_cycles != cycles) {
                    cycles = m_cycles;
                    continue;
                }
            }
        }
        cycles += Step();
    }
    return cycles;
}

} // namespace mare::stv::sound
