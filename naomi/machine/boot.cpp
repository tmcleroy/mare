// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The board started in C++, without running the BIOS (docs/NATIVE.md, "Boot"): the game's program loaded as the
// cart's header lists it, the CPU and the board's registers as the BIOS leaves them when it hands over (the values seen
// at that moment, the same for every game so far), and the few things the BIOS keeps in RAM for the game (its function
// table, its interrupt handler table and stack, its coin settings and the block the game copies) written here. The
// BIOS's library and interrupt entry are C++ already (runtime/hle_bios), so none of its code is needed.
#include "naomi.h"

#include <cstring>

namespace naomicomp {

namespace {
    // The PowerVR's registers as the BIOS leaves them at the handover (offset, value): display timing and the frame
    // buffers, the fog table and the rest; the game sets what it uses
    constexpr uint32_t kPvrAtHandover[][2] = {

    };
    // Holly's system block registers likewise (maple, G1 and G2 timing)
    constexpr uint32_t kSbAtHandover[][2] = {
        {0x005F6800, 0x10000000}, {0x005F6C04, 0x0C296A20}, {0x005F6C80, 0x3A980000}, {0x005F6C8C, 0x6155407F},
        {0x005F7480, 0x00000600}, {0x005F7484, 0x00000600}, {0x005F7488, 0x00000200}, {0x005F748C, 0x00000200},
        {0x005F7490, 0x00000511}, {0x005F7494, 0x00000511}, {0x005F74A0, 0x00001006}, {0x005F74A4, 0x00001006},
        {0x005F74B8, 0x8843007F}, {0x005F74E4, 0x001FFFFF},
    };
    // The BIOS's RAM, as the game finds it (docs/BIOS.md)
    constexpr uint32_t kFunctionTable = 0x0C018000u;
    constexpr uint32_t kServiceEntries[26] = {
        0, 0, 0, 0, 0x0C018436u, 0, 0x0C01862Cu, 0x0C0185DCu, 0x0C01874Eu, 0x0C018E4Cu, 0x0C0183A4u, 0x0C0183BCu, 0, 0x0C01840Au,
    };
    constexpr uint32_t kRegionLimits[8] = {9, 24, 24, 9, 9, 9, 9, 9};
} // namespace

bool Naomi::BootNative(std::string &error) {
    const std::vector<uint8_t> rom = cart.Header();
    auto word = [&](size_t o) {
        uint32_t v = 0;
        if (o + 4 <= rom.size()) {
            std::memcpy(&v, &rom[o], 4);
        }
        return v;
    };
    // A cart with no header (The House of the Dead 2's): its own BIOS (MAME's hod2bios) copies 2 MB of the cart from
    // offset 0 to 0x0C020000 through the ROM board's PIO port and calls it there (its loader at 0x20000 in epr-21330,
    // copied to RAM and run from there); game.cfg's boot_program says where, and the rest is as for any other game
    // with the header's parts (the region's bits, the coin costs, the ID) left as a header of zeros has them
    const bool headerless = cart.bootProgram[2] != 0;
    // ("NAOMI" on a NAOMI's game, "Naomi2" on a NAOMI 2's)
    if (!headerless && (rom.size() < 0x500 || (std::memcmp(rom.data(), "NAOMI", 5) != 0 && std::memcmp(rom.data(), "Naomi2", 6) != 0))) {
        error = "the cart has no NAOMI header";
        return false;
    }
    std::vector<uint8_t> zeros;
    if (headerless) {
        zeros.assign(0x500, 0);
    }
    const std::vector<uint8_t> &header = headerless ? zeros : rom;
    // The game's program: (cart offset, RAM address, length) entries from 0x360, ended by 0xFFFFFFFF; its entry at 0x420
    std::fill(ram.begin(), ram.end(), 0);
    cpu.ramPages.MarkAll();
    for (size_t at = 0x360; !headerless && at + 12 <= 0x420 && word(at) != 0xFFFFFFFFu; at += 12) {
        const uint32_t from = word(at), to = word(at + 4) & (SH4::kRamSize - 1), length = word(at + 8);
        if (to + static_cast<size_t>(length) > ram.size() || !cart.Load(from, &ram[to], length)) {
            error = "the cart's program is not where its header says";
            return false;
        }
    }
    if (headerless) {
        const uint32_t from = cart.bootProgram[0], to = cart.bootProgram[1] & (SH4::kRamSize - 1), length = cart.bootProgram[2];
        if (to + static_cast<size_t>(length) > ram.size() || !cart.Load(from, &ram[to], length)) {
            error = "the cart's program is not where game.cfg's boot_program says";
            return false;
        }
    }
    const uint32_t entry = headerless ? cart.bootProgram[1] : word(0x420);
    // The board's region (0 Japan, 1 USA, 2 Export, 3 Korea, 4 Australia): USA, as the BIOS the handover was taken from,
    // unless the game is not for it (the header's byte at 0x428 has a bit for each region it runs on: Guilty Gear XX
    // Accent Core is Japan's only, and says ERROR 02 on another board): then the first region it is for
    // (or the region the game.cfg names: Capcom vs. SNK 2's Japanese disc runs on a US board too, as the US game)
    uint32_t kRegion = 1;
    if (cart.region >= 0) {
        kRegion = static_cast<uint32_t>(cart.region);
    } else if (const uint8_t regions = header[0x428]; regions && !(regions & (1u << kRegion))) {
        for (kRegion = 0; !(regions & (1u << kRegion)); kRegion++) {
        }
    }

    // The BIOS's RAM: the function table (the coin and credit library, in C++ at these addresses), the interrupt
    // handlers (all "none" until the game puts its own), the interrupt stack, the coin settings, the block the game
    // copies, the region's credit limits, the header's copy, the running flag
    auto put = [&](uint32_t address, uint32_t v) { std::memcpy(&ram[address & (SH4::kRamSize - 1)], &v, 4); };
    // (the entries the games are not seen to call get a place of their own each, where the C++ says what was called:
    // HleBios::Unprovided; +0x48, the operator's test switch, starts the cart's test program)
    for (uint32_t i = 0; i < 26; i++) {
        put(kFunctionTable + 4 * i, kServiceEntries[i] ? kServiceEntries[i] : HleBios::kUnprovided + 4 * i);
    }
    for (uint32_t i = 0; i < 64; i++) {
        put(HleBios::kHandlerTable + 4 * i, HleBios::kDefaultHandler);
    }
    put(HleBios::kInterruptStackWord, 0xAC0007ECu);
    // coin settings: credit limit 9 (the library puts the region's in), 2 players, common chute, no free play, coin
    // setting 0, the sequence costs from the header's group for the region (bytes 8-15 of 0x1E0 + 16 * region), one coin
    // a chute, no bonus, one coin a credit
    const uint32_t settings[17] = {9, 1, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1};
    for (uint32_t i = 0; i < 17; i++) {
        put(0x0C01F000u + 4 * i, settings[i]);
    }
    for (uint32_t i = 0; i < 8; i++) {
        const uint8_t cost = header[0x1E0 + 16 * kRegion + 8 + i];
        put(0x0C01F014u + 4 * i, cost >= 1 && cost <= 5 ? cost : 1);
    }
    put(0x0C01F100u, kRegion);
    put(0x0C01F104u, 1);
    put(0x0C01F108u, 0);
    put(0x0C01F10Cu, 1);
    std::memcpy(&ram[0x0001F110], &header[0x134], 4); // (the game's ID)
    for (uint32_t i = 0; i < 8; i++) {
        put(0x0C019E34u + 4 * i, kRegionLimits[i]);
    }
    std::memcpy(&ram[0x0001F400], header.data(), 0x500);
    put(0x0C01FF00u, 1);
    if (cart.dimmFirmware) {
        DimmBoot(); // (a DIMM board that says what it is: machine/dimm.cpp)
    }

    // The CPU as the BIOS hands over
    cpu.SetFPSCR(0x00040001);
    cpu.SetSR(0x60000001);
    cpu.VBR = 0x0C000000u;
    cpu.DBR = 0x00000FFFu;
    cpu.R[15] = 0x0CC00000u;
    cpu.PC = entry;
    // CCR: the caches on (The House of the Dead 2's BIOS leaves both on, write-back, as its loader's last word before the
    // jump: 0x105. Its program counts time in busy loops, which take seconds longer with the caches as the others have them)
    cpu.Write32(0xFF00001Cu, headerless ? 0x00000105u : 0x00000808u);
    cpu.Write32(0xFF000038u, 0x10u);       // QACR0, QACR1
    cpu.Write32(0xFF00003Cu, 0x10u);
    cpu.Write32(0xFF80002Cu, 0x00000EFEu); // PCTRA, PDTRA (the main board's EEPROM lines)
    cpu.Write16(0xFF800030u, 0x0002);
    cpu.Write8(0xFFD80000u, 0x01);         // TOCR; timer 0 running, counting down from 0xFFFFFFFF, clock / 64
    cpu.Write32(0xFFD80008u, 0xFFFFFFFFu);
    cpu.Write32(0xFFD8000Cu, 0xFFFFFFFFu);
    cpu.Write16(0xFFD80010u, 0x0002);
    cpu.Write8(0xFFD80004u, 0x01);
    for (const auto &[address, value] : kSbAtHandover) {
        SB(address) = value;
    }
    for (const auto &[offset, value] : kPvrAtHandover) {
        pvr.regs[offset >> 2] = value;
    }
    hleBios.cart = &cart;
    hleBios.GameRunning();
    return true;
}

// ---------------------------------------------------------------------------------------------------------
// The Atomiswave's boot in C++: the BIOS's work up to its jump to the game, without its code. Its loader (0x8A0 in
// Sammy's BIOS) reads the program's place in the cart, where it goes in RAM, its length and its entry from the
// header's words at 0x60, 0x64, 0x68 and 0x6C, has the ROM board send it by DMA (unscrambled), and jumps to the entry
// uncached. It leaves nothing in RAM for the game but the leftovers of its RAM test, nor in the battery RAM; the
// registers it set are those below (the values at its jump, the same each boot). The game calls none of its code
// afterwards (Fist of the North Star: none run once its program has started).

namespace {
    // The bus state controller (BCR1, BCR2, WCR1-3, MCR, the refresh timer's RTCSR, RTCNT, RTCOR) as written
    constexpr uint32_t kAwBscAtHandover[][3] = {
        {0xFF800000u, 0xA3020008u, 4}, {0xFF800004u, 0x00FFu, 2},    {0xFF800008u, 0x01110111u, 4}, {0xFF80000Cu, 0x618066D8u, 4},
        {0xFF800010u, 0x07777777u, 4}, {0xFF800014u, 0xC00A0E24u, 4}, {0xFF80001Cu, 0xA594u, 2},     {0xFF800020u, 0xA521u, 2},
        {0xFF800024u, 0xA55Eu, 2},
    };
    // Holly's system block (the G1 bus's timing and its last DMA, the G2 bus's, maple's speed)
    constexpr uint32_t kAwSbAtHandover[][2] = {
        {0x005F68A0, 0x80000000}, {0x005F6C80, 0xC3500000}, {0x005F7404, 0x8C010000}, {0x005F7408, 0x0030EFE0}, {0x005F740C, 0x00000001},
        {0x005F7480, 0x00000400}, {0x005F7484, 0x00000400}, {0x005F7488, 0x00000400}, {0x005F748C, 0x00000400}, {0x005F7490, 0x00000A32},
        {0x005F7494, 0x00000A32}, {0x005F74A0, 0x0000600A}, {0x005F74A4, 0x00001001}, {0x005F74B8, 0x8843007F}, {0x005F74E4, 0x0000A677},
        {0x005F7810, 0x00000005}, {0x005F7830, 0x00000005}, {0x005F7850, 0x00000005}, {0x005F7870, 0x00000005}, {0x005F7890, 0x0000001B},
        {0x005F7894, 0x00000271}, {0x005F78BC, 0x4659007F},
    };
    // The PowerVR's (the display as the BIOS's screens left it: 640 x 480, the frame buffers, the border)
    constexpr uint32_t kAwPvrAtHandover[][2] = {
        {0x0030, 0x00000101}, {0x0044, 0x00800005}, {0x0048, 0x00000009}, {0x004C, 0x00000050}, {0x0054, 0x00000500}, {0x005C, 0x00177D3F},
        {0x0068, 0x027F0000}, {0x006C, 0x01DF0000}, {0x00A0, 0x00000020}, {0x00A8, 0x15D1C951}, {0x00C8, 0x03450000}, {0x00CC, 0x00150208},
        {0x00D0, 0x00000100}, {0x00D4, 0x007E0345}, {0x00DC, 0x00280208}, {0x00E0, 0x03F1933F}, {0x00E8, 0x00160000}, {0x00EC, 0x000000A8},
        {0x00F0, 0x00280028}, {0x00F4, 0x00000400}, {0x0118, 0x00008040},
    };
} // namespace

bool Naomi::BootAtomiswave(std::string &error) {
    AwCart &board = cart.aw;
    auto word = [&](uint32_t at) { return board.Word(at / 2) | (static_cast<uint32_t>(board.Word(at / 2 + 1)) << 16); };
    const uint32_t from = word(0x60), to = word(0x64) & (SH4::kRamSize - 1), length = word(0x68), entry = word(0x6C);
    if (static_cast<size_t>(from) + length > cart.rom.size() || to + static_cast<size_t>(length) > ram.size() || (from & 1)) {
        error = "the cart's program is not where its header says";
        return false;
    }
    std::fill(ram.begin(), ram.end(), 0);
    cpu.ramPages.MarkAll();
    board.eprOffset = from / 2;
    board.dmaOffset = from;
    board.Dma(&ram[to], length);
    cpu.NoteRamWrite(0x0C000000u | to, length);

    cpu.SetFPSCR(0x00040001);
    cpu.SetSR(0x700000F0);
    cpu.VBR = 0;
    cpu.PC = 0xA0000000u | (entry & 0x1FFFFFFFu);
    cpu.Write32(0xFF00001Cu, 0x00000808u); // CCR: the caches on
    cpu.Write32(0xFFA00040u, 0x00008201u); // DMAOR
    for (const auto &[address, value, size] : kAwBscAtHandover) {
        size == 4 ? cpu.Write32(address, value) : cpu.Write16(address, static_cast<uint16_t>(value));
    }
    for (const auto &[address, value] : kAwSbAtHandover) {
        SB(address) = value;
    }
    for (const auto &[offset, value] : kAwPvrAtHandover) {
        pvr.regs[offset >> 2] = value;
    }
    return true;
}

} // namespace naomicomp

