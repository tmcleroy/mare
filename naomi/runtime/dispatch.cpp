// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The block dispatcher: translations where there are any (and the RAM still holds what they were made from), the
// interpreter a block at a time where not. runtime/blocks.h says how blocks are cut.
#include "blocks.h"

#include "../machine/sh4.h"
#include "../machine/sh4_ops.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace naomicomp {

namespace {
    BlockEnd g_ends[0x10000];
    bool g_ready = false;
    void BuildEnds() {
        using namespace ops;
        for (uint32 op = 0; op < 0x10000; op++) {
            const OpFn f = SH4::s_ops[op];
            BlockEnd e = BlockEnd::No;
            if (f == BRA || f == BSR || f == BRAF || f == BSRF || f == JMP || f == JSR || f == RTS || f == RTE || f == BT ||
                f == BF || f == BTS || f == BFS) {
                e = BlockEnd::Branch;
            } else if (f == TRAPA || f == ILLEGAL || f == SLEEP || f == LDC_SR || f == LDCL_SR) {
                e = BlockEnd::Barrier;
            }
            g_ends[op] = e;
        }
        g_ready = true;
    }
    bool Delayed(uint16 op) {
        using namespace ops;
        const OpFn f = SH4::s_ops[op];
        return f != BT && f != BF && f != TRAPA && f != ILLEGAL && f != SLEEP && f != LDC_SR && f != LDCL_SR;
    }
} // namespace

BlockEnd EndsBlock(uint16_t opcode) {
    if (!g_ready) [[unlikely]] {
        BuildEnds();
    }
    return g_ends[opcode];
}

bool SH4::RecordBlock(uint32 pc, bool found) {
    const uint32 phys = pc & (kRamSize - 1);
    std::vector<uint32> &versions = m_recordedAt[pc];
    // (the same bytes as a version already recorded: the same block, since where it ends is read from them)
    for (uint32 i : versions) {
        Recorded &r = m_recorded[i];
        if (phys + r.bytes.size() <= kRamSize && std::memcmp(ram + phys, r.bytes.data(), r.bytes.size()) == 0) {
            if (!found) {
                r.found = false; // (found by following, and now run)
            }
            return false;
        }
    }
    // (the block's bytes as they are now, by the shared rule)
    std::vector<uint8> bytes;
    uint32 a = pc;
    for (unsigned n = 0; n < kMaxBlockInstructions; n++) {
        const uint16 op = Fetch(a);
        bytes.push_back(static_cast<uint8>(op));
        bytes.push_back(static_cast<uint8>(op >> 8));
        const BlockEnd end = EndsBlock(op);
        if (end != BlockEnd::No) {
            if (end == BlockEnd::Branch && Delayed(op)) {
                const uint16 slotOp = Fetch(a + 2);
                bytes.push_back(static_cast<uint8>(slotOp));
                bytes.push_back(static_cast<uint8>(slotOp >> 8));
            }
            break;
        }
        a += 2;
    }
    versions.push_back(static_cast<uint32>(m_recorded.size()));
    m_recorded.push_back({pc, found, std::move(bytes)});
    return true;
}

void SH4::FollowBlock(uint32 start, unsigned steps) {
    using namespace ops;
    std::vector<std::pair<uint32, unsigned>> work{{start, steps}};
    while (!work.empty()) {
        const auto [pc, left] = work.back();
        work.pop_back();
        uint32 a = pc;
        uint16 op = 0;
        BlockEnd end = BlockEnd::No;
        for (unsigned n = 0; n < kMaxBlockInstructions; n++, a += 2) {
            op = Fetch(a);
            end = EndsBlock(op);
            if (end != BlockEnd::No) {
                break;
            }
        }
        // Where the CPU can go next from this block's end, as far as the code says (not through a register)
        uint32 next[2];
        int count = 0;
        const OpFn f = SH4::s_ops[op];
        const uint32 near = a + 4 + static_cast<uint32>(static_cast<sint32>(static_cast<sint8>(op & 0xFF)) * 2);
        const uint32 far = a + 4 + static_cast<uint32>((static_cast<sint32>((op & 0xFFF) << 20) >> 20) * 2);
        if (end == BlockEnd::No) {
            next[count++] = a; // (128 instructions: the next block goes on from there)
        } else if (f == BT || f == BF) {
            next[count++] = near;
            next[count++] = a + 2;
        } else if (f == BTS || f == BFS) {
            next[count++] = near;
            next[count++] = a + 4;
        } else if (f == BRA) {
            next[count++] = far;
        } else if (f == BSR) {
            next[count++] = far;
            next[count++] = a + 4; // (where the call returns to)
        } else if (f == BSRF || f == JSR) {
            next[count++] = a + 4;
        } else if (f == TRAPA || f == SLEEP || f == LDC_SR || f == LDCL_SR) {
            next[count++] = a + 2;
        }
        for (int i = 0; i < count; i++) {
            if (IsRam(next[i]) && !(next[i] & 1) && RecordBlock(next[i], true) && left > 1) {
                work.push_back({next[i], left - 1});
            }
        }
    }
}

