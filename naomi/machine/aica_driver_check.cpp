// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "aica_driver_check.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace naomicomp {

namespace {
    uint64_t Key(uint32_t address, unsigned size) {
        return (static_cast<uint64_t>(address) << 3) | size;
    }
    bool Register(uint32_t address) {
        return address >= 0x800000u;
    }
} // namespace

AicaDriverCheck::AicaDriverCheck(const AicaDriver::Version &version, std::vector<uint8_t> &soundRam, Arm7 &arm, bool fromReset)
    : m_version(version)
    , m_ram(soundRam)
    , m_arm(arm)
    , m_driver(std::make_unique<AicaDriver>(version, *this)) {
    m_driver->nestedFiq = Nested;
    m_driver->waitsInPlace = true;
    m_driver->nestedFiqContext = this;
    hooks.assign(0x4000, 0);
    for (unsigned t = 0; t < m_driver->TaskCount(); t++) {
        hooks[m_driver->TaskCall(t) >> 2] = 1;
    }
    hooks[m_driver->FiqReturn() >> 2] = 1;
    if (const char *limit = getenv("NAOMICOMP_SOUND_SHADOW_LIMIT")) {
        m_limit = static_cast<unsigned>(strtoul(limit, nullptr, 0));
    }
    if (fromReset) {
        Begin(m_main, kReset); // (the ARM starts from its reset vector now)
    } else if (m_arm.InFiq()) {
        m_fiqDepth = 1; // (in its interrupt: checked from the next)
    }
}

void AicaDriverCheck::Pause() {
    m_main.open = false;
    m_fiq.open = false;
    m_fiqDepth = 0;
    m_journal.clear();
}

AicaDriverCheck::~AicaDriverCheck() {
    Report(0);
    if (getenv("NAOMICOMP_SOUND_SHADOW_COSTS")) {
        for (const auto &[name, cost] : m_costs) {
            fprintf(stderr, "sound shadow cost: %-10s %10llu pieces, %8.1f cycles each, %6.2f commands each\n", name.c_str(),
                    static_cast<unsigned long long>(cost.count), static_cast<double>(cost.cycles) / static_cast<double>(cost.count),
                    static_cast<double>(cost.commands) / static_cast<double>(cost.count));
        }
    }
}

std::string AicaDriverCheck::Name(int kind) const {
    if (kind == kReset) {
        return "reset";
    }
    if (kind == kFiq) {
        return "fiq";
    }
    char text[32];
    snprintf(text, sizeof(text), "task %d", kind);
    return text;
}

void AicaDriverCheck::Report(uint64_t samples) {
    if (samples && samples < m_reportAt) {
        return;
    }
    m_reportAt = samples + 10 * 44100;
    fprintf(stderr, "sound shadow: %llu pieces of work compared (%llu register writes), %llu differed",
            static_cast<unsigned long long>(m_pieces), static_cast<unsigned long long>(m_registerWrites),
            static_cast<unsigned long long>(m_differ));
    for (const auto &[name, count] : m_differBy) {
        fprintf(stderr, "; %s %llu", name.c_str(), static_cast<unsigned long long>(count));
    }
    fprintf(stderr, "; %llu left to the ARM", static_cast<unsigned long long>(m_left));
    fprintf(stderr, "\n");
}

bool AicaDriverCheck::Stack(uint32_t address) const {
    return address >= m_driver->StackLow() && address < m_driver->StackHigh();
}

void AicaDriverCheck::Begin(Piece &piece, int kind) {
    piece.started = m_arm.cycles;
    piece.inFiq = 0;
    piece.open = true;
    piece.kind = kind;
    piece.journalStart = m_journal.size();
    piece.reads.clear();
    piece.lastRead.clear();
    piece.writes.clear();
    piece.nested = 0;
    piece.fiqWrote.clear();
}

// ---- The ARM ----

void AicaDriverCheck::ArmRead(uint32_t address, uint32_t value, unsigned size) {
    if (address >= 0x10000u && !Register(address)) {
        return; // (the banks: read where they are)
    }
    Piece &piece = m_arm.InFiq() ? m_fiq : m_main;
    if (!piece.open) {
        return;
    }
    const uint64_t key = Key(address, size);
    piece.reads[key].push_back(value);
}

