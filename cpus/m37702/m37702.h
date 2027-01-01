// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Mitsubishi's M37702M2: a processor of the 65816's family with a second accumulator, multiply and divide, 512 bytes of RAM and
// 16 KB of ROM of its own, eight timers, a converter with eight inputs and priorities for its interrupts. Its cycles are half its
// crystal's. After Mitsubishi's MELPS 7700 software manual (1989: what each instruction does and takes, the queue of three
// bytes its bus unit reads ahead) and the M37702's user's manual (1991); MAME's m37710 (BSD-3-Clause; R. Belmont, Karl Stenrud)
// was read beside them. Its serial ports are not here: nothing is on them.
#pragma once

#include <cstddef>
#include <cstdint>

namespace mare {

class Archive;
template <class Cpu> struct Translated;

// What is outside the chip: 24-bit addresses, the lower byte first; half words are at even ones
struct M37702Bus {
    virtual ~M37702Bus() = default;
    virtual uint8_t Read8(uint32_t address) = 0;
    virtual uint16_t Read16(uint32_t address) = 0;
    virtual void Write8(uint32_t address, uint8_t data) = 0;
    virtual void Write16(uint32_t address, uint16_t data) = 0;
    virtual uint8_t Analog(int channel) = 0;
};

class M37702 {
public:
    enum Line { kInt0, kInt1, kInt2 };

    explicit M37702(M37702Bus &bus)
        : m_bus(bus) {}
    const uint8_t *rom = nullptr; // (16 KB, at C000)
    // ROM outside, read without asking the bus: from `outside` on, repeated as often as it fits
    const uint8_t *program = nullptr;
    uint32_t programSize = 0;
    uint64_t cycles = 0;
    uint64_t translated = 0, interpreted = 0; // (of those, spent in each)
    void (*unknown)(uint32_t pc, int what) = nullptr; // (an instruction it has not got)

    void Reset();
    void RunTo(uint64_t until);
    // Asks for an interrupt by one of its three pins (at the edge the program set it to)
    void Interrupt(Line line);
    void Serialize(Archive &ar);
    uint32_t Pc() const {
        return m_pg << 16 | m_pc;
    }
    // (an instruction's byte)
    uint8_t read_arg8(uint32_t at) {
        return Peek8(at);
    }

private:
    friend struct Translated<M37702>;
    bool m_native = false; // (the program is the one that was translated)
    uint64_t m_until = 0;
    // Translated code stops before the next instruction
    bool Stops() const {
        return cycles >= m_until || m_next <= cycles || m_sampled || m_waiting || m_stopped || Wanted() >= 0;
    }
    void SetPc(uint32_t pc) {
        m_pg = pc >> 16;
        m_pc = pc & 0xFFFF;
    }
    enum Source { kAd, kTx1, kRx1, kTx0, kRx0, kB2, kB1, kB0, kA4, kA3, kA2, kA1, kA0, kPin2, kPin1, kPin0, kSources }; // (the first wins)
    enum Mode { kImm, kD, kDX, kDY, kDI, kDXI, kDIY, kDLI, kDLIY, kA, kAX, kAY, kL, kLX, kS, kSIY };
    enum Alu { kOra, kAnd, kEor, kAdc, kSta, kLda, kCmp, kSbc };
    static constexpr uint8_t kC = 1, kZ = 2, kI = 4, kDec = 8, kX = 0x10, kM = 0x20, kV = 0x40, kN = 0x80;
    static constexpr uint64_t kNever = ~uint64_t{0};
    struct Timer {
        uint16_t reload = 0, count = 0;
        uint64_t from = 0; // the source's tick `count` was right at
        uint64_t at = kNever;
        bool fresh = true; // (it has not run out since it was started)
    };

