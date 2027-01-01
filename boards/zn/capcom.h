// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The sound half of Capcom's ZN game boards: a Z80 at 8 MHz with 4 KB of RAM, its program in 16 KB banks, and the QSound chip
// with its samples. The PlayStation side leaves it a command in a latch, which interrupts the Z80 (NMI); it answers nothing.
// After MAME's zn.cpp (BSD-3-Clause, smf, R. Belmont).
#pragma once

#include "sound_board.h"

#include "../../chips/qsound.h"
#include "../../cpus/z80/z80.h"

#include <cstdint>
#include <vector>

namespace mare::zn {

class CapcomSound final : public SoundBoard, public Z80Bus {
public:
    static constexpr uint64_t kHz = 8000000;

    // The first two are the caller's, and must outlast this; `chip` is the QSound's own ROM, if there is one
    CapcomSound(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples, const std::vector<uint8_t> &chip);
    void Reset() override;
    uint64_t Hz() const override {
        return kHz;
    }
    void RunTo(uint64_t cycles) override;
    bool GameWrite(uint32_t address, uint32_t value, int size) override {
        if (address != 0x1FB60000) {
            return false;
        }
        m_latch = static_cast<uint8_t>(value);
        m_cpu.RaiseNmi();
        Asked(m_latch);
        return true;
    }
    // (between the chip's last two samples)
    void Sample(uint64_t cycles, int32_t &left, int32_t &right) const override;
    void Serialize(Archive &ar) override;
    void Shares(uint64_t &translated, uint64_t &interpreted) const override {
        translated = m_cpu.translated;
        interpreted = m_cpu.interpreted;
    }

    // A custom soundtrack, for a game whose QSound plays only music: Capcom's own sound driver 2.00 with nothing but music
    // in its song table (OnlyMusic: SF EX Plus, whose effects and voices are the PlayStation's sound; not Star Gladiator,
    // whose table has effects too). The game asks for sounds two bytes at a time, as on CPS-2: a song's number (00 nn), or
    // FF and a command (00 everything stops, 05 the music stops). The music left out is QSound, all of it, which plays on
    // unheard
    naomicomp::MusicAsk Music() const override {
        return m_music;
    }
    void SilenceMusic(bool on) override {
        m_silenced = on && m_onlyMusic;
    }
    void SerializeMusic(Archive &ar) override;
    void ClearMusic() override {
        m_music = {};
        m_musicHigh = 0;
        m_musicHalf = false;
    }

    uint8_t Read(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;
    uint8_t In(uint16_t port) override {
        return (port & 0xFF) == 0 ? m_latch : 0xFF;
    }

private:
    static constexpr uint64_t kTimer = kHz / 250; // the driver's interrupt (measured on a CPS-2 board: MAME's cps2.cpp)
    static uint64_t SampleAt(uint64_t n) { // the chip's sample n, in the Z80's clocks: 60 MHz / 2 / 1248
        return n * 1664 / 5;
    }

    const std::vector<uint8_t> &m_program;
    Z80 m_cpu;
    QSound m_chip;
    uint8_t m_ram[0x1000] = {};
    uint32_t m_bank = 0;
    uint8_t m_latch = 0;
    uint64_t m_nextTimer = kTimer, m_samples = 0;
    int16_t m_last[2] = {}, m_now[2] = {};
    void Asked(uint8_t byte);
    naomicomp::MusicAsk m_music;
    uint8_t m_musicHigh = 0;
    bool m_musicHalf = false; // (the request's first byte has come)
    bool m_silenced = false;  // (not the state: the program sets it each frame)
    static bool OnlyMusic(const std::vector<uint8_t> &program);
    const bool m_onlyMusic;
};

} // namespace mare::zn
