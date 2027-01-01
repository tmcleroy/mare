// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A Dreamcast keyboard on the NAOMI's maple bus (The Typing of the Dead has one a player, on ports B and C; the MIE
// stays on port A): it answers device info, all status, reset and get condition. Its condition is the modifier keys,
// the LEDs and up to six keys held, as USB HID usage codes (4 'a' to 29 'z', 30 '1' to 39 '0', 40 Enter, 44 Space...).
//
// The replies as MAME's dc-ctrl.cpp gives them (dc_keyboard_device, BSD-3-Clause, Olivier Galibert; facts only).
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace naomicomp::maple {

// A maple frame for a keyboard: its reply (words), or nothing (no reply)
inline void KeyboardFrame(const uint32_t *data, uint32_t words, uint8_t modifiers, const uint8_t keys[6],
                          std::vector<uint32_t> &reply) {
    reply.clear();
    if (!words) {
        return;
    }
    const uint8_t command = data[0] & 0xFF, to = (data[0] >> 8) & 0xFF, from = (data[0] >> 16) & 0xFF;
    auto header = [&](uint8_t code, uint32_t length) {
        return code | (static_cast<uint32_t>(from) << 8) | (static_cast<uint32_t>(to) << 16) | (length << 24);
    };
    auto text = [](uint8_t *at, const char *s, size_t width) {
        const size_t n = strlen(s);
        for (size_t i = 0; i < width; i++) {
            at[i] = i < n ? static_cast<uint8_t>(s[i]) : ' ';
        }
    };
    switch (command) {
    case 0x01: // device info
    case 0x02: { // all status
        const uint32_t length = command == 0x01 ? 28 : 48;
        std::vector<uint32_t> body(length, 0);
        body[0] = 0x40000000u; // the keyboard function
        body[1] = 0x00201000u; // its function data
        body[2] = 0x00000008u;
        body[4] = 0x00000002u; // Japan's region, no expansion
        uint8_t *bytes = reinterpret_cast<uint8_t *>(body.data());
        text(bytes + 18, "92key Keyboard for JPN", 30);
        text(bytes + 48, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 60);
        body[27] = 0x0190015Eu; // (current drawn: 40 mA, 35 standing by)
        if (command == 0x02) {
            text(bytes + 112, "Version 1.000,1998/06/12,315-6215-AD   ,Key Scan Module: The 1st Edition. 05/20", 80);
        }
        reply.push_back(header(command == 0x01 ? 0x05 : 0x06, length));
        reply.insert(reply.end(), body.begin(), body.end());
        return;
    }
    case 0x03: // reset
        reply.push_back(header(0x07, 0));
        return;
    case 0x09: // get condition: the modifiers, the LEDs (none lit), then the six keys
        reply.push_back(header(0x08, 3));
        reply.push_back(0x40000000u);
        reply.push_back(modifiers | (static_cast<uint32_t>(keys[0]) << 16) | (static_cast<uint32_t>(keys[1]) << 24));
        reply.push_back(keys[2] | (static_cast<uint32_t>(keys[3]) << 8) | (static_cast<uint32_t>(keys[4]) << 16) |
                        (static_cast<uint32_t>(keys[5]) << 24));
        return;
    default:
        reply.push_back(header(0xFD, 0)); // (unknown command)
        return;
    }
}

} // namespace naomicomp::maple
