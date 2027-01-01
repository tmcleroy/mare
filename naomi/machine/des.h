// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// DES as FIPS 46-3 defines it (tables numbered from bit 1 = the most significant bit), used to decipher a GD-ROM
// game the way the NAOMI's DIMM board does, with the key the player's own security PIC holds. Written from the
// standard; the DIMM's use of it (whole 8-byte blocks, the key as the PIC gives it) follows MAME's naomigd.cpp.
#pragma once

#include <cstdint>

namespace naomicomp::des {

namespace detail {
constexpr uint8_t kInitial[64] = {58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4,
                                  62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
                                  57, 49, 41, 33, 25, 17, 9,  1, 59, 51, 43, 35, 27, 19, 11, 3,
                                  61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7};
constexpr uint8_t kFinal[64] = {40, 8, 48, 16, 56, 24, 64, 32, 39, 7, 47, 15, 55, 23, 63, 31,
                                38, 6, 46, 14, 54, 22, 62, 30, 37, 5, 45, 13, 53, 21, 61, 29,
                                36, 4, 44, 12, 52, 20, 60, 28, 35, 3, 43, 11, 51, 19, 59, 27,
                                34, 2, 42, 10, 50, 18, 58, 26, 33, 1, 41, 9,  49, 17, 57, 25};
constexpr uint8_t kExpand[48] = {32, 1,  2,  3,  4,  5,  4,  5,  6,  7,  8,  9,  8,  9,  10, 11,
                                 12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21, 20, 21,
                                 22, 23, 24, 25, 24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1};
constexpr uint8_t kPermute[32] = {16, 7, 20, 21, 29, 12, 28, 17, 1,  15, 23, 26, 5,  18, 31, 10,
                                  2,  8, 24, 14, 32, 27, 3,  9,  19, 13, 30, 6,  22, 11, 4,  25};
constexpr uint8_t kChoice1[56] = {57, 49, 41, 33, 25, 17, 9,  1,  58, 50, 42, 34, 26, 18,
                                  10, 2,  59, 51, 43, 35, 27, 19, 11, 3,  60, 52, 44, 36,
                                  63, 55, 47, 39, 31, 23, 15, 7,  62, 54, 46, 38, 30, 22,
                                  14, 6,  61, 53, 45, 37, 29, 21, 13, 5,  28, 20, 12, 4};
constexpr uint8_t kChoice2[48] = {14, 17, 11, 24, 1,  5,  3,  28, 15, 6,  21, 10, 23, 19, 12, 4,
                                  26, 8,  16, 7,  27, 20, 13, 2,  41, 52, 31, 37, 47, 55, 30, 40,
                                  51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32};
constexpr uint8_t kShifts[16] = {1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1};
constexpr uint8_t kBoxes[8][4][16] = {
    {{14, 4, 13, 1, 2, 15, 11, 8, 3, 10, 6, 12, 5, 9, 0, 7}, {0, 15, 7, 4, 14, 2, 13, 1, 10, 6, 12, 11, 9, 5, 3, 8},
     {4, 1, 14, 8, 13, 6, 2, 11, 15, 12, 9, 7, 3, 10, 5, 0}, {15, 12, 8, 2, 4, 9, 1, 7, 5, 11, 3, 14, 10, 0, 6, 13}},
    {{15, 1, 8, 14, 6, 11, 3, 4, 9, 7, 2, 13, 12, 0, 5, 10}, {3, 13, 4, 7, 15, 2, 8, 14, 12, 0, 1, 10, 6, 9, 11, 5},
     {0, 14, 7, 11, 10, 4, 13, 1, 5, 8, 12, 6, 9, 3, 2, 15}, {13, 8, 10, 1, 3, 15, 4, 2, 11, 6, 7, 12, 0, 5, 14, 9}},
    {{10, 0, 9, 14, 6, 3, 15, 5, 1, 13, 12, 7, 11, 4, 2, 8}, {13, 7, 0, 9, 3, 4, 6, 10, 2, 8, 5, 14, 12, 11, 15, 1},
     {13, 6, 4, 9, 8, 15, 3, 0, 11, 1, 2, 12, 5, 10, 14, 7}, {1, 10, 13, 0, 6, 9, 8, 7, 4, 15, 14, 3, 11, 5, 2, 12}},
    {{7, 13, 14, 3, 0, 6, 9, 10, 1, 2, 8, 5, 11, 12, 4, 15}, {13, 8, 11, 5, 6, 15, 0, 3, 4, 7, 2, 12, 1, 10, 14, 9},
     {10, 6, 9, 0, 12, 11, 7, 13, 15, 1, 3, 14, 5, 2, 8, 4}, {3, 15, 0, 6, 10, 1, 13, 8, 9, 4, 5, 11, 12, 7, 2, 14}},
    {{2, 12, 4, 1, 7, 10, 11, 6, 8, 5, 3, 15, 13, 0, 14, 9}, {14, 11, 2, 12, 4, 7, 13, 1, 5, 0, 15, 10, 3, 9, 8, 6},
     {4, 2, 1, 11, 10, 13, 7, 8, 15, 9, 12, 5, 6, 3, 0, 14}, {11, 8, 12, 7, 1, 14, 2, 13, 6, 15, 0, 9, 10, 4, 5, 3}},
    {{12, 1, 10, 15, 9, 2, 6, 8, 0, 13, 3, 4, 14, 7, 5, 11}, {10, 15, 4, 2, 7, 12, 9, 5, 6, 1, 13, 14, 0, 11, 3, 8},
     {9, 14, 15, 5, 2, 8, 12, 3, 7, 0, 4, 10, 1, 13, 11, 6}, {4, 3, 2, 12, 9, 5, 15, 10, 11, 14, 1, 7, 6, 0, 8, 13}},
    {{4, 11, 2, 14, 15, 0, 8, 13, 3, 12, 9, 7, 5, 10, 6, 1}, {13, 0, 11, 7, 4, 9, 1, 10, 14, 3, 5, 12, 2, 15, 8, 6},
     {1, 4, 11, 13, 12, 3, 7, 14, 10, 15, 6, 8, 0, 5, 9, 2}, {6, 11, 13, 8, 1, 4, 10, 7, 9, 5, 0, 15, 14, 2, 3, 12}},
    {{13, 2, 8, 4, 6, 15, 11, 1, 10, 9, 3, 14, 5, 0, 12, 7}, {1, 15, 13, 8, 10, 3, 7, 4, 12, 5, 6, 11, 0, 14, 9, 2},
     {7, 11, 4, 1, 9, 12, 14, 2, 0, 6, 10, 13, 15, 3, 5, 8}, {2, 1, 14, 7, 4, 10, 8, 13, 15, 12, 9, 0, 3, 5, 6, 11}}};

// Bit n (1 = most significant) of a value `width` bits wide, gathered into a new value by `table`.
template <unsigned N>
constexpr uint64_t Gather(uint64_t in, unsigned width, const uint8_t (&table)[N]) {
    uint64_t out = 0;
    for (unsigned i = 0; i < N; i++) {
        out = (out << 1) | ((in >> (width - table[i])) & 1);
    }
    return out;
}

constexpr uint32_t Rotate28(uint32_t v, unsigned n) { return ((v << n) | (v >> (28 - n))) & 0x0FFFFFFF; }

constexpr uint32_t Feistel(uint32_t half, uint64_t roundKey) {
    const uint64_t mixed = Gather(half, 32, kExpand) ^ roundKey;
    uint32_t boxed = 0;
    for (unsigned box = 0; box < 8; box++) {
        const unsigned six = (mixed >> (42 - 6 * box)) & 0x3F;
        const unsigned row = ((six >> 4) & 2) | (six & 1);
        boxed = (boxed << 4) | kBoxes[box][row][(six >> 1) & 0xF];
    }
    return static_cast<uint32_t>(Gather(boxed, 32, kPermute));
}
// Byte-at-a-time forms of the permutations above, made from them at compile time: entry [i][v] is what byte i of the
// input, holding v, contributes to the output.
template <unsigned N, unsigned Width>
struct ByteTable {
    uint64_t part[Width / 8][256];
    explicit constexpr ByteTable(const uint8_t (&table)[N]) : part{} {
        for (unsigned i = 0; i < Width / 8; i++) {
            for (unsigned v = 0; v < 256; v++) {
                part[i][v] = Gather(uint64_t(v) << (Width - 8 - 8 * i), Width, table);
            }
        }
    }
    constexpr uint64_t operator()(uint64_t in) const {
        uint64_t out = 0;
        for (unsigned i = 0; i < Width / 8; i++) {
            out |= part[i][(in >> (Width - 8 - 8 * i)) & 0xFF];
        }
        return out;
    }
};
inline const ByteTable<64, 64> kInitialBytes{kInitial};
inline const ByteTable<64, 64> kFinalBytes{kFinal};
inline const ByteTable<48, 32> kExpandBytes{kExpand};

// Each S-box's four bits put through P: entry [box][six bits].
struct BoxTable {
    uint32_t out[8][64];
    constexpr BoxTable() : out{} {
        for (unsigned box = 0; box < 8; box++) {
            for (unsigned six = 0; six < 64; six++) {
                const unsigned row = ((six >> 4) & 2) | (six & 1);
                const uint32_t bits = uint32_t(kBoxes[box][row][(six >> 1) & 0xF]) << (28 - 4 * box);
                out[box][six] = static_cast<uint32_t>(Gather(bits, 32, kPermute));
            }
        }
    }
};
inline const BoxTable kBoxPermuted{};

inline uint32_t FeistelFast(uint32_t half, uint64_t roundKey) {
    const uint64_t mixed = kExpandBytes(half) ^ roundKey;
    uint32_t out = 0;
    for (unsigned box = 0; box < 8; box++) {
        out |= kBoxPermuted.out[box][(mixed >> (42 - 6 * box)) & 0x3F];
    }
    return out;
}
} // namespace detail

// The sixteen 48-bit round keys of a 64-bit key (its first byte the most significant).
struct Schedule {
    uint64_t round[16];
    explicit constexpr Schedule(uint64_t key) : round{} {
        const uint64_t chosen = detail::Gather(key, 64, detail::kChoice1);
        uint32_t c = static_cast<uint32_t>(chosen >> 28), d = static_cast<uint32_t>(chosen & 0x0FFFFFFF);
        for (unsigned i = 0; i < 16; i++) {
            c = detail::Rotate28(c, detail::kShifts[i]);
            d = detail::Rotate28(d, detail::kShifts[i]);
            round[i] = detail::Gather((uint64_t(c) << 28) | d, 56, detail::kChoice2);
        }
    }
};

// One 64-bit block (its first byte the most significant), enciphered or deciphered.
inline uint64_t Crypt(uint64_t block, const Schedule &keys, bool decipher) {
    const uint64_t permuted = detail::kInitialBytes(block);
    uint32_t left = static_cast<uint32_t>(permuted >> 32), right = static_cast<uint32_t>(permuted);
    for (unsigned i = 0; i < 16; i++) {
        const uint32_t next = left ^ detail::FeistelFast(right, keys.round[decipher ? 15 - i : i]);
        left = right;
        right = next;
    }
    return detail::kFinalBytes((uint64_t(right) << 32) | left);
}

} // namespace naomicomp::des
