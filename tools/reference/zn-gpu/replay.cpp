// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Our GPU alone, given the words of a log: replay LOG VRAM_IN VRAM_OUT [board, or old: the older chip; both with 2 MB], with 1 MB of memory (1024 x 512) as the console's
// core has, so that the two can be compared (docs in run.sh).
#include "../../../boards/zn/gpu.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char **argv) {
    if (argc < 4) {
        return 2;
    }
    mare::zn::Gpu gpu;
    const size_t rows = argc > 4 ? 1024 : 512, pixels = 1024 * rows;
    gpu.SetOld(argc > 4 && !strcmp(argv[4], "old"));
    gpu.SetRows(static_cast<int>(rows));
    FILE *in = fopen(argv[2], "rb");
    if (!in || fread(gpu.vram.data(), 2, pixels, in) != pixels) {
        return 1;
    }
    fclose(in);
    FILE *log = fopen(argv[1], "r");
    int port;
    unsigned word;
    while (log && fscanf(log, "%d %x", &port, &word) == 2) {
        if (port) {
            gpu.Control(word);
        } else {
            gpu.Command(word);
            // (a picture read back: thrown away, as the bench does)
            while (gpu.Status(false) & 1u << 27) {
                gpu.ReadData();
            }
        }
    }
    FILE *out = fopen(argv[3], "wb");
    fwrite(gpu.vram.data(), 2, pixels, out);
    fclose(out);
    return 0;
}
