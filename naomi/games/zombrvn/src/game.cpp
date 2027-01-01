// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Zombie Revenge: the game's features, and its cabinet's analog sticks made from a pad's or a keyboard's
// (games/zombrvn/PROGRESS.md)
#include "zombrvn.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

namespace {
    namespace zr = zombrvn;

    enum Feature { kFreePlay };

    // The cabinet: each player's stick is analog, two of the I/O board's channels (player 1: 0 up and down, 1 left and
    // right; player 2: 4 and 5), 0x8000 in the middle; the game reads no direction bits in play. Here the direction bits
    // (a keyboard's keys, a pad's d-pad or stick) push it all the way, and player 1's pad's left stick as far as it is
    // pushed. Both channels run the other way from MAME's usual (PORT_REVERSE): up and left are 0xFF00
    constexpr uint16_t kUp = 0x2000, kDown = 0x1000, kLeft = 0x0800, kRight = 0x0400;
    constexpr int kStickDeadZone = 6000;

    uint16_t Axis(bool low, bool high) {
        return low && !high ? 0xFF00 : high && !low ? 0x0000 : 0x8000;
    }

    uint16_t FromStick(int value) {
        // (-32768..32767, the dead zone left out: 0x8000 less as far as it goes, so the stick's negative half is
        // the channel's high half, as the cabinet's up and left)
        const int beyond = std::max(0, std::abs(value) - kStickDeadZone);
        const int by = std::min(0x7F00, beyond * 0x7F00 / (32767 - kStickDeadZone));
        return static_cast<uint16_t>(value < 0 ? 0x8000 + by : 0x8000 - by);
    }

    void Controls(JvsInputs &in) {
        for (int p = 0; p < 2; p++) {
            const uint16_t bits = in.player[p];
            in.analog[4 * p + 0] = Axis(bits & kUp, bits & kDown);
            in.analog[4 * p + 1] = Axis(bits & kLeft, bits & kRight);
        }
        if (std::abs(in.padAxes[1]) > kStickDeadZone) {
            in.analog[0] = FromStick(in.padAxes[1]);
        }
        if (std::abs(in.padAxes[0]) > kStickDeadZone) {
            in.analog[1] = FromStick(in.padAxes[0]);
        }
    }

    uint32_t Read32(Naomi &naomi, uint32_t address) {
        uint32_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    void Write32(Naomi &naomi, uint32_t address, uint32_t v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        Controls(naomi.mie.inputs);
        // Free play: the credits kept up (two players can join)
        if (on(kFreePlay) && Read32(naomi, zr::kCredits) < 2) {
            Write32(naomi, zr::kCredits, 9);
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
        };
        g.wideDescription = "16:9 in play and its scenes: more of each place, nothing stretched. The fighter select stays 4:3 in "
                            "the middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        return g;
    }();
    return game;
}

} // namespace naomicomp
