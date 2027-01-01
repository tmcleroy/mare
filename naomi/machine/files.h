// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The game's file reads in C++ (docs/FILES.md). Both games read the cartridge (MvC2's ROM board, CvS2's DIMM board,
// which holds the game deciphered from the GD-ROM) through the NAOMI library's two cart DMA routines (one for plain
// data, one for the M1 board's compressed data) and its PIO routine (a stream's header, 64 bytes). Each is an SH-4 native call here: the bytes go straight from the cart's
// image into the destination (the M1 files decoded when the game's program is loaded, from its own file table), and the
// board's registers, the CPU's registers, the stack, the cycle count and the DMA's completion are left as the routine
// leaves them, so the game sees the same thing at the same time.
//
// Recognised by CRC-32 in game.cfg (files_dma, files_dma_m1, files_pio, files_table: address:bytes:crc); a routine that does not
// match keeps the board's register path (machine/naomi.cpp RomBoardWrite and G1Dma), as does NAOMICOMP_FILES_REGISTERS=1.
// NAOMICOMP_FILES_SHADOW=1 runs the register path and checks each read against what the C++ would have left.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace naomicomp {

struct FileReads {
    // game.cfg's files_* keys (romset.cpp copies them here)
    std::map<std::string, std::string> config;

    struct Routine {
        uint32_t address = 0, bytes = 0, crc = 0;
        bool m1 = false;           // the compressed-data variant (clears the address's bit 29: the board decodes)
        bool pio = false;          // the PIO routine (ROM_DATA a halfword at a time)
        std::vector<uint8_t> code; // (its bytes, compared at every call)
    };
    std::vector<Routine> routines;
    // The M1 board's compressed files, decoded at load: by their place on the board (the DMA offset, bits 28-0)
    std::map<uint32_t, std::vector<uint8_t>> decoded;
    bool installed = false;
    bool shadow = false;      // NAOMICOMP_FILES_SHADOW: the register path runs, checked against the C++
    bool registers = false;   // NAOMICOMP_FILES_REGISTERS: the register path only
    bool installTried = false;

    // What the C++ leaves (or, under the shadow, would have left) when the routine hands back
    struct Expected {
        bool pending = false;
        bool pio = false;
        uint32_t endPc = 0, routine = 0;
        uint64_t cycles = 0, eventAt = 0;
        uint32_t regs[16] = {};
        bool t = false;
        uint32_t stackAt = 0, stack[2] = {};
        unsigned stackWords = 0;
        uint32_t romOffset = 0, pioAddress = 0, dmaOffset = 0, dmaCount = 0, dmaCursor = 0;
        bool dmaReady = false;
        uint32_t gdstar = 0, gdlen = 0, gddir = 0, gden = 0, gdst = 0;
        uint32_t destination = 0;
        std::vector<uint8_t> data;
    } expected;

    struct Stats {
        uint64_t native = 0, nativeBytes = 0, nativeCompressed = 0, nativePio = 0, guest = 0, compared = 0, differ = 0, uncheckable = 0;
        // (why the game's code ran instead: the CPU would stop inside the routine, a DMA still running, a compressed file
        // not decoded at load, anything else)
        uint64_t atStop = 0, busy = 0, noFile = 0, other = 0;
        uint64_t pioReads = 0; // (ROM_DATA read by the CPU: the census; none in either game once its code runs)
        unsigned reported = 0;
    } stats;
};

} // namespace naomicomp
