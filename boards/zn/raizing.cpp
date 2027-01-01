// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "raizing.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstring>

namespace mare::zn {

RaizingSound::RaizingSound(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples)
    : m_program(program)
    , m_cpu(*this)
    , m_ram(0x80000) {
    m_chip.rom = samples.data();
    m_chip.romSize = static_cast<uint32_t>(samples.size());
    Reset();
}

void RaizingSound::Reset() {
    std::fill(m_ram.begin(), m_ram.end(), uint8_t{0});
    m_chip.Reset();
    m_cpu.cycles = 0;
    m_cpu.SetInterruptLevel(0);
    m_cpu.Reset(true);
    m_latch = 0;
    m_samples = 0;
    memset(m_now, 0, sizeof m_now);
}

void RaizingSound::RunTo(uint64_t cycles) {
    while (m_cpu.cycles < cycles) {
        m_cpu.RunTo(std::min(cycles, (m_samples + 1) * Hz() / 44100));
        // (the chip's samples: its 16.9344 MHz / 384 = 44100 a second)
        while ((m_samples + 1) * Hz() / 44100 <= m_cpu.cycles) {
            m_samples++;
            int32_t out[8];
            m_chip.Step(out);
            m_now[0] = out[0];
            m_now[1] = out[1];
        }
    }
}

bool RaizingSound::GameWrite(uint32_t address, uint32_t value, int size) {
    if (address == 0x1FB00000) {
        m_latch = static_cast<uint8_t>(value);
    } else if (address == 0x1FB00004) {
        m_cpu.SetInterruptLevel(2);
    } else {
        return false;
    }
    return true;
}

uint8_t RaizingSound::Read8(uint32_t address) {
    address &= 0xFFFFFF;
    if (address < 0x80000) {
        return address < m_program.size() ? m_program[address] : 0xFF;
    }
    if (address < 0x100000) {
        return m_ram[address & 0x7FFFF];
    }
    if (address < 0x100020 && (address & 1)) {
        return m_chip.Read((address & 0x1F) >> 1);
    }
    return address == 0x180009 ? m_latch : 0xFF;
}

void RaizingSound::Write8(uint32_t address, uint8_t value) {
    address &= 0xFFFFFF;
    if (address >= 0x80000 && address < 0x100000) {
        m_ram[address & 0x7FFFF] = value;
    } else if (address >= 0x100000 && address < 0x100020 && (address & 1)) {
        m_chip.Write((address & 0x1F) >> 1, value);
    }
}

void RaizingSound::Serialize(Archive &ar) {
    m_cpu.Serialize(ar);
    m_chip.Serialize(ar);
    ar.Vec(m_ram);
    ar.Pod(m_latch);
    ar.Pod(m_samples);
    ar.Pod(m_now);
}

} // namespace mare::zn