// The timing of the block at `pc` as RAM holds it now (the interpreter's: the translations have their own)
SH4::BlockTiming &SH4::TimingAt(uint32 pc) {
    auto &versions = m_interpretedTiming[pc];
    const bool inRam = IsRam(pc);
    for (auto &v : versions) {
        bool same = true;
        if (inRam && (pc & (kRamSize - 1)) + v->code.size() <= kRamSize) {
            same = std::memcmp(ram + (pc & (kRamSize - 1)), v->code.data(), v->code.size()) == 0;
        } else {
            for (size_t i = 0; same && i < v->code.size(); i += 2) {
                same = Fetch(pc + static_cast<uint32>(i)) == (v->code[i] | (v->code[i + 1] << 8));
            }
        }
        if (same) {
            return v->timing;
        }
    }
    auto made = std::make_unique<InterpretedTiming>();
    auto add = [&](uint32 a) {
        const uint16 op = Fetch(a);
        made->code.push_back(static_cast<uint8>(op));
        made->code.push_back(static_cast<uint8>(op >> 8));
        return op;
    };
    uint32 a = pc;
    for (unsigned n = 0; n < kMaxBlockInstructions; n++, a += 2) {
        const uint16 op = add(a);
        const BlockEnd end = EndsBlock(op);
        if (end != BlockEnd::No) {
            if (end == BlockEnd::Branch && Delayed(op)) {
                add(a + 2);
            }
            break;
        }
    }
    made->timing.code = made->code.data();
    made->timing.address = pc;
    made->timing.count = static_cast<uint32>(made->code.size() / 2);
    versions.push_back(std::move(made));
    return versions.back()->timing;
}

void SH4::InterpretBlock() {
    if (recording && IsRam(PC)) [[unlikely]] {
        if (RecordBlock(PC, false) && recordStatic) {
            FollowBlock(PC, recordStatic);
        }
    }
    BeginBlock(TimingAt(PC));
    for (unsigned n = 0; n < kMaxBlockInstructions; n++) {
        const uint16 op = Fetch(PC);
        branched = false;
        s_ops[op](*this, op);
        cycles += s_cycles[op];
        if (!branched) {
            PC += 2;
        }
        const BlockEnd end = EndsBlock(op);
        if (end != BlockEnd::No || n + 1 == kMaxBlockInstructions) {
            EndBlock(end == BlockEnd::Branch && branched);
            return;
        }
    }
}

SH4::Translation *SH4::Lookup(uint32 pc) {
    if (!IsRam(pc)) {
        return nullptr;
    }
    const uint32 phys = pc & (kRamSize - 1), page = phys >> 12;
    std::vector<Translation *> &slots = m_pages[page];
    if (slots.empty()) {
        return nullptr;
    }
    // (an address can have more than one translation: code loaded over other code, each version recorded)
    for (Translation *t = slots[(phys & 0xFFF) >> 1]; t; t = t->next) {
        if (t->timing.address != pc) {
            continue;
        }
        const uint32 last = t->lastPage;
        const uint32 lastEpoch = last < kPages ? pageEpoch[last] : 0;
        if (t->epoch != pageEpoch[page] || t->epoch2 != lastEpoch) [[unlikely]] {
            t->epoch = pageEpoch[page];
            t->epoch2 = lastEpoch;
            t->valid = phys + t->block->length <= kRamSize && std::memcmp(ram + phys, t->block->bytes, t->block->length) == 0;
        }
        if (t->valid) [[likely]] {
            return t;
        }
    }
    return nullptr;
}

