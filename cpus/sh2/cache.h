// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The SH7604's cache, as far as time goes: which lines it holds (64 sets of 4 ways of 16 bytes), so that the
// CPU knows what an access costs. What is in the lines is not kept: programs see memory itself, always.
#pragma once

#include <array>
#include <cstdint>

namespace mare::stv::machine {

class CacheTags {
public:
    // Control register bits
    static constexpr uint8_t kEnable = 0x01, kNoCodeFill = 0x02, kNoDataFill = 0x04, kTwoWay = 0x08, kPurge = 0x10;

    // Whether the line of this address is held; it counts as used
    bool Hit(uint32_t address) {
        const unsigned set = (address >> 4) & 63;
        const uint32_t tag = Tag(address);
        for (unsigned way = 0; way < 4; way++) {
            if (m_tags[set][way] == tag) {
                Use(set, way);
                return true;
            }
        }
        return false;
    }
    // ... without that
    bool Holds(uint32_t address) const {
        const auto &set = m_tags[(address >> 4) & 63];
        const uint32_t tag = Tag(address);
        return set[0] == tag || set[1] == tag || set[2] == tag || set[3] == tag;
    }
    // (which ways were used last: all of the cache that hits change)
    using Used = std::array<uint8_t, 64>;
    const Used &LastUsed() const { return m_lru; }
    void PutBack(const Used &used) { m_lru = used; }
    // Takes the line in, in the place of the one longest unused
    void Fill(uint32_t address, bool twoWay) {
        const unsigned set = (address >> 4) & 63;
        const int way = Oldest(m_lru[set], twoWay);
        if (way >= 0) {
            m_tags[set][static_cast<unsigned>(way)] = Tag(address);
            Use(set, static_cast<unsigned>(way));
        }
    }
    void PurgeLine(uint32_t address) {
        for (uint32_t &tag : m_tags[(address >> 4) & 63]) {
            if (tag == Tag(address)) {
                tag = 0;
            }
        }
    }
    void PurgeAll() {
        m_tags = {};
        m_lru = {};
    }
    // The address array, which programs can read and write: the way is the one the control register names
    uint32_t ReadAddressArray(uint32_t address, unsigned way) const {
        const unsigned set = (address >> 4) & 63;
        const uint32_t tag = m_tags[set][way];
        return (tag & 0x1FFFFC00u) | (static_cast<uint32_t>(m_lru[set]) << 4) | ((tag & 1) << 2);
    }
    void WriteAddressArray(uint32_t address, uint32_t value, unsigned way) {
        const unsigned set = (address >> 4) & 63;
        m_tags[set][way] = (address & 4) ? Tag(address) : 0;
        m_lru[set] = (value >> 4) & 63;
    }

private:
    // (bit 0: the line is valid)
    static uint32_t Tag(uint32_t address) {
        return (address & 0x1FFFFC00u) | 1;
    }
    // Six bits of a set say, for each pair of ways, which was used last
    void Use(unsigned set, unsigned way) {
        static constexpr uint8_t kKeep[4] = {0b000111, 0b011001, 0b101010, 0b110100}, kSet[4] = {0, 0b100000, 0b010100, 0b001011};
        m_lru[set] = static_cast<uint8_t>((m_lru[set] & kKeep[way]) | kSet[way]);
    }
    static int Oldest(uint8_t lru, bool twoWay) {
        if (twoWay) {
            return (lru & 1) ? 2 : 3;
        }
        if ((lru & 0b111000) == 0b111000) {
            return 0;
        }
        if ((lru & 0b100110) == 0b000110) {
            return 1;
        }
        if ((lru & 0b010101) == 0b000001) {
            return 2;
        }
        return (lru & 0b001011) == 0 ? 3 : -1;
    }

    std::array<std::array<uint32_t, 4>, 64> m_tags{};
    std::array<uint8_t, 64> m_lru{};
};

} // namespace mare::stv::machine
