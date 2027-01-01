// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The input lag search's frames (frontend/look_time.h) never make a shown frame late, and are run where there is time.
#include "../frontend/look_time.h"

#include <cstdio>

int main() {
    int failed = 0;
    const auto check = [&](bool good, const char *what) {
        printf("  %s   %s\n", good ? "ok" : "FAILED", what);
        failed += !good;
    };
    // (a game of `work` ms a frame, a look's frame taking `look` ms, one in ten half as long again: an hour of it)
    const auto play = [](double work, double look, int &ran, int &late) {
        port::LookTime t;
        ran = late = 0;
        for (int f = 1, waited = 0; f < 216000; f++) {
            const double left = 16.7 - work;
            t.Worked(work, work);
            if (t.Need(8.35) < left) {
                const double took = f % 10 ? look : look * 1.2;
                t.Ran(took);
                ran++, waited = 0;
                late += took > left;
            } else if (++waited % 60 == 0) {
                t.Waited();
            }
        }
    };
    int ran = 0, late = 0;
    play(5, 6, ran, late);
    check(ran > 200000 && late == 0, "time enough: run, none late");
    play(10, 6, ran, late);
    check(ran == 0 && late == 0, "no time, and none run yet: never run");
    play(8, 8, ran, late);
    check(ran == 0 && late == 0, "8.7 ms left, a look of 8: not run");
    play(7, 8, ran, late);
    check(ran <= 2 && late == 0, "9.7 left: tried, too close, not again");
    port::LookTime t;
    t.Ran(20);
    t.Ran(5);
    t.Ran(12);
    check(t.Need(0) >= 15, "a slow one counts at once");
    for (int i = 0; i < 100; i++) {
        t.Waited();
    }
    check(t.Need(0) == 6.25, "and is forgotten, to the shortest there was");
    check(t.LeftBeforeRefresh(16.7) <= 0, "paced by the screen: none until a frame's work is known");
    t.Worked(5, 5);
    check(t.LeftBeforeRefresh(16.7) > 9 && t.LeftBeforeRefresh(16.7) < 10, "then what the work leaves");
    return failed != 0;
}
