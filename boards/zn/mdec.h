// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The PlayStation's picture decoder (MDEC), which plays the games' movies: packed blocks go in by DMA channel 0, and pictures
// come out by channel 1. After psx-spx.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mare {
class Archive;
}

namespace mare::zn {

class Mdec {
public:
    void Reset();
    void Command(uint32_t value);
    void Control(uint32_t value);
    uint32_t Status() const;
    uint32_t Read();
    // What has been decoded and not yet read, in words
    size_t Waiting() const {
        return m_out.size() - m_outAt;
    }
    // Pieces of picture (16 x 16, or 8 x 8 in grey) decoded since last asked, for what it costs
    int TakePieces() {
        const int n = m_pieces;
        m_pieces = 0;
        return n;
    }
    int WordsAPiece() const;
    int BlocksAPiece() const { // of 8 x 8: a colour piece has four of brightness and two of colour
        return m_command >> 28 & 1 ? 6 : 1;
    }
    void Serialize(Archive &ar);

private:
    void Decode();
    bool Block(size_t &at, int16_t (&block)[64], const uint8_t *table) const;
    void Transform(int16_t (&block)[64]) const;

    std::vector<uint16_t> m_in; // what is not yet a whole piece
    std::vector<uint32_t> m_out;
    uint32_t m_outAt = 0, m_command = 0, m_left = 0;
    int32_t m_pieces = 0;
    uint8_t m_quant[128] = {};
    int16_t m_scale[64] = {};
};

} // namespace mare::zn
