// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The replay viewer's moments (frontend/viewer_moment.h) with a board whose state ends in a part that is there only when in
// use, as the ZN's (Newest controls) and the Model 2's do: read back the same, with and without it. `make check-moments`
#include "../frontend/viewer_moment.h"

#include <cstdio>

namespace {
struct Board {
    uint32_t frame = 0;
    std::vector<uint32_t> late; // (what is there only when in use)
    void Serialize(mare::Archive &ar) {
        ar.Pod(frame);
        if (ar.Saving() ? late.empty() : ar.AtEnd()) {
            late.clear();
            return;
        }
        ar.Vec(late);
    }
};
} // namespace

int main() {
    int failed = 0;
    for (const std::vector<uint32_t> &late : {std::vector<uint32_t>{}, std::vector<uint32_t>{7, 8, 9}}) {
        for (const std::vector<uint8_t> &counted : {std::vector<uint8_t>{}, std::vector<uint8_t>{1, 2, 3, 4, 5}}) {
            Board was;
            was.frame = 1234;
            was.late = late;
            std::vector<uint8_t> moment, read{9};
            port::WriteMoment(moment, was, counted);
            Board now;
            now.late = {1};
            const bool ok = port::ReadMoment(moment, now, read) && now.frame == 1234 && now.late == late && read == counted;
            failed += !ok;
            printf("  %s the last part %s, the readouts' %s\n", ok ? "ok    " : "FAILED", late.empty() ? "left out" : "there", counted.empty() ? "empty" : "there");
        }
    }
    printf("replay moments: %s\n", failed ? "FAILED" : "ok");
    return failed ? 1 : 0;
}
