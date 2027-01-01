// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The sound half of Eighting/Raizing's ZN-1 game board: a 68000 at 12 MHz with 512 KB of RAM, and a YMF271 with its samples.
// The PlayStation side leaves it a command in a latch and then interrupts it. After MAME's zn.cpp (BSD-3-Clause, smf, R. Belmont).
#pragma once

#include "sound_board.h"

#include "../../chips/ymf271.h"
#include "../../cpus/m68k/m68k.h"

#include <vector>

namespace mare::zn {

class RaizingSound final : public SoundBoard, public M68KBus {
public:
    // Both are the caller's, and must outlast this
    RaizingSound(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples);
    void Reset() override;
    uint64_t Hz() const override {
        return 12000000;
    }
    void RunTo(uint64_t cycles) override;
    bool GameWrite(uint32_t address, uint32_t value, int size) override;
    void Sample(uint64_t cycles, int32_t &left, int32_t &right) const override {
        left = m_now[0];
        right = m_now[1];
    }
    void Serialize(Archive &ar) override;
    void Shares(uint64_t &translated, uint64_t &interpreted) const override {
        translated = m_cpu.translated;
        interpreted = m_cpu.interpreted;
    }

    uint8_t Read8(uint32_t address) override;
    uint16_t Read16(uint32_t address) override {
        return static_cast<uint16_t>(Read8(address) << 8 | Read8(address + 1));
    }
    void Write8(uint32_t address, uint8_t value) override;
    void Write16(uint32_t address, uint16_t value) override {
        Write8(address, static_cast<uint8_t>(value >> 8));
        Write8(address + 1, static_cast<uint8_t>(value));
    }
    uint16_t Fetch16(uint32_t address) override {
        return Read16(address);
    }
    void InterruptAck(unsigned level) override { // (the request ends as it is taken)
        m_cpu.SetInterruptLevel(0);
    }

private:
    const std::vector<uint8_t> &m_program;
    M68K m_cpu;
    Ymf271 m_chip;
    std::vector<uint8_t> m_ram;
    uint8_t m_latch = 0;
    uint64_t m_samples = 0;
    int32_t m_now[2] = {};
};

} // namespace mare::zn
