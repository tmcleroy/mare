// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Aim sensitivity (port/light_gun.h): at 5 a sight moves as it did before the setting, each step up is quicker, for the sticks,
// the direction keys and the gyro alike, and the mouse points where it is at any.
#include <cstdio>

#if __has_include(<SDL3/SDL.h>)
#include "../port/light_gun.h"

int main() {
    int failed = 0;
    const auto expect = [&](const char *what, bool right) {
        if (!right) {
            printf("FAILED: %s\n", what);
            failed++;
        }
    };
    // (how far right of the middle a sight is after `frames`)
    const auto moved = [](int sensitivity, uint16_t bits, int16_t stick, float turn, int frames) {
        port::LightGuns guns;
        const int16_t sticks[4] = {stick, 0, 0, 0};
        const float gyro[3] = {0, turn, 0};
        for (int n = 0; n < frames; n++) {
            guns.Frame(0, bits, sticks, turn != 0 ? gyro : nullptr, sensitivity);
        }
        return guns.X(0) - 320;
    };
    constexpr uint16_t kRight = 0x0400;
    expect("5: the stick all the way over, 14 pixels a frame", moved(5, 0, 32767, 0, 10) == 140);
    expect("5: a direction key, 8 pixels a frame", moved(5, kRight, 0, 0, 10) == 80);
    expect("5: the gyro, a sixth of a radian in ten frames", moved(5, 0, 0, -1, 10) == 102);
    for (int s = 0; s < 10; s++) {
        expect("a step up is quicker with the stick", moved(s + 1, 0, 32767, 0, 5) > moved(s, 0, 32767, 0, 5));
        expect("a step up is quicker with a key", moved(s + 1, kRight, 0, 0, 5) > moved(s, kRight, 0, 0, 5));
        expect("a step up is quicker with the gyro", moved(s + 1, 0, 0, -2, 5) > moved(s, 0, 0, -2, 5));
    }
    expect("0 still moves", moved(0, kRight, 0, 0, 10) == 32);
    port::LightGuns guns;
    const int16_t still[4] = {};
    guns.Mouse(0.25f, 0.5f);
    guns.Frame(0, 0, still, nullptr, 10);
    expect("the mouse points where it is", guns.X(0) == 160 && guns.Y(0) == 240);
    if (!failed) {
        printf("light_gun_test: ok\n");
    }
    return failed != 0;
}
#else
int main() {
    printf("light_gun_test: no SDL3, not run\n");
    return 0;
}
#endif
