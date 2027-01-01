// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// port/auto_picture.h: when Automatic changes from the exact picture to the graphics card's.
#include "../port/auto_picture.h"

#include <cstdio>

int main() {
    int failed = 0;
    auto expect = [&](const char *what, bool is, bool wanted) {
        if (is != wanted) {
            printf("FAILED: %s\n", what);
            failed++;
        }
    };
    constexpr double kFrame = 16.67;
    // `blocks` of 300 frames, of which `over` in 100 take 20 ms: how often the picture changed
    auto play = [](port::AutoPicture &a, int blocks, int over) {
        int changes = 0;
        for (int i = 0; i < blocks * 300; i++) {
            changes += a.Frame(i % 100 < over ? 20 : 12);
        }
        return changes;
    };
    {
        port::AutoPicture a(kFrame);
        expect("ten slow seconds at the start", play(a, 2, 100) || a.Fast(), false);
        expect("one slow block after them", play(a, 1, 50) || a.Fast(), false);
        expect("the second: changed, once", play(a, 3, 50) == 1 && a.Fast(), true);
        expect("never again, nor back", play(a, 20, 0) == 0 && a.Fast(), true);
        a.Forget();
        expect("forgotten", a.Fast(), false);
        expect("and measured anew", play(a, 4, 50) == 1 && a.Fast(), true);
    }
    {
        port::AutoPicture a(kFrame);
        play(a, 2, 0);
        expect("an hour with one frame in ten over", play(a, 720, 10) || a.Fast(), false);
        for (int i = 0; i < 300 * 40; i++) {
            a.Frame(i % 300 == 0 ? 400 : 12); // (a long frame in each block)
        }
        expect("long frames, one a block", a.Fast(), false);
    }
    {
        port::AutoPicture a(kFrame);
        play(a, 2, 0);
        play(a, 1, 100);
        play(a, 3, 0);
        expect("a slow block, three quick, a slow one", play(a, 1, 100) || a.Fast(), false);
        play(a, 1, 0);
        expect("a slow one two blocks after another", play(a, 1, 100) == 1 && a.Fast(), true);
    }
    {
        port::AutoPicture a(kFrame);
        a.Remembered();
        expect("remembered", a.Fast() && play(a, 5, 100) == 0, true);
    }
    // Back to the exact picture. `blocks` of the card's frames, as `play`: how often it changed
    auto fast = [](port::AutoPicture &a, int blocks, int over) {
        int changes = 0;
        for (int i = 0; i < blocks * 300; i++) {
            changes += a.Back(i % 100 < over ? 20 : 12);
        }
        return changes;
    };
    auto slowExact = [&](port::AutoPicture &a, int over) { // (changed to the card's by two blocks with so many late)
        play(a, 2, 0);
        return play(a, 2, over) == 1 && a.Fast();
    };
    {
        port::AutoPicture a(kFrame);
        expect("the card's better: changed", slowExact(a, 50) && a.ExactLate() == 150, true);
        expect("the card's better: kept", fast(a, 700, 10) == 0 && a.Fast(), true);
    }
    {
        port::AutoPicture a(kFrame);
        expect("the exact one just over the limit: changed", slowExact(a, 21) && a.ExactLate() == 63, true);
        expect("the card's no trouble before the fight", fast(a, 6, 0) == 0 && a.Fast(), true);
        expect("one block slower", fast(a, 1, 50) == 0 && a.Fast(), true);
        expect("the second: back, once", fast(a, 1, 50) == 1 && !a.Fast(), true);
        expect("no third change", play(a, 40, 100) == 0 && fast(a, 40, 100) == 0 && !a.Fast(), true);
        a.Forget();
        expect("forgotten: all of it again", slowExact(a, 50), true);
    }
    {
        port::AutoPicture a(kFrame);
        slowExact(a, 50);
        expect("the card's slower: ten seconds that do not count", fast(a, 2, 100) == 0 && a.Fast(), true);
        expect("the card's slower: back", fast(a, 2, 100) == 1 && !a.Fast(), true);
    }
    {
        port::AutoPicture a(kFrame);
        slowExact(a, 90);
        expect("both slow, the card's less: kept", fast(a, 100, 60) == 0 && a.Fast(), true);
        expect("both slow, the same: kept", fast(a, 100, 90) == 0 && a.Fast(), true);
    }
    {
        port::AutoPicture a(kFrame);
        a.Remembered(63);
        auto exact = [](port::AutoPicture &p, int blocks, int over) { // (the exact picture's frames after going back)
            int told = 0;
            for (int i = 0; i < blocks * 300; i++) {
                told += p.ExactWorse(i % 100 < over ? 20 : 12);
            }
            return told;
        };
        port::AutoPicture c(kFrame), d(kFrame);
        slowExact(c, 21), fast(c, 4, 50);
        expect("back, and the exact one is no slower: remembered", !c.Fast() && exact(c, 100, 50) == 0, true);
        slowExact(d, 21), fast(d, 4, 50);
        expect("back, and the exact one is slower yet: the card's for good, told once", !d.Fast() && exact(d, 100, 80) == 1 && d.Fast() && fast(d, 40, 100) == 0 && d.Fast(), true);
        expect("remembered with its count: back too", fast(a, 4, 50) == 1 && !a.Fast(), true);
        port::AutoPicture b(kFrame);
        b.RememberedExact();
        expect("the exact one remembered", play(b, 40, 100) == 0 && !b.Fast(), true);
    }
    {
        using A = port::AutoPicture;
        const std::string kept = A::Kept(20000, "0.1.0", "direct3d12 A card", 8, 0);
        auto holds = [&](int64_t day, const char *build, const char *card, int processors, int resolution) {
            return A::Holds(kept, A::Kept(day, build, card, processors, resolution), day);
        };
        expect("kept: Fast is not Exact", A::Holds(kept, A::Kept(20000, "0.1.0", "direct3d12 A card", 8, 0, true), 20000), false);
        expect("kept: the same day", holds(20000, "0.1.0", "direct3d12 A card", 8, 0), true);
        expect("kept: 30 days later", holds(20030, "0.1.0", "direct3d12 A card", 8, 0), true);
        expect("kept: 31 days later", holds(20031, "0.1.0", "direct3d12 A card", 8, 0), false);
        expect("kept: the clock put back a month", holds(19970, "0.1.0", "direct3d12 A card", 8, 0), false);
        expect("kept: another build", holds(20001, "0.1.1", "direct3d12 A card", 8, 0), false);
        expect("kept: another card", holds(20001, "0.1.0", "direct3d12 Another", 8, 0), false);
        expect("kept: another processor", holds(20001, "0.1.0", "direct3d12 A card", 4, 0), false);
        expect("kept: another resolution", holds(20001, "0.1.0", "direct3d12 A card", 8, 1), false);
        for (const char *bad : {"", " ", "fast", "x fast: build 0.1.0", "99999999999999999999 fast: build 0.1.0"}) {
            expect("kept: not one of these", A::Holds(bad, A::Kept(20000, "0.1.0", "direct3d12 A card", 8, 0), 20000), false);
        }
    }
    {
        // A jump every five seconds, a second of slow frames after each: none of them counts
        port::AutoPicture with(kFrame), without(kFrame);
        port::AfterJump after;
        int counted = 0;
        for (int i = 0; i < 300 * 40; i++) {
            if (i % 300 == 0) {
                after.Jumped();
            }
            const double ms = i % 300 < 60 ? 40 : 12;
            without.Frame(ms);
            if (after.Counts()) {
                counted++;
                with.Frame(ms);
            }
        }
        expect("slow frames after jumps, counted: changed", without.Fast(), true);
        expect("slow frames after jumps, left out: not changed", with.Fast(), false);
        expect("the others are counted", counted == 40 * (300 - port::AfterJump::kRest), true);
    }
    printf(failed ? "%d failed\n" : "auto_picture: passed\n", failed);
    return failed ? 1 : 0;
}
