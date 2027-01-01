// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A state kept as what differs from another (frontend/packed_state.h): whole again to the byte, whatever its length, and small.
#include "../frontend/packed_state.h"

#include <cstdio>
#include <random>

static int failed = 0;
static void Check(bool good, const char *what) {
    printf("  %s   %s\n", good ? "ok" : "FAILED", what);
    failed += !good;
}

int main() {
    std::mt19937 random(7);
    const auto noise = [&](size_t n) {
        std::vector<uint8_t> v(n);
        for (uint8_t &b : v) {
            b = static_cast<uint8_t>(random());
        }
        return v;
    };
    std::vector<uint8_t> first = noise(4'000'000);
    std::fill(first.begin() + 1'000'000, first.begin() + 1'600'000, uint8_t{0}); // (a stretch of nothing, as memory has)
    const auto back = [&](const std::vector<uint8_t> &state, size_t &bytes) {
        const port::PackedState packed(first, state);
        std::vector<uint8_t> out = noise(100);
        packed.Unpack(first, out);
        bytes = packed.Bytes();
        return out == state;
    };
    size_t bytes = 0;
    Check(back(first, bytes) && bytes < 100, "the same state: nothing of its own");
    std::vector<uint8_t> state = first;
    state[5'000] ^= 1;
    state[3'999'999] ^= 1;
    Check(back(state, bytes) && bytes < 10'000, "two bytes changed: two pages");
    for (const int by : {1, 700, 40'000}) {
        state = first;
        const auto more = noise(static_cast<size_t>(by));
        state.insert(state.begin() + 300'123, more.begin(), more.end());
        Check(back(state, bytes) && bytes < static_cast<size_t>(by) + 20'000, "longer, by some bytes in its middle");
        state = first;
        state.erase(state.begin() + 300'123, state.begin() + 300'123 + by);
        state.insert(state.begin() + 2'500'001, more.begin(), more.begin() + by / 2);
        Check(back(state, bytes) && bytes < static_cast<size_t>(by) + 40'000, "shorter there, longer further on");
    }
    Check(back({}, bytes) && back(noise(10), bytes) && back(noise(5'000'000), bytes), "empty, tiny, and nothing alike");
    bool good = true;
    for (int n = 0; n < 200; n++) {
        state = first;
        for (int edits = static_cast<int>(random() % 8); edits > 0; edits--) {
            const size_t at = random() % state.size(), size = random() % 9'000;
            if (random() % 2) {
                const auto more = noise(size);
                state.insert(state.begin() + static_cast<ptrdiff_t>(at), more.begin(), more.end());
            } else {
                state.erase(state.begin() + static_cast<ptrdiff_t>(at), state.begin() + static_cast<ptrdiff_t>(std::min(state.size(), at + size)));
            }
        }
        good = good && back(state, bytes);
    }
    Check(good, "200 states cut and added to anywhere");
    failed ? printf("packed states: %d FAILED\n", failed) : printf("packed states: ok\n");
    return failed ? 1 : 0;
}
