// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "taito.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstring>

namespace mare::zn {

namespace {
constexpr uint64_t kSampleCycles = 192; // (25 MHz / 768 = 32552 samples a second, of the processor's 6.25 M cycles)
constexpr int kEffectSteps = 384;       // the TMS57002's instructions in one sample
constexpr int kCommandPin = 0, kEffectsPin = 1;
} // namespace

TaitoSound::TaitoSound(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples)
    : m_cpu(*this)
    , m_ram(0x20000) {
    m_cpu.rom = program.data();
    m_cpu.ram = m_ram.data();
    m_chip.rom = samples.data();
    m_chip.romSize = static_cast<uint32_t>(samples.size());
    Reset();
}

void TaitoSound::Reset() {
    std::fill(m_ram.begin(), m_ram.end(), uint8_t{0});
    memset(m_shared, 0, sizeof m_shared);
    m_control = m_register = 0;
    m_volume[0] = m_volume[1] = 63;
    m_samples = 0;
    memset(m_now, 0, sizeof m_now);
    m_chip.Reset();
    m_effects = Tms57002();
    m_cpu.Reset();
}

void TaitoSound::RunTo(uint64_t cycles) {
    while (m_cpu.cycles < cycles) {
        const uint64_t next = (m_samples + 1) * kSampleCycles;
        m_cpu.RunTo(std::min(cycles, next));
        if (m_cpu.cycles >= next) {
            m_samples++;
            OneSample();
        }
    }
}

void TaitoSound::OneSample() {
    int32_t voices[4], out[4];
    m_chip.Step(voices);
    voices[0] /= 2; // (to the reverb and the chorus at half)
    voices[1] /= 2;
    const bool empty = m_effects.Empty();
    m_effects.Step(voices, out, kEffectSteps);
    if (m_effects.Empty() != empty) {
        m_cpu.SetIrq(kEffectsPin, !m_effects.Empty());
    }
    m_now[0] = out[2] * m_volume[0] / 63;
    m_now[1] = out[3] * m_volume[1] / 63;
}

// --- The game's side ---

bool TaitoSound::GameWrite(uint32_t address, uint32_t value, int size) {
    if (address >= 0x1FBE0000 && address < 0x1FBE0200) { // (a byte of the RAM in each half word)
        for (int i = 0; i < size; i++) {
            if (const uint32_t a = address + static_cast<uint32_t>(i); !(a & 1)) {
                m_shared[(a & 0x1FF) >> 1] = static_cast<uint8_t>(value >> (i * 8));
            }
        }
        return true;
    }
    switch (address & ~3u) {
    case 0x1FB80000:
        if (address & 2) {
            m_register = static_cast<uint8_t>(value);
            return true;
        }
        if (m_register == 4 || m_register == 5) {
            m_volume[m_register - 4] = value & 0x3F;
        }
        if (size == 4) {
            m_register = static_cast<uint8_t>(value >> 16);
        }
        return true;
    case 0x1FBA0000:
        m_cpu.SetIrq(kCommandPin, 1);
        m_cpu.SetIrq(kCommandPin, 0);
        return true;
    default: return false;
    }
}

bool TaitoSound::GameRead(uint32_t address, uint32_t &value, int size) {
    if (address >= 0x1FBE0000 && address < 0x1FBE0200) {
        value = 0;
        for (int i = 0; i < size; i++) {
            const uint32_t a = address + static_cast<uint32_t>(i);
            value |= static_cast<uint32_t>(a & 1 ? 0 : m_shared[(a & 0x1FF) >> 1]) << (i * 8);
        }
        return true;
    }
    if ((address & ~3u) == 0x1FBC0000) { // (looked at before an interrupt: never busy)
        value = 0;
        return true;
    }
    return false;
}

// --- The processor's side ---

uint8_t TaitoSound::Read8(uint32_t address) {
    if (address >= 0x800000 && address < 0x800800) {
        return static_cast<uint8_t>(m_chip.Read((address & 0x7FF) >> 1) >> (address & 1) * 8);
    }
    if (address == 0xC00000) {
        return m_effects.Read();
    }
    return address >= 0xE00000 && address < 0xE00100 ? m_shared[address & 0xFF] : 0;
}

uint16_t TaitoSound::Read16(uint32_t address) {
    if (address >= 0x800000 && address < 0x800800) {
        return m_chip.Read((address & 0x7FF) >> 1);
    }
    const uint8_t low = Read8(address);
    return static_cast<uint16_t>(low | Read8(address + 1) << 8);
}

void TaitoSound::Write8(uint32_t address, uint8_t data) {
    if (address == 0xC00000) {
        m_effects.Write(data);
        m_cpu.SetIrq(kEffectsPin, !m_effects.Empty());
    } else if (address >= 0xE00000 && address < 0xE00100) {
        m_shared[address & 0xFF] = data;
    }
}

void TaitoSound::Write16(uint32_t address, uint16_t data) {
    if (address >= 0x800000 && address < 0x800800) {
        m_chip.Write((address & 0x7FF) >> 1, data);
        return;
    }
    Write8(address, static_cast<uint8_t>(data));
    Write8(address + 1, static_cast<uint8_t>(data >> 8));
}

void TaitoSound::PortWrite(int port, uint8_t data) {
    if (port == 1) {
        m_effects.CoefficientLoad(data & 2);
        m_effects.ProgramLoad(data & 1);
        m_control = data;
    }
}

void TaitoSound::Serialize(Archive &ar) {
    m_cpu.Serialize(ar);
    m_chip.Serialize(ar);
    m_effects.Serialize(ar);
    ar.Bytes(m_ram.data(), m_ram.size()); // (the processor holds where it is)
    ar.Pod(m_shared);
    ar.Pod(m_control);
    ar.Pod(m_register);
    ar.Pod(m_volume);
    ar.Pod(m_samples);
    ar.Pod(m_now);
}

} // namespace mare::zn
