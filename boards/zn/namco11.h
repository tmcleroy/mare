// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The other half of Namco's System 11: their C76, an M37702 at 16.9344 MHz with a program of its own inside, that plays the
// sound (a C352) and reads the controls, and tells the PlayStation's CPU by 32 KB of RAM both see. The memory is as MAME's
// namcos11.cpp has it (BSD-3-Clause; smf, R. Belmont). What rings what is not from there, but from the two programs: the C76 sees
// the vertical blank at its first pin, and times half a frame from it; its third is rung by the CPU when it wants something done.
#pragma once

#include "sound_board.h"

#include "../../chips/c352.h"
#include "../../cpus/m37702/m37702.h"

#include <vector>

namespace mare::zn {

// The controls as the C76 sees them, a 0 bit pressed: its four ports (player 4's, the switches, player 1's and 2's), and the
// eight inputs of its converter, which these games have buttons on
struct Namco11Controls {
    uint16_t port[4] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
    uint8_t analog[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
};

class Namco11 final : public SoundBoard, public M37702Bus {
public:
    // All are the caller's, and must outlast this: the C76's own program (16 KB), the game's for it, and the C352's sounds
    Namco11(const std::vector<uint8_t> &inside, const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples);
    void Reset() override;
    uint64_t Hz() const override {
        return 8467200; // (the crystal's half: the processor's cycles)
    }
    void RunTo(uint64_t cycles) override;
    bool GameWrite(uint32_t address, uint32_t value, int size) override;
    bool GameRead(uint32_t address, uint32_t &value, int size) override;
    void Sample(uint64_t cycles, int32_t &left, int32_t &right) const override;
    int PlayStationLevel() const override {
        return 0; // (its sound chip is not on the board)
    }
    void VBlank(bool on) override;
    void Serialize(Archive &ar) override;
    void Shares(uint64_t &translated, uint64_t &interpreted) const override {
        translated = cpu.translated;
        interpreted = cpu.interpreted;
    }

    const Namco11Controls &(*controls)(void *context) = nullptr;
    void *controlsContext = nullptr;

    uint8_t Read8(uint32_t address) override;
    uint16_t Read16(uint32_t address) override;
    void Write8(uint32_t address, uint8_t data) override;
    void Write16(uint32_t address, uint16_t data) override;
    uint8_t Analog(int channel) override;

    M37702 cpu;

private:
    void Put(uint32_t address, uint16_t data, uint16_t mask);

    C352 m_chip;
    const std::vector<uint8_t> &m_program;
    std::vector<uint16_t> m_shared; // (from the C76's 4000 on: what is above C000 only the CPU sees)
    uint64_t m_samples = 0;
    int32_t m_last[7][2] = {}; // (the newest last)
};

} // namespace mare::zn
