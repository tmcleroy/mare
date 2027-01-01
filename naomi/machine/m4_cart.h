// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The NAOMI's M4 ROM board: flash ROMs whose data an FPGA deciphers as it is read, with a 32-bit key the board's PIC
// holds. A read that asks for it (ROM_OFFSET's bit 30) goes through a stream cipher made of a 16-bit block cipher of two
// equal rounds, the first round's result whitening the next word; the whitening starts over every 16 words, counted
// from where the read started and not from the address.
//
// The cipher, its tables, the PIC's layout and the board's ID register are as MAME's naomim4.cpp describes them
// (BSD-3-Clause, Olivier Galibert and Andreas Naive; THIRD_PARTY_NOTICES.md). The key is never stored here: it is read
// from the PIC's dump in the player's set when it is loaded.
#pragma once

#include <cstdint>
#include <vector>

namespace naomicomp {

struct M4Cart {
    uint16_t key1 = 0, key2 = 0;
    uint16_t id = 0x5500; // (the ID register, 0x34: 0x55, bit 7 set with a program EPROM fitted, the flash ROMs' count)

    // The key from the PIC's dump (false: not one)
    bool LoadKey(const std::vector<uint8_t> &pic) {
        if (pic.size() < 0x5E8) {
            return false;
        }
        key1 = static_cast<uint16_t>(pic[0x5E0] | (pic[0x5E2] << 8));
        key2 = static_cast<uint16_t>(pic[0x5E4] | (pic[0x5E6] << 8));
        MakeRound();
        return true;
    }

    // `length` bytes, `skip` bytes into a read that started at `start` in the ROMs (all three even)
    void Read(const std::vector<uint8_t> &rom, uint32_t start, uint32_t skip, uint8_t *out, uint32_t length) const {
        uint32_t at = skip & ~31u; // (the whitening starts over here)
        uint16_t white = 0;
        for (const uint32_t end = skip + length; at < end; at += 2) {
            if ((at & 31) == 0) {
                white = 0;
            }
            const size_t from = static_cast<size_t>(start) + at;
            const uint16_t word = from + 1 < rom.size() ? static_cast<uint16_t>(rom[from] | (rom[from + 1] << 8)) : 0xFFFF;
            const uint16_t before = white;
            white = Round(word ^ white, key1);
            const uint16_t plain = before ^ Round(white, key2);
            if (at >= skip) {
                out[at - skip] = static_cast<uint8_t>(plain);
                if (at - skip + 1 < length) {
                    out[at - skip + 1] = static_cast<uint8_t>(plain >> 8);
                }
            }
        }
    }

private:
    std::vector<uint16_t> m_round; // (one round without its key, for every word)

    uint16_t Round(uint16_t word, uint16_t key) const {
        return static_cast<uint16_t>(m_round[word ^ key] ^ key);
    }
    void MakeRound() {
        static constexpr uint8_t kS[4][16] = {
            {9, 8, 2, 11, 1, 14, 5, 15, 12, 6, 0, 3, 7, 13, 10, 4},
            {2, 10, 0, 15, 14, 1, 11, 3, 7, 12, 13, 8, 4, 9, 5, 6},
            {4, 11, 3, 8, 7, 2, 15, 13, 1, 5, 14, 9, 6, 12, 0, 10},
            {1, 13, 8, 2, 0, 5, 6, 14, 4, 11, 15, 10, 12, 3, 7, 9},
        };
        m_round.resize(0x10000);
        for (uint32_t word = 0; word < 0x10000; word++) {
            // (each nibble through its S-box, added to the one before; each bit then goes to another nibble)
            uint32_t carried = word >> 12, result = 0;
            for (uint32_t n = 0; n < 4; n++) {
                carried ^= kS[n][(word >> (4 * n)) & 15];
                for (uint32_t bit = 0; bit < 4; bit++) {
                    result |= (carried & (1u << bit)) << (4 * ((n - bit) & 3));
                }
            }
            m_round[word] = static_cast<uint16_t>(result);
        }
    }
};

} // namespace naomicomp
