// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Atomiswave's controls: each player's stick and buttons is a Dreamcast controller on the maple bus (player 1 on
// port A, player 2 on port B; the four-player board adds C and D), answering device info, reset and get condition.
// Coins and the cabinet's switches are not on the maple bus: the coin chutes read at 0x00600280 (AwIo).
//
// The replies and the button bits (active low) as MAME's dc-ctrl.cpp and dc_atomiswave.cpp give them (BSD-3-Clause /
// LGPL-2.1+, Olivier Galibert and others; facts only).
#pragma once

#include "mie.h" // (JvsInputs: the controls as the frontend gives them, the same for both boards)

#include <cstdint>
#include <cstring>
#include <vector>

namespace naomicomp {

namespace aw {

    // The two button bytes of a Dreamcast controller as the Atomiswave wires them (bits low when held)
    inline uint16_t PadBits(uint16_t player, bool test, bool service, bool first) {
        uint8_t b0 = 0xFF, b1 = 0xFF;
        auto held = [&](uint16_t bit) { return (player & bit) != 0; };
        if (held(0x0400)) b0 &= ~0x80; // right
        if (held(0x0800)) b0 &= ~0x40; // left
        if (held(0x1000)) b0 &= ~0x20; // down
        if (held(0x2000)) b0 &= ~0x10; // up
        if (held(0x8000)) b0 &= ~0x08; // start
        if (held(0x0200)) b0 &= ~0x04; // button 1
        if (held(0x0100)) b0 &= ~0x02; // button 2
        if (held(0x0080)) b0 &= ~0x01; // button 3
        if (held(0x0040)) b1 &= ~0x04; // button 4
        if (held(0x0020)) b1 &= ~0x02; // button 5
        if (held(0x0010)) b1 &= ~0x01; // button 6
        if (first && test) b1 &= ~0x40;          // (the board's test switch, on player 1's pad)
        if (held(0x4000) || (first && service)) b1 &= ~0x20; // service
        return static_cast<uint16_t>(b0 | (b1 << 8));
    }

    // A maple frame for a controller: its reply (words), or nothing (no reply)
    inline void ControllerFrame(const uint32_t *data, uint32_t words, uint16_t pad, std::vector<uint32_t> &reply) {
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
            body[0] = 0x01000000u; // the controller function
            body[1] = 0xFFFF0000u; // its two button bytes, no axes (as MAME's pad for the Atomiswave answers)
            body[4] = 0x000000FFu; // every region, no expansion
            uint8_t *bytes = reinterpret_cast<uint8_t *>(body.data());
            text(bytes + 18, "Dreamcast Controller", 30);
            text(bytes + 48, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 60);
            body[27] = 0x01F401AEu;
            if (command == 0x02) {
                text(bytes + 112, "Version 1.000,1998/05/11,315-6215-AB   ,Analog Module: The 4th Edition. 05/08", 80);
            }
            reply.push_back(header(command == 0x01 ? 0x05 : 0x06, length));
            reply.insert(reply.end(), body.begin(), body.end());
            return;
        }
        case 0x03: // reset
            reply.push_back(header(0x07, 0));
            return;
        case 0x09: // get condition: the buttons, the triggers (none), the stick's axes (centred)
            reply.push_back(header(0x08, 3));
            reply.push_back(0x01000000u);
            reply.push_back(pad);
            reply.push_back(0x80808080u);
            return;
        default:
            reply.push_back(header(0xFD, 0)); // (unknown command)
            return;
        }
    }

} // namespace aw

// The board's own I/O at 0x00600000: the coin chutes and the controller-type register
struct AwIo {
    // Each coin the frontend adds (JvsInputs::coins) holds that chute's switch low for a few frames
    uint16_t seenCoins[2] = {};
    uint8_t coinFrames[2] = {};
    uint32_t controllerType = 0;
    void Frame(const JvsInputs &in) {
        for (int i = 0; i < 2; i++) {
            if (in.coins[i] != seenCoins[i]) {
                seenCoins[i] = in.coins[i];
                coinFrames[i] = 6;
            } else if (coinFrames[i]) {
                coinFrames[i]--;
            }
        }
    }
    uint32_t Read(uint32_t offset) const {
        if (offset == 0x280) {
            return 0xF & ~((coinFrames[0] > 3 ? 1u : 0u) | (coinFrames[1] > 3 ? 2u : 0u));
        }
        if (offset == 0x284) {
            return controllerType;
        }
        return 0;
    }
    void Write(uint32_t offset, uint32_t v) {
        if (offset == 0x284) {
            controllerType = v & 0xF0;
        }
    }
};

} // namespace naomicomp
