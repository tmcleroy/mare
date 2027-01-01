// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Whether a machine keeps up, as a choice named Automatic goes by it (frontend/auto_early.h)
#include "../frontend/auto_early.h"

#include <cstdio>

static int failed;
static void Expect(const char *what, bool is) {
    if (!is) {
        printf("FAILED: %s\n", what);
        failed++;
    }
}
// The first of `count` frames that says so, one in `each` late (0: none)
static int Slow(int count, int each) {
    mare::KeepsUp k;
    for (int i = 1; i <= count; i++) {
        if (const bool late = i % each == 0; k.Frame(late, late)) {
            return i;
        }
    }
    return 0;
}

int main() {
    Expect("every frame late: within three seconds", Slow(600, 1) > 60 && Slow(600, 1) <= 180);
    Expect("one in ten late: within five seconds", Slow(1200, 10) > 0 && Slow(1200, 10) <= 300);
    Expect("one in a thousand late: never", Slow(20000, 1000) == 0);
    { // a scene loading: half a second late, once
        mare::KeepsUp k;
        bool slow = false;
        for (int i = 0; i < 2000; i++) {
            const bool late = i >= 600 && i < 630;
            slow |= k.Frame(late, late);
        }
        Expect("half a second of loading: no", !slow);
    }
    { // (the count kept for the way back)
        mare::KeepsUp k;
        for (int i = 0; i < 160; i++) {
            k.Frame(true, true);
        }
        Expect("all of too few frames late are all of 300", k.Late(300) == 300);
        for (int i = 0; i < 300; i++) {
            k.Frame(i % 2 == 0, false);
        }
        Expect("half of 300 late", k.Late(300) == 150);
    }
    printf(failed ? "auto_early_test: %d failed\n" : "auto_early_test: ok\n", failed);
    return failed != 0;
}
