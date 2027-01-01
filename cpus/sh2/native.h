// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// What the translated units (native_code.h) are written in terms of. Each instruction does what SH2::Interpret does, to the clock;
// what it is, and which cycles it takes besides those of the bus and the cache, was worked out when it was translated.
//
// A unit is entered at any of its instructions, for the two CPUs take turns at every one. It is left when control leaves it, when the
// time is up or something else wants the CPU, and at the few instructions that are not translated.
#pragma once

#include "../../boards/stv/machine.h"
#include "execute.h"
#include "sh2_timing.h"

namespace mare::stv::machine {

struct NativeRun {
    SH2 &c;
    const uint64 changes;
    uint32 count = 0;
    uint32 to = 0; // where the jump whose delay slot this is leads

    explicit NativeRun(SH2 &cpu)
        : c(cpu), changes(cpu.m_machine.code.changes) {
        c.m_intrFlags.allow = true;
        c.m_delaySlot = false;
        c.TimeFetch(c.PC);
    }
    // Whether the last instruction was one that loads these registers, as one that does not begin a stretch reckons with
    static bool Behind(const SH2 &cpu, uint32 loaded) { return cpu.m_loaded == loaded; }
    // Whether to leave before the next instruction (SH2::Attend: also for anything else that wants the CPU), or a delay slot's
    // (time up: it may go on ahead of the other CPU, SH2::GoAhead)
    bool Over(uint32 pc) { return c.m_cyclesExecuted >= c.m_until && !Further(pc); }
    bool Further(uint32 pc) {
        if (c.m_cyclesExecuted >= c.m_private || c.m_machine.code.changes != changes || !c.MayGoAhead()) {
            return false;
        }
        c.m_readCount = 0;
        return GoAhead(pc);
    }
    [[gnu::noinline]] bool GoAhead(uint32 pc) {
        c.PC = pc;
        c.shares.native += count;
        count = 0;
        c.CopyAhead();
        return true;
    }
    // ... where what the other sees, or could have changed, has to wait
    template <Op kOp, bool kFetched> [[gnu::noinline]] bool Further(uint32 pc, uint16 opcode, uint32 pcBase) {
        if (c.m_cyclesExecuted >= c.m_private || c.m_machine.code.changes != changes || !c.MayGoAhead()) {
            return false;
        }
        c.m_readCount = 0;
        return !c.Waits<static_cast<int>(kOp), kFetched>(kOp, pc, opcode, pcBase) && GoAhead(pc);
    }
    template <Op kOp, bool kFetched> bool Over(uint32 pc, uint16 opcode, uint32 pcBase) {
        if (c.m_cyclesExecuted < c.m_until) {
            return c.m_ahead && c.Waits<static_cast<int>(kOp), kFetched>(kOp, pc, opcode, pcBase);
        }
        return !Further<kOp, kFetched>(pc, opcode, pcBase);
    }
    template <Op kOp, bool kFetched> bool SlotStop(uint32 pc, uint16 opcode, uint32 pcBase) {
        if (c.m_cyclesExecuted < c.m_until) {
            return c.m_ahead && c.Waits<static_cast<int>(kOp), kFetched>(kOp, pc, opcode, pcBase);
        }
        c.SetupDelaySlot(to); // (it is copied with that)
        const bool on = Further<kOp, kFetched>(pc, opcode, pcBase);
        c.m_delaySlot = false;
        return !on;
    }
    bool Leave(uint32 pc) {
        c.PC = pc;
        c.shares.native += count;
        return false;
    }
    bool LeaveSlot(uint32 pc) {
        c.SetupDelaySlot(to);
        return Leave(pc);
    }
    // (what an access may depend on: the divider's time does, on where the instruction is that starts it)
    void At(uint32 pc) { c.PC = pc; }
    void Fetch(uint32 pc) { c.TimeFetch(pc); }
    // The instruction at `pc`, come to from another
    void Allow() { c.m_intrFlags.allow = true; }
    template <Op kOp> [[gnu::always_inline]] void Do(uint16 opcode, uint32 pcBase) { c.Do<static_cast<int>(kOp)>(kOp, opcode, pcBase); }
    void End(uint32 cycles) {
        c.m_cyclesExecuted += cycles;
        c.Marked();
        count++;
    }
    // A cycle more behind the load of a register it reads
    uint32 Late(uint32 reads) const { return (c.m_loaded & reads) != 0; }
    void Loaded(uint16 reg) { c.m_loaded = reg; }
    // ... for one in the second half of a long word that has to do with memory, unless a jump is next
    uint32 Clash(uint32 next) const { return !g_opTiming[c.Peek16(next)].jump; }
    // The multiplier
    void WaitProduct() {
        const uint64 now = c.m_machine.Now() + c.m_cyclesExecuted;
        if (c.m_productReady > now) {
            c.m_cyclesExecuted += c.m_productReady - now;
        }
    }
    void Product(uint32 cycles) { c.m_productReady = c.m_machine.Now() + c.m_cyclesExecuted + cycles; }
    uint32 R(int n) const { return c.R[static_cast<size_t>(n)]; }
    bool T() const { return c.SR.T; }
    // Back to the start of a loop that waits for something
    [[gnu::noinline]] void Again(uint32 pc) { c.Again(pc); }
    void Return(uint32 pc) { c.PR = pc; }
    uint32 PR() const { return c.PR; }
    uint32 Rte() {
        const uint32 target = c.Read32(c.R[15]);
        c.R[15] += 4;
        const uint32 sr = c.Read32(c.R[15]);
        c.R[15] += 4;
        c.WriteSR(sr);
        return target;
    }
};

} // namespace mare::stv::machine
