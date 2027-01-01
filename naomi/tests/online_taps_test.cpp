// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Short taps kept while an online match waits (port/online_taps.h)
#include "../port/online_taps.h"

#include <cstdio>
#include <vector>

namespace {
    int failed = 0;
    void Check(const char *what, const std::vector<uint16_t> &got, const std::vector<uint16_t> &wanted) {
        printf("%s: %s\n", got == wanted ? "PASS" : "FAIL", what);
        failed += got != wanted;
    }
    uint16_t Run(port::OnlineTaps &taps, uint16_t held, uint64_t now) {
        const uint16_t given = taps.Look(held, now);
        taps.Taken();
        return given;
    }
} // namespace

int main() {
    constexpr uint16_t kLP = 0x200, kHP = 0x100, kLeft = 0x800;
    {
        port::OnlineTaps t;
        Check("no wait: what is held, on its own frame", {Run(t, 0, 0), Run(t, kLP, 16), Run(t, kLP, 33), Run(t, 0, 50)}, {0, kLP, kLP, 0});
    }
    {
        port::OnlineTaps t;
        Run(t, 0, 0);
        t.Look(kLP, 10), t.Look(kLP, 11), t.Look(0, 25);
        const bool late = t.Late();
        Check("a tap inside a wait: a frame of it, then let go", {Run(t, 0, 40), Run(t, 0, 57), uint16_t(late), uint16_t(t.Late())}, {kLP, 0, 1, 0});
    }
    {
        port::OnlineTaps t;
        Run(t, kLeft, 0);
        for (const uint16_t held : {uint16_t(kLeft | kLP), kLeft, uint16_t(kLeft | kLP), kLeft}) {
            t.Look(held, 20);
        }
        Check("two taps with a direction held, in order", {Run(t, kLeft, 30), Run(t, kLeft, 47), Run(t, kLeft, 64), Run(t, kLeft, 80), Run(t, kLeft, 97)},
              {uint16_t(kLeft | kLP), kLeft, uint16_t(kLeft | kLP), kLeft, kLeft});
    }
    {
        port::OnlineTaps t;
        Run(t, 0, 0);
        t.Look(kLP, 10), t.Look(0, 30);
        Check("a wait over 100 ms: from what is held as it ends", {Run(t, kHP, 111), Run(t, 0, 128)}, {kHP, 0});
    }
    {
        port::OnlineTaps t;
        Run(t, 0, 0);
        for (const uint16_t held : {kLP, uint16_t(0), kLP, uint16_t(0), kLP}) {
            t.Look(held, 20);
        }
        Check("a fifth change: from what is held as it ends", {Run(t, 0, 30), Run(t, kHP, 47)}, {0, kHP});
    }
    return failed != 0;
}
