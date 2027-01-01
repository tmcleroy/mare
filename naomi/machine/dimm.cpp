// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The DIMM board's side of its link with the NAOMI, for a game that asks for the board itself (game.cfg's
// dimm_firmware; Virtua Fighter 4 Final Tuned). The board's registers on the G1 bus (0x5F703C-0x5F704C: a command, an
// offset and two parameter words, and a status word whose bit 0 the NAOMI clears to signal the board and whose bit 8 is
// the board's signal back, Holly's external interrupt 3), and the words the board's firmware leaves in the NAOMI's RAM
// at 0x0C01FC00 as it starts: its configuration, its firmware's version, its network settings. The board also looks at
// 0x0C01FC08 now and then for the test requests the game puts there (its DIMM and network tests) and answers them in
// RAM. The other DIMM games take the board's registers as no DIMM board at all (they read 0xFFFF) and need none of it.
//
// The layout of these words and the commands follow the public descriptions of the board (MAME's naomigd.cpp notes,
// Flycast's netdimm notes); nothing here is the board's firmware. There is no network: the board answers each of the
// game's network commands with a failure, as a board with no cable would.
#include "naomi.h"

#include <cstdlib>
#include <cstring>

namespace naomicomp {

namespace {
    constexpr uint32_t kIstextDimm = 1u << 3; // (Holly's external interrupt from the board: ISTEXT bit 3)
    constexpr uint32_t kBlock = 0x0C01FC00u;   // (the board's words in the NAOMI's RAM)
} // namespace

uint16_t Naomi::DimmRead(uint32_t reg) {
    switch (reg) {
    case 0x3C: return m_dimmCommand;
    case 0x40: return m_dimmOffset;
    case 0x44: return m_dimmParameterLow;
    case 0x48: return m_dimmParameterHigh;
    case 0x4C: return static_cast<uint16_t>(0x111u & ~((m_istextSources & kIstextDimm) ? 0x100u : 0u));
    default: return 0xFFFF;
    }
}

void Naomi::DimmWrite(uint32_t reg, uint16_t v) {
    switch (reg) {
    case 0x3C: m_dimmCommand = v; return;
    case 0x40: m_dimmOffset = v; return;
    case 0x44: m_dimmParameterLow = v; return;
    case 0x48: m_dimmParameterHigh = v; return;
    case 0x4C:
        if (v & 0x100) { // (the NAOMI has taken the board's signal)
            m_istextSources &= ~kIstextDimm;
            UpdateInterrupts();
        }
        if (!(v & 1)) { // (the NAOMI signals the board: a command)
            const unsigned group = (m_dimmCommand >> 13) & 3, command = (m_dimmCommand >> 9) & 15;
            static const bool trace = getenv("NAOMICOMP_TRACE_CART");
            if (trace) {
                fprintf(stderr, "dimm: f%llu command group %u %X offset %04X parameter %04X%04X\n", (unsigned long long)frame,
                        group, command, m_dimmOffset, m_dimmParameterHigh, m_dimmParameterLow);
            }
            if (group == 0) {
                // (the system commands are the board's own calls answered by the NAOMI, its startup done at the boot
                // already: nothing comes back)
                return;
            }
            // (a network command, or one the board does not know: it fails)
            m_dimmCommand = static_cast<uint16_t>(((m_dimmCommand & 0x7E00) + 0x400) | 0xFF);
            m_dimmOffset = 0;
            m_dimmParameterHigh = m_dimmParameterLow = 0xFFFF;
            m_istextSources |= kIstextDimm;
            UpdateInterrupts();
        }
        return;
    default: return;
    }
}

void Naomi::DimmBoot() {
    auto put = [&](uint32_t address, uint32_t v) { std::memcpy(&ram[address & (SH4::kRamSize - 1)], &v, 4); };
    for (uint32_t a = kBlock; a < kBlock + 0x100; a += 4) {
        put(a, 0);
    }
    // its configuration: one 512 MB DIMM (bits 16-17), the network there (28), set (29), the GD-ROM (30), the buffers'
    // place at 16 MB below the memory's end (the low bits, in MB)
    put(kBlock + 0x04, 0x70000000u | (3u << 16) | (0x1F000000u >> 20));
    // its firmware's version and what it can do (0x264)
    put(kBlock + 0x0C, (static_cast<uint32_t>(cart.dimmFirmware) << 16) | 0x264u);
    put(kBlock + 0x14, 1);
    // (from firmware 3.17 on)
    put(kBlock + 0x20, 0x78000u);
    put(kBlock + 0x24, 0x3E000Au);
    put(kBlock + 0x28, 0x18077Fu);
    put(kBlock + 0x2C, 0x10014u);
    // the network: fixed addresses (no DHCP) on a home network of class C, the board the first, the gateway and DNS near the last
    put(kBlock + 0x18, 0x10002u);
    auto ip = [](uint32_t a, uint32_t b, uint32_t c, uint32_t d) { return a | (b << 8) | (c << 16) | (d << 24); };
    put(kBlock + 0x60, ip(192, 168, 1, 1));
    put(kBlock + 0x64, ip(255, 255, 255, 0));
    put(kBlock + 0x68, ip(192, 168, 1, 254));
    put(kBlock + 0x6C, ip(192, 168, 1, 254));
    put(kBlock + 0x70, ip(192, 168, 1, 254));
    m_dimmCommand = m_dimmOffset = m_dimmParameterLow = m_dimmParameterHigh = 0;
}

void Naomi::DimmFrame() {
    // The test requests (bits of the word at 0x0C01FC08): the board clears the one it has done and says so with its
    // version word (the DIMM test: its memory good; the network's: as a board with no network finds it)
    uint8_t *at = RamAt(kBlock + 0x08);
    uint32_t request;
    std::memcpy(&request, at, 4);
    if (!request) {
        return;
    }
    auto put = [&](uint32_t address, uint32_t v) {
        std::memcpy(RamAt(address), &v, 4);
        cpu.NoteRamWrite(address, 4);
    };
    auto text = [&](uint32_t address, const char *s) {
        std::memset(RamAt(address), 0, 16);
        std::memcpy(RamAt(address), s, std::strlen(s));
        cpu.NoteRamWrite(address, 16);
    };
    const uint32_t version = (static_cast<uint32_t>(cart.dimmFirmware) << 16) | 0x264u;
    uint32_t done = request;
    if (request & 1) {
        done = 1;
        text(kBlock + 0x100, "CHECKING DIMM BD");
        text(kBlock + 0x110, "DIMM0 - GOOD");
        text(kBlock + 0x120, "DIMM1 - GOOD");
        text(kBlock + 0x130, "--- COMPLETED---");
    } else if (request & 0x20000) {
        done = 0x20000;
        text(kBlock + 0x100, "CHECKING NETWORK");
        text(kBlock + 0x110, "NO NETWORK");
        text(kBlock + 0x120, "--- COMPLETED---");
    } else {
        for (const uint32_t bit : {0x40u, 0x400u, 0x10000u}) {
            if (request & bit) {
                done = bit;
                break;
            }
        }
    }
    put(kBlock + 0x08, request & ~done);
    put(kBlock + 0x0C, version);
}

} // namespace naomicomp
