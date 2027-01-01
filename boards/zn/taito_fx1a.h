// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The sound half of Taito's FX-1A game board: a Z80 at 4 MHz with 8 KB of RAM, its program in 16 KB banks, and a YM2610B at
// 8 MHz (six FM voices, three square waves, samples) playing from a ROM. A TC0140SYT stands between it and the PlayStation:
// four bits at a time, two bytes each way, the Z80's NMI for each byte that comes, and its reset. After MAME's zn.cpp (smf,
// R. Belmont) and taitosnd.cpp (BSD-3-Clause; Philip Bennett, Nathan Woods); the chip is ymfm (Aaron Giles, BSD-3-Clause),
// with its times as in neogecomp, which held them against MiSTer's jt10.
#pragma once

#include "sound_board.h"

#include "../../cpus/z80/z80.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace mare::zn {

class TaitoFx1aSound final : public SoundBoard, public Z80Bus {
public:
    static constexpr uint64_t kHz = 4000000;

    // Both are the caller's, and must outlast this
    TaitoFx1aSound(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples);
    ~TaitoFx1aSound() override;
    void Reset() override;
    uint64_t Hz() const override {
        return kHz;
    }
    void RunTo(uint64_t cycles) override;
    bool GameWrite(uint32_t address, uint32_t value, int size) override;
    bool GameRead(uint32_t address, uint32_t &value, int size) override;
    void Sample(uint64_t cycles, int32_t &left, int32_t &right) const override; // (between the chip's last two samples)
    void Serialize(Archive &ar) override;
    void Shares(uint64_t &translated, uint64_t &interpreted) const override {
        translated = m_cpu.translated;
        interpreted = m_cpu.interpreted;
    }

    uint8_t Read(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;

private:
    struct Chip;
    // The TC0140SYT's side of each processor: which of the four half bytes (or what else) its next access is
    struct Link {
        uint8_t gamePlace = 0, soundPlace = 0;
        uint8_t status = 0;             // a byte waiting: 1 and 2 for the Z80, 4 and 8 for the game
        uint8_t nmiOn = 0, nmiLine = 0, held = 0;
        uint8_t toSound[4] = {}, toGame[4] = {};
    };
    void UpdateNmi();
    void ResetProcessor();

    const std::vector<uint8_t> &m_program;
    Z80 m_cpu;
    std::unique_ptr<Chip> m_chip;
    uint8_t m_ram[0x2000] = {};
    uint8_t m_bank = 1;
    Link m_link;
};

} // namespace mare::zn