void AicaDriverCheck::ArmWrite(uint32_t address, uint32_t value, unsigned size) {
    // (NAOMICOMP_SOUND_SHADOW_WATCH=address: who writes it)
    static const uint32_t watch = getenv("NAOMICOMP_SOUND_SHADOW_WATCH") ? static_cast<uint32_t>(strtoul(getenv("NAOMICOMP_SOUND_SHADOW_WATCH"), nullptr, 16)) : 0;
    if (watch && address <= watch && watch < address + size) {
        fprintf(stderr, "arm writes %06X = %X/%u at %08X (lr %08X, fiq %d, cycle %llu = window %llu + %llu)\n", address, value, size, m_arm.r[15] - 4, m_arm.r[14], m_arm.InFiq(), (unsigned long long)m_arm.cycles, (unsigned long long)(m_arm.cycles / 64), (unsigned long long)(m_arm.cycles % 64));
    }
    if (address < 0x10000u) {
        for (unsigned i = 0; i < size; i++) {
            m_journal.push_back({address + i, m_ram[address + i]});
            if (m_arm.InFiq() && m_main.open) {
                m_main.fiqWrote[address + i] = true;
            }
        }
    }
    Piece &piece = m_arm.InFiq() ? m_fiq : m_main;
    if (piece.open) {
        piece.writes.push_back({address, value, static_cast<uint8_t>(size)});
    }
}

void AicaDriverCheck::ArmFiq() {
    if (m_fiqDepth++ == 0) {
        Begin(m_fiq, kFiq);
    } else {
        m_fiq.nested++;
    }
}

void AicaDriverCheck::ArmHook(uint32_t pc) {
    if (m_arm.InFiq()) {
        if (pc == m_driver->FiqReturn() && m_fiqDepth && --m_fiqDepth == 0 && m_fiq.open) {
            if (m_main.open) {
                m_main.inFiq += m_arm.cycles - m_fiq.started;
            }
            Finish(m_fiq);
        }
        return;
    }
    const unsigned count = m_driver->TaskCount();
    for (unsigned t = 0; t < count; t++) {
        if (pc == m_driver->TaskCall(t)) {
            if (m_main.open) {
                Finish(m_main);
            }
            Begin(m_main, static_cast<int>(t));
            return;
        }
    }
}

// ---- The C++, doing what the ARM just did ----

bool AicaDriverCheck::Nested(void *self) {
    AicaDriverCheck &c = *static_cast<AicaDriverCheck *>(self);
    if (!c.m_replay || c.m_nestedUsed >= c.m_replay->nested) {
        return false;
    }
    c.m_nestedUsed++;
    return true;
}

uint8_t AicaDriverCheck::Before(uint32_t address) const {
    if (const auto it = m_before.find(address); it != m_before.end()) {
        return it->second;
    }
    return m_ram[address];
}

// What the ARM read here (in turn), or `otherwise`
uint32_t AicaDriverCheck::Replayed(uint32_t address, unsigned size, uint32_t otherwise) {
    if (!m_replay) {
        return otherwise;
    }
    const uint64_t key = Key(address, size);
    const auto it = m_replay->reads.find(key);
    if (it == m_replay->reads.end()) {
        return otherwise;
    }
    if (it->second.empty()) {
        return m_replay->lastRead[key];
    }
    const uint32_t v = it->second.front();
    it->second.pop_front();
    m_replay->lastRead[key] = v;
    return v;
}

// (memory an interrupt changed while the ARM did this piece: what the ARM read there, whatever the C++ wrote)
bool AicaDriverCheck::InterruptWrote(uint32_t address, unsigned size) const {
    if (!m_replay || m_replay->fiqWrote.empty()) {
        return false;
    }
    for (unsigned i = 0; i < size; i++) {
        if (m_replay->fiqWrote.count(address + i)) {
            return m_replay->reads.count(Key(address, size)) != 0;
        }
    }
    return false;
}

