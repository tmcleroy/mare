// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// replay LOG RAM OUT : our sound unit given the same log as the core's (bench.vhd)
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#define private public // (RAM is put in from outside, as the bench does)
#include "../../../boards/zn/spu.h"
#undef private

int main(int argc, char **argv) {
    FILE *log = argc > 3 ? fopen(argv[1], "r") : nullptr, *ram = argc > 3 ? fopen(argv[2], "rb") : nullptr, *out = argc > 3 ? fopen(argv[3], "w") : nullptr;
    if (!log || !ram || !out) {
        return 1;
    }
    mare::zn::Spu spu;
    if (fread(spu.m_ram.data(), 1, spu.m_ram.size(), ram) != spu.m_ram.size()) {
        return 1;
    }
    unsigned kind, place, value;
    while (fscanf(log, "%u %u %u", &kind, &place, &value) == 3) {
        const uint16_t half = static_cast<uint16_t>(value);
        if (kind == 1) {
            spu.Write(place, half);
        } else if (kind == 2) {
            memcpy(&spu.m_ram[place], &half, 2);
        } else {
            int16_t l, r;
            spu.Sample(l, r);
            fprintf(out, "%d %d %d\n", l, r, spu.TakeInterrupt());
        }
    }
    fclose(out);
}
