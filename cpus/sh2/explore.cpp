// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "explore.h"

#include "sh2_timing.h"

#include <algorithm>

namespace mare::stv::machine {
namespace {
bool Program(uint32 pc) { // (where a program can be: the BIOS, work RAM, the cartridge)
    const uint32 a = pc & 0x07FFFFFF;
    return pc < 0x40000000 && !(pc & 1) && (a < 0x80000 || a >> 20 == 2 || a >= 0x06000000 || (a >= 0x02000000 && a < 0x04FFFFF0));
}
bool Conditional(Op op) { return op == Op::BT || op == Op::BF || op == Op::BTS || op == Op::BFS; }
uint64 Key(uint32 pc, uint16 op) { return uint64{pc} << 16 | op; }
} // namespace

void SH2Explorer::Ran(const SH2 &cpu, uint16 op) {
    const uint32 pc = cpu.PC, a = pc & 0x07FFFFFF;
    if (!Program(pc)) {
        return;
    }
    if (a < 0x02000000 || a >= 0x06000000) {
        if (m_last.empty()) {
            m_last.assign(0x180000, 0);
        }
        uint32 &last = m_last[(a >= 0x06000000 ? 0 : a >> 20 == 2 ? 0x80000 : 0x100000) + ((a & 0xFFFFF) >> 1)];
        if (last == op + 1u + (pc >> 29 << 16)) {
            return;
        }
        last = op + 1u + (pc >> 29 << 16);
    }
    if (!m_seen.count(Key(pc, op))) {
        Look(cpu, pc, true);
        while (!m_behind.empty()) {
            const uint32 next = m_behind.back();
            m_behind.pop_back();
            Look(cpu, next, false);
        }
    }
}

void SH2Explorer::Look(const SH2 &cpu, uint32 first, bool sure) {
    std::vector<uint32> open{first}, behind; // (`behind`: the ends of routines, and what they call by an address from memory)
    std::unordered_set<uint32> here, data;   // (`data`: the constants among the code)
    std::vector<std::pair<uint32, uint16>> code;
    bool sane = true;
    const auto word = [&](uint32 pc) { return cpu.Peek16(pc); };
    const auto add = [&](uint32 pc) {
        if (here.insert(pc).second) {
            code.push_back({pc, word(pc)});
        }
    };
    while (!open.empty() && (sane || sure)) {
        uint32 pc = open.back();
        open.pop_back();
        uint32 constant[16] = {}; // (what the registers were last loaded with, from among the code)
        for (;; pc += 2) {
            if (!Program(pc)) {
                sane = false;
                break;
            }
            const uint16 op = word(pc);
            if (here.count(pc) || m_seen.count(Key(pc, op))) {
                break;
            }
            const Op kind = g_opKinds[op];
            if (kind == Op::Illegal) {
                sane = false;
                break;
            }
            add(pc);
            const uint32 n = op >> 8 & 15;
            if (kind == Op::MOVL_I) {
                const uint32 at = (pc + 4 & ~3u) + (op & 0xFF) * 4;
                if (Program(at)) {
                    data.insert(at), data.insert(at + 2);
                    constant[n] = static_cast<uint32>(word(at)) << 16 | word(at + 2);
                }
            } else if (kind == Op::MOVW_I) {
                data.insert(pc + 4 + (op & 0xFF) * 2);
            }
            const bool jump = IsJump(kind), conditional = Conditional(kind);
            if (!jump && !conditional) {
                continue;
            }
            if (conditional) {
                open.push_back(pc + 4 + static_cast<uint32>(static_cast<sint8>(op) * 2));
            } else if (kind == Op::BRA || kind == Op::BSR) {
                open.push_back(pc + 4 + static_cast<uint32>((static_cast<sint32>(static_cast<uint32>(op) << 20) >> 20) * 2));
            } else if ((kind == Op::JSR || kind == Op::JMP) && constant[n]) {
                behind.push_back(constant[n]);
            }
            if (!jump) {
                continue;
            }
            if (!Program(pc + 2) || g_opKinds[word(pc + 2)] == Op::Illegal) {
                sane = false;
                break;
            }
            add(pc + 2);
            if (kind != Op::BSR && kind != Op::JSR && kind != Op::BSRF) {
                behind.push_back(pc + 4);
                break;
            }
            pc += 2;
        }
        if (code.size() > 200000) {
            sane = false;
            break;
        }
    }
    if ((!sane && !sure) || code.empty()) {
        return;
    }
    for (const auto &[pc, op] : code) {
        m_seen.insert(Key(pc, op));
    }
    m_batches.push_back({sure, std::move(code)});
    // Behind a routine's end, and its constants, there is often another, which something not run yet calls
    for (uint32 pc : behind) {
        for (int n = 0; n < 512 && Program(pc) && (data.count(pc) || word(pc) == 0 || word(pc) == 9); n++) {
            pc += 2;
        }
        if (Program(pc) && !m_seen.count(Key(pc, word(pc)))) {
            m_behind.push_back(pc);
        }
    }
}

bool SH2Explorer::Write(const char *path) const {
    FILE *f = fopen(path, "w");
    if (!f) {
        return false;
    }
    for (const Batch &b : m_batches) {
        auto code = b.code;
        std::sort(code.begin(), code.end());
        fputc(b.sure ? 'R' : 'G', f);
        for (size_t i = 0; i < code.size(); i++) {
            if (i && code[i].first == code[i - 1].first + 2) {
                fprintf(f, ",%x", code[i].second);
            } else {
                fprintf(f, " %x:%x", code[i].first, code[i].second);
            }
        }
        fputc('\n', f);
    }
    return fclose(f) == 0;
}

bool SH2Explorer::WriteOpcodes(const char *path) {
    static constexpr const char *kNames[] = {
        "NOP", "SLEEP", "MOV_R", "MOVB_L", "MOVW_L", "MOVL_L", "MOVB_L0", "MOVW_L0", "MOVL_L0", "MOVB_L4", "MOVW_L4", "MOVL_L4", "MOVB_LG",
        "MOVW_LG", "MOVL_LG", "MOVB_M", "MOVW_M", "MOVL_M", "MOVB_P", "MOVW_P", "MOVL_P", "MOVB_S", "MOVW_S", "MOVL_S", "MOVB_S0", "MOVW_S0",
        "MOVL_S0", "MOVB_S4", "MOVW_S4", "MOVL_S4", "MOVB_SG", "MOVW_SG", "MOVL_SG", "MOV_I", "MOVW_I", "MOVL_I", "MOVA", "MOVT", "CLRT", "SETT",
        "EXTUB", "EXTUW", "EXTSB", "EXTSW", "SWAPB", "SWAPW", "XTRCT", "LDC_GBR_R", "LDC_SR_R", "LDC_VBR_R", "LDS_MACH_R", "LDS_MACL_R",
        "LDS_PR_R", "STC_GBR_R", "STC_SR_R", "STC_VBR_R", "STS_MACH_R", "STS_MACL_R", "STS_PR_R", "LDC_GBR_M", "LDC_SR_M", "LDC_VBR_M",
        "LDS_MACH_M", "LDS_MACL_M", "LDS_PR_M", "STC_GBR_M", "STC_SR_M", "STC_VBR_M", "STS_MACH_M", "STS_MACL_M", "STS_PR_M", "ADD", "ADD_I",
        "ADDC", "ADDV", "AND_R", "AND_I", "AND_M", "NEG", "NEGC", "NOT", "OR_R", "OR_I", "OR_M", "ROTCL", "ROTCR", "ROTL", "ROTR", "SHAL", "SHAR", "SHLL",
        "SHLL2", "SHLL8", "SHLL16", "SHLR", "SHLR2", "SHLR8", "SHLR16", "SUB", "SUBC", "SUBV", "XOR_R", "XOR_I", "XOR_M", "DT", "CLRMAC", "MACW", "MACL",
        "MUL", "MULS", "MULU", "DMULS", "DMULU", "DIV0S", "DIV0U", "DIV1", "CMP_EQ_I", "CMP_EQ_R", "CMP_GE", "CMP_GT", "CMP_HI", "CMP_HS", "CMP_PL",
        "CMP_PZ", "CMP_STR", "TAS", "TST_R", "TST_I", "TST_M", "BF", "BFS", "BT", "BTS", "BRA", "BRAF", "BSR", "BSRF", "JMP", "JSR", "TRAPA", "RTE", "RTS",
        "Illegal"};
    static_assert(std::size(kNames) == static_cast<size_t>(Op::Illegal) + 1);
    FILE *f = fopen(path, "w");
    if (!f) {
        return false;
    }
    for (uint32 op = 0; op < 0x10000; op++) {
        const OpTiming &t = g_opTiming[op];
        fprintf(f, "%x %s %d %d %d %d %d %d\n", op, kNames[static_cast<size_t>(g_opKinds[op])], t.cycles, t.taken, t.product, t.usesProduct | t.memory << 1 | t.loads << 2, t.reads, t.loads ? LoadTarget(op) : 0);
    }
    return fclose(f) == 0;
}

} // namespace mare::stv::machine
