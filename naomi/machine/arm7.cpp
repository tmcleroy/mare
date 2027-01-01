// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "arm7.h"
#include "arm7_ops.h"

#include "../runtime/state.h"

#include <cstdlib>

namespace naomicomp {

void Arm7::Reset() {
    for (auto &v : r) {
        v = 0;
    }
    cpsr = kModeSvc | kI | kF;
    m_fiq = false;
}

void Arm7::Run(uint64_t until) {
    // (the marked instructions, the counts and the checks are the interpreter's)
    static const bool interpret = getenv("NAOMICOMP_ARM_INTERPRET") != nullptr;
    size_t programs = 0;
    const ArmProgram *const program = ArmPrograms(programs);
    const bool native = programs && memory && !interpret && !coverage && (!hooks || nativeHooks);
    m_until = until;
    while (cycles < until) {
        if (m_fiq && !(cpsr & kF)) {
            // (r15 is the next instruction; LR = it + 4, as the handler returns with SUBS PC, LR, #4)
            Exception(0x1C, kModeFiq, r[15] + 4, true);
            fiqs++;
            bus.FiqTaken();
        }
        // (before a marked instruction, once: the C++ sound driver may take over here)
        if (hooks && m_hooked != r[15] && r[15] < 0x10000 && hooks[r[15] >> 2]) {
            bus.Hook(r[15]);
            if (stop) {
                stop = false;
                return;
            }
            m_hooked = r[15];
        }
        if (native) {
            // The translated driver, from any of its instructions on; what it leaves at once, the interpreter does
            const uint64_t before = translated;
            for (size_t i = 0; i < programs && translated == before; i++) {
                const ArmProgram &p = program[(m_program + i) % programs];
                const uint32_t part = r[15] >> 12;
                if (part < p.parts && p.run[part]) {
                    p.run[part](*this);
                    if (translated != before) {
                        m_program = (m_program + i) % programs;
                    }
                }
            }
            if (translated != before) {
                continue;
            }
            // Empty sound RAM (a game that lets the ARM go before it uploads its driver): a word of nothing is an
            // instruction that does nothing (andeq r0, r0, r0), and the ARM walks on through them
            const uint64_t walked = empty;
            uint32_t word;
            while (cycles < until && !(m_fiq && !(cpsr & kF)) && (std::memcpy(&word, memory + (r[15] & 0x7FFFFCu), 4), word == 0)) {
                r[15] += 4;
                cycles += 1;
                empty++;
            }
            if (empty != walked) {
                continue;
            }
        }
        const uint32_t pc = r[15];
        if (coverage) {
            coverage[(pc >> 2) & 0x3FFFF]++;
        }
        m_hooked = ~0u;
        const uint32_t op = bus.Fetch32(pc & ~3u);
        if (record) {
            record(pc, op);
        }
        r[15] = pc + 4;
        interpreted++;
        cycles += 1;
        if (Condition(op >> 28)) {
            Execute(op);
        }
    }
}

void Arm7::Place(uint32_t newCpsr, const uint32_t regs[16]) {
    SetMode(newCpsr & 0x1F);
    cpsr = newCpsr;
    for (int i = 0; i < 16; i++) {
        r[i] = regs[i];
    }
}

void Arm7::SetBanked(uint32_t mode, uint32_t r13, uint32_t r14, uint32_t spsr) {
    if ((cpsr & 0x1F) == (mode & 0x1F) || (Bank(cpsr) == 0 && Bank(mode) == 0)) {
        r[13] = r13;
        r[14] = r14;
    } else {
        m_r13[Bank(mode)] = r13;
        m_r14[Bank(mode)] = r14;
    }
    m_spsr[Bank(mode)] = spsr;
}

void Arm7::SetFiqHigh(const uint32_t r8to12[5]) {
    for (int i = 0; i < 5; i++) {
        (InFiq() ? r[8 + i] : m_fiqR8[i]) = r8to12[i];
    }
}

void Arm7::Serialize(Archive &ar) {
    ar.Pod(r);
    ar.Pod(cpsr);
    ar.Pod(m_fiq);
    ar.Pod(m_fiqR8);
    ar.Pod(m_usrR8);
    ar.Pod(m_r13);
    ar.Pod(m_r14);
    ar.Pod(m_spsr);
    ar.Pod(cycles);
}

} // namespace naomicomp
