// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "mdec.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstring>

namespace mare::zn {

namespace {
constexpr uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                 41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
constexpr int kWholeBlock = 0xFE00; // (also what a stream is filled up with)

int Signed10(int v) {
    return (v & 0x3FF) - (v & 0x200) * 2;
}
} // namespace

void Mdec::Reset() {
    m_in.clear();
    m_out.clear();
    m_outAt = m_command = m_left = 0;
    m_pieces = 0;
}

void Mdec::Control(uint32_t value) {
    if (value >> 31) {
        Reset();
    }
}

int Mdec::WordsAPiece() const {
    static constexpr int kWords[4] = {8, 16, 192, 128};
    return kWords[m_command >> 27 & 3];
}

uint32_t Mdec::Status() const {
    const bool busy = m_left || Waiting();
    return static_cast<uint32_t>(Waiting() == 0) << 31 | static_cast<uint32_t>(busy) << 29 | static_cast<uint32_t>(m_left != 0) << 28 |
           static_cast<uint32_t>(Waiting() != 0) << 27 | (m_command >> 25 & 15) << 23 | 4u << 16 | ((m_left - 1) & 0xFFFF);
}

uint32_t Mdec::Read() {
    if (!Waiting()) {
        return 0;
    }
    const uint32_t value = m_out[m_outAt++];
    if (m_outAt == m_out.size()) {
        m_out.clear();
        m_outAt = 0;
    }
    return value;
}

void Mdec::Command(uint32_t value) {
    if (!m_left) {
        m_command = value;
        m_in.clear();
        switch (value >> 29) {
        case 1: m_left = value & 0xFFFF; break;
        case 2: m_left = value & 1 ? 32 : 16; break;
        case 3: m_left = 32; break;
        default: break;
        }
        return;
    }
    m_in.push_back(static_cast<uint16_t>(value));
    m_in.push_back(static_cast<uint16_t>(value >> 16));
    m_left--;
    if (m_command >> 29 == 1) {
        // (a piece is tried when there may be one; the last of the data always)
        if (!m_left || m_in.size() % 64 == 0) {
            Decode();
        }
    } else if (!m_left) {
        if (m_command >> 29 == 2) {
            memcpy(m_quant, m_in.data(), m_in.size() * 2);
        } else {
            memcpy(m_scale, m_in.data(), sizeof m_scale);
        }
        m_in.clear();
    }
}

// One 8 x 8 block from the run lengths at `at`: false if they are not all there yet
bool Mdec::Block(size_t &at, int16_t (&block)[64], const uint8_t *table) const {
    memset(block, 0, sizeof block);
    while (at < m_in.size() && m_in[at] == kWholeBlock) {
        at++;
    }
    if (at >= m_in.size()) {
        return false;
    }
    int n = m_in[at++], k = 0;
    const int scale = n >> 10 & 63;
    int value = Signed10(n) * table[0];
    for (;;) {
        if (!scale) {
            value = Signed10(n) * 2;
        }
        block[scale ? kZigzag[k] : k] = static_cast<int16_t>(std::clamp(value, -0x400, 0x3FF));
        if (at >= m_in.size()) {
            return false;
        }
        n = m_in[at++];
        k += (n >> 10 & 63) + 1;
        if (k > 63) {
            break;
        }
        value = (Signed10(n) * table[k] * scale + 4) / 8;
    }
    Transform(block);
    return true;
}

void Mdec::Transform(int16_t (&block)[64]) const {
    int16_t half[64];
    const int16_t *from = block;
    int16_t *to = half;
    for (int pass = 0; pass < 2; pass++) {
        for (int x = 0; x < 8; x++) {
            for (int y = 0; y < 8; y++) {
                int sum = 0;
                for (int z = 0; z < 8; z++) {
                    sum += from[y + z * 8] * (m_scale[x + z * 8] / 8);
                }
                to[x + y * 8] = static_cast<int16_t>((sum + 0xFFF) / 0x2000);
            }
        }
        from = half;
        to = block;
    }
}

void Mdec::Decode() {
    const int depth = static_cast<int>(m_command >> 27 & 3);
    const int flip = m_command >> 26 & 1 ? 0 : 0x80;
    const uint32_t top = m_command >> 25 & 1 ? 0x8000 : 0;
    size_t from = 0;
    for (;;) {
        size_t at = from;
        int16_t block[6][64];
        if (depth < 2) { // grey, 8 x 8
            if (!Block(at, block[0], m_quant)) {
                break;
            }
            uint32_t word = 0;
            const int bits = depth ? 8 : 4, words = 32 / bits;
            for (int i = 0; i < 64; i++) {
                const uint32_t p = static_cast<uint32_t>((std::clamp<int>(block[0][i], -128, 127) ^ flip) & 0xFF);
                word |= (p >> (8 - bits)) << (i % words * bits);
                if (i % words == words - 1) {
                    m_out.push_back(word);
                    word = 0;
                }
            }
        } else { // colour: Cr, Cb and four of Y make 16 x 16
            bool whole = true;
            for (int i = 0; i < 6 && whole; i++) {
                whole = Block(at, block[i], i < 2 ? m_quant + 64 : m_quant);
            }
            if (!whole) {
                break;
            }
            uint8_t rgb[16 * 16 * 3];
            for (int y = 0; y < 16; y++) {
                for (int x = 0; x < 16; x++) {
                    const int cr = block[0][x / 2 + y / 2 * 8], cb = block[1][x / 2 + y / 2 * 8];
                    const int luma = block[2 + x / 8 + y / 8 * 2][x % 8 + y % 8 * 8];
                    // (1.402, -0.3437, -0.7143 and 1.772, in 65536ths)
                    const int part[3] = {cr * 91881 >> 16, (cb * -22525 + cr * -46812) >> 16, cb * 116130 >> 16};
                    for (int c = 0; c < 3; c++) {
                        rgb[(y * 16 + x) * 3 + c] = static_cast<uint8_t>(std::clamp(luma + part[c], -128, 127) ^ flip);
                    }
                }
            }
            const size_t had = m_out.size();
            m_out.resize(had + static_cast<size_t>(WordsAPiece()));
            if (depth == 2) {
                memcpy(&m_out[had], rgb, sizeof rgb);
            } else {
                for (int i = 0; i < 256; i++) {
                    const uint32_t p = rgb[i * 3] >> 3 | (rgb[i * 3 + 1] >> 3) << 5 | (rgb[i * 3 + 2] >> 3) << 10 | top;
                    m_out[had + static_cast<size_t>(i / 2)] |= p << (i % 2 * 16);
                }
            }
        }
        m_pieces++;
        from = at;
    }
    m_in.erase(m_in.begin(), m_in.begin() + static_cast<std::ptrdiff_t>(from));
    if (!m_left) {
        m_in.clear();
    }
}

void Mdec::Serialize(Archive &ar) {
    ar.Vec(m_in);
    ar.Vec(m_out);
    ar.Pod(m_outAt);
    ar.Pod(m_command);
    ar.Pod(m_left);
    ar.Pod(m_pieces);
    ar.Pod(m_quant);
    ar.Pod(m_scale);
}

} // namespace mare::zn
