// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Atomiswave's ROM board (Sammy's "Romeo" ASIC). Its ROMs are one address space: the EPR area (the header and the
// game's program) from 0, the MPR area (the mask ROMs: a small file system, then the files) from the offset the header
// gives at 0x58. Every 16-bit word read by DMA is unscrambled by a cipher keyed by 8 bits the cartridge's CPLD holds;
// the board's PIO reads the ROMs as they are.
//
// The cipher (a permutation of the word's bits, the address mixed in, four S-boxes and a final XOR, each picked by part
// of the key), the register map and the file-system addressing are as MAME's awboard.cpp describes them (BSD-3-Clause,
// Olivier Galibert and Andreas Naive; after CaH4e3's notes; THIRD_PARTY_NOTICES.md). The key is never stored: it is
// found at load as the one that turns the header's first words into "SYSTEM_X_APP" (AwCart::SolveKey).
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace naomicomp {

struct AwCart {
    // --- the cipher ---
    static uint16_t Decrypt(uint16_t cipher, uint32_t wordAddress, uint8_t key) {
        static constexpr uint8_t kPermutation[4][16] = {
            {14, 1, 11, 15, 7, 3, 8, 13, 0, 4, 2, 12, 6, 10, 5, 9},
            {8, 10, 1, 3, 7, 4, 11, 2, 5, 15, 6, 0, 12, 13, 9, 14},
            {4, 5, 9, 6, 1, 13, 7, 11, 10, 0, 14, 12, 8, 15, 2, 3},
            {12, 7, 11, 2, 0, 5, 15, 6, 1, 8, 14, 4, 9, 13, 3, 10},
        };
        static constexpr uint8_t kS0[4][32] = {
            {11, 8, 6, 25, 2, 7, 23, 28, 5, 10, 21, 20, 1, 26, 17, 19, 14, 27, 22, 30, 15, 4, 9, 24, 31, 3, 16, 12, 0, 18, 29, 13},
            {9, 15, 28, 7, 13, 24, 2, 23, 21, 1, 22, 16, 18, 8, 17, 31, 27, 6, 30, 12, 4, 20, 5, 19, 0, 25, 3, 29, 10, 14, 11, 26},
            {17, 25, 29, 27, 5, 11, 10, 21, 2, 8, 13, 0, 30, 3, 14, 16, 22, 1, 7, 15, 31, 18, 4, 20, 9, 19, 26, 24, 23, 28, 12, 6},
            {7, 21, 9, 20, 10, 28, 31, 11, 16, 15, 14, 30, 27, 23, 5, 25, 0, 22, 24, 2, 6, 17, 3, 18, 4, 12, 13, 19, 26, 1, 29, 8},
        };
        static constexpr uint8_t kS1[4][16] = {
            {13, 5, 9, 6, 4, 2, 11, 10, 12, 0, 8, 1, 3, 14, 15, 7},
            {5, 2, 13, 11, 8, 6, 12, 1, 4, 3, 0, 10, 14, 15, 7, 9},
            {15, 3, 2, 11, 7, 14, 6, 12, 1, 13, 0, 8, 9, 4, 10, 5},
            {10, 6, 5, 1, 13, 0, 9, 2, 15, 14, 7, 11, 8, 3, 12, 4},
        };
        static constexpr uint8_t kS2[4][16] = {
            {1, 13, 11, 3, 8, 7, 9, 10, 12, 15, 4, 14, 0, 5, 6, 2},
            {11, 6, 10, 0, 12, 1, 8, 14, 2, 9, 13, 3, 7, 4, 15, 5},
            {6, 12, 5, 7, 4, 8, 2, 3, 1, 14, 13, 11, 9, 10, 0, 15},
            {8, 6, 15, 13, 2, 7, 1, 3, 11, 0, 14, 10, 4, 5, 12, 9},
        };
        static constexpr uint8_t kS3[4][8] = {
            {3, 0, 5, 6, 2, 4, 1, 7},
            {1, 5, 6, 2, 4, 7, 3, 0},
            {5, 1, 0, 3, 4, 6, 2, 7},
            {6, 5, 4, 1, 0, 2, 3, 7},
        };
        // (the address's bits, from bit 15 of the result down)
        static constexpr uint8_t kAddressBits[16] = {13, 5, 2, 14, 10, 9, 4, 15, 11, 6, 1, 12, 8, 7, 3, 0};
        const uint8_t *p = kPermutation[key >> 6];
        const unsigned set = (key >> 4) & 3;
        uint16_t aux = 0;
        for (int i = 0; i < 16; i++) {
            aux |= static_cast<uint16_t>(((cipher >> p[i]) & 1) << i);
        }
        for (int i = 0; i < 16; i++) { // (after the whole permutation: the two touch the same bits in another order)
            aux ^= static_cast<uint16_t>(((wordAddress >> kAddressBits[i]) & 1) << (15 - i));
        }
        const unsigned b0 = kS0[set][aux & 0x1F], b1 = kS1[set][(aux >> 5) & 0xF], b2 = kS2[set][(aux >> 9) & 0xF],
                       b3 = kS3[set][aux >> 13];
        return static_cast<uint16_t>(((b3 << 13) | (b2 << 9) | (b1 << 5) | b0) ^ Xor(key));
    }
    // The final XOR by the key's low four bits (-1: never seen in a game)
    static int Xor(uint8_t key) {
        static constexpr int kXor[16] = {0x0000, -1, 0x97CF, 0x4BE3, 0x2255, 0x8DD6, -1, 0xC6A2, 0xA1E8, 0xB3BF, 0x3B1A, 0x547A, -1, 0x935F, -1, -1};
        return kXor[key & 0xF];
    }

    // --- the ROMs and the key ---
    std::vector<uint8_t> *rom = nullptr;
    uint8_t key = 0;
    uint32_t mprOffset = 0; // (where the mask ROMs' area starts: the header's word at 0x58)
    uint16_t Raw(uint32_t wordAddress) const {
        const size_t at = static_cast<size_t>(wordAddress) * 2;
        return rom && at + 1 < rom->size() ? static_cast<uint16_t>((*rom)[at] | ((*rom)[at + 1] << 8)) : 0xFFFF;
    }
    uint16_t Word(uint32_t wordAddress) const {
        return Decrypt(Raw(wordAddress), wordAddress, key);
    }
    // The key that makes the header start "SYSTEM_X_APP" (false: none does: not an Atomiswave cart, or a bad dump)
    bool SolveKey() {
        static const char kMagic[] = "SYSTEM_X_APP";
        for (unsigned k = 0; k < 256; k++) {
            if (Xor(static_cast<uint8_t>(k)) < 0) {
                continue;
            }
            bool match = true;
            for (uint32_t w = 0; w < 6 && match; w++) {
                const uint16_t v = Decrypt(Raw(w), w, static_cast<uint8_t>(k));
                match = (v & 0xFF) == static_cast<uint8_t>(kMagic[2 * w]) && (v >> 8) == static_cast<uint8_t>(kMagic[2 * w + 1]);
            }
            if (match) {
                key = static_cast<uint8_t>(k);
                mprOffset = Word(0x58 / 2) | (static_cast<uint32_t>(Word(0x5A / 2)) << 16);
                return true;
            }
        }
        return false;
    }

    // --- the board's registers (0x005F7000 + reg) ---
    uint32_t eprOffset = 0, mprRecordIndex = 0, mprFirstFileIndex = 0, mprFileOffset = 0, mprBank = 0;
    uint32_t dmaOffset = 0; // (bytes into the ROM space, where the next DMA reads)
    void Reset() {
        eprOffset = mprRecordIndex = mprFirstFileIndex = mprFileOffset = mprBank = dmaOffset = 0;
    }
    void Write(uint32_t reg, uint16_t v) {
        switch (reg) {
        case 0x00: eprOffset = (eprOffset & 0xFFFF0000u) | v; Epr(); break;
        case 0x04: eprOffset = (eprOffset & 0x0000FFFFu) | (static_cast<uint32_t>(v) << 16); Epr(); break;
        case 0x0C: mprRecordIndex = v; dmaOffset = Banked(mprOffset + mprRecordIndex * 0x40); break;
        case 0x10: mprFirstFileIndex = v; File(); break;
        case 0x14: mprFileOffset = (mprFileOffset & 0xFFFF0000u) | v; File(); break;
        case 0x18: mprFileOffset = (mprFileOffset & 0x0000FFFFu) | (static_cast<uint32_t>(v) << 16); File(); break;
        case 0x80: // PIO: a write into the ROM space (flash programming, not done); the type-2 board's bank select
            if (eprOffset == 0x7FFFFF) {
                mprBank = v & 3;
            }
            break;
        default: break;
        }
    }
    uint16_t Read(uint32_t reg) const {
        if (reg == 0x80) { // PIO: the ROM word at the EPR offset, as it is (not unscrambled)
            uint32_t w = eprOffset & 0x3FFFFFF;
            if (w >= mprOffset / 2) {
                w += mprBank * 0x4000000;
            }
            return Raw(w);
        }
        return 0xFFFF;
    }
    // DMA: `length` bytes from the DMA offset on, unscrambled; the offset moves on
    void Dma(uint8_t *out, uint32_t length) {
        for (uint32_t i = 0; i + 1 < length; i += 2) {
            const uint16_t v = Word((dmaOffset + i) / 2);
            out[i] = static_cast<uint8_t>(v);
            out[i + 1] = static_cast<uint8_t>(v >> 8);
        }
        dmaOffset += length;
    }

private:
    uint32_t Banked(uint32_t offset) const {
        return offset >= mprOffset ? offset + mprBank * 0x8000000u : offset;
    }
    void Epr() {
        dmaOffset = Banked(eprOffset * 2);
    }
    void File() {
        // (the first file's record holds the files' area's start, relative to the mask ROMs' area)
        const uint32_t record = (mprBank * 0x8000000u + mprOffset + mprFirstFileIndex * 0x40 + 8) / 2;
        const uint32_t start = Word(record) | (static_cast<uint32_t>(Word(record + 1)) << 16);
        dmaOffset = Banked((mprOffset + start + mprFileOffset * 2) & 0x7FFFFFF);
    }
};

} // namespace naomicomp
