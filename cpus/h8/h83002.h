// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Hitachi's H8/3002: the H8/300H processor (sixteen address lines more than the first H8, 32-bit registers) with its bus
// controller, timers, two serial ports, converter and interrupts, in its 16 MB mode with a 16-bit bus. The instructions' times are
// those of Hitachi's tables (fetches, stack, bytes, words and inner states), each access at what the bus controller is set to.
// How the parts behave is after the hardware manual, and MAME's h8 (BSD-3-Clause; Olivier Galibert), which was read beside it.
#pragma once

#include <cstddef>
#include <cstdint>

namespace mare {

class Archive;
template <class Cpu> struct Translated;

// What is outside the chip: 24-bit addresses, the higher byte first
struct H8Bus {
    virtual ~H8Bus() = default;
    virtual uint8_t Read8(uint32_t address) = 0;
    virtual uint16_t Read16(uint32_t address) = 0;
    virtual void Write8(uint32_t address, uint8_t data) = 0;
    virtual void Write16(uint32_t address, uint16_t data) = 0;
    // Ports 4, 6, 7, 8, 9, 10 (A) and 11 (B): what comes in, and what goes out
    virtual uint8_t PortRead(int port) = 0;
    virtual void PortWrite(int port, uint8_t data) = 0;
    // One pulse of a serial port's clock, in step with it (not the ports' other way, a byte with a start and a stop bit): the
    // bit that goes out, and the one that comes in
    virtual bool SerialPulse(int channel, bool out) = 0;
    virtual uint16_t Analog(int channel) = 0;
};

class H83002 {
public:
    explicit H83002(H8Bus &bus)
        : m_bus(bus) {}
    const uint8_t *rom = nullptr; // from 000000
    uint32_t romSize = 0;
    uint64_t cycles = 0;
    uint64_t translated = 0, interpreted = 0; // (of those, spent in each)
    void (*unknown)(uint32_t address, int value) = nullptr; // (a register nothing here answers for: -1 read)

    void Reset();
    void RunTo(uint64_t until);
    void SetIrq(int line, bool on);
    void SetTrigger(bool high); // (the converter's ADTRG pin)
    void Serialize(Archive &ar);
    uint32_t Pc() const {
        return m_pc;
    }
    // (an instruction's byte)
    uint8_t read_arg8(uint32_t at) const {
        return at < romSize ? rom[at] : at >= 0xFFFD10 && at < 0xFFFF10 ? m_ram[at - 0xFFFD10] : m_bus.Read8(at);
    }
    uint32_t er[8] = {};

private:
    friend struct Translated<H83002>;
    bool m_native = false; // (the program is the one that was translated)
    uint64_t m_until = 0;
    // Translated code stops before the next instruction
    bool Stops() const {
        return cycles >= m_until || cycles >= m_event || m_check || m_asleep;
    }
    void SetPc(uint32_t pc) {
        m_pc = pc;
    }
    static constexpr uint32_t Top(int bits) {
        return 1u << (bits - 1);
    }
    static constexpr uint32_t Mask(int bits) {
        return 0xFFFFFFFFu >> (32 - bits);
    }
    static constexpr uint32_t Signed16(uint32_t v) {
        return static_cast<uint32_t>(static_cast<int16_t>(v));
    }
    static constexpr uint32_t Signed8(uint32_t v) {
        return static_cast<uint32_t>(static_cast<int8_t>(v));
    }
    static constexpr uint8_t kC = 1, kV = 2, kZ = 4, kN = 8, kU = 0x10, kH = 0x20, kUI = 0x40, kI = 0x80;
    static constexpr uint64_t kNever = ~uint64_t{0};

    // Registers by their number in an instruction
    uint8_t R8(int n) const {
        return static_cast<uint8_t>(n & 8 ? er[n & 7] : er[n & 7] >> 8);
    }
    void W8(int n, uint32_t v) {
        uint32_t &r = er[n & 7];
        r = n & 8 ? (r & 0xFFFFFF00) | (v & 0xFF) : (r & 0xFFFF00FF) | (v & 0xFF) << 8;
    }
    uint16_t R16(int n) const {
        return static_cast<uint16_t>(n & 8 ? er[n & 7] >> 16 : er[n & 7]);
    }
    void W16(int n, uint32_t v) {
        uint32_t &r = er[n & 7];
        r = n & 8 ? (r & 0xFFFF) | v << 16 : (r & 0xFFFF0000) | (v & 0xFFFF);
    }

