// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Fujitsu's MB86234, the "TGP" that does the sums of Sega's Model 2: a program of 32-bit words the game sends it when it starts,
// two FIFOs to the main processor, and tables of sines, arctangents and reciprocals in ROM. An interpreter, and what translated
// code is made of, as cpus/i960/i960.h. How the instructions work is from MAME's core by Olivier Galibert (BSD-3-Clause:
// THIRD_PARTY_NOTICES.md); only the floating mode is known, and every program of Sega's uses that alone.
#pragma once

#include <cstdint>

namespace mare {

class Archive;

struct Mb86233Bus {
    virtual ~Mb86233Bus() = default;
    // The next word sent to it; false when there is none
    virtual bool Take(uint32_t &value) = 0;
    virtual void Give(uint32_t value) = 0;
};

class Mb86233 {
public:
    explicit Mb86233(Mb86233Bus &b)
        : bus(b) {}

    void Reset();
    // Instructions as long as they begin before `until`, or until it has to wait for a word or Stop
    void Run(uint64_t until);
    void Stop() { m_until = 0; }
    bool Stops() const { return time >= m_until; }

    static constexpr uint64_t kCycle = 3; // ticks of its 50 MHz
    uint64_t time = 0;
    bool running = false; // (let go by the main processor)
    bool waiting = false; // for a word: Run does nothing until this is cleared

    uint32_t program[0x1000] = {};
    uint32_t data[0x400] = {}; // (000-0FF and 200-3FF are there)
    const uint32_t *tables = nullptr;   // 64 K words
    const uint32_t *dataRom = nullptr;  // (none: null)
    uint32_t dataRomMask = 0;
    uint32_t *buffer = nullptr;         // the board's buffer RAM, 32 K words

    uint64_t interpreted = 0, native = 0;
    uint32_t unknown = 0, unknownAt = 0;
    void (*translated)(Mb86233 &) = nullptr;
    void (*watch)(void *, Mb86233 &, uint32_t op) = nullptr;
    void *watcher = nullptr;

    [[gnu::always_inline]] inline void One(uint32_t op);

    uint16_t pc = 0;
    void Serialize(Archive &ar);
    Mb86233Bus &bus;

private:
    friend struct Mb86233Code;
    enum : uint32_t { ZRD = 0x04, SGD = 0x08 }; // (d is nothing, d is below nothing)
    struct Alu {
        uint32_t d = 0, p = 0;
        uint32_t flags = 0;
        uint8_t what = 0; // 1: d, 2: p, 4: the flags; 8: done after the move, which floating sums are
    };
    [[gnu::always_inline]] inline Alu Sum(uint32_t alu);
    [[gnu::always_inline]] inline void Early(const Alu &a);
    [[gnu::always_inline]] inline void Late(const Alu &a);
    [[gnu::always_inline]] inline uint16_t Place(uint32_t r, uint16_t b, uint16_t x) const;
    [[gnu::always_inline]] inline void Step(uint32_t r, uint16_t &x, uint16_t i);
    [[gnu::always_inline]] inline uint32_t ReadReg(uint32_t r);
    [[gnu::always_inline]] inline void WriteReg(uint32_t r, uint32_t v);
    [[gnu::always_inline]] inline uint32_t ReadData(uint32_t a) const { return a < 0x400 ? data[a] : 0; }
    [[gnu::always_inline]] inline void WriteData(uint32_t a, uint32_t v) {
        if (a < 0x400 && (a & 0x300) != 0x100) {
            data[a] = v;
        }
    }
    uint32_t ReadIo(uint16_t a);
    void WriteIo(uint16_t a, uint32_t v);
    uint32_t TakeWord();
    void Unknown(uint32_t op);

    uint32_t m_a = 0, m_b = 0, m_d = 0, m_p = 0, m_flags = 0;
    uint16_t m_b0 = 0, m_b1 = 0, m_x0 = 0, m_x1 = 0, m_i0 = 0, m_i1 = 0, m_sp = 0, m_vsmr = 7, m_pcs[4] = {}, m_mask = 0, m_m = 1;
    uint8_t m_r = 1, m_rpc = 1, m_c0 = 1, m_c1 = 1, m_sft = 0;
    bool m_gpio0 = false;
    uint16_t m_at = 0;
    uint32_t m_bank = 0, m_sincos = 0, m_inverse = 0, m_root = 0, m_atan[4] = {};
    uint64_t m_until = 0;
};

} // namespace mare
