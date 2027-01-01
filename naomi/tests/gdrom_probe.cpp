// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Prints sectors of a GD-ROM image (for finding one's way in it): gdrom_probe FILE.chd LBA [COUNT]
#include "../machine/chd.h"
#include "../machine/gdrom.h"

#include <cstdio>
#include <cstdlib>
#include <string>

int main(int argc, char **argv) {
    if (argc < 3) {
        return 2;
    }
    naomicomp::GdRom disc;
    std::string error;
    if (!disc.Open(argv[1], error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    const unsigned lba = static_cast<unsigned>(strtoul(argv[2], nullptr, 0));
    const int count = argc > 3 ? atoi(argv[3]) : 1;
    for (int n = 0; n < count; n++) {
        uint8_t s[2048];
        if (!disc.ReadSector(lba + n, s)) {
            printf("%u: unreadable\n", lba + n);
            continue;
        }
        printf("%u:", lba + n);
        for (int i = 0; i < 48; i++) {
            printf(" %02X", s[i]);
        }
        printf("\n");
    }
    return 0;
}