uint32_t AicaDriverCheck::Read32(uint32_t address) {
    address &= 0x00FFFFFCu;
    if (Register(address)) {
        return Replayed(address, 4, 0);
    }
    if (address >= 0x10000u) {
        uint32_t v;
        memcpy(&v, &m_ram[address & 0x7FFFFC], 4);
        return v;
    }
    if (InterruptWrote(address, 4)) {
        return Replayed(address, 4, 0);
    }
    bool written = false;
    for (unsigned i = 0; i < 4; i++) {
        written = written || m_written.count(address + i);
    }
    if (!written) {
        uint32_t before = 0;
        for (unsigned i = 0; i < 4; i++) {
            before |= static_cast<uint32_t>(Before(address + i)) << (8 * i);
        }
        return Replayed(address, 4, before);
    }
    uint32_t v = 0;
    for (unsigned i = 0; i < 4; i++) {
        const auto it = m_written.find(address + i);
        v |= static_cast<uint32_t>(it != m_written.end() ? it->second : Before(address + i)) << (8 * i);
    }
    return v;
}

uint8_t AicaDriverCheck::Read8(uint32_t address) {
    address &= 0x00FFFFFFu;
    if (Register(address)) {
        return static_cast<uint8_t>(Replayed(address, 1, 0));
    }
    if (address >= 0x10000u) {
        return m_ram[address & 0x7FFFFF];
    }
    if (InterruptWrote(address, 1)) {
        return static_cast<uint8_t>(Replayed(address, 1, 0));
    }
    if (const auto it = m_written.find(address); it != m_written.end()) {
        return it->second;
    }
    return static_cast<uint8_t>(Replayed(address, 1, Before(address)));
}

void AicaDriverCheck::Write32(uint32_t address, uint32_t value) {
    address &= 0x00FFFFFCu;
    if (address < 0x10000u) {
        for (unsigned i = 0; i < 4; i++) {
            m_written[address + i] = static_cast<uint8_t>(value >> (8 * i));
        }
    }
    m_cppWrites.push_back({address, value, 4});
}

void AicaDriverCheck::Write8(uint32_t address, uint8_t value) {
    address &= 0x00FFFFFFu;
    if (address < 0x10000u) {
        m_written[address] = value;
    }
    m_cppWrites.push_back({address, value, 1});
}

