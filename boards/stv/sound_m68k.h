// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
// The sound CPU: a Motorola 68000 (MC68EC000), which runs the game's sound driver from sound RAM.
//
// The driver's code runs translated (sound_native.h); Step, the interpreter, runs one instruction that is not (or takes an interrupt)
// and says how many clock cycles it took.
// Bus and address errors are not modelled (the sound driver causes none).
#pragma once

#include <cstdint>
#include <functional>

namespace mare {
class Archive;
}

namespace mare::stv::sound {

// What the CPU is connected to: 24-bit addresses, big-endian words
struct M68KBus {
    virtual ~M68KBus() = default;
    virtual uint8_t Read8(uint32_t address) = 0;
    virtual uint16_t Read16(uint32_t address) = 0;
    virtual void Write8(uint32_t address, uint8_t value) = 0;
    virtual void Write16(uint32_t address, uint16_t value) = 0;
};

class SoundCode;

class M68K {
public:
    M68K(M68KBus &bus, SoundCode &code)
        : m_bus(bus), m_code(code) {}

    // The reset line: the stack pointer and PC from the first two vectors
    void Reset(bool hard);
    // The level on the interrupt lines (0: none); taken before an instruction when above the mask in SR
    void SetInterruptLevel(uint8_t level) {
        m_interruptLevel = level;
    }
    // One instruction or interrupt; the clock cycles it took
    uint32_t Step();
    uint32_t Run(uint32_t cycles, uint32_t limit);
    // Instructions run, by how (not part of the state)
    uint64_t native = 0, interpreted = 0;
    std::function<void(uint32_t at, uint16_t op)> explore; // (called behind each instruction interpreted: sound_explore.h, in builds
    // with SH2_EXPLORE; there in all, so that translated code fits either)

    uint32_t d[8] = {}, a[8] = {}; // a[7] is the stack pointer in use
    uint32_t otherSP = 0;          // the user or supervisor stack pointer not in use
    uint32_t pc = 0;               // of the next instruction
    bool flagC = false, flagV = false, flagZ = false, flagN = false, flagX = false;
    bool supervisor = true, trace = false;
    uint8_t interruptMask = 7;
    bool stopped = false; // (after STOP: until an interrupt)

    uint16_t SR() const;
    void SetSR(uint16_t value);
    void Serialize(Archive &ar); // save states (runtime/state.h)

private:
    friend struct SoundRun;
    M68KBus &m_bus;
    SoundCode &m_code;
    uint8_t m_interruptLevel = 0;
    uint32_t m_cycles = 0; // of the instruction being run

    struct Operand {
        enum class Kind : uint8_t { Data, Address, Memory, Immediate } kind;
        uint32_t at; // register number, memory address or immediate value
    };
    uint16_t Fetch();
    uint32_t Fetch32();
    uint32_t Read(uint32_t address, unsigned size);
    void Write(uint32_t address, unsigned size, uint32_t value);
    template <bool kNative> uint16_t Word(const uint16_t *&ext);
    template <bool kNative> uint32_t Word32(const uint16_t *&ext);
    template <bool kNative> Operand Locate(unsigned mode, unsigned reg, unsigned size, const uint16_t *&ext);
    uint32_t Load(const Operand &operand, unsigned size);
    void Store(const Operand &operand, unsigned size, uint32_t value);
    void Push32(uint32_t value);
    void Push16(uint16_t value);
    uint32_t Pop32();
    uint16_t Pop16();
    bool Condition(unsigned cc) const;
    void Exception(unsigned vector, uint32_t returnAddress, int level);
    uint32_t Add(uint32_t a, uint32_t b, unsigned size, bool withX, bool keepZ);
    uint32_t Sub(uint32_t a, uint32_t b, unsigned size, bool withX, bool keepZ, bool setX = true);
    void Logic(uint32_t result, unsigned size);
    uint32_t Shift(unsigned kind, bool left, uint32_t value, unsigned count, unsigned size);
    template <int kOp, bool kLive = false> void Execute(uint16_t opcode, const uint16_t *ext); // (sound_m68k_ops.h)
    void Illegal(uint16_t op, uint32_t address);
};

} // namespace mare::stv::sound
