// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "namco12.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mare::zn {

namespace {
constexpr uint64_t kSampleCycles = 192; // (25.4016 MHz / 288 = 88200 samples a second, of the processor's 16.9344 M cycles)
constexpr int kBlankPin = 1;

uint8_t Decimal(int64_t v) {
    return static_cast<uint8_t>(v / 10 * 16 + v % 10);
}
} // namespace

Namco12::Namco12(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples, int64_t clock)
    : cpu(*this)
    , m_shared(0x8000)
    , m_start(clock) {
    cpu.rom = program.data();
    cpu.romSize = static_cast<uint32_t>(program.size());
    m_chip.rom = samples.data();
    m_chip.romSize = static_cast<uint32_t>(samples.size());
    if (getenv("MARE_H8_LOG")) {
        cpu.unknown = [](uint32_t address, int value) { fprintf(stderr, "[h8] %06x %x\n", address, value); };
    }
    Reset();
}

void Namco12::Reset() {
    std::fill(m_shared.begin(), m_shared.end(), uint16_t{0});
    m_portA = 0;
    m_portB = 0x50;
    m_blank = m_clockOn = m_clockOut = false;
    m_clockAt = 0;
    m_samples = 0;
    memset(m_last, 0, sizeof m_last);
    m_chip.Reset();
    cpu.cycles = 0;
    cpu.Reset();
    m_held = true;
    deaf = false;
}

void Namco12::RunTo(uint64_t cycles) {
    while (cpu.cycles < cycles) {
        const uint64_t next = (m_samples + 1) * kSampleCycles;
        if (m_held) {
            cpu.cycles = std::min(cycles, next);
        } else {
            cpu.RunTo(std::min(cycles, next));
        }
        while (cpu.cycles >= (m_samples + 1) * kSampleCycles) {
            m_samples++;
            int32_t out[4];
            m_chip.Step(out);
            memmove(m_last, m_last + 1, sizeof m_last - sizeof m_last[0]);
            m_last[6][0] = out[0];
            m_last[6][1] = out[1];
        }
    }
}

// Every other sample, without what is too high for that
void Namco12::Sample(uint64_t, int32_t &left, int32_t &right) const {
    auto at = [this](int s) { return (16 * m_last[3][s] + 9 * (m_last[2][s] + m_last[4][s]) - m_last[0][s] - m_last[6][s]) / 32; };
    left = at(0);
    right = at(1);
}

void Namco12::VBlank(bool on) {
    m_blank = on;
    cpu.SetIrq(kBlankPin, on);
    cpu.SetTrigger(on);
}

// --- The game's side ---

bool Namco12::GameWrite(uint32_t address, uint32_t value, int size) {
    // (the last thing a game's start-up does before the game: 3 to 1F1BFF0C and 1 here. Until then the H8 is held: Fighting
    // Layer tests the shared RAM before it, and starts over if anything else writes there)
    if (address == 0x1F1BFF0A && (value & 1) && m_held) {
        cpu.Reset();
        m_held = false;
        return true;
    }
    if (address < 0x1F080000 || address >= 0x1F084000) {
        return false;
    }
    for (int i = 0; i < size; i++) {
        const uint32_t a = (address & 0x3FFF) + static_cast<uint32_t>(i), shift = (a & 1) * 8;
        uint16_t &cell = m_shared[a >> 1 & 0x7FFF];
        cell = static_cast<uint16_t>((cell & ~(0xFF << shift)) | (value >> (i * 8) & 0xFF) << shift);
    }
    return true;
}

bool Namco12::GameRead(uint32_t address, uint32_t &value, int size) {
    if (address < 0x1F080000 || address >= 0x1F084000) {
        return false;
    }
    if (deaf) {
        value = 0xFFFFFFFF;
        return true;
    }
    value = 0;
    for (int i = 0; i < size; i++) {
        const uint32_t a = (address & 0x3FFF) + static_cast<uint32_t>(i);
        value |= static_cast<uint32_t>(m_shared[a >> 1 & 0x7FFF] >> ((a & 1) * 8) & 0xFF) << (i * 8);
    }
    return true;
}

// --- The processor's side: the shared RAM's half words are the same for both, though one has the lower byte first ---

uint8_t Namco12::Read8(uint32_t address) {
    if (address >= 0x300000 && address < 0x300004) {
        return controls ? controls(controlsContext)[address & 3] : 0xFF;
    }
    const uint16_t v = Read16(address);
    return static_cast<uint8_t>(address & 1 ? v : v >> 8);
}