void AicaDriverCheck::Finish(Piece &piece) {
    piece.open = false;
    // The state the piece started from: sound RAM with the ARM's writes since undone
    m_before.clear();
    for (size_t i = piece.journalStart; i < m_journal.size(); i++) {
        m_before.emplace(m_journal[i].address, m_journal[i].old);
    }
    m_replay = &piece;
    m_written.clear();
    m_cppWrites.clear();
    m_nestedUsed = 0;
    const auto unwritten = m_driver->unprovided;
    if (piece.kind == kReset) {
        m_driver->Reset();
    } else if (piece.kind == kFiq) {
        m_driver->Fiq();
    } else {
        m_driver->Task(static_cast<unsigned>(piece.kind));
    }
    m_replay = nullptr;
    m_pieces++;
    {
        std::string name = piece.kind == kFiq ? "fiq" : piece.kind == kReset ? "reset" : "task";
        if (piece.kind >= 0 && piece.kind < 100) {
            name += " " + std::to_string(piece.kind);
        }
        unsigned commands = 0;
        for (const auto &[where, command] : m_driver->seen) {
            commands += where == 'D' || where == 'S';
        }
        if (commands) {
            name += "+";
        }
        Cost &cost = m_costs[name];
        cost.count++;
        cost.cycles += m_arm.cycles - piece.started - piece.inFiq;
        static const uint64_t slow = getenv("NAOMICOMP_SOUND_SHADOW_SLOW") ? strtoull(getenv("NAOMICOMP_SOUND_SHADOW_SLOW"), nullptr, 0) : 0;
        if (slow && m_arm.cycles - piece.started - piece.inFiq >= slow) {
            fprintf(stderr, "sound shadow: %s took %llu cycles (at %llu)", name.c_str(),
                    static_cast<unsigned long long>(m_arm.cycles - piece.started - piece.inFiq), static_cast<unsigned long long>(m_arm.cycles / 64));
            for (const auto &[where, command] : m_driver->seen) {
                fprintf(stderr, " %c:%08X", where, command);
            }
            fprintf(stderr, "\n");
        }
        cost.commands += commands;
    }

    // The registers (and sound RAM past 64 KB), in order
    std::vector<Access> arm, cpp;
    for (const Access &a : piece.writes) {
        if (a.address >= 0x10000u) {
            arm.push_back(a);
        }
    }
    for (const Access &a : m_cppWrites) {
        if (a.address >= 0x10000u) {
            cpp.push_back(a);
        }
    }
    m_registerWrites += arm.size();
    bool same = arm.size() == cpp.size();
    size_t first = 0;
    while (first < arm.size() && first < cpp.size() && arm[first].address == cpp[first].address &&
           arm[first].value == cpp[first].value && arm[first].size == cpp[first].size) {
        first++;
    }
    same = same && first == arm.size();
    // The first 64 KB: what each left there (the stacks aside)
    std::map<uint32_t, uint8_t> armBytes;
    for (const Access &a : piece.writes) {
        if (a.address < 0x10000u) {
            for (unsigned i = 0; i < a.size; i++) {
                armBytes[a.address + i] = static_cast<uint8_t>(a.value >> (8 * i));
            }
        }
    }
    std::vector<uint32_t> memoryDiffers;
    {
        std::map<uint32_t, bool> addresses;
        for (const auto &[a, v] : armBytes) {
            addresses[a] = true;
        }
        for (const auto &[a, v] : m_written) {
            addresses[a] = true;
        }
        for (const auto &[a, unused] : addresses) {
            if (Stack(a)) {
                continue;
            }
            const auto ai = armBytes.find(a);
            const auto ci = m_written.find(a);
            const uint8_t av = ai != armBytes.end() ? ai->second : Before(a);
            const uint8_t cv = ci != m_written.end() ? ci->second : Before(a);
            if (av != cv) {
                memoryDiffers.push_back(a);
            }
        }
    }
    if (m_driver->unprovided != unwritten) {
        // (it needs something not written in C++: in the ARM's place the driver leaves the whole piece to it, Aica::HandBackHere)
        m_left++;
    } else if (!same || !memoryDiffers.empty()) {
        m_differ++;
        m_differBy[Name(piece.kind)]++;
        if (m_printed++ < m_limit) {
            fprintf(stderr, "sound shadow: %s differs (piece %llu)", Name(piece.kind).c_str(), static_cast<unsigned long long>(m_pieces));
            for (const auto &[where, command] : m_driver->seen) {
                fprintf(stderr, " %c:%08X", where, command);
            }
            fprintf(stderr, "\n");
            if (getenv("NAOMICOMP_SOUND_SHADOW_READS")) {
                fprintf(stderr, "  ARM reads:");
                for (const auto &[key, values] : piece.reads) {
                    if (!values.empty() && ((key >> 3) < 0x500 || (key >> 3) >= 0x800000)) {
                        fprintf(stderr, " %06llX/%llu=%X(%zu)", static_cast<unsigned long long>(key >> 3),
                                static_cast<unsigned long long>(key & 7), values.front(), values.size());
                    }
                }
                fprintf(stderr, "\n  ARM writes to the header:");
                for (const Access &a : piece.writes) {
                    if (a.address < 0x500) {
                        fprintf(stderr, " %03X=%X/%u", a.address, a.value, a.size);
                    }
                }
                fprintf(stderr, "\n");
            }
            if (!same) {
                auto list = [&](const char *who, const std::vector<Access> &w) {
                    fprintf(stderr, "  %s registers:", who);
                    for (size_t k = first > 4 ? first - 4 : 0; k < w.size() && k < first + 12; k++) {
                        fprintf(stderr, "%s%04X=%X/%u", k == first ? " >" : " ", w[k].address & 0xFFFF, w[k].value, w[k].size);
                    }
                    fprintf(stderr, " (%zu)\n", w.size());
                };
                list("ARM", arm);
                list("C++", cpp);
            }
            if (!memoryDiffers.empty()) {
                fprintf(stderr, "  memory (address: before ARM C++):");
                for (size_t k = 0; k < memoryDiffers.size() && k < 24; k++) {
                    const uint32_t a = memoryDiffers[k];
                    const auto ai = armBytes.find(a);
                    const auto ci = m_written.find(a);
                    fprintf(stderr, " %04X:%02X %02X %02X", a, Before(a), ai != armBytes.end() ? ai->second : Before(a),
                            ci != m_written.end() ? ci->second : Before(a));
                }
                fprintf(stderr, " (%zu bytes)\n", memoryDiffers.size());
            }
        }
    }
    if (!m_main.open && !m_fiq.open) {
        m_journal.clear();
    }
}

} // namespace naomicomp
