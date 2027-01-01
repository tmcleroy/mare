// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Our 3D maths beside a real console's: every register before and after 1,150 random commands, from the log in JaCzekanski's
// ps1-tests (gte-fuzz/gte_valid_0xc0ffee_50.log; not ours, not in this repository).
//   gte_log LOG
#include "../../../cpus/r3000/gte.h"

#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <string>

int main(int argc, char **argv) {
    FILE *f = argc > 1 ? fopen(argv[1], "r") : nullptr;
    if (!f) {
        fprintf(stderr, "gte_log LOG\n");
        return 2;
    }
    struct Count {
        int tests = 0, wrong = 0;
    };
    std::map<std::string, Count> counts;
    std::map<int, int> registers;
    auto gte = std::make_unique<mare::Gte>();
    char line[256], name[16] = "none";
    int test = 0, shown = 0;
    bool bad = false;
    while (fgets(line, sizeof line, f)) {
        int reg = 0, sf = 0, lm = 0, tx = 0, vx = 0, mx = 0;
        unsigned value = 0, op = 0;
        if (sscanf(line, "Test %d", &test) == 1) {
            gte = std::make_unique<mare::Gte>();
            snprintf(name, sizeof name, "none");
            bad = false;
        } else if (sscanf(line, "> r[%d] = 0x%x", &reg, &value) == 2) {
            reg < 32 ? gte->WriteData(reg, value) : gte->WriteControl(reg - 32, value);
        } else if (sscanf(line, "GTE 0x%x %15s (sf=%d, lm=%d, tx=%d, vx=%d, mx=%d)", &op, name, &sf, &lm, &tx, &vx, &mx) == 7) {
            gte->Run(0x4A000000u | static_cast<uint32_t>(sf << 19 | mx << 17 | vx << 15 | tx << 13 | lm << 10) | op);
        } else if (sscanf(line, "< r[%d] = 0x%x", &reg, &value) == 2) {
            const uint32_t ours = reg < 32 ? gte->ReadData(reg) : gte->ReadControl(reg - 32);
            if (ours != value) {
                bad = true;
                registers[reg]++;
                if (shown++ < 24) {
                    printf("test %d %s sf %d lm %d tx %d vx %d mx %d: r%d console %08x ours %08x\n", test, name, sf, lm, tx, vx, mx, reg, value, ours);
                }
            }
            if (reg == 63) {
                counts[name].tests++;
                counts[name].wrong += bad;
            }
        }
    }
    int tests = 0, wrong = 0;
    for (const auto &[n, c] : counts) {
        printf("%-6s %3d of %3d wrong\n", n.c_str(), c.wrong, c.tests);
        tests += c.tests;
        wrong += c.wrong;
    }
    for (const auto &[r, n] : registers) {
        printf("r%d %d times\n", r, n);
    }
    printf("%d commands, %d wrong\n", tests, wrong);
    return tests == 0 || wrong;
}
