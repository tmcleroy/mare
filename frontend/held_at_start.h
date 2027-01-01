// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// A gamepad's inputs that were down already when the game first read it: not played until they are let go once. A button
// held from before (the A that started the game in the launcher, an arcade stick with a switch stuck or a turbo lock on)
// would otherwise start a game, or change its options, by itself. The boards' own keys are not touched by this.
#pragma once

#include <array>
#include <cstdint>

namespace port {

class HeldAtStart {
public:
    // `held`: an input (0-63) of gamepad `pad` is down at `now` (ms). Whether the game is to have it
    bool Plays(uint32_t pad, int input, bool held, uint64_t now) {
        Pad &p = Of(pad, now);
        const uint64_t bit = uint64_t(1) << (input & 63);
        if (!held) {
            p.ignored &= ~bit;
            return false;
        }
        // (a driver may report the first state a few frames after the pad is opened)
        if (now - p.since < kFirstLook) {
            p.ignored |= bit;
        }
        return !(p.ignored & bit);
    }

private:
    static constexpr uint64_t kFirstLook = 250;
    struct Pad {
        uint32_t id = 0; // (0: none, as SDL_JoystickID; one unplugged and back has a new id)
        uint64_t since = 0, ignored = 0;
    };
    Pad &Of(uint32_t id, uint64_t now) {
        for (Pad &p : m_pads) {
            if (p.id == id) {
                return p;
            }
        }
        Pad &p = m_pads[m_next++ % m_pads.size()];
        p = {id, now, 0};
        return p;
    }
    std::array<Pad, 8> m_pads;
    unsigned m_next = 0;
};

} // namespace port