    // Memory: what each access takes is added to m_data (the bus's time) and m_more (what the table's times have not in them)
    uint8_t Inside8(uint32_t a);
    void SetInside8(uint32_t a, uint8_t v);
    uint8_t Peek8(uint32_t a);
    uint32_t Read(uint32_t a, bool byte);
    void Write(uint32_t a, uint32_t v, bool byte);
    void Time(uint32_t a, bool byte);
    template <class Code> [[gnu::always_inline]] uint8_t Fetch(Code code) {
        const uint8_t v = code.Arg8(*this, m_pg << 16 | m_pc);
        if (++m_pc == 0x10000) { // (it goes on in the next bank)
            m_pc = 0;
            m_pg = (m_pg + 1) & 0xFF;
        }
        m_bytes++;
        return v;
    }
    template <class Code> [[gnu::always_inline]] uint32_t Fetch16(Code code) {
        const uint32_t low = Fetch(code);
        return low | static_cast<uint32_t>(Fetch(code)) << 8;
    }
    template <class Code> [[gnu::always_inline]] uint32_t Immediate(Code code, bool byte) {
        return byte ? Fetch(code) : Fetch16(code);
    }
    void Push8(uint32_t v);
    void Push16(uint32_t v);
    uint32_t Pull8();
    uint32_t Pull16();
    uint32_t Direct(uint32_t offset) const {
        return m_dpr + offset; // (it can run into bank 1)
    }
    template <class Code> uint32_t Address(Code code, Mode mode);

    bool Byte() const {
        return m_ps & kM;
    }
    bool Short() const {
        return m_ps & kX;
    }
    void Flags(uint32_t v, bool byte) {
        const bool zero = !(v & (byte ? 0xFF : 0xFFFF)), minus = v & (byte ? 0x80 : 0x8000);
        m_ps = static_cast<uint8_t>((m_ps & ~(kZ | kN)) | (zero ? kZ : 0) | (minus ? kN : 0));
    }
    void Carry(bool on) {
        m_ps = static_cast<uint8_t>((m_ps & ~kC) | (on ? kC : 0));
    }
    static void Put(uint32_t &r, uint32_t v, bool byte) {
        r = byte ? (r & 0xFF00) | (v & 0xFF) : v & 0xFFFF;
    }
    uint32_t Index(uint32_t r) const {
        return Short() ? r & 0xFF : r;
    }
    void SetPs(uint32_t v);
    void Jump(uint32_t pc);
    void Branch(uint32_t offset);

    template <class Code> int Step(Code code);
    template <class Code> void One(Code code);
    template <class Code> int Group(Code code, int alu, Mode mode, uint32_t &a);
    void Add(uint32_t &a, uint32_t v, bool byte);
    void Subtract(uint32_t &a, uint32_t v, bool byte);
    uint32_t Change(int what, uint32_t v, bool byte);
    template <class Code> int Second(Code code, uint32_t &a); // (the byte after 42: the other accumulator)
    template <class Code> int Third(Code code);             // (after 89: multiply, divide and the like)
    int Software(uint32_t vector);
    int Wanted() const;
    void Enter(int source);

    int Scale(int timer) const;
    bool Counts(int timer) const;
    void StartTimer(int timer);
    uint16_t TimerCount(int timer) const;
    void Events();
    void Next();
    void StartAd();

    M37702Bus &m_bus;
    uint32_t m_a = 0, m_b = 0, m_x = 0, m_y = 0, m_s = 0, m_dpr = 0, m_pc = 0, m_pg = 0, m_dt = 0; // (m_dt is moved up 16 bits)
    uint8_t m_ps = 0, m_ipl = 0;
    bool m_waiting = false, m_stopped = false;
    // The instruction under way: its bytes, the bus's time for its data, and what is above the table's cycles
    int m_bytes = 0, m_data = 0, m_more = 0;
    bool m_jumped = false;
    int m_queue = 0, m_idle = 0; // (bytes read ahead, and what of the next read of them is done)
    uint64_t m_sampled = 0;      // when the interrupt it has seen will have been chosen (0: none seen)
    uint8_t m_ram[0x200] = {};
    uint8_t m_registers[0x80] = {};
    uint8_t m_control[kSources] = {}; // (level, request)
    Timer m_timer[8];
    uint64_t m_adAt = kNever, m_next = kNever;
};

} // namespace mare