void SH4::RunBlocks(uint64 stop) {
    blockStop = stop;
    if (mode == Mode::Native) {
        Translation *last = nullptr;
        if (m_idle) {
            m_idle->times = 0; // (what came before this stop is not known to be the same)
        }
        while (cycles < stop && !interruptReady && !sleeping) {
            if (stopPc != 0xFFFFFFFFu) [[unlikely]] {
                if ((PC & 0x1FFFFFFFu) == (stopPc & 0x1FFFFFFFu)) {
                    stopPc = 0xFFFFFFFFu;
                    if (onStopPc) {
                        onStopPc();
                    }
                }
            }
            if (RunNativeCall()) [[unlikely]] {
                continue;
            }
            // (the block after the last one, as it was the last time or two, while its pages are as they were: what Lookup
            // would give, since it is the only translation at its address)
            Translation *t = nullptr;
            if (last) [[likely]] {
                const int k = last->nextPc[0] == PC ? 0 : last->nextPc[1] == PC ? 1 : -1;
                if (k >= 0) {
                    Translation *a = last->after[k];
                    if (a->epoch == pageEpoch[a->page] && a->epoch2 == (a->lastPage < kPages ? pageEpoch[a->lastPage] : 0)) [[likely]] {
                        t = a->valid ? a : nullptr;
                        goto found;
                    }
                }
            }
            if (Translation *q = m_quick[(PC >> 1) & (kQuick - 1)];
                q && q->timing.address == PC && q->epoch == pageEpoch[q->page] && q->epoch2 == (q->lastPage < kPages ? pageEpoch[q->lastPage] : 0)) {
                t = q->valid ? q : nullptr;
            } else {
                t = Lookup(PC);
                if (t && t->alone) {
                    m_quick[(PC >> 1) & (kQuick - 1)] = t;
                }
            }
            if (t && last && t->alone) {
                const uint8 slot = last->nextSlot++ & 1;
                last->nextPc[slot] = PC;
                last->after[slot] = t;
            }
        found:
            if (t) [[likely]] {
                if (t->timing.address == m_idleHead) [[unlikely]] {
                    IdleVisit(stop);
                }
                BeginBlock(t->timing);
                t->run(*this);
                nativeBlocks++;
                last = t;
            } else {
                last = nullptr;
                if (countInterpreted) [[unlikely]] {
                    m_interpretedAt[PC]++;
                }
                InterpretBlock();
                interpretedBlocks++;
            }
        }
        return;
    }
    while (cycles < stop && !interruptReady && !sleeping) {
        if (stopPc != 0xFFFFFFFFu && (PC & 0x1FFFFFFFu) == (stopPc & 0x1FFFFFFFu)) [[unlikely]] {
            stopPc = 0xFFFFFFFFu;
            if (onStopPc) {
                onStopPc();
            }
        }
        if (RunNativeCall()) [[unlikely]] {
            continue;
        }
        if (countInterpreted) [[unlikely]] {
            m_interpretedAt[PC]++;
        }
        InterpretBlock();
        interpretedBlocks++;
    }
}

void SH4::RunOneBlock(bool native) {
    if (native && RunNativeCall()) {
        return;
    }
    if (mode == Mode::Native) {
        if (Translation *t = Lookup(PC)) {
            BeginBlock(t->timing);
            t->block->run(*this);
            nativeBlocks++;
            return;
        }
    }
    InterpretBlock();
    interpretedBlocks++;
}

void SH4::InstallTranslations() {
    size_t count = 0;
    const NativeBlock *blocks = NativeBlocks(count);
    m_translations.assign(count, Translation{});
    std::fill(m_quick.begin(), m_quick.end(), nullptr);
    for (size_t i = 0; i < count; i++) {
        Translation &t = m_translations[i];
        t.block = &blocks[i];
        t.run = blocks[i].run;
        t.timing.code = blocks[i].bytes;
        t.timing.address = blocks[i].address;
        t.timing.count = blocks[i].length / 2;
        const uint32 phys = blocks[i].address & (kRamSize - 1);
        const uint32 first = phys >> 12, last = (phys + blocks[i].length - 1) >> 12;
        for (uint32 p = first; p <= last && p < kPages; p++) {
            codeMark[p] = 1;
        }
        std::vector<Translation *> &slots = m_pages[first];
        if (slots.empty()) {
            slots.assign(2048, nullptr);
        }
        Translation *&head = slots[(phys & 0xFFF) >> 1];
        t.next = head;
        head = &t;
        t.page = first;
        t.lastPage = last;
    }
    for (Translation &t : m_translations) {
        const uint32 phys = t.block->address & (kRamSize - 1);
        unsigned versions = 0;
        for (const Translation *u = m_pages[phys >> 12][(phys & 0xFFF) >> 1]; u; u = u->next) {
            versions += u->block->address == t.block->address;
        }
        t.alone = versions == 1;
    }
}

