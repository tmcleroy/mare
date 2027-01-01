// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The 93C46, 64 words of 16 bits kept with the power off, on a wire each way: the settings of Sega's boards (ST-V, Model 2).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace mare {

struct Eeprom93c46 {
    static constexpr size_t kSize = 128;
    uint8_t *bytes = nullptr; // the 64 words, high byte first (Machine::Kept has them)
    bool changed = false; // (since the port last looked: not a part of the board's state)
    struct {
        bool select = false, clock = false, out = true, writable = false;
        uint32_t shift = 0;
        uint8_t bits = 0, phase = 0, address = 0; // phase: 0 waiting for the start bit, 1 the command, 2 reading, 3 a word coming in, 4 done
        uint8_t command = 0;
    } s;
    void Lines(bool select, bool clock, bool in);
};

inline void Eeprom93c46::Lines(bool select, bool clock, bool in) {
    if (!select) {
        s.select = false;
        s.clock = clock;
        s.phase = 0;
        s.bits = 0;
        s.shift = 0;
        s.out = true;
        return;
    }
    const bool rise = clock && !s.clock;
    s.select = true;
    s.clock = clock;
    if (!rise) {
        return;
    }
    switch (s.phase) {
    case 0:
        if (in) {
            s.phase = 1;
            s.bits = 0;
            s.shift = 0;
        }
        break;
    case 1: // two bits of command, six of address
        s.shift = (s.shift << 1) | in;
        if (++s.bits < 8) {
            break;
        }
        s.command = static_cast<uint8_t>(s.shift >> 6 & 3);
        s.address = static_cast<uint8_t>(s.shift & 63);
        s.bits = 0;
        s.phase = 4;
        if (s.command == 2) {
            s.shift = static_cast<uint32_t>(bytes[s.address * 2] << 8 | bytes[s.address * 2 + 1]);
            s.out = false; // (a 0 before the word)
            s.phase = 2;
        } else if (s.command == 1) {
            s.shift = 0;
            s.phase = 3;
        } else if (s.command == 3) {
            if (s.writable) {
                bytes[s.address * 2] = bytes[s.address * 2 + 1] = 0xFF;
                changed = true;
            }
        } else {
            switch (s.address >> 4) {
            case 0: s.writable = false; break;
            case 3: s.writable = true; break;
            case 2:
                if (s.writable) {
                    memset(bytes, 0xFF, kSize);
                    changed = true;
                }
                break;
            default:
                s.shift = 0;
                s.phase = 3;
                break;
            }
        }
        break;
    case 2:
        s.out = s.shift >> 15 & 1;
        s.shift <<= 1;
        if (++s.bits == 16) { // (and on to the next word)
            s.bits = 0;
            s.address = (s.address + 1) & 63;
            s.shift = static_cast<uint32_t>(bytes[s.address * 2] << 8 | bytes[s.address * 2 + 1]);
        }
        break;
    case 3:
        s.shift = (s.shift << 1) | in;
        if (++s.bits == 16) {
            if (s.writable) {
                for (unsigned i = 0; i < 64; i++) {
                    if (s.command == 0 || i == s.address) {
                        bytes[i * 2] = static_cast<uint8_t>(s.shift >> 8);
                        bytes[i * 2 + 1] = static_cast<uint8_t>(s.shift);
                    }
                }
                changed = true;
            }
            s.out = true; // (ready at once)
            s.phase = 4;
        }
        break;
    default: break;
    }
}

} // namespace mare
