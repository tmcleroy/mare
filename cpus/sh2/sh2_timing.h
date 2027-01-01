// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
// What each SH-2 instruction needs of the pipeline (docs/ST-V-TIMING.md)
#pragma once

#include "sh2_ops.h"

namespace mare::stv::machine {

// What an instruction needs of the pipeline, by its kind (memory, cache and bus come on top: Bus timing below)
struct OpTiming {
    uint8_t cycles = 1;      // the cycles it is issued for (a branch: when it is not taken)
    uint8_t taken = 0;       // a conditional branch: more cycles when it is
    uint8_t product = 0;     // it starts the multiplier, which is busy this long
    bool usesProduct = false, memory = false, loads = false;
    bool jump = false;     // it always leads elsewhere, behind its delay slot
    uint16_t reads = 0;      // the registers it reads (bits)
};
inline OpTiming TimingOf(Op op, uint32_t opcode) {
    OpTiming t;
    const uint16_t n = static_cast<uint16_t>(1u << ((opcode >> 8) & 15)), m = static_cast<uint16_t>(1u << ((opcode >> 4) & 15)), r0 = 1;
    switch (op) {
    case Op::MOV_R: case Op::EXTUB: case Op::EXTUW: case Op::EXTSB: case Op::EXTSW: case Op::SWAPB: case Op::SWAPW:
    case Op::NEG: case Op::NEGC: case Op::NOT: t.reads = m; break;
    case Op::MOVB_L: case Op::MOVW_L: case Op::MOVL_L: case Op::MOVB_P: case Op::MOVW_P: case Op::MOVL_P: case Op::MOVB_L4:
    case Op::MOVW_L4: case Op::MOVL_L4: t.reads = m; t.memory = t.loads = true; break;
    case Op::MOVB_L0: case Op::MOVW_L0: case Op::MOVL_L0: t.reads = m | r0; t.memory = t.loads = true; break;
    case Op::MOVB_LG: case Op::MOVW_LG: case Op::MOVL_LG: case Op::MOVW_I: case Op::MOVL_I: t.memory = t.loads = true; break;
    case Op::MOVB_M: case Op::MOVW_M: case Op::MOVL_M: case Op::MOVB_S: case Op::MOVW_S: case Op::MOVL_S: case Op::MOVL_S4:
        t.reads = n | m; t.memory = true; break;
    case Op::MOVB_S0: case Op::MOVW_S0: case Op::MOVL_S0: t.reads = n | m | r0; t.memory = true; break;
    case Op::MOVB_S4: case Op::MOVW_S4: t.reads = m | r0; t.memory = true; break;
    case Op::MOVB_SG: case Op::MOVW_SG: case Op::MOVL_SG: t.reads = r0; t.memory = true; break;
    case Op::LDC_GBR_R: case Op::LDC_SR_R: case Op::LDC_VBR_R: case Op::LDS_PR_R: case Op::ADD_I: case Op::ROTCL: case Op::ROTCR:
    case Op::ROTL: case Op::ROTR: case Op::SHAL: case Op::SHAR: case Op::SHLL: case Op::SHLL2: case Op::SHLL8: case Op::SHLL16:
    case Op::SHLR: case Op::SHLR2: case Op::SHLR8: case Op::SHLR16: case Op::DT: case Op::CMP_PL: case Op::CMP_PZ: t.reads = n; break;
    case Op::LDS_MACH_R: case Op::LDS_MACL_R: t.reads = n; t.usesProduct = t.memory = true; break;
    case Op::STS_MACH_R: case Op::STS_MACL_R: case Op::CLRMAC: t.usesProduct = t.memory = true; break;
    case Op::LDC_GBR_M: case Op::LDC_SR_M: case Op::LDC_VBR_M: t.cycles = 3; t.reads = n; t.memory = true; break;
    case Op::LDS_MACH_M: case Op::LDS_MACL_M: t.reads = n; t.memory = t.usesProduct = true; break;
    case Op::LDS_PR_M: case Op::STS_PR_M: t.reads = n; t.memory = true; break;
    case Op::STC_GBR_M: case Op::STC_SR_M: case Op::STC_VBR_M: t.cycles = 2; t.reads = n; t.memory = true; break;
    case Op::STS_MACH_M: case Op::STS_MACL_M: t.reads = n; t.memory = t.usesProduct = true; break;
    case Op::AND_I: case Op::OR_I: case Op::XOR_I: case Op::TST_I: case Op::CMP_EQ_I: t.reads = r0; break;
    case Op::AND_M: case Op::OR_M: case Op::XOR_M: case Op::TST_M: t.cycles = 3; t.reads = r0; t.memory = true; break;
    case Op::MACW: t.cycles = 2; t.product = 2; t.memory = true; t.reads = n | m; break;
    case Op::MACL: t.cycles = 2; t.product = 4; t.memory = true; t.reads = n | m; break;
    case Op::MUL: case Op::DMULS: case Op::DMULU: t.cycles = 2; t.product = 4; t.memory = true; t.reads = n | m; break;
    case Op::MULS: case Op::MULU: t.product = 1; t.memory = true; t.reads = n | m; break;
    case Op::TAS: t.cycles = 4; t.reads = n; t.memory = true; break;
    case Op::BT: case Op::BF: t.taken = 2; break;
    case Op::BTS: case Op::BFS: t.taken = 1; break;
    case Op::BRA: case Op::BSR: case Op::RTS: t.cycles = 2; break;
    case Op::BRAF: case Op::BSRF: case Op::JMP: case Op::JSR: t.cycles = 2; t.reads = n; break;
    case Op::RTE: t.cycles = 4; t.memory = true; break;
    case Op::TRAPA: t.cycles = 8; break;
    case Op::SLEEP: t.cycles = 3; break;
    case Op::NOP: case Op::MOV_I: case Op::MOVA: case Op::MOVT: case Op::CLRT: case Op::SETT: case Op::STC_GBR_R: case Op::STC_SR_R:
    case Op::STC_VBR_R: case Op::STS_PR_R: case Op::DIV0U: case Op::Illegal: break;
    default: t.reads = n | m; break; // (two registers, one cycle)
    }
    return t;
}

// The register a load from memory goes to: R0 for the short forms, else the one named
inline uint16_t LoadTarget(uint32_t opcode) {
    const uint32_t top = opcode >> 12;
    return static_cast<uint16_t>(top == 8 || top == 12 ? 1u : 1u << ((opcode >> 8) & 15));
}

inline bool IsJump(Op op) {
    return op == Op::BRA || op == Op::BSR || op == Op::BRAF || op == Op::BSRF || op == Op::JMP || op == Op::JSR || op == Op::RTS || op == Op::RTE;
}
// ... by opcode, with the kind of each
extern Op g_opKinds[0x10000];
extern OpTiming g_opTiming[0x10000];

} // namespace mare::stv::machine
