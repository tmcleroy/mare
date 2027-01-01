// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The native sound driver checked against the ARM (NAOMICOMP_SOUND_SHADOW=1): the ARM runs the game's driver as
// usual; the C++ one (aica_driver.h) does each piece of work the ARM finishes (the reset, each main-loop task, each
// FIQ), on the state the ARM started that piece with, given what the ARM read along the way (the AICA's registers,
// the ring and header the SH-4 writes, what an interrupt changed meanwhile), and what it writes is compared with
// what the ARM wrote: the AICA registers (offset, value, size, in order) and sound RAM's first 64 KB (the header,
// the ring and the driver's work RAM; final values, the ARM's stacks left out). Differences are printed (the first
// few in full), with counts every ten seconds of sound and at exit.
#pragma once

#include "aica_driver.h"
#include "arm7.h"

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace naomicomp {

class Arm7;

class AicaDriverCheck : public Arm7Bus {
public:
    // (fromReset: the ARM starts from its reset vector now; otherwise it is under way, and the check begins with the
    // next piece of work it starts)
    AicaDriverCheck(const AicaDriver::Version &version, std::vector<uint8_t> &soundRam, Arm7 &arm, bool fromReset = true);
    ~AicaDriverCheck() override;

    // From the AICA, as the ARM runs: its data accesses (after a read, before a write), its hooks, its FIQ
    void ArmRead(uint32_t address, uint32_t value, unsigned size);
    void ArmWrite(uint32_t address, uint32_t value, unsigned size);
    void ArmHook(uint32_t pc);
    void ArmFiq();
    void Report(uint64_t samples);
    // (the ARM stops at a main-loop call, the C++ driver going on: what is open is dropped; the next piece the ARM
    // starts is checked again)
    void Pause();
    uint64_t Differ() const {
        return m_differ;
    }

    // Arm7Bus: what the C++ driver sees while it does a piece of work
    uint32_t Read32(uint32_t address) override;
    uint8_t Read8(uint32_t address) override;
    void Write32(uint32_t address, uint32_t value) override;
    void Write8(uint32_t address, uint8_t value) override;

    std::vector<uint8_t> hooks; // (Arm7::hooks)

private:
    struct Access {
        uint32_t address, value;
        uint8_t size;
    };
    // The ARM's accesses in one piece of work: its reads by address (in the order made), its writes in order
    struct Piece {
        bool open = false;
        int kind = -1; // a task number, or kReset / kFiq
        size_t journalStart = 0;
        std::map<uint64_t, std::deque<uint32_t>> reads;
        std::map<uint64_t, uint32_t> lastRead;
        std::vector<Access> writes;
        unsigned nested = 0; // (FIQ: entries taken inside it)
        std::unordered_map<uint32_t, bool> fiqWrote; // (main: bytes an interrupt wrote while it ran)
        uint64_t started = 0, inFiq = 0; // (the ARM's cycles: at its start, and in interrupts since)
    };
    enum { kReset = 100, kFiq = 101 };

    const AicaDriver::Version &m_version;
    std::vector<uint8_t> &m_ram;
    Arm7 &m_arm;
    std::unique_ptr<AicaDriver> m_driver;

    Piece m_main, m_fiq;
    unsigned m_fiqDepth = 0;
    // The ARM's writes to sound RAM's first 64 KB, with what was there before (to see the state a piece started from)
    struct Undo {
        uint32_t address;
        uint8_t old;
    };
    std::vector<Undo> m_journal;

    // While the C++ does a piece: the state it started from, what it has written, what the ARM read
    Piece *m_replay = nullptr;
    std::unordered_map<uint32_t, uint8_t> m_before;  // (bytes the ARM has changed since, as they were)
    std::unordered_map<uint32_t, uint8_t> m_written; // (the C++'s writes to memory)
    std::vector<Access> m_cppWrites;
    unsigned m_nestedUsed = 0;
    static bool Nested(void *self);

    uint8_t Before(uint32_t address) const;
    bool InterruptWrote(uint32_t address, unsigned size) const;
    uint32_t Replayed(uint32_t address, unsigned size, uint32_t otherwise);
    void Begin(Piece &piece, int kind);
    void Finish(Piece &piece);
    bool Stack(uint32_t address) const;
    std::string Name(int kind) const;

    uint64_t m_pieces = 0, m_differ = 0, m_registerWrites = 0, m_printed = 0;
    uint64_t m_left = 0; // (pieces that need something not written in C++)
    std::map<std::string, uint64_t> m_differBy;
    uint64_t m_reportAt = 0;
    unsigned m_limit = 20;
    // The ARM's time over each kind of piece (cycles, interrupts left out), and over commands
    struct Cost {
        uint64_t count = 0, cycles = 0, commands = 0;
    };
    std::map<std::string, Cost> m_costs;
};

} // namespace naomicomp