void SH4::IdleVisit(uint64 stop) {
    static_assert(offsetof(SH4, cycles) - offsetof(SH4, R) == sizeof(IdleSeen::regs), "the registers, one run of words");
    if (!m_idle) {
        m_idle = std::make_unique<IdleSeen>();
    }
    IdleSeen &s = *m_idle;
    const auto regs = reinterpret_cast<const uint32 *>(&R);
    // (the bus and PREF's lines done with by now: their times, the only ones kept as cycles, are then all in the past
    // after a skip as they would be)
    bool quiet = memory.busFree <= cycles && stopPc == 0xFFFFFFFFu && !watching && breakpoints.empty();
    for (const auto &c : memory.coming) {
        quiet = quiet && c.at <= cycles;
    }
    const bool same = quiet && s.times && s.entry == blockEntry && s.interpreted == interpretedBlocks + nativeCallsRun &&
                      s.changes == MemoryTime::changes && s.memory == &memory && std::memcmp(s.regs, regs, sizeof s.regs) == 0;
    if (same) {
        const uint64 delta = cycles - s.cycles;
        if (s.times >= 2 && delta == s.delta && delta) {
            // (round k more times would bring it back here at cycles + k * delta: the last such before the stop)
            const uint64 k = (stop - 1 - cycles) / delta;
            if (k) {
                nativeBlocks += k * (nativeBlocks - s.blocks);
                cycles += k * delta;
                idleLoopsSkipped += k;
            }
            s.times = 0;
            return;
        }
        s.delta = delta;
        s.times++;
    } else {
        s.times = quiet ? 1 : 0;
        if (!quiet) {
            return;
        }
    }
    s.cycles = cycles;
    s.blocks = nativeBlocks;
    s.interpreted = interpretedBlocks + nativeCallsRun;
    s.entry = blockEntry;
    std::memcpy(s.regs, regs, sizeof s.regs);
    s.changes = MemoryTime::changes;
    s.memory = &memory;
}

void SH4::NoteRamWrite(uint32 a, uint32 length) {
    if (!length) {
        return;
    }
    const uint32 first = (a & (kRamSize - 1)) >> 12, last = ((a & (kRamSize - 1)) + length - 1) >> 12;
    for (uint32 p = first; p <= last && p < kPages; p++) {
        ramDirty[p] = 1;
        if (codeMark[p]) {
            ++pageEpoch[p];
        }
    }
}

void SH4::SaveRecording(const char *path) const {
    FILE *out = fopen(path, "w");
    if (!out) {
        return;
    }
    for (const Recorded &r : m_recorded) {
        fprintf(out, "%08X ", r.pc);
        for (uint8 b : r.bytes) {
            fprintf(out, "%02X", b);
        }
        fputs(r.found ? " found\n" : "\n", out);
    }
    fclose(out);
}

void SH4::SaveInterpreted(const char *path) {
    FILE *out = fopen(path, "w");
    if (!out) {
        return;
    }
    std::vector<std::pair<uint64, uint32>> order;
    for (const auto &[pc, n] : m_interpretedAt) {
        order.push_back({n, pc});
    }
    std::sort(order.begin(), order.end(), [](const auto &x, const auto &y) { return x.first != y.first ? x.first > y.first : x.second < y.second; });
    for (const auto &[n, pc] : order) {
        // (stale: a translation of another version of the code there; none: never recorded)
        bool translated = false;
        if (IsRam(pc)) {
            const uint32 phys = pc & (kRamSize - 1);
            const std::vector<Translation *> &slots = m_pages[phys >> 12];
            for (Translation *t = slots.empty() ? nullptr : slots[(phys & 0xFFF) >> 1]; t; t = t->next) {
                translated |= t->block->address == pc;
            }
        }
        fprintf(out, "%08X %llu %s\n", pc, static_cast<unsigned long long>(n), translated ? "stale" : "none");
    }
    fclose(out);
}

} // namespace naomicomp