    int States(uint32_t address, bool word) const {
        const uint32_t a = address & 0xFFFFFF;
        if (a >= 0xFFFD10) {
            return a < 0xFFFF10 ? 2 : word && !(a >= 0xFFFF64 && a < 0xFFFFA0) ? 6 : 3;
        }
        return m_states[a >> 21][word];
    }
    void SetStates();
    template <class Code> uint16_t Fetch(Code code);
    void Waste() { // (the word after a jump: it was fetched already, and is not used)
        cycles += static_cast<uint64_t>(States(m_pc, true));
    }
    void Inner(int states) {
        cycles += static_cast<uint64_t>(states);
    }
    uint8_t Load8(uint32_t address);
    uint16_t Load16(uint32_t address);
    uint32_t Load32(uint32_t address);
    void Store8(uint32_t address, uint8_t v);
    void Store16(uint32_t address, uint16_t v);
    void Store32(uint32_t address, uint32_t v);
    void Push32(uint32_t v);

    void Logic(uint32_t v, int bits);
    uint32_t Add(uint32_t a, uint32_t b, int bits);
    uint32_t Sub(uint32_t a, uint32_t b, int bits);
    uint32_t AddX(uint32_t a, uint32_t b, bool subtract);
    uint32_t Inc(uint32_t a, uint32_t by, int bits, bool subtract);
    uint32_t Shift(int kind, uint32_t v, int bits);
    bool Condition(int which) const;
    void Bits(uint16_t op, uint8_t &v, int bit, bool &writes);
    template <class Code> void BitsAt(Code code, uint32_t address, bool writes);
    template <class Code> void One(Code code);
    template <class Code> void Extended(Code code, uint16_t op);
    template <class Code> void Far(Code code, uint16_t op);
    void Exception(int vector);
    void Illegal(uint16_t op);
    bool TakeInterrupt();

    // The parts beside it
    uint8_t ReadRegister(uint32_t at);
    void WriteRegister(uint32_t at, uint8_t v);
    void Update();
    void Plan();
    int Pending() const;

    struct Timer {
        uint8_t tcr = 0x80, tior = 0x88, tier = 0xF8, tsr = 0, seen = 0;
        uint16_t count = 0, general[2] = {0xFFFF, 0xFFFF}, buffer[2] = {0xFFFF, 0xFFFF};
        uint64_t at = 0; // (its source's tick when `count` was right)
    };
    uint64_t Tick(const Timer &t) const {
        return cycles >> (t.tcr & 3);
    }
    void Advance(int n);
    uint64_t TimerEvent(int n) const;

    struct Sci {
        uint8_t smr = 0, brr = 0xFF, scr = 0, tdr = 0xFF, ssr = 0x84, rdr = 0, seen = 0, out = 0, in = 0;
        int bits = 0; // (left of the byte under way)
        bool sends = false;
        uint64_t next = kNever; // when the next of them is over
    };
    uint64_t BitTime(const Sci &s) const;
    void SciStart(int n);
    void SciBit(int n);

    H8Bus &m_bus;
    uint32_t m_pc = 0;
    uint8_t m_ccr = kI;
    bool m_asleep = false;
    bool m_hold = false; // (no interrupt between this instruction and the next)
    uint8_t m_ram[512] = {};
    uint8_t m_registers[256] = {}; // (as written, for those that only keep what they are given)
    Timer m_timer[5];
    Sci m_sci[2];
    uint8_t m_states[8][2] = {};
    uint8_t m_irqLines = 0, m_irqStatus = 0, m_irqSeen = 0;
    uint16_t m_adResult[4] = {};
    uint8_t m_adStatus = 0, m_adSeen = 0;
    int m_adChannel = 0;
    uint64_t m_adDone = kNever;
    bool m_trigger = true;
    uint64_t m_event = 0;
    bool m_check = true; // (an interrupt may have come up)
};

} // namespace mare
