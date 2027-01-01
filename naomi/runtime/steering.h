// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A driving cabinet's wheel made from a pad's stick or a d-pad (Crazy Taxi, Initial D: any driving game), and the
// Steering row that chooses how.
//
// The cabinet's wheel is an analog channel, 0x8000 straight ahead, 0x0000 to 0xFF00 from full left to full right. A
// pad's stick has a short throw where the wheel has a long one, so read straight across (Arcade) a small push turns
// the wheel far, and a d-pad's press runs it to full lock in 8 frames: a tap is a third of the wheel. Smooth and Firm
// shape it:
// - the stick: a small dead zone, then a curve that is gentle near the middle and full at the edge (part straight, part
//   cubed), and a limit on how fast the wheel follows it, so a flick turns the wheel over a few frames rather than in one
// - the d-pad and keys: the wheel turns slowly at first and faster the further it has turned, so a tap is a nudge and a
//   held press still reaches full lock (in about a third of a second, Smooth; nearly half, Firm)
// - and letting go brings the wheel back to the middle faster than it went out.
// Everything the wheel does next comes from where it is now (the channel itself) and what is held: nothing else is
// kept, so saved states, rewind and rollback have it all, and integer arithmetic only, so it is the same on every
// system (online play sends the buttons and each side makes the wheel of them).
#pragma once

#include "../recomp-common/settings.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace naomicomp::steering {

enum Feel { kArcade = 0, kSmooth = 1, kFirm = 2 };

// The row (the game's Game page; on in the Enhanced preset, Smooth; Arcade in Pure, as the board's own code read it)
inline recomp::FeatureInfo Feature() {
    return {"steering", "Game", "Steering",
            "How the stick and d-pad turn the wheel. Arcade: straight across. Smooth: gentle near the middle. "
            "Firm: gentler still.",
            recomp::kFeatureEnhanced, {"Arcade", "Smooth", "Firm"}, {"off", "smooth", "firm"}};
}

inline constexpr int kCentre = 0x8000, kFull = 0x7F00; // (the wheel's middle, and how far each way the stick turns it)

// Arcade: the wheel as the games always made it (the stick where it is past its dead zone, or the keys a step a frame:
// full lock in 8 frames, back to the middle in 4). Kept exactly, value for value
inline int Arcade(int wheel, int stick, bool left, bool right) {
    constexpr int kStickDeadZone = 4000, kTurnStep = 0x1000, kReturnStep = 0x2000;
    if (std::abs(stick) > kStickDeadZone) {
        const int beyond = std::max(0, std::abs(stick) - kStickDeadZone);
        const int by = std::min(kFull, beyond * kFull / (32767 - kStickDeadZone));
        wheel = stick < 0 ? kCentre - by : kCentre + by;
    } else {
        const int target = left && !right ? 0x0000 : right && !left ? 0xFF00 : kCentre;
        const int step = target == kCentre ? kReturnStep : kTurnStep;
        wheel = wheel < target ? std::min(target, wheel + step) : std::max(target, wheel - step);
    }
    return std::clamp(wheel, 0, 0xFF00);
}

struct Shape {
    int deadZone;   // (of the stick's 32767)
    int straight;   // (of 256: how much of the curve is straight; the rest is cubed)
    int stickOut;   // (the most the wheel follows the stick away from the middle each frame)
    int keyStart;   // (a key's first step, and the share of how far the wheel has turned added to each step: 1/keyGrow)
    int keyGrow;
    int back;       // (the most it comes back toward the middle each frame)
};
inline constexpr Shape kShapes[3] = {
    {}, // (Arcade: Arcade())
    {3000, 96, kFull / 6, 0x180, 6, 0x2000},
    {3000, 48, kFull / 9, 0x100, 8, 0x1800},
};

// Where the stick asks the wheel to be (Smooth, Firm): past the dead zone, the curve, as far each way as Arcade's
inline int StickTarget(const Shape &s, int stick) {
    const int64_t beyond = std::max(0, std::abs(stick) - s.deadZone);
    const int64_t x = std::min<int64_t>(65536, beyond * 65536 / (32767 - s.deadZone)); // (0 to 1, in 1/65536)
    const int64_t cubed = x * x / 65536 * x / 65536;
    const int64_t shaped = (s.straight * x + (256 - s.straight) * cubed) / 256;
    const int by = static_cast<int>(shaped * kFull / 65536);
    return stick < 0 ? kCentre - by : kCentre + by;
}

// The wheel this frame, from where it was, the stick (-32768..32767) and the d-pad's or keys' left and right
inline int Wheel(int feel, int wheel, int stick, bool left, bool right) {
    if (feel <= kArcade || feel > kFirm) {
        return Arcade(wheel, stick, left, right);
    }
    const Shape &s = kShapes[feel];
    const bool keys = std::abs(stick) <= s.deadZone;
    const int way = keys ? (left && !right ? -1 : right && !left ? 1 : 0) : 0;
    const int target = keys ? kCentre + way * kFull : StickTarget(s, stick);
    const int now = wheel - kCentre, want = target - kCentre;
    int next = now;
    if (want == now) {
        return std::clamp(wheel, 0, 0xFF00);
    }
    const bool outward = (want > 0 && now >= 0 && want > now) || (want < 0 && now <= 0 && want < now);
    if (!outward) {
        // (back toward the middle, or past it the other way: first to the middle at the quicker rate)
        const int toward = want > now ? 1 : -1;
        next = now + toward * s.back;
        if ((now > 0 && next < 0) || (now < 0 && next > 0)) {
            next = 0; // (the middle this frame; out the other way from the next)
        }
        if ((toward > 0 && next > want) || (toward < 0 && next < want)) {
            next = want;
        }
    } else {
        const int out = keys ? std::min(s.back, s.keyStart + std::abs(now) / s.keyGrow) : s.stickOut;
        next = want > 0 ? std::min(want, now + out) : std::max(want, now - out);
    }
    return std::clamp(kCentre + next, 0, 0xFF00);
}

} // namespace naomicomp::steering
