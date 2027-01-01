// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "capcom.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstring>

namespace mare::zn {

CapcomSound::CapcomSound(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples, const std::vector<uint8_t> &chip)
    : m_program(program)
    , m_cpu(*this)
    , m_chip(samples.data(), samples.size(), chip)
    , m_onlyMusic(OnlyMusic(program)) {
    Reset();
}

void CapcomSound::Reset() {
    m_cpu.Reset();
    m_cpu.cycles = 0;
    m_chip.Reset();
    memset(m_ram, 0, sizeof m_ram);
    m_bank = 0;
    m_latch = 0;
    m_nextTimer = kTimer;
    m_samples = 0;
    memset(m_last, 0, sizeof m_last);
    memset(m_now, 0, sizeof m_now);
}

void CapcomSound::RunTo(uint64_t cycles) {
    while (m_cpu.cycles < cycles) {
        if (m_cpu.cycles >= m_nextTimer) {
            m_nextTimer += kTimer;
            m_cpu.RaiseInterrupt();
        }
        m_cpu.Run(std::min({cycles, m_nextTimer, SampleAt(m_samples + 1)}));
        while (SampleAt(m_samples + 1) <= m_cpu.cycles) {
            m_samples++;
            memcpy(m_last, m_now, sizeof m_now);
            m_chip.Step(m_now);
        }
    }
}

void CapcomSound::Sample(uint64_t cycles, int32_t &left, int32_t &right) const {
    const int64_t from = static_cast<int64_t>(SampleAt(m_samples));
    const int64_t at = std::clamp<int64_t>(static_cast<int64_t>(cycles) - from, 0, 332);
    left = static_cast<int32_t>(m_last[0] + (m_now[0] - m_last[0]) * at / 332);
    right = static_cast<int32_t>(m_last[1] + (m_now[1] - m_last[1]) * at / 332);
    if (m_silenced) {
        left = right = 0; // (a custom soundtrack's file plays for the music: QSound's is all music, sound_board.h)
    }
}

uint8_t CapcomSound::Read(uint16_t address) {
    if (address < 0x8000) {
        return address < m_program.size() ? m_program[address] : 0xFF;
    }
    if (address < 0xC000) {
        const size_t at = 0x8000 + m_bank * 0x4000 + (address & 0x3FFF);
        return at < m_program.size() ? m_program[at] : 0xFF;
    }
    if (address >= 0xF000) {
        return m_ram[address & 0xFFF];
    }
    return address == 0xD007 ? m_chip.Read() : 0xFF;
}

void CapcomSound::Write(uint16_t address, uint8_t value) {
    if (address >= 0xF000) {
        m_ram[address & 0xFFF] = value;
    } else if (address >= 0xD000 && address <= 0xD002) {
        m_chip.Write(address & 3, value);
    } else if (address == 0xD003) {
        m_bank = value & 15;
    }
}

void CapcomSound::Asked(uint8_t byte) {
    if (!m_onlyMusic) {
        return;
    }
    if (!m_musicHalf) {
        m_musicHigh = byte;
        m_musicHalf = true;
        return;
    }
    m_musicHalf = false;
    if (m_musicHigh == 0x00) {
        m_music.song = byte;
        m_music.serial++;
        m_music.startFrame = frameNow;
    } else if (m_musicHigh == 0xFF && (byte == 0x00 || byte == 0x05)) {
        m_music.song = -1;
        m_music.serial++;
        m_music.startFrame = frameNow;
    }
}

void CapcomSound::SerializeMusic(Archive &ar) {
    ar.Pod(m_music);
    ar.Pod(m_musicHigh);
    ar.Pod(m_musicHalf);
}

// Capcom's own sound driver 2.00 says so at 0020 or 0021 ("2.00     1996 /FEBRUARY"; Arika's games carry a driver of their
// own), and keeps its song table at 6000: the number of songs (a word, high byte first), two volumes, then four bytes a song,
// a three-byte address in the program and one more, as 2.01b on CPS-2. A song whose data starts with 0 is music
bool CapcomSound::OnlyMusic(const std::vector<uint8_t> &program) {
    constexpr size_t kTable = 0x6000;
    const auto says = [&](size_t at) { return program.size() > at + 4 && std::memcmp(&program[at], "2.00 ", 5) == 0; };
    if (program.size() < kTable + 5 || !(says(0x20) || says(0x21))) {
        return false;
    }
    const uint32_t songs = static_cast<uint32_t>(program[kTable] << 8 | program[kTable + 1]);
    for (uint32_t song = 0; song < songs; song++) {
        const size_t entry = kTable + 5 + song * 4;
        if (entry + 3 > program.size()) {
            return false;
        }
        const size_t at = static_cast<size_t>(program[entry] << 16 | program[entry + 1] << 8 | program[entry + 2]);
        if (at == 0 || at >= program.size() || program[at] != 0) {
            return false;
        }
    }
    return songs > 0;
}

void CapcomSound::Serialize(Archive &ar) {
    m_cpu.Serialize(ar);
    m_chip.Serialize(ar);
    ar.Pod(m_ram);
    ar.Pod(m_bank);
    ar.Pod(m_latch);
    ar.Pod(m_nextTimer);
    ar.Pod(m_samples);
    ar.Pod(m_last);
    ar.Pod(m_now);
}

} // namespace mare::zn
