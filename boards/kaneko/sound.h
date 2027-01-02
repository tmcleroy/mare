// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The board's YM2203 (three FM voices, three square waves) at 3 MHz, with its timers and its interrupt: ymfm's (Aaron Giles,
// BSD-3-Clause), with its times as boards/zn/taito_fx1a.cpp's YM2610B has them.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace mare {
class Archive;
}

namespace mare::kaneko {

class SoundChip {
public:
    static constexpr uint32_t kHz = 50000; // (samples a second: one in 60 of the chip's clocks)
    SoundChip();
    ~SoundChip();
    void Reset();
    // To this time, in the chip's clocks
    void Run(uint64_t now);
    uint8_t Read(int address);
    void Write(int address, uint8_t value);
    bool Interrupt() const;
    uint64_t NextTimer() const; // (the time of the next that runs out; ~0: none)
    void Serialize(Archive &ar);
    // Voices left out of `out` (bits 0 to 2 the FM's, bit 3 the squares); they play on unheard, and the chip is the same
    void LeaveOut(uint32_t voices);
    std::vector<int16_t> out; // one channel, since it was last cleared

private:
    struct Chip;
    std::unique_ptr<Chip> m_chip;
};

} // namespace mare::kaneko
