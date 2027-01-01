// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "explore.h"

#include <algorithm>

namespace mare {
namespace {
bool Real(uint32_t op) { // an instruction a compiler or a person would have written
    const uint32_t group = op >> 26, rs = op >> 21 & 31, rt = op >> 16 & 31;
    if (group == 0) {
        constexpr uint64_t kKnown = 0xCFF0F0F33DDull; // (by the low six bits)
        const uint32_t what = op & 63, rd = op >> 11 & 31, shift = op >> 6 & 31;
        // (the fields an instruction has no use for are 0: numbers taken for code seldom have them so)
        const bool plain = what < 4 ? rs == 0 : what == 12 || what == 13 ? true : shift == 0 && (what != 8 || (rt | rd) == 0) && (what != 9 || rt == 0) &&
                           ((what != 16 && what != 18) || (rs | rt) == 0) && ((what != 17 && what != 19) || (rt | rd) == 0) && (what < 24 || what > 27 || rd == 0);
        return (kKnown >> what & 1) && plain;
    }
    if (group == 6 || group == 7) {
        return rt == 0;
    }
    if (group == 15) {
        return rs == 0;
    }
    if (group == 1) {
        return rt == 0 || rt == 1 || rt == 16 || rt == 17;
    }
    if (group == 0x10) {
        return rs == 0 || rs == 4 || rs == 16;
    }
    if (group == 0x12) {
        return rs & 16 || rs == 0 || rs == 2 || rs == 4 || rs == 6;
    }
    return group < 0x10 || (group >= 0x20 && group <= 0x26) || (group >= 0x28 && group <= 0x2B) || group == 0x2E || group == 0x32 || group == 0x3A;
}
} // namespace

void R3000Explorer::Ran(uint32_t pc, uint32_t op, const R3000 &cpu) {
    const uint32_t at = pc & 0x1FFFFFFF;
    const bool rom = at >= R3000::kRom && at < R3000::kRomEnd;
    if (!rom && at >= cpu.ramWindow) {
        return;
    }
    if (m_last.empty()) {
        m_last.assign((((cpu.ramMask + 1) >> 2) + ((R3000::kRomEnd - R3000::kRom) >> 2)) * 2, 0);
    }
    uint32_t &last = m_last[(pc >= 0xA0000000 ? m_last.size() / 2 : 0) + (rom ? ((cpu.ramMask + 1) >> 2) + ((at - R3000::kRom) >> 2) : (at & cpu.ramMask) >> 2)];
    if (last == ~op) {
        return;
    }
    last = ~op;
    m_ran.push_back(pc);
    if (!m_seen.count(uint64_t{pc} << 32 | op)) {
        LookFrom(cpu, pc);
    }
}

void R3000Explorer::LookFrom(const R3000 &cpu, uint32_t from) {
    Look(cpu, from, true);
    while (!m_behind.empty()) {
        const uint32_t next = m_behind.back();
        m_behind.pop_back();
        Look(cpu, next, false);
    }
}

void R3000Explorer::Sweep(const R3000 &cpu) {
    auto word = [&](uint32_t pc) { return const_cast<R3000 &>(cpu).ProgramWord(pc); };
    auto inRam = [&](uint32_t pc) { return (pc & 0x1FFFFFFF) <= cpu.ramMask; };
    std::unordered_set<uint32_t> stands;
    auto look = [&](const Batch &b) {
        if (std::all_of(b.code.begin(), b.code.end(), [&](const auto &c) { return !inRam(c.first) || word(c.first) == c.second; })) {
            for (const auto &c : b.code) {
                stands.insert(c.first);
            }
        }
    };
    for (const Batch &b : m_batches) {
        look(b);
    }
    const std::vector<uint32_t> ran = std::move(m_ran);
    m_ran.clear();
    for (const uint32_t pc : ran) {
        if (inRam(pc) && !stands.count(pc) && m_seen.count(uint64_t{pc} << 32 | word(pc))) {
            const size_t from = m_batches.size();
            LookFrom(cpu, pc);
            for (size_t i = from; i < m_batches.size(); i++) {
                look(m_batches[i]);
            }
            stands.insert(pc);
        }
    }
    std::fill(m_last.begin(), m_last.end(), 0);
}

void R3000Explorer::Look(const R3000 &cpu, uint32_t first, bool sure) {
    struct Way {
        uint32_t pc;
        bool call;
    };
    std::vector<Way> open{{first, false}};
    std::unordered_set<uint32_t> here;
    std::vector<std::pair<uint32_t, uint32_t>> code;
    std::vector<uint32_t> behind; // the ends of routines
    auto word = [&](uint32_t pc) { return const_cast<R3000 &>(cpu).ProgramWord(pc); };
    auto there = [&](uint32_t pc) {
        const uint32_t at = pc & 0x1FFFFFFF;
        return !(pc & 3) && (at <= cpu.ramMask || (at >= R3000::kRom && at < R3000::kRomEnd));
    };
    auto seen = [&](uint32_t pc) { return m_seen.count(uint64_t{pc} << 32 | word(pc)) != 0; };
    auto add = [&](uint32_t pc) {
        const uint32_t op = word(pc);
        if (!here.insert(pc).second) {
            return false;
        }
        code.push_back({pc, op});
        return true;
    };
    // Along each way in turn; one that comes to what is no instruction was none, from where it left the last
    while (!open.empty() && code.size() < 100000) {
        uint32_t pc = open.back().pc;
        const bool call = open.back().call;
        open.pop_back();
        if (call && there(pc) && seen(pc)) {
            continue;
        }
        const size_t from = code.size(), ways = open.size(), ends = behind.size();
        size_t certain = 0; // (what runs without fail once `first` does)
        bool good = true, straight = from == 0;
        for (int blank = 0;; pc += 4) {
            if (!there(pc) || here.count(pc)) {
                good = there(pc);
                break;
            }
            const uint32_t op = word(pc);
            const bool known = seen(pc); // (gone along all the same: a routine is translated as it stands, and one word of it may be new)
            blank = op ? 0 : blank + 1;
            if (!Real(op) || blank > 8) { // (memory nothing has been loaded to yet is all nops)
                good = false;
                break;
            }
            add(pc);
            certain += straight;
            const uint32_t group = op >> 26;
            const bool branch = group == 1 || (group >= 4 && group <= 7), jump = group == 2 || group == 3, reg = group == 0 && (op & 0x3E) == 8;
            if (!branch && !jump && !reg) {
                continue;
            }
            if (!Real(word(pc + 4))) {
                good = false;
                break;
            }
            add(pc + 4);
            certain += straight;
            straight = false;
            if (branch) {
                open.push_back({pc + 4 + (static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(op))) << 2), group == 1 && (op >> 20 & 1)});
            } else if (group == 2 || (jump && !known)) {
                open.push_back({(pc & 0xF0000000) | (op & 0x3FFFFFF) << 2, group == 3});
            }
            const bool always = group == 2 || (reg && (op & 1) == 0) || (group == 4 && !(op >> 16 & 0x3FF));
            if (always) {
                behind.push_back(pc + 8);
                break;
            }
            pc += 4;
        }
        if (!good) {
            if (!sure) {
                return;
            }
            code.resize(from + (from == 0 ? certain : 0));
            open.resize(ways);
            behind.resize(ends);
        }
    }
    if (code.empty()) {
        return;
    }
    // And the routine's part before it, if that has been seen (up to the return of the one before)
    for (uint32_t pc = first - 4, n = 0; n < 2048 && there(pc) && seen(pc) && word(pc - 4) != 0x03E00008; pc -= 4, n++) {
        add(pc);
    }
    for (const auto &[pc, op] : code) {
        m_seen.insert(uint64_t{pc} << 32 | op);
    }
    m_batches.push_back({sure, std::move(code)});
    // Behind a routine's end there is often another, which something not run yet calls
    for (uint32_t pc : behind) {
        for (int n = 0; n < 4 && there(pc) && word(pc) == 0; n++) {
            pc += 4;
        }
        if (there(pc) && word(pc) && !m_seen.count(uint64_t{pc} << 32 | word(pc))) {
            m_behind.push_back(pc);
        }
    }
}

bool R3000Explorer::Write(const char *path) const {
    FILE *f = fopen(path, "w");
    if (!f) {
        return false;
    }
    for (const Batch &b : m_batches) {
        auto code = b.code;
        std::sort(code.begin(), code.end());
        fputc(b.sure ? 'R' : 'G', f);
        for (size_t i = 0; i < code.size(); i++) {
            fprintf(f, i && code[i].first == code[i - 1].first + 4 ? ",%x" : " %x:%x", i && code[i].first == code[i - 1].first + 4 ? code[i].second : code[i].first, code[i].second);
        }
        fputc('\n', f);
    }
    return fclose(f) == 0;
}

} // namespace mare
