// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// port/first_picture.h: a black screen, or a line of text on one, is no picture yet; a logo is.
#include "../port/first_picture.h"

#include <cstdio>

int main() {
    using naomicomp::IsPicture;
    std::vector<uint32_t> screen(640 * 480, 0xFF000000u);
    auto fill = [&](int width, int height) {
        std::vector<uint32_t> made = screen;
        for (int y = 100; y < 100 + height; y++) {
            for (int x = 100; x < 100 + width; x++) {
                made[static_cast<size_t>(y) * 640 + x] = 0xFFFFFFFFu;
            }
        }
        return made;
    };
    int failed = 0;
    auto check = [&](const char *what, bool got, bool wanted) {
        if (got != wanted) {
            printf("FAILED: %s\n", what);
            failed++;
        }
    };
    check("no pixels", IsPicture({}), false);
    check("black", IsPicture(screen), false);
    check("a line of text", IsPicture(fill(200, 16)), false);
    check("a logo", IsPicture(fill(200, 100)), true);
    screen[5] = 0x00000000u; // (the alpha alone)
    check("black, the alpha not the same", IsPicture(screen), false);
    printf(failed ? "first picture: %d failed\n" : "first picture: ok\n", failed);
    return failed != 0;
}
