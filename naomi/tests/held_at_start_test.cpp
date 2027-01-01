// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// frontend/held_at_start.h: a button down since before the game started is not played until it is let go once.
#include "../../frontend/held_at_start.h"

#include <cstdio>

int main() {
    int failed = 0;
    auto expect = [&](const char *what, bool is, bool wanted) {
        if (is != wanted) {
            printf("FAILED: %s\n", what);
            failed++;
        }
    };
    port::HeldAtStart h;
    expect("held at the first look", h.Plays(1, 6, true, 1000), false);
    expect("another button, up", h.Plays(1, 0, false, 1000), false);
    expect("first told of a few frames later", h.Plays(1, 3, true, 1100), false);
    expect("still held an hour later", h.Plays(1, 6, true, 3600000), false);
    expect("another button pressed meanwhile", h.Plays(1, 0, true, 5000), true);
    expect("let go", h.Plays(1, 6, false, 3600001), false);
    expect("and pressed", h.Plays(1, 6, true, 3600002), true);
    expect("a second pad's own, held as it came", h.Plays(2, 0, true, 3700000), false);
    expect("the first pad's goes on", h.Plays(1, 0, true, 3700000), true);
    expect("the second's, pressed again", h.Plays(2, 0, false, 3700500) || !h.Plays(2, 0, true, 3700600), false);
    printf(failed ? "%d failed\n" : "held at start: ok\n", failed);
    return failed != 0;
}
