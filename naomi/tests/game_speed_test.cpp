// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The game's speed with stills and slowdowns (port/game_speed.h)
#include "../port/game_speed.h"

#include <cstdio>
#include <functional>

namespace {
    int failed = 0;
    // `frames` frames of the pattern (fresh(i): a new picture at frame i), then the speed wanted
    void Check(const char *what, int frames, const std::function<bool(int)> &fresh, int wanted, int rate = 60) {
        port::GameSpeed speed;
        speed.SetRate(rate);
        for (int i = 0; i < frames; i++) {
            speed.Frame(fresh(i));
        }
        const bool ok = speed.Percent() == wanted;
        failed += ok ? 0 : 1;
        printf("  %s %s: %d%% (wanted %d%%)\n", ok ? "ok  " : "FAIL", what, speed.Percent(), wanted);
    }
}

int main() {
    Check("full speed", 120, [](int) { return true; }, 100);
    Check("a loading screen: two seconds with no new picture", 120, [](int i) { return i < 10; }, 100);
    Check("a loading screen, then play", 200, [](int i) { return i < 10 || i >= 100; }, 100);
    Check("a slowdown to half: a picture every other frame", 121, [](int i) { return i % 2 == 0; }, 50);
    Check("a slowdown to a third", 121, [](int i) { return i % 3 == 0; }, 33);
    Check("a hitch of 20 frames, the last second", 121, [](int i) { return i < 100 || i >= 120; }, 66);
    Check("a still of exactly half a second is slow", 91, [](int i) { return i < 60 || i == 90; }, 50);
    Check("one frame more: a still", 92, [](int i) { return i < 60 || i == 91; }, 100);
    Check("a title whose picture changes every 40 frames", 400, [](int i) { return i % 40 == 0; }, 100);
    Check("a stretch still going on is not counted yet", 70, [](int i) { return i < 60; }, 100);
    Check("a game drawing 30 a second, at full speed", 121, [](int i) { return i % 2 == 0; }, 100, 30);
    Check("... slowed to 20 a second", 121, [](int i) { return i % 3 == 0; }, 66, 30);
    Check("... slowed to 15 a second", 121, [](int i) { return i % 4 == 0; }, 50, 30);
    Check("... a loading screen", 120, [](int i) { return i < 10; }, 100, 30);
    {
        // (a game that never turns the page as the board sees it: no speed known, none shown)
        port::GameSpeed speed;
        for (int i = 0; i < 300; i++) {
            speed.Frame(false);
        }
        const bool none = speed.Percent() == -1;
        speed.Frame(true);
        const bool known = speed.Percent() == 100;
        printf("  %s   no new picture since the start: none known (%s), then one: 100%% (%s)\n", none && known ? "ok" : "FAIL",
               none ? "yes" : "no", known ? "yes" : "no");
        failed += none && known ? 0 : 1;
    }
    printf(failed ? "game_speed_test: %d failed\n" : "game_speed_test: ok\n", failed);
    return failed ? 1 : 0;
}
