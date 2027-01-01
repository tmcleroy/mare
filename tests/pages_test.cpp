// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A list's pages (recomp-common/launcher/src/pages.h): which rows a page has, and the numbers shown for any page of any count.
#include "../recomp-common/launcher/src/pages.h"

#include <cstdio>

static int failed = 0;
static void Check(bool good, const char *what) {
    printf("  %s   %s\n", good ? "ok" : "FAILED", what);
    failed += !good;
}

int main() {
    ui::Pages p;
    Check(p.shown(63) == std::pair<size_t, size_t>(0, 10) && p.count(63) == 7, "63 rows: 1-10, 7 pages");
    p.page = 6;
    Check(p.shown(63) == std::pair<size_t, size_t>(60, 63), "the last page: 61-63");
    Check(p.shown(60) == std::pair<size_t, size_t>(50, 60), "three deleted: the page before");
    Check(p.shown(0) == std::pair<size_t, size_t>(0, 0) && p.count(0) == 1, "none left");
    p.page = 4;
    p.resize(25);
    Check(p.page == 1 && p.shown(63) == std::pair<size_t, size_t>(25, 50), "25 a page: the page with the row that was first");
    Check(ui::page_size("50") == 50 && ui::page_size("") == 10 && ui::page_size("7") == 10, "a size from the settings");
    Check(!ui::pages_needed(10) && ui::pages_needed(11), "no row of pages for 10 rows");
    bool good = true;
    for (size_t count = 1; count <= 60; count++) {
        for (size_t most = 5; most <= 9; most++) {
            for (size_t page = 0; page < count; page++) {
                const std::vector<int> n = ui::page_numbers(page, count, most);
                bool here = false, order = true;
                for (size_t i = 0; i < n.size(); i++) {
                    here = here || n[i] == static_cast<int>(page);
                    // (a gap stands for two pages or more, and never beside another)
                    order = order && (i == 0 || (n[i] >= 0 && n[i - 1] >= 0 ? n[i] == n[i - 1] + 1 : n[i] >= 0 || n[i - 1] >= 0));
                    order = order && (n[i] >= 0 || (i > 0 && i + 1 < n.size() && n[i + 1] - n[i - 1] > 2));
                }
                good = good && here && order && n.size() == std::min(count, most) && n.front() == 0 && n.back() == static_cast<int>(count) - 1;
            }
        }
    }
    Check(good, "the numbers: the first, the last and this one always there, in order");
    printf(failed ? "pages: %d FAILED\n" : "pages: ok\n", failed);
    return failed ? 1 : 0;
}
