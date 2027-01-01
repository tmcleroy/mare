// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
// What the SH-2's instructions do, but for those that lead elsewhere: for the interpreter (sh2.cpp), which finds out what an opcode is
// as it comes to it, and for the translated code (native.h), which names it, so that nothing is left of the others there.
#pragma once

#include "sh2.h"
#include "sh2_timing.h"

namespace mare::stv::machine {

// `kOp`: the instruction (an Op), or -1: `op` says. `pcBase`: what PC-relative addressing sees as "PC + 4" (after a branch, that is
// already where it leads)
template <int kOp> [[gnu::always_inline]] inline void SH2::Do(Op op, uint16 opcode, uint32 pcBase) {
    const uint32 n = (opcode >> 8) & 15, m = (opcode >> 4) & 15;
    const uint32 d4 = opcode & 15, d8 = opcode & 0xFF;
    const sint32 imm = static_cast<sint8>(opcode);
    uint32 &Rn = R[n], &Rm = R[m], &R0 = R[0];
    auto sext8 = [](uint32 v) { return static_cast<uint32>(static_cast<sint32>(static_cast<sint8>(v))); };
    auto sext16 = [](uint32 v) { return static_cast<uint32>(static_cast<sint32>(static_cast<sint16>(v))); };
    (void)pcBase, (void)d4, (void)d8, (void)imm, (void)Rn, (void)Rm, (void)R0, (void)sext8, (void)sext16, (void)op;
    switch (kOp < 0 ? op : static_cast<Op>(kOp)) {
    case Op::NOP: break;
    case Op::MOV_R: Rn = Rm; break;
    case Op::MOVB_L: Rn = sext8(Read8(Rm)); break;
    case Op::MOVW_L: Rn = sext16(Read16(Rm)); break;
    case Op::MOVL_L: Rn = Read32(Rm); break;
    case Op::MOVB_L0: Rn = sext8(Read8(Rm + R0)); break;
    case Op::MOVW_L0: Rn = sext16(Read16(Rm + R0)); break;
    case Op::MOVL_L0: Rn = Read32(Rm + R0); break;
    case Op::MOVB_L4: R0 = sext8(Read8(Rm + d4)); break;
    case Op::MOVW_L4: R0 = sext16(Read16(Rm + d4 * 2)); break;
    case Op::MOVL_L4: Rn = Read32(Rm + d4 * 4); break;
    case Op::MOVB_LG: R0 = sext8(Read8(GBR + d8)); break;
    case Op::MOVW_LG: R0 = sext16(Read16(GBR + d8 * 2)); break;
    case Op::MOVL_LG: R0 = Read32(GBR + d8 * 4); break;
    case Op::MOVB_M: Write8(Rn - 1, static_cast<uint8>(Rm)); Rn -= 1; break;
    case Op::MOVW_M: Write16(Rn - 2, static_cast<uint16>(Rm)); Rn -= 2; break;
    case Op::MOVL_M: Write32(Rn - 4, Rm); Rn -= 4; break;
    case Op::MOVB_P: { const uint32 v = sext8(Read8(Rm)); if (n != m) { Rm += 1; } Rn = v; break; }
    case Op::MOVW_P: { const uint32 v = sext16(Read16(Rm)); if (n != m) { Rm += 2; } Rn = v; break; }
    case Op::MOVL_P: { const uint32 v = Read32(Rm); if (n != m) { Rm += 4; } Rn = v; break; }
    case Op::MOVB_S: Write8(Rn, static_cast<uint8>(Rm)); break;
    case Op::MOVW_S: Write16(Rn, static_cast<uint16>(Rm)); break;
    case Op::MOVL_S: Write32(Rn, Rm); break;
    case Op::MOVB_S0: Write8(Rn + R0, static_cast<uint8>(Rm)); break;
    case Op::MOVW_S0: Write16(Rn + R0, static_cast<uint16>(Rm)); break;
    case Op::MOVL_S0: Write32(Rn + R0, Rm); break;
    case Op::MOVB_S4: Write8(Rm + d4, static_cast<uint8>(R0)); break;
    case Op::MOVW_S4: Write16(Rm + d4 * 2, static_cast<uint16>(R0)); break;
    case Op::MOVL_S4: Write32(Rn + d4 * 4, Rm); break;
    case Op::MOVB_SG: Write8(GBR + d8, static_cast<uint8>(R0)); break;
    case Op::MOVW_SG: Write16(GBR + d8 * 2, static_cast<uint16>(R0)); break;
    case Op::MOVL_SG: Write32(GBR + d8 * 4, R0); break;
    case Op::MOV_I: Rn = static_cast<uint32>(imm); break;
    case Op::MOVW_I: Rn = sext16(Read16(pcBase + d8 * 2)); break;
    case Op::MOVL_I: Rn = Read32((pcBase & ~3u) + d8 * 4); break;
    case Op::MOVA: R0 = (pcBase & ~3u) + d8 * 4; break;
    case Op::MOVT: Rn = SR.T; break;
    case Op::CLRT: SR.T = 0; break;
    case Op::SETT: SR.T = 1; break;
    case Op::EXTUB: Rn = Rm & 0xFF; break;
    case Op::EXTUW: Rn = Rm & 0xFFFF; break;
    case Op::EXTSB: Rn = sext8(Rm); break;
    case Op::EXTSW: Rn = sext16(Rm); break;
    case Op::SWAPB: Rn = (Rm & 0xFFFF0000u) | ((Rm & 0xFF) << 8) | ((Rm >> 8) & 0xFF); break;
    case Op::SWAPW: Rn = (Rm << 16) | (Rm >> 16); break;
    case Op::XTRCT: Rn = (Rn >> 16) | (Rm << 16); break;
    case Op::LDC_GBR_R: GBR = Rn; m_intrFlags.allow = false; break;
    case Op::LDC_SR_R: WriteSR(Rn); m_intrFlags.allow = false; break;
    case Op::LDC_VBR_R: VBR = Rn; m_intrFlags.allow = false; break;
    case Op::LDS_MACH_R: MAC.H = Rn; m_intrFlags.allow = false; break;
    case Op::LDS_MACL_R: MAC.L = Rn; m_intrFlags.allow = false; break;
    case Op::LDS_PR_R: PR = Rn; m_intrFlags.allow = false; break;
    case Op::STC_GBR_R: Rn = GBR; m_intrFlags.allow = false; break;
    case Op::STC_SR_R: Rn = SR.u32; m_intrFlags.allow = false; break;
    case Op::STC_VBR_R: Rn = VBR; m_intrFlags.allow = false; break;
    case Op::STS_MACH_R: Rn = MAC.H; m_intrFlags.allow = false; break;
    case Op::STS_MACL_R: Rn = MAC.L; m_intrFlags.allow = false; break;
    case Op::STS_PR_R: Rn = PR; m_intrFlags.allow = false; break;
    case Op::LDC_GBR_M: GBR = Read32(Rn); Rn += 4; m_intrFlags.allow = false; break;
    case Op::LDC_SR_M: { const uint32 v = Read32(Rn); Rn += 4; WriteSR(v); m_intrFlags.allow = false; break; }
    case Op::LDC_VBR_M: VBR = Read32(Rn); Rn += 4; m_intrFlags.allow = false; break;
    case Op::LDS_MACH_M: MAC.H = Read32(Rn); Rn += 4; m_intrFlags.allow = false; break;
    case Op::LDS_MACL_M: MAC.L = Read32(Rn); Rn += 4; m_intrFlags.allow = false; break;
    case Op::LDS_PR_M: PR = Read32(Rn); Rn += 4; m_intrFlags.allow = false; break;
    case Op::STC_GBR_M: Write32(Rn - 4, GBR); Rn -= 4; m_intrFlags.allow = false; break;
    case Op::STC_SR_M: Write32(Rn - 4, SR.u32); Rn -= 4; m_intrFlags.allow = false; break;
    case Op::STC_VBR_M: Write32(Rn - 4, VBR); Rn -= 4; m_intrFlags.allow = false; break;
    case Op::STS_MACH_M: Write32(Rn - 4, MAC.H); Rn -= 4; m_intrFlags.allow = false; break;
    case Op::STS_MACL_M: Write32(Rn - 4, MAC.L); Rn -= 4; m_intrFlags.allow = false; break;
    case Op::STS_PR_M: Write32(Rn - 4, PR); Rn -= 4; m_intrFlags.allow = false; break;
    case Op::ADD: Rn += Rm; break;
    case Op::ADD_I: Rn += static_cast<uint32>(imm); break;
    case Op::ADDC: {
        const uint64 sum = static_cast<uint64>(Rn) + Rm + SR.T;
        Rn = static_cast<uint32>(sum);
        SR.T = (sum >> 32) & 1;
        break;
    }
    case Op::ADDV: {
        const uint32 sum = Rn + Rm;
        SR.T = (~(Rn ^ Rm) & (Rn ^ sum)) >> 31;
        Rn = sum;
        break;
    }
    case Op::AND_R: Rn &= Rm; break;
    case Op::AND_I: R0 &= d8; break;
    case Op::AND_M: Write8(GBR + R0, static_cast<uint8>(Read8(GBR + R0) & d8)); break;
    case Op::NEG: Rn = 0u - Rm; break;
    case Op::NEGC: {
        const uint32 source = Rm;
        const uint32 result = 0u - source - SR.T;
        SR.T = (source != 0 || SR.T) ? 1 : 0;
        Rn = result;
        break;
    }
    case Op::NOT: Rn = ~Rm; break;
    case Op::OR_R: Rn |= Rm; break;
    case Op::OR_I: R0 |= d8; break;
    case Op::OR_M: Write8(GBR + R0, static_cast<uint8>(Read8(GBR + R0) | d8)); break;
    case Op::ROTCL: { const uint32 t = Rn >> 31; Rn = (Rn << 1) | SR.T; SR.T = t; break; }
    case Op::ROTCR: { const uint32 t = Rn & 1; Rn = (Rn >> 1) | (static_cast<uint32>(SR.T) << 31); SR.T = t; break; }
    case Op::ROTL: SR.T = Rn >> 31; Rn = (Rn << 1) | SR.T; break;
    case Op::ROTR: SR.T = Rn & 1; Rn = (Rn >> 1) | (static_cast<uint32>(SR.T) << 31); break;
    case Op::SHAL: case Op::SHLL: SR.T = Rn >> 31; Rn <<= 1; break;
    case Op::SHAR: SR.T = Rn & 1; Rn = static_cast<uint32>(static_cast<sint32>(Rn) >> 1); break;
    case Op::SHLR: SR.T = Rn & 1; Rn >>= 1; break;
    case Op::SHLL2: Rn <<= 2; break;
    case Op::SHLL8: Rn <<= 8; break;
    case Op::SHLL16: Rn <<= 16; break;
    case Op::SHLR2: Rn >>= 2; break;
    case Op::SHLR8: Rn >>= 8; break;
    case Op::SHLR16: Rn >>= 16; break;
    case Op::SUB: Rn -= Rm; break;
    case Op::SUBC: {
        const uint64 difference = static_cast<uint64>(Rn) - Rm - SR.T;
        Rn = static_cast<uint32>(difference);
        SR.T = (difference >> 32) & 1;
        break;
    }
    case Op::SUBV: {
        const uint32 difference = Rn - Rm;
        SR.T = ((Rn ^ Rm) & (Rn ^ difference)) >> 31;
        Rn = difference;
        break;
    }
    case Op::XOR_R: Rn ^= Rm; break;
    case Op::XOR_I: R0 ^= d8; break;
    case Op::XOR_M: Write8(GBR + R0, static_cast<uint8>(Read8(GBR + R0) ^ d8)); break;
    case Op::DT: Rn -= 1; SR.T = Rn == 0; break;
    case Op::CLRMAC: MAC.u64 = 0; break;
    case Op::MACW: {
        const sint32 a = static_cast<sint16>(Read16(Rn));
        Rn += 2;
        const sint32 b = static_cast<sint16>(Read16(Rm));
        Rm += 2;
        const sint64 product = static_cast<sint64>(a) * b;
        if (SR.S) {
            // (the sum saturates at 32 bits, with a mark in MACH)
            const sint64 sum = static_cast<sint64>(static_cast<sint32>(MAC.L)) + product;
            if (sum > INT32_MAX) {
                MAC.L = 0x7FFFFFFFu;
                MAC.H |= 1;
            } else if (sum < INT32_MIN) {
                MAC.L = 0x80000000u;
                MAC.H |= 1;
            } else {
                MAC.L = static_cast<uint32>(sum);
            }
        } else {
            MAC.u64 += static_cast<uint64>(product);
        }
        break;
    }
    case Op::MACL: {
        const sint64 a = static_cast<sint32>(Read32(Rn));
        Rn += 4;
        const sint64 b = static_cast<sint32>(Read32(Rm));
        Rm += 4;
        const sint64 product = a * b;
        if (SR.S) {
            // (the sum saturates at 48 bits)
            const __int128 sum = static_cast<__int128>(static_cast<sint64>(MAC.u64)) + product;
            const sint64 high = 0x00007FFFFFFFFFFFll, low = -0x0000800000000000ll;
            MAC.u64 = static_cast<uint64>(sum > high ? high : sum < low ? low : static_cast<sint64>(sum));
        } else {
            MAC.u64 += static_cast<uint64>(product);
        }
        break;
    }
    case Op::MUL: MAC.L = Rn * Rm; break;
    case Op::MULS: MAC.L = static_cast<uint32>(static_cast<sint32>(static_cast<sint16>(Rn)) * static_cast<sint16>(Rm)); break;
    case Op::MULU: MAC.L = (Rn & 0xFFFF) * (Rm & 0xFFFF); break;
    case Op::DMULS: MAC.u64 = static_cast<uint64>(static_cast<sint64>(static_cast<sint32>(Rn)) * static_cast<sint32>(Rm)); break;
    case Op::DMULU: MAC.u64 = static_cast<uint64>(Rn) * Rm; break;
    case Op::DIV0S: SR.Q = Rn >> 31; SR.M = Rm >> 31; SR.T = SR.Q != SR.M; break;
    case Op::DIV0U: SR.Q = SR.M = SR.T = 0; break;
    case Op::DIV1: {
        // One step of a division: the dividend shifted left with T coming in, the divisor taken off or added
        const bool oldQ = SR.Q;
        bool q = Rn >> 31;
        Rn = (Rn << 1) | SR.T;
        const uint32 before = Rn;
        bool carry;
        if (oldQ == static_cast<bool>(SR.M)) {
            Rn -= Rm;
            carry = Rn > before;
        } else {
            Rn += Rm;
            carry = Rn < before;
        }
        q = (q != carry) != static_cast<bool>(SR.M) ? true : false;
        // (Q is the old top bit, turned over by a carry and by M)
        SR.Q = q;
        SR.T = SR.Q == SR.M;
        break;
    }
    case Op::CMP_EQ_I: SR.T = R0 == static_cast<uint32>(imm); break;
    case Op::CMP_EQ_R: SR.T = Rn == Rm; break;
    case Op::CMP_GE: SR.T = static_cast<sint32>(Rn) >= static_cast<sint32>(Rm); break;
    case Op::CMP_GT: SR.T = static_cast<sint32>(Rn) > static_cast<sint32>(Rm); break;
    case Op::CMP_HI: SR.T = Rn > Rm; break;
    case Op::CMP_HS: SR.T = Rn >= Rm; break;
    case Op::CMP_PL: SR.T = static_cast<sint32>(Rn) > 0; break;
    case Op::CMP_PZ: SR.T = static_cast<sint32>(Rn) >= 0; break;
    case Op::CMP_STR: {
        const uint32 x = Rn ^ Rm;
        SR.T = !(x & 0xFF000000u) || !(x & 0x00FF0000u) || !(x & 0x0000FF00u) || !(x & 0x000000FFu);
        break;
    }
    case Op::TAS: {
        m_locked = true; // (not from the cache)
        const uint8 value = Read8(Rn);
        m_locked = false;
        m_cyclesExecuted++;
        SR.T = value == 0;
        Write8(Rn, value | 0x80);
        break;
    }
    case Op::TST_R: SR.T = (Rn & Rm) == 0; break;
    case Op::TST_I: SR.T = (R0 & d8) == 0; break;
    case Op::TST_M: SR.T = (Read8(GBR + R0) & d8) == 0; break;
    default: break;
    }
}

// Whether an instruction the CPU comes to ahead of the other has to wait for its turn: what is fetched or read from anywhere but its
// cache or its divider, and all that writes, but to its divider
template <int kOp, bool kFetched> inline bool SH2::Waits(Op op, uint32 pc, uint16 opcode, uint32 pcBase) {
    if (kFetched && FetchWaits(pc & ~3u)) {
        return true;
    }
    const uint32 n = R[opcode >> 8 & 15], m = R[opcode >> 4 & 15], d4 = opcode & 15, d8 = opcode & 0xFF;
    (void)n, (void)m, (void)d4, (void)d8, (void)pcBase, (void)op;
    switch (kOp < 0 ? op : static_cast<Op>(kOp)) {
    case Op::MOVB_L: case Op::MOVB_P: return !KeptRead(m);
    case Op::MOVW_L: case Op::MOVW_P: return !KeptRead(m & ~1u);
    case Op::MOVL_L: case Op::MOVL_P: return !KeptRead(m & ~3u);
    case Op::MOVB_L0: return !KeptRead(m + R[0]);
    case Op::MOVW_L0: return !KeptRead((m + R[0]) & ~1u);
    case Op::MOVL_L0: return !KeptRead((m + R[0]) & ~3u);
    case Op::MOVB_L4: return !KeptRead(m + d4);
    case Op::MOVW_L4: return !KeptRead((m + d4 * 2) & ~1u);
    case Op::MOVL_L4: return !KeptRead((m + d4 * 4) & ~3u);
    case Op::MOVB_LG: return !KeptRead(GBR + d8);
    case Op::MOVW_LG: return !KeptRead((GBR + d8 * 2) & ~1u);
    case Op::MOVL_LG: return !KeptRead((GBR + d8 * 4) & ~3u);
    case Op::MOVW_I: return !KeptRead((pcBase + d8 * 2) & ~1u);
    case Op::MOVL_I: return !KeptRead((pcBase & ~3u) + d8 * 4);
    case Op::TST_M: return !KeptRead(GBR + R[0]);
    case Op::LDC_GBR_M: case Op::LDC_VBR_M: case Op::LDS_MACH_M: case Op::LDS_MACL_M: case Op::LDS_PR_M: return !KeptRead(n & ~3u);
    case Op::MOVL_S: return !KeptWrite(n & ~3u);
    case Op::MOVL_S0: return !KeptWrite((n + R[0]) & ~3u);
    case Op::MOVL_S4: return !KeptWrite((n + d4 * 4) & ~3u);
    // (what it multiplies and adds up comes from its cache, or not: the second address is the first's next if they share a register)
    case Op::MACW: return !KeptRead(n & ~1u) || !KeptRead((m + ((opcode >> 8 & 15) == (opcode >> 4 & 15) ? 2 : 0)) & ~1u);
    case Op::MACL: return !KeptRead(n & ~3u) || !KeptRead((m + ((opcode >> 8 & 15) == (opcode >> 4 & 15) ? 4 : 0)) & ~3u);
    // (the multiplier and its registers are its own: they are in the way of a fetch as an access to memory is, but are none)
    case Op::MUL: case Op::MULS: case Op::MULU: case Op::DMULS: case Op::DMULU: case Op::CLRMAC:
    case Op::LDS_MACH_R: case Op::LDS_MACL_R: case Op::STS_MACH_R: case Op::STS_MACL_R: return false;
    case Op::LDC_SR_R: case Op::RTE: case Op::TRAPA: case Op::SLEEP: case Op::Illegal: return true;
    default: return g_opTiming[opcode].memory;
    }
}

} // namespace mare::stv::machine
