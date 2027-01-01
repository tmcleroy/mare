// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// port/hud_cover.h: the lines down the sides kept clear of the replay viewer's bar.
#include "../port/hud_cover.h"

#include <cstdio>

using naomicomp::HudLine;

int main() {
    int failed = 0;
    auto expect = [&](const char *what, bool is) {
        if (!is) {
            printf("FAILED: %s\n", what);
            failed++;
        }
    };
    std::vector<HudLine> lines;
    for (int i = 0; i < 7; i++) {
        lines.push_back({0.03f, 0.30f + 0.062f * static_cast<float>(i), -1, std::to_string(i)});
        lines.push_back({0.97f, 0.30f + 0.062f * static_cast<float>(i), 1, std::to_string(i)});
    }
    lines.push_back({0.5f, 0.89f, 0, "notice"});
    lines.push_back({0.005f, 0.95f, -1, "fps", 255, 255, 255, true});
    lines.push_back({0.03f, 0.76f, -1, "numbers"});
    const size_t all = lines.size();
    expect("no bar: as they were", naomicomp::ClearOfBar(lines, 0, 0).size() == all);
    expect("its thin line: as they were", naomicomp::ClearOfBar(lines, 0.99f, 1).size() == all);
    {
        const auto left = naomicomp::ClearOfBar(lines, 0.65f, 1);
        // (the last two inputs of each side and the numbers under them)
        expect("along the bottom: the covered ones left out", left.size() == all - 5);
        expect("the newest where it was", left[0].text == "0" && left[0].y == lines[0].y);
        bool clear = true;
        for (const HudLine &line : left) {
            clear &= line.align == 0 || line.small || line.y + naomicomp::kSideLine <= 0.65f;
        }
        expect("none under it", clear);
    }
    {
        const auto left = naomicomp::ClearOfBar(lines, 0.175f, 0.50f);
        bool clear = true, newest = false, numbers = false;
        for (const HudLine &line : left) {
            clear &= line.align == 0 || line.small || line.y >= 0.50f;
            newest |= line.text == "0";
            numbers |= line.text == "numbers" && line.y == 0.76f;
        }
        expect("up under the health: all below it", clear);
        expect("the newest among them, the numbers where they were", newest && numbers);
    }
    printf(failed ? "%d failed\n" : "hud_cover: passed\n", failed);
    return failed ? 1 : 0;
}
