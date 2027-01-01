// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A recording that plays differently than it was recorded (frontend/replay_viewer.h): the player is told once, whatever is sought or
// watched again, and it goes on to its end; one that plays the same says nothing; the next one opened says it again.
#include "../frontend/replay_viewer.h"

#include <cstdio>
#include <cstring>

int main() {
    int failed = 0;
    const auto check = [&](bool good, const char *what) {
        printf("  %s   %s\n", good ? "ok" : "FAILED", what);
        failed += !good;
    };
    std::vector<uint8_t> state(100'000, 1);
    uint32_t differsFrom = 0;
    int told = 0;
    port::ReplayViewer v;
    v.host.keep = [&](std::vector<uint8_t> &to) { to = state; };
    v.host.putBack = [&](const std::vector<uint8_t> &from) {
        state = from;
        return true;
    };
    v.host.run = [&](uint32_t at, bool) { std::memcpy(state.data(), &at, 4); };
    v.host.inStep = [&](uint32_t frames) { return !differsFrom || frames < differsFrom; };
    v.host.differs = [&] { told++; };
    const auto watch = [&] {
        for (int n = 0; n < 5000 && !v.Over(); n++) {
            v.Tick(0);
        }
        return v.Over() && v.At() == 1000;
    };
    v.Open(state, 1000, {}, 60, "MADE UP", true);
    check(watch() && told == 0 && !v.OutOfStep(), "the same: nothing said");
    differsFrom = 400;
    v.Open(state, 1000, {}, 60, "MADE UP", true);
    check(watch() && told == 1 && v.OutOfStep(), "another way from frame 400: said once, and on to its end");
    v.Seek(0, true);
    check(watch() && told == 1 && v.OutOfStep(), "watched again: not said again");
    v.Open(state, 1000, {}, 60, "MADE UP", true);
    check(watch() && told == 2, "opened again: said again");
    failed ? printf("a recording that differs: %d FAILED\n", failed) : printf("a recording that differs: ok\n");
    return failed ? 1 : 0;
}
