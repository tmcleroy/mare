// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The AICA's sound CPU: an ARM7 (ARM7DI, ARM instructions only), which runs the sound driver the game puts in
// sound RAM. The drivers are translated to C++ (tools/translate_arm.py, docs/SOUND.md section 8); this is the
// interpreter, which finds their code, checks the translation and does what is left over: from the ARM Architecture Reference Manual (ARMv4, without Thumb).
#pragma once

#include <cstddef>
#include <cstdint>

namespace naomicomp {

class Archive;

struct Arm7Bus {
    virtual ~Arm7Bus() = default;
    virtual uint32_t Read32(uint32_t address) = 0;
    virtual uint8_t Read8(uint32_t address) = 0;
    virtual void Write32(uint32_t address, uint32_t value) = 0;
    virtual void Write8(uint32_t address, uint8_t value) = 0;
    // An instruction fetch (apart from data reads, for those watching them)
    virtual uint32_t Fetch32(uint32_t address) {
        return Read32(address);
    }
    // (for checks: the ARM is about to run an instruction marked in Arm7::hooks; it has taken its FIQ)
    virtual void Hook(uint32_t) {}
    // (a look without what a read does: the AICA's registers as they stand, for the sound driver's trials)
    virtual uint32_t Peek32(uint32_t address) {
        return Read32(address);
    }
    virtual uint8_t Peek8(uint32_t address) {
        return Read8(address);
    }
    virtual void FiqTaken() {}
};

class Arm7;

// A sound driver translated to C++: a function for each 4 KB of sound RAM it has code in (null: none), which goes on from
// the instruction at r15 until the time is up, an interrupt comes or it meets an instruction it does not have
struct ArmProgram {
    void (*const *run)(Arm7 &);
    uint32_t parts;
};
// (work/<game>/sound; none in a build without it)
const ArmProgram *ArmPrograms(size_t &count);

class Arm7 {
public:
    explicit Arm7(Arm7Bus &bus)
        : bus(bus) {}
    void Reset();
    // Runs until `cycles` reaches `until`
    void Run(uint64_t until);
    // The FIQ line (the AICA's interrupt)
    void SetFiq(bool level) {
        m_fiq = level;
    }
    uint64_t cycles = 0;
    uint64_t fiqs = 0; // (taken, for checks)
    // How many instructions ran translated, and how many the interpreter did (not part of the board's state)
    uint64_t translated = 0, interpreted = 0;
    uint64_t empty = 0; // (words of empty sound RAM it walked over before there was a driver: no code of the game's)
    // Sound RAM, where the translated driver looks for its own words
    const uint8_t *memory = nullptr;
    // (for finding code: when set, told of each instruction the interpreter does)
    void (*record)(uint32_t pc, uint32_t word) = nullptr;
    // (for finding things out: when set, counts each instruction executed, by word address in sound RAM's first MB)
    uint32_t *coverage = nullptr;
    // (for checks: when set, one byte per instruction word of sound RAM's first 64 KB; the bus's Hook is called before
    // a marked one runs)
    const uint8_t *hooks = nullptr;
    // (the translated driver may run with hooks set: it stops at a marked instruction too. Not for the checks beside the
    // ARM, which count what the interpreter does)
    bool nativeHooks = false;
    bool InFiq() const {
        return (cpsr & 0x1F) == 0x11;
    }
    // (set from the bus's Hook: Run returns before the hooked instruction runs)
    bool stop = false;
    // Placing the ARM somewhere in a program (the native sound driver handing work back): the mode and flags, and
    // the registers each mode keeps (r13, r14, SPSR; FIQ's own r8-r12)
    void Place(uint32_t newCpsr, const uint32_t regs[16]);
    void SetBanked(uint32_t mode, uint32_t r13, uint32_t r14, uint32_t spsr);
    void SetFiqHigh(const uint32_t r8to12[5]);
    void Serialize(Archive &ar);

    uint32_t r[16] = {};
    uint32_t cpsr = 0xD3;

private:
    friend struct ArmCode; // (arm7_ops.h)
    uint64_t m_until = 0;  // (Run's)
    // (the instruction the Hook has just been called for: it runs now, without another call. Its address, as a marked one
    // that is no place the translation stops at, the FIQ's return, leaves this set)
    uint32_t m_hooked = ~0u;
    size_t m_program = 0;  // (the translated driver it last ran in: tried first)
    Arm7Bus &bus;
    bool m_fiq = false;
    // Banked registers: r8-r12 for FIQ and for the rest; r13-r14 and SPSR per mode
    uint32_t m_fiqR8[5] = {}, m_usrR8[5] = {};
    uint32_t m_r13[6] = {}, m_r14[6] = {}, m_spsr[6] = {}; // usr/sys, fiq, irq, svc, abt, und

    static int Bank(uint32_t mode);
    void SetMode(uint32_t mode);
    void SetCpsr(uint32_t value);
    uint32_t &Spsr();
    bool Condition(uint32_t cond) const;
    void Exception(uint32_t vector, uint32_t mode, uint32_t returnAddress, bool disableFiq);
    void Execute(uint32_t op);
    uint32_t Shifted(uint32_t op, bool &carry);
    void DataProcessing(uint32_t op);
    void SingleTransfer(uint32_t op);
    void HalfTransfer(uint32_t op);
    void BlockTransfer(uint32_t op);
    uint32_t ReadWordRotated(uint32_t address);
};

} // namespace naomicomp
