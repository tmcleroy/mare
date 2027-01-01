// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The other half of Namco's System 12: an H8/3002 at 16.9344 MHz that plays the sound (a C352) and reads the controls, and
// tells the PlayStation's CPU by 64 KB of RAM both see. A clock with a battery (an RTC-4543) and the board's settings are on
// its serial port. After MAME's namcos12.cpp (BSD-3-Clause; smf, R. Belmont and others).
#pragma once

#include "sound_board.h"

#include "../../chips/c352.h"
#include "../../cpus/h8/h83002.h"

#include <vector>

namespace mare::zn {

class Namco12 final : public SoundBoard, public H8Bus {
public:
    // Both are the caller's, and must outlast this (the program 512 KB). `clock` is the time it is started at, in seconds
    // since the start of 1970, as the clock on the board says it
    Namco12(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples, int64_t clock);
    void Reset() override;
    uint64_t Hz() const override {
        return 16934400;
    }
    void RunTo(uint64_t cycles) override;
    bool GameWrite(uint32_t address, uint32_t value, int size) override;
    bool GameRead(uint32_t address, uint32_t &value, int size) override;
    void Sample(uint64_t cycles, int32_t &left, int32_t &right) const override;
    int PlayStationLevel() const override {
        return 0; // (its sound chip is on the board, and goes nowhere)
    }
    void VBlank(bool on) override;
    void Serialize(Archive &ar) override;
    void Shares(uint64_t &translated, uint64_t &interpreted) const override {
        translated = cpu.translated;
        interpreted = cpu.interpreted;
    }

    // The connector's four bytes, a 0 bit pressed: player 2, player 1, coins and switches, the buttons from 4 on
    const uint8_t *(*controls)(void *context) = nullptr;
    void *controlsContext = nullptr;

    uint8_t Read8(uint32_t address) override;
    uint16_t Read16(uint32_t address) override;
    void Write8(uint32_t address, uint8_t data) override;
    void Write16(uint32_t address, uint16_t data) override;
    uint8_t PortRead(int port) override;
    void PortWrite(int port, uint8_t data) override;
    bool SerialPulse(int channel, bool out) override;
    uint16_t Analog(int) override {
        return 0;
    }
    H83002 cpu;
    bool deaf = false; // (the board is being reset, and the shared RAM no longer answers)

private:
    void Selected();

    C352 m_chip;
    bool m_held = true; // (the H8, in reset until the game's start-up lets it go)
    std::vector<uint16_t> m_shared;
    int64_t m_start;
    uint8_t m_portA = 0, m_portB = 0;
    bool m_blank = false;
    // The clock: what is being read of it
    bool m_clockOn = false, m_clockOut = false;
    uint8_t m_clockAt = 0, m_time[7] = {};
    uint64_t m_samples = 0;
    int32_t m_last[7][2] = {}; // (the newest last)
};

} // namespace mare::zn
