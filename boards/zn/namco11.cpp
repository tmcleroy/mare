// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "namco11.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mare::zn {

namespace {
constexpr uint64_t kSampleCycles = 96; // (25.4016 MHz / 288 = 88200 samples a second, of the processor's 8.4672 M cycles)
constexpr uint32_t kSharedWords = 0x6000;
const bool kLog = getenv("MARE_C76_LOG") != nullptr;
} // namespace

Namco11::Namco11(const std::vector<uint8_t> &inside, const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples)
    : cpu(*this)
    , m_program(program)
    , m_shared(kSharedWords) {
    cpu.rom = inside.data();
    cpu.program = program.data();
    cpu.programSize = static_cast<uint32_t>(program.size());
    m_chip.rom = samples.data();
    m_chip.romSize = static_cast<uint32_t>(samples.size());
    if (kLog) {
        cpu.unknown = [](uint32_t pc, int what) { fprintf(stderr, "[c76] no instruction %x before %06x\n", what, pc); };
    }
    Reset();
}

void Namco11::Reset() {
    std::fill(m_shared.begin(), m_shared.end(), uint16_t{0});
    m_samples = 0;
    memset(m_last, 0, sizeof m_last);
    m_chip.Reset();
    cpu.cycles = 0;
    cpu.Reset();
}

void Namco11::RunTo(uint64_t cycles) {
    while (cpu.cycles < cycles) {
        const uint64_t next = (m_samples + 1) * kSampleCycles;
        cpu.RunTo(std::min(cycles, next));
        while (cpu.cycles >= (m_samples + 1) * kSampleCycles) {
            m_samples++;
            int32_t out[4];
            m_chip.Step(out);
            memmove(m_last, m_last + 1, sizeof m_last - sizeof m_last[0]);
            m_last[6][0] = out[0];
            m_last[6][1] = out[1];
        }
    }
}

// Every other sample, without what is too high for that
void Namco11::Sample(uint64_t, int32_t &left, int32_t &right) const {
    auto at = [this](int s) { return (16 * m_last[3][s] + 9 * (m_last[2][s] + m_last[4][s]) - m_last[0][s] - m_last[6][s]) / 32; };
    left = at(0);
    right = at(1);
}

void Namco11::VBlank(bool on) {
    if (on) {
        cpu.Interrupt(M37702::kInt0);
    }
}

// --- The game's side ---

bool Namco11::GameWrite(uint32_t address, uint32_t value, int size) {
    if (address >= 0x1FB00000 && address < 0x1FB00004) {
        if (kLog) {
            fprintf(stderr, "[c76] %.3f rung for %04x\n", static_cast<double>(cpu.cycles) / 8467200, m_shared[(0xBE96 - 0x4000) >> 1]);
        }
        cpu.Interrupt(M37702::kInt2);
        return true;
    }
    if (address < 0x1FA04000 || address >= 0x1FA10000) {
        return false;
    }
    for (int i = 0; i < size; i++) {
        const uint32_t a = address - 0x1FA04000 + static_cast<uint32_t>(i), shift = (a & 1) * 8;
        uint16_t &cell = m_shared[a >> 1];
        cell = static_cast<uint16_t>((cell & ~(0xFF << shift)) | (value >> (i * 8) & 0xFF) << shift);
    }
    if (kLog && (address & 0xFFFF) != 0xBE88 && (address & 0xFFFF) != 0xBD00) {
        fprintf(stderr, "[c76] cpu writes %04x = %x\n", address & 0xFFFF, value);
    }
    return true;
}

bool Namco11::GameRead(uint32_t address, uint32_t &value, int size) {
    if (address < 0x1FA04000 || address >= 0x1FA10000) {
        return false;
    }
    value = 0;
    for (int i = 0; i < size; i++) {
        const uint32_t a = address - 0x1FA04000 + static_cast<uint32_t>(i);
        value |= static_cast<uint32_t>(m_shared[a >> 1] >> ((a & 1) * 8) & 0xFF) << (i * 8);
    }
    return true;
}

// --- The C76's side ---

uint8_t Namco11::Read8(uint32_t address) {
    return static_cast<uint8_t>(Read16(address & ~1u) >> ((address & 1) * 8));
}

uint16_t Namco11::Read16(uint32_t address) {
    if (address >= 0x004000 && address < 0x00C000) {
        return m_shared[(address - 0x4000) >> 1];
    }
    if (address >= 0x002000 && address < 0x003000) {
        return m_chip.Read((address & 0xFFF) >> 1);
    }
    if (address >= 0x200000 && address < 0x300000) {
        const uint32_t at = address % static_cast<uint32_t>(m_program.size());
        return static_cast<uint16_t>(m_program[at] | m_program[at + 1] << 8);
    }
    if (address >= 0x001000 && address < 0x001008) {
        return controls ? controls(controlsContext).port[(address & 7) >> 1] : 0xFFFF;
    }
    if (kLog) {
        fprintf(stderr, "[c76] read %06x at %06x\n", address, cpu.Pc());
    }
    return 0xFFFF;
}

void Namco11::Put(uint32_t address, uint16_t data, uint16_t mask) {
    if (address >= 0x004000 && address < 0x00C000) {
        uint16_t &cell = m_shared[(address - 0x4000) >> 1];
        cell = static_cast<uint16_t>((cell & ~mask) | (data & mask));
    } else if (address >= 0x002000 && address < 0x003000) {
        if (kLog) {
            fprintf(stderr, "[c76] %.3f c352 %03x = %04x/%04x at %06x\n", static_cast<double>(cpu.cycles) / 8467200, (address & 0xFFF) >> 1, data, mask, cpu.Pc());
        }
        m_chip.Write((address & 0xFFF) >> 1, data, mask);
    } else if (kLog && address != 0x301000) { // (which is where it says that it has heard the ring)
        fprintf(stderr, "[c76] write %06x = %04x at %06x\n", address, data, cpu.Pc());
    }
}

void Namco11::Write8(uint32_t address, uint8_t data) {
    Put(address & ~1u, static_cast<uint16_t>(data * 0x101), address & 1 ? 0xFF00 : 0x00FF);
}

void Namco11::Write16(uint32_t address, uint16_t data) {
    Put(address, data, 0xFFFF);
}

uint8_t Namco11::Analog(int channel) {
    return controls ? controls(controlsContext).analog[channel & 7] : 0xFF;
}

void Namco11::Serialize(Archive &ar) {
    cpu.Serialize(ar);
    m_chip.Serialize(ar);
    ar.Vec(m_shared);
    ar.Pod(m_samples);
    ar.Pod(m_last);
}

} // namespace mare::zn
