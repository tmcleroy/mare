// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Intel's 8051 (8751, 80C51): the processor with its 128 bytes of RAM, four ports, two timers and its interrupts, running the
// program inside the chip. Times are in its machine cycles, twelve clocks each. The serial port only keeps what it is given, and
// there is nothing on the bus for movx. After Intel's MCS-51 manual.
#pragma once

#include <cstddef>
#include <cstdint>

namespace mare {

class Archive;
template <class Cpu> struct Translated;

// What is at the pins of the four ports: what comes in (a pin nothing drives reads high), and what the chip puts out
struct Mcs51Bus {
    virtual ~Mcs51Bus() = default;
    virtual uint8_t PortRead(int port) = 0;
    virtual void PortWrite(int port, uint8_t data) = 0;
};

class Mcs51 {
public:
    explicit Mcs51(Mcs51Bus &bus)
        : m_bus(bus) {}
    const uint8_t *rom = nullptr; // from 0000
    uint32_t romSize = 0;
    uint64_t cycles = 0;
    uint64_t translated = 0, interpreted = 0; // (of those, spent in each)
    uint8_t *ran = nullptr;                   // (to find its code, as large as `rom`: 1 for each instruction that was interpreted)
    uint64_t unknown = 0;                     // (the instructions and registers met that are not here)

    void Reset();
    void RunTo(uint64_t until);
    // INT0 and INT1: whether the pin is low
    void SetInterrupt(int line, bool low);
    void Serialize(Archive &ar);
    uint32_t Pc() const { return m_pc; }
    uint8_t read_arg8(uint32_t at) const { return at < romSize ? rom[at] : 0; }
    uint8_t *Ram() { return m_ram; } // (128 bytes)

private:
    friend struct Translated<Mcs51>;
    static constexpr uint8_t kCarry = 0x80, kHalf = 0x40, kOver = 0x04;
    // Its registers, by address
    enum : uint8_t { kP0 = 0x80, kSp = 0x81, kDpl = 0x82, kDph = 0x83, kPcon = 0x87, kTcon = 0x88, kTmod = 0x89, kTl0 = 0x8A, kTl1 = 0x8B, kTh0 = 0x8C, kTh1 = 0x8D,
        kP1 = 0x90, kP2 = 0xA0, kIe = 0xA8, kP3 = 0xB0, kIp = 0xB8, kPsw = 0xD0, kAcc = 0xE0, kB = 0xF0 };
    bool m_native = false; // (the program is the one that was translated)
    uint64_t m_until = 0;
    // Translated code stops before the next instruction
    bool Stops() const { return cycles >= m_until || m_check; }
    void SetPc(uint32_t pc) { m_pc = static_cast<uint16_t>(pc); }

    uint8_t &S(uint8_t at) { return m_sfr[at & 0x7F]; }
    uint8_t S(uint8_t at) const { return m_sfr[at & 0x7F]; }
    uint8_t &R(unsigned n) { return m_ram[(S(kPsw) & 0x18) | n]; }
    uint8_t &At(unsigned n) { return m_ram[R(n) & 0x7F]; } // (an 8052's upper 128 bytes are not here)
    uint16_t Dptr() const { return static_cast<uint16_t>(S(kDph) << 8 | S(kDpl)); }
    // `latch`: as an instruction that changes what it reads does it, a port's own latch and not its pins
    uint8_t Load(uint8_t at, bool latch = false);
    void Store(uint8_t at, uint8_t v);
    bool LoadBit(uint8_t bit, bool latch = false);
    void StoreBit(uint8_t bit, bool on);
    void Push(uint8_t v) { m_ram[++S(kSp) & 0x7F] = v; }
    uint8_t Pop() { return m_ram[S(kSp)-- & 0x7F]; }
    void Add(uint8_t v, unsigned carry);
    void Subtract(uint8_t v);
    void Call(uint16_t to) {
        Push(static_cast<uint8_t>(m_pc));
        Push(static_cast<uint8_t>(m_pc >> 8));
        m_pc = to;
    }
    template <class Code> void One(Code code);
    void Count(unsigned machineCycles);
    bool TakeInterrupt();

    Mcs51Bus &m_bus;
    uint16_t m_pc = 0;
    uint8_t m_ram[128] = {};
    uint8_t m_sfr[128] = {};
    uint8_t m_low = 0;     // INT0 and INT1 held low: bits 0 and 1
    uint8_t m_serving = 0; // the interrupts it is in: bit 0 one of low priority, bit 1 of high
    bool m_hold = false;   // (one more instruction before an interrupt is taken)
    bool m_check = true;   // (an interrupt may have come up)
};

} // namespace mare
