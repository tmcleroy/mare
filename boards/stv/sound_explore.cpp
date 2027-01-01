// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "sound_explore.h"

namespace mare::stv::sound {
namespace {
// The words behind an opcode
uint32_t Operand(uint32_t mode, uint32_t reg, bool isLong) {
    return mode < 5 ? 0 : mode < 7 ? 1 : reg == 1 ? 2 : reg == 4 ? (isLong ? 2 : 1) : 1;
}
uint32_t More(uint32_t op) {
    const uint32_t mode = op >> 3 & 7, reg = op & 7, reg2 = op >> 9 & 7, size = op >> 6 & 3;
    const auto operand = [&](bool isLong) { return Operand(mode, reg, isLong); };
    switch (op >> 12) {
    case 0x0:
        if (op & 0x0100) {
            return mode == 1 ? 1 : operand(false);
        }
        if (reg2 != 4 && (op & 0x3F) == 0x3C && size < 2) {
            return 1;
        }
        return reg2 == 4 ? 1 + operand(false) : (size == 2 ? 2 : 1) + operand(size == 2);
    case 0x1: case 0x2: case 0x3: return operand(op >> 12 == 2) + Operand(op >> 6 & 7, reg2, op >> 12 == 2);
    case 0x4:
        if (op == 0x4E72 || (op & 0xFFF8) == 0x4E50) {
            return 1;
        }
        if ((op >= 0x4E40 && op < 0x4E80) || (op & 0xFFF8) == 0x4840 || ((op & 0xFE38) == 0x4800 && (op & 0x80))) {
            return 0; // (SWAP, EXT, and those with no operand)
        }
        if ((op & 0xFB80) == 0x4880) {
            return 1 + operand(false); // MOVEM
        }
        return operand(size == 2 && (op & 0xFF80) != 0x4E80);
    case 0x5: return size == 3 && mode == 1 ? 1 : operand(false);
    case 0x6: return (op & 0xFF) == 0;
    case 0x7: return 0;
    case 0x8: case 0xC: return size == 3 ? operand(false) : (op & 0x0100) && mode < 2 ? 0 : operand(size == 2);
    case 0x9: case 0xB: case 0xD: return size == 3 ? operand(op & 0x0100) : (op & 0x0100) && mode < 2 ? 0 : operand(size == 2);
    case 0xE: return size == 3 ? operand(false) : 0;
    default: return 0;
    }
}
} // namespace

void SoundExplorer::Ran(uint32_t at, uint16_t op, const M68K &cpu) {
    if (const auto known = m_last.find(at); at >= 0x80000 || (known != m_last.end() && known->second[0] == op)) {
        for (size_t n = 1; at < 0x80000 && n < known->second.size(); n++) {
            if (known->second[n] != Word(at + static_cast<uint32_t>(n) * 2)) {
                m_live.insert(static_cast<uint64_t>(at) << 16 | op); // (the driver wrote over the words behind it)
                break;
            }
        }
        return;
    }
    const bool leads = op >> 12 == 6 || (op & 0xF0F8) == 0x50C8 || (op >= 0x4E40 && op < 0x4F00);
    if (!leads && cpu.pc != at + 2 + More(op) * 2) {
        fprintf(stderr, "sound CPU: %04X at %05X: how long it is was worked out wrong (PC %05X)\n", op, at, cpu.pc);
    }
    std::vector<uint32_t> open{at};
    std::vector<std::pair<uint32_t, Instruction>> batch;
    while (!open.empty()) {
        uint32_t pc = open.back();
        open.pop_back();
        while (!(pc & 1) && pc < 0x7FFF0) {
            const uint16_t w = Word(pc);
            Instruction words{w};
            for (uint32_t n = More(w); n; n--) {
                words.push_back(Word(pc + static_cast<uint32_t>(words.size()) * 2));
            }
            if (Instruction &last = m_last[pc]; last == words || w >> 12 == 0xA || w >> 12 == 0xF) {
                break;
            } else {
                last = words;
            }
            const uint32_t next = pc + static_cast<uint32_t>(words.size()) * 2;
            batch.push_back({pc, words});
            const auto near = [&](size_t n) { return pc + 2 + static_cast<uint32_t>(static_cast<int16_t>(words[n])); };
            bool ends = false;
            if (w >> 12 == 6) {
                open.push_back((w & 0xFF) ? pc + 2 + static_cast<uint32_t>(static_cast<int8_t>(w)) : near(1));
                ends = (w & 0xFF00) == 0x6000;
            } else if ((w & 0xF0F8) == 0x50C8) {
                open.push_back(near(1));
            } else if ((w & 0xFF80) == 0x4E80) { // JSR, JMP: to an address it names
                if ((w & 0x3F) == 0x38) {
                    open.push_back(static_cast<uint32_t>(static_cast<int16_t>(words[1])) & 0xFFFFFF);
                } else if ((w & 0x3F) == 0x39) {
                    open.push_back((static_cast<uint32_t>(words[1]) << 16 | words[2]) & 0xFFFFFF);
                } else if ((w & 0x3F) == 0x3A) {
                    open.push_back(near(1));
                }
                ends = w & 0x40;
            } else {
                ends = w == 0x4E75 || w == 0x4E73 || w == 0x4E77;
            }
            if (ends) {
                break;
            }
            pc = next;
        }
    }
    m_found += batch.size();
    m_batches.push_back(std::move(batch));
}

bool SoundExplorer::Write(const char *path) const {
    FILE *f = fopen(path, "w");
    if (!f) {
        return false;
    }
    for (const auto &batch : m_batches) {
        for (const auto &[at, words] : batch) {
            fprintf(f, "%x:", at);
            for (size_t i = 0; i < words.size(); i++) {
                fprintf(f, i ? ",%x" : "%x", words[i]);
            }
            fputc(' ', f);
        }
        fputc('\n', f);
    }
    for (const uint64_t live : m_live) {
        fprintf(f, "? %x:%x\n", static_cast<uint32_t>(live >> 16), static_cast<uint32_t>(live & 0xFFFF));
    }
    return fclose(f) == 0;
}

} // namespace mare::stv::sound
