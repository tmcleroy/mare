// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The M1 ROM board's compressed data: a byte stream coded against a dictionary of its own most common bytes, read
// through a 32-bit mask the board's FPGA applies. The decoding follows MAME's naomim1.cpp (BSD-3-Clause, Olivier
// Galibert; THIRD_PARTY_NOTICES.md).
//
// The mask is not stored anywhere: SolveMask works it out from the data when the set is loaded. A stream starts with
// its dictionary (a flags byte, then 110 byte values, all different); that the values must all differ fixes the
// mask's four bytes against one another, and of the 256 masks left only one decodes the stream to its known length.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace naomicomp {

class M1Decoder {
public:
    void Start(const std::vector<uint8_t> &rom, uint32_t address, uint32_t mask);
    // The next `count` bytes of output (zeros once the stream has ended)
    void Read(uint8_t *out, uint32_t count);
    bool Ended() const {
        return m_ended && m_at == m_have;
    }
    uint64_t produced = 0;
    // (save states: everything but where the ROM is)
    template <typename A>
    void Serialize(A &ar) {
        const std::vector<uint8_t> *rom = m_rom;
        ar.Pod(*this);
        m_rom = rom;
    }

private:
    const std::vector<uint8_t> *m_rom = nullptr;
    uint32_t m_address = 0, m_mask = 0;
    uint64_t m_bits = 0;
    int m_count = 0;
    uint8_t m_dict[111] = {};
    uint8_t m_history[2] = {};
    bool m_hasHistory = false, m_ended = false;
    std::array<uint8_t, 0x4000> m_buffer{};
    uint32_t m_have = 0, m_at = 0;

    uint32_t NextWord();
    uint32_t Look(int bits);
    void Skip(int bits) {
        m_count -= bits;
    }
    uint32_t Get(int bits) {
        const uint32_t v = Look(bits);
        Skip(bits);
        return v;
    }
    void Put(uint8_t byte);
    void Fill();
};

// The mask from the streams at `starts` (a ROM offset and how many bytes it decodes to); 0 and false if none fits
bool SolveM1Mask(const std::vector<uint8_t> &rom, const std::vector<std::pair<uint32_t, uint32_t>> &streams, uint32_t &mask);

} // namespace naomicomp
