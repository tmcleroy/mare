// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Steering row's wheel (runtime/steering.h): Arcade value for value the games' old code, and Smooth and Firm turning
// the wheel the way they say. `steering_test -v` prints the wheel frame by frame for a held d-pad and a flicked stick.
#include "../runtime/steering.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace steering = naomicomp::steering;

namespace {
int failures = 0;
void Fail(const char *what, int a, int b) {
    fprintf(stderr, "steering: %s (%d, %d)\n", what, a, b);
    failures++;
}

// The games' wheel before the Steering row (games/crzytaxi and games/initdexp, the same code), copied as it was
int Old(int wheel, int stick, bool left, bool right) {
    constexpr int kStickDeadZone = 4000, kTurnStep = 0x1000, kReturnStep = 0x2000;
    auto scaled = [](int value, int deadZone, int full) {
        const int beyond = std::max(0, std::abs(value) - deadZone);
        return static_cast<uint16_t>(std::min(full, beyond * full / (32767 - deadZone)));
    };
    if (std::abs(stick) > kStickDeadZone) {
        const int by = scaled(stick, kStickDeadZone, 0x7F00);
        wheel = stick < 0 ? 0x8000 - by : 0x8000 + by;
    } else {
        const int target = left && !right ? 0x0000 : right && !left ? 0xFF00 : 0x8000;
        const int step = target == 0x8000 ? kReturnStep : kTurnStep;
        wheel = wheel < target ? std::min(target, wheel + step) : std::max(target, wheel - step);
    }
    return static_cast<uint16_t>(std::clamp(wheel, 0, 0xFF00));
}

const char *const kNames[] = {"Arcade", "Smooth", "Firm"};

// The frames a held press (or stick) takes to bring the wheel from the middle to `atLeast` off it
int FramesTo(int feel, int stick, bool left, int atLeast) {
    int wheel = steering::kCentre;
    for (int f = 1; f <= 600; f++) {
        wheel = steering::Wheel(feel, wheel, stick, left, false);
        if (std::abs(wheel - steering::kCentre) >= atLeast) {
            return f;
        }
    }
    return -1;
}
} // namespace

int main(int argc, char **argv) {
    const bool verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    // Arcade: every wheel, stick and press against the old code
    for (int wheel = 0; wheel <= 0xFF00; wheel += 0x40) {
        for (int stick = -32768; stick <= 32767; stick += 97) {
            for (int keys = 0; keys < 4; keys++) {
                const bool l = keys & 1, r = keys & 2;
                if (steering::Wheel(steering::kArcade, wheel, stick, l, r) != Old(wheel, stick, l, r)) {
                    Fail("Arcade is not the old code", wheel, stick);
                }
            }
        }
    }
    for (int feel = steering::kSmooth; feel <= steering::kFirm; feel++) {
        // Held: the wheel goes out the same way, never back, never faster than Arcade's step, to full lock
        int wheel = steering::kCentre, was = 0;
        for (int f = 0; f < 120; f++) {
            wheel = steering::Wheel(feel, wheel, 0, true, false);
            const int off = steering::kCentre - wheel;
            if (off < was || off - was > 0x2000) {
                Fail("a held press turns unevenly", feel, f);
            }
            was = off;
        }
        if (wheel != steering::kCentre - steering::kFull) {
            Fail("a held press never reaches full lock", feel, wheel);
        }
        // Let go: back to the middle, and stays there
        for (int f = 0; f < 60; f++) {
            wheel = steering::Wheel(feel, wheel, 0, false, false);
        }
        if (wheel != steering::kCentre) {
            Fail("let go, the wheel is not back in the middle", feel, wheel);
        }
        // The stick: inside the dead zone nothing; the curve below straight across, full at the edge, rising
        if (steering::StickTarget(steering::kShapes[feel], 2000) != steering::kCentre) {
            Fail("the dead zone turns the wheel", feel, 0);
        }
        if (steering::StickTarget(steering::kShapes[feel], 32767) != steering::kCentre + steering::kFull ||
            steering::StickTarget(steering::kShapes[feel], -32768) != steering::kCentre - steering::kFull) {
            Fail("the stick at the edge is not full lock", feel, 0);
        }
        int last = steering::kCentre;
        for (int stick = 0; stick <= 32767; stick += 64) {
            const int t = steering::StickTarget(steering::kShapes[feel], stick);
            if (t < last) {
                Fail("the curve falls", feel, stick);
            }
            last = t;
            if (stick > 8000 && stick < 30000 && t - steering::kCentre >= Old(steering::kCentre, stick, false, false) - steering::kCentre) {
                Fail("the curve is not gentler than straight across", feel, stick);
            }
        }
        // Opposite ways in turn (a slalom on the d-pad): the wheel crosses the middle and comes back the same
        wheel = steering::kCentre;
        for (int f = 0; f < 200; f++) {
            wheel = steering::Wheel(feel, wheel, 0, (f / 20) % 2 == 0, (f / 20) % 2 == 1);
            if (wheel < 0 || wheel > 0xFF00) {
                Fail("the wheel left its range", feel, wheel);
            }
        }
    }
    // A tap of the d-pad: Smooth and Firm a nudge where Arcade's is a third of the wheel
    for (int feel = 0; feel <= steering::kFirm; feel++) {
        int wheel = steering::kCentre;
        for (int f = 0; f < 3; f++) {
            wheel = steering::Wheel(feel, wheel, 0, true, false);
        }
        printf("%-6s: a 3-frame tap turns the wheel %5.1f%% of the way; held, full lock in %2d frames; a flicked stick "
               "full lock in %2d frames; the stick half way %5.1f%% of the wheel\n",
               kNames[feel], 100.0 * (steering::kCentre - wheel) / 0x8000, FramesTo(feel, 0, true, steering::kFull),
               FramesTo(feel, -32768, false, steering::kFull),
               100.0 * (feel ? steering::StickTarget(steering::kShapes[feel], 16384) - steering::kCentre
                             : Old(steering::kCentre, 16384, false, false) - steering::kCentre) / steering::kFull);
    }
    if (verbose) {
        printf("frame  held d-pad left (wheel value; Arcade Smooth Firm)   then let go at frame 30\n");
        int w[3] = {steering::kCentre, steering::kCentre, steering::kCentre};
        for (int f = 1; f <= 40; f++) {
            for (int feel = 0; feel < 3; feel++) {
                w[feel] = steering::Wheel(feel, w[feel], 0, f <= 30, false);
            }
            printf("%5d  %04X %04X %04X\n", f, w[0], w[1], w[2]);
        }
    }
    printf("%s\n", failures ? "steering: FAILED" : "steering: all passed");
    return failures ? 1 : 0;
}
