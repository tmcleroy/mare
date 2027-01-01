// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "m1.h"

#include <cstring>

namespace naomicomp {

namespace {
    // The word the board makes of four ROM bytes, before the mask
    uint32_t Mixed(const std::vector<uint8_t> &rom, uint32_t at) {
        auto byte = [&](uint32_t o) -> uint32_t { return o < rom.size() ? rom[o] : 0xFF; };
        const uint32_t a = byte(at), b = byte(at + 1), c = byte(at + 2), d = byte(at + 3);
        return ((b ^ d) << 24) | ((a ^ c) << 16) | (b << 8) | a;
    }
} // namespace

uint32_t M1Decoder::NextWord() {
    const uint32_t v = m_mask ^ Mixed(*m_rom, m_address);
    m_address += 4;
    return v;
}

uint32_t M1Decoder::Look(int bits) {
    if (bits > m_count) {
        m_bits = (m_bits << 32) | NextWord();
        m_count += 32;
    }
    return static_cast<uint32_t>(m_bits >> (m_count - bits)) & ((1u << bits) - 1);
}

void M1Decoder::Start(const std::vector<uint8_t> &rom, uint32_t address, uint32_t mask) {
    m_rom = &rom;
    m_address = address;
    m_mask = mask;
    m_bits = 0;
    m_count = 0;
    m_hasHistory = false;
    m_ended = false;
    m_have = m_at = 0;
    produced = 0;
    for (uint8_t &d : m_dict) {
        d = static_cast<uint8_t>(Get(8));
    }
    Fill();
}

void M1Decoder::Put(uint8_t byte) {
    // (with the dictionary's flag, each byte is told as its difference from the one two before)
    if (m_dict[0] & 64) {
        if (m_have < 2) {
            m_buffer[m_have] = m_hasHistory ? static_cast<uint8_t>(m_history[m_have] - byte) : byte;
        } else {
            m_buffer[m_have] = static_cast<uint8_t>(m_buffer[m_have - 2] - byte);
        }
    } else {
        m_buffer[m_have] = byte;
    }
    m_have++;
}

void M1Decoder::Fill() {
    // (only refilled when empty, so the history is the last two bytes of the previous fill)
    while (m_have < m_buffer.size() && !m_ended) {
        switch (Look(3)) {
        case 0: case 1: {
            Skip(2);
            const uint32_t at = Get(2);
            Put(at ? m_dict[at] : static_cast<uint8_t>(Get(8)));
            break;
        }
        case 2:
            Skip(3);
            Put(m_dict[Get(2) + 4]);
            break;
        case 3:
            Skip(3);
            Put(m_dict[Get(3) + 8]);
            break;
        case 4: case 5:
            Skip(2);
            Put(m_dict[Get(5) + 16]);
            break;
        default: {
            Skip(2);
            const uint32_t at = Get(6) + 48;
            if (at == 111) {
                m_ended = true;
            } else {
                Put(m_dict[at]);
            }
            break;
        }
        }
    }
}

void M1Decoder::Read(uint8_t *out, uint32_t count) {
    while (count) {
        if (m_at == m_have) {
            if (m_ended) {
                std::memset(out, 0, count);
                return;
            }
            if (m_have >= 2) {
                m_history[0] = m_buffer[m_have - 2];
                m_history[1] = m_buffer[m_have - 1];
                m_hasHistory = true;
            }
            m_have = m_at = 0;
            Fill();
            continue;
        }
        const uint32_t take = std::min(count, m_have - m_at);
        std::memcpy(out, &m_buffer[m_at], take);
        out += take;
        count -= take;
        m_at += take;
        produced += take;
    }
}

bool SolveM1Mask(const std::vector<uint8_t> &rom, const std::vector<std::pair<uint32_t, uint32_t>> &streams, uint32_t &mask) {
    if (streams.empty()) {
        return false;
    }
    // The dictionaries without the mask: byte i of a stream is lane (3 - i % 4) of word i / 4
    std::vector<std::array<uint8_t, 111>> dicts;
    for (const auto &[start, size] : streams) {
        std::array<uint8_t, 111> d{};
        for (int i = 0; i < 111; i++) {
            const uint32_t word = Mixed(rom, start + static_cast<uint32_t>(i / 4) * 4);
            d[i] = static_cast<uint8_t>(word >> (8 * (3 - i % 4)));
        }
        dicts.push_back(d);
    }
    // Lane 3 (the first byte of each word) taken as unmasked: masks that differ only by one value in all four lanes
    // leave the values as different as before, so they are told apart by decoding below. The other lanes' values
    // are chosen one lane at a time, each kept only if its values stay clear of those already placed.
    std::vector<uint32_t> relative;
    auto place = [&](uint32_t lanes, int lane, auto &&self) -> void {
        if (lane < 0) {
            relative.push_back(lanes);
            return;
        }
        for (uint32_t k = 0; k < 256; k++) {
            const uint32_t trial = lanes | (k << (8 * lane));
            bool clear = true;
            for (const auto &d : dicts) {
                uint8_t seen[256] = {};
                for (int i = 1; i < 111 && clear; i++) {
                    const int l = 3 - i % 4;
                    if (l < lane) {
                        continue; // (not placed yet)
                    }
                    const uint8_t v = d[i] ^ static_cast<uint8_t>(trial >> (8 * l));
                    clear = !seen[v]++;
                }
                if (!clear) {
                    break;
                }
            }
            if (clear) {
                self(trial, lane - 1, self);
            }
        }
    };
    place(0, 2, place);
    // Each with each of the 256 common values: the one whose streams decode to their full length
    std::vector<uint8_t> out(4096);
    for (uint32_t lanes : relative) {
        for (uint32_t common = 0; common < 256; common++) {
            const uint32_t candidate = lanes ^ (common * 0x01010101u);
            bool fits = true;
            for (const auto &[start, size] : streams) {
                M1Decoder decoder;
                decoder.Start(rom, start, candidate);
                for (uint32_t done = 0; done < size && fits; done += static_cast<uint32_t>(out.size())) {
                    decoder.Read(out.data(), std::min<uint32_t>(static_cast<uint32_t>(out.size()), size - done));
                    // (the size the game knows is rounded up: a stream may end up to 64 bytes before it)
                    if (decoder.Ended() && decoder.produced + 64 < size) {
                        fits = false;
                    }
                }
                if (!fits) {
                    break;
                }
            }
            if (fits) {
                mask = candidate;
                return true;
            }
        }
    }
    return false;
}

} // namespace naomicomp
