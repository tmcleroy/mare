// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The sound half of Taito's FX-1B game board, made by Zoom: an MN1020012A at 12.5 MHz with 128 KB of RAM, a ZSG-2 playing 48
// voices, and a TMS57002 that mixes them and adds the reverb and chorus. The PlayStation side writes its commands in a small
// RAM both see, and interrupts it. After MAME's taito_zm.cpp and zn.cpp (BSD-3-Clause; Olivier Galibert, hap, superctr,
// cam900, smf, R. Belmont).
#pragma once

#include "sound_board.h"

#include "../../chips/tms57002.h"
#include "../../chips/zsg2.h"
#include "../../cpus/mn10200/mn10200.h"

#include <vector>

namespace mare::zn {

class TaitoSound final : public SoundBoard, public Mn10200Bus {
public:
    // Both are the caller's, and must outlast this (the program 512 KB)
    TaitoSound(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples);
    void Reset() override;
    uint64_t Hz() const override {
        return 6250000;
    }
    void RunTo(uint64_t cycles) override;
    bool GameWrite(uint32_t address, uint32_t value, int size) override;
    bool GameRead(uint32_t address, uint32_t &value, int size) override;
    void Sample(uint64_t cycles, int32_t &left, int32_t &right) const override {
        left = m_now[0];
        right = m_now[1];
    }
    int PlayStationLevel() const override {
        return 100; // (recordings of two boards: Fighters' Impact 95 to 120, RayStorm about 77; MiSTer's core: 100)
    }
    void Serialize(Archive &ar) override;
    void Shares(uint64_t &translated, uint64_t &interpreted) const override {
        translated = m_cpu.translated;
        interpreted = m_cpu.interpreted;
    }
    void EffectShares(uint64_t &translated, uint64_t &interpreted) const override {
        translated = m_effects.translated;
        interpreted = m_effects.interpreted;
    }

    uint8_t Read8(uint32_t address) override;
    uint16_t Read16(uint32_t address) override;
    void Write8(uint32_t address, uint8_t data) override;
    void Write16(uint32_t address, uint16_t data) override;
    uint8_t PortRead(int port) override {
        return port == 1 ? m_control : 0xFF;
    }
    void PortWrite(int port, uint8_t data) override;

private:
    void OneSample();

    Mn10200 m_cpu;
    Zsg2 m_chip;
    Tms57002 m_effects;
    std::vector<uint8_t> m_ram;
    uint8_t m_shared[256] = {};
    uint8_t m_control = 0, m_register = 0, m_volume[2] = {63, 63};
    uint64_t m_samples = 0;
    int32_t m_now[2] = {};
};

} // namespace mare::zn