uint16_t Namco12::Read16(uint32_t address) {
    if (address >= 0x080000 && address < 0x090000) {
        return m_shared[address >> 1 & 0x7FFF];
    }
    if (address >= 0x280000 && address < 0x288000) {
        return m_chip.Read((address & 0x7FFF) >> 1);
    }
    if (address >= 0x300000 && address < 0x300004) {
        const uint8_t *c = controls ? controls(controlsContext) : nullptr;
        return c ? static_cast<uint16_t>(c[address & 2] << 8 | c[(address & 2) + 1]) : 0xFFFF;
    }
    if (cpu.unknown && address != 0x300010 && address != 0x300030) {
        cpu.unknown(address, -2);
    }
    return 0xFFFF;
}

void Namco12::Write8(uint32_t address, uint8_t data) {
    const uint16_t mask = address & 1 ? 0x00FF : 0xFF00;
    if (address >= 0x080000 && address < 0x090000) {
        uint16_t &cell = m_shared[address >> 1 & 0x7FFF];
        cell = static_cast<uint16_t>((cell & ~mask) | (data * 0x101 & mask));
    } else if (address >= 0x280000 && address < 0x288000) {
        m_chip.Write((address & 0x7FFF) >> 1, static_cast<uint16_t>(data * 0x101), mask);
    }
}

void Namco12::Write16(uint32_t address, uint16_t data) {
    if (address >= 0x080000 && address < 0x090000) {
        m_shared[address >> 1 & 0x7FFF] = data;
    } else if (address >= 0x280000 && address < 0x288000) {
        m_chip.Write((address & 0x7FFF) >> 1, data);
    } else if (cpu.unknown && address != 0x300010 && address != 0x300030) {
        cpu.unknown(address, data);
    }
}

uint8_t Namco12::PortRead(int port) {
    switch (port) {
    case 8: return 0xEF; // (nothing on the I/O connector)
    case 11: return static_cast<uint8_t>(m_blank ? 0xFF : 0x7F);
    default: return 0xFF; // (7: the board's switches, all off)
    }
}

void Namco12::PortWrite(int port, uint8_t data) {
    if (port == 10) {
        m_portA = data;
    } else if (port == 11) {
        m_portB = data;
    } else {
        return;
    }
    Selected();
}

// Port B picks the serial port's part, and port A which: the clock, or the settings (which nothing here needs)
void Namco12::Selected() {
    const bool on = (m_portB & 0x20) && (m_portA & 1);
    if (on && !m_clockOn) {
        m_clockAt = 0;
        const int64_t now = m_start + static_cast<int64_t>(cpu.cycles / Hz()), days = now / 86400, second = now % 86400;
        // (the date of a day counted from 1970: years from March on, in the calendar's 400-year rounds)
        const int64_t z = days + 719468, era = z / 146097, day = z % 146097;
        const int64_t year = (day - day / 1460 + day / 36524 - day / 146096) / 365, rest = day - (365 * year + year / 4 - year / 100);
        const int64_t month = (5 * rest + 2) / 153, calendar = month < 10 ? month + 3 : month - 9;
        m_time[0] = Decimal(second % 60);
        m_time[1] = Decimal(second / 60 % 60);
        m_time[2] = Decimal(second / 3600);
        const int64_t weekday = (days + 4) % 7; // (0 a Sunday, which it has as 7)
        m_time[3] = static_cast<uint8_t>(weekday ? weekday : 7);
        m_time[4] = Decimal(rest - (153 * month + 2) / 5 + 1);
        m_time[5] = Decimal(calendar);
        m_time[6] = Decimal((year + era * 400 + (calendar <= 2 ? 1 : 0)) % 100);
    }
    m_clockOn = on;
}

bool Namco12::SerialPulse(int channel, bool) {
    if (channel != 1) {
        return true;
    }
    if (m_clockOn && m_clockAt < 56) {
        m_clockOut = m_time[m_clockAt / 8] >> (m_clockAt & 7) & 1;
        m_clockAt = static_cast<uint8_t>(m_clockAt == 27 ? 32 : m_clockAt + 1); // (the day of the week is four bits)
    }
    return m_clockOut;
}

void Namco12::Serialize(Archive &ar) {
    cpu.Serialize(ar);
    m_chip.Serialize(ar);
    ar.Pod(m_held);
    ar.Pod(deaf);
    ar.Vec(m_shared);
    ar.Pod(m_start);
    ar.Pod(m_portA);
    ar.Pod(m_portB);
    ar.Pod(m_blank);
    ar.Pod(m_clockOn);
    ar.Pod(m_clockOut);
    ar.Pod(m_clockAt);
    ar.Pod(m_time);
    ar.Pod(m_samples);
    ar.Pod(m_last);
}

} // namespace mare::zn
