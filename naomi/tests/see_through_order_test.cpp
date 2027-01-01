// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The see-through triangles' order (video/see_through_order.h) is made with what its first half found kept for the second. It
// must be the one made by looking at every two again: made-up scenes of smoke, strips and large sheets, a few of them past the limits of its work, sorted both ways
//   see_through_order_test [SCENES [FIRST SEED]]
#include "../video/see_through_order.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

using namespace naomicomp;

namespace {
std::vector<ta::Triangle> Scene(uint32_t seed) {
    std::mt19937 random(seed);
    const auto in = [&](float from, float to) { return std::uniform_real_distribution<float>(from, to)(random); };
    static constexpr int kCounts[] = {0, 1, 2, 30, 200, 700, 1500, 4000};
    const int count = kCounts[random() % 8];
    const bool crowded = random() % 3 == 0, level = random() % 4 == 0;
    std::vector<ta::Triangle> tris;
    while (static_cast<int>(tris.size()) < count) {
        const float size = random() % 20 == 0 ? 600 : in(4, crowded ? 160 : 60), x = crowded ? in(200, 400) : in(-100, 740), y = crowded ? in(100, 300) : in(-60, 540);
        const float z = level ? 0.01f * static_cast<float>(1 + random() % 4) : in(0.001f, 0.1f), lean = random() % 2 ? 0 : z / 2;
        ta::Vertex v[4];
        for (int i = 0; i < 4; i++) {
            v[i].x = x + (i & 1 ? size : 0) + (random() % 2 ? in(-5, 5) : 0), v[i].y = y + (i & 2 ? size : 0), v[i].z = z + (lean ? in(-lean, lean) : 0);
        }
        for (int i = 0; i < 2; i++) { // (the two halves of one sprite)
            ta::Triangle t;
            t.v[0] = v[i], t.v[1] = v[i + 1], t.v[2] = v[i + 2];
            t.params = random() % 16 == 0; // (1: culled)
            tris.push_back(t);
        }
    }
    return tris;
}

using Order = std::vector<std::pair<float, uint32_t>>;
Order FirstOrder(const std::vector<ta::Triangle> &tris) {
    Order order;
    for (const ta::Triangle &t : tris) {
        order.emplace_back(std::min({t.v[0].z, t.v[1].z, t.v[2].z}), static_cast<uint32_t>(order.size()));
    }
    std::stable_sort(order.begin(), order.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
    return order;
}
} // namespace

int main(int argc, char **argv) {
    const uint32_t scenes = argc > 1 ? static_cast<uint32_t>(atoi(argv[1])) : 1500, firstSeed = argc > 2 ? static_cast<uint32_t>(atoi(argv[2])) : 1;
    video::SeeThroughOrder again, kept;
    again.lookAgain = true;
    size_t over = 0, left = 0, moved = 0;
    double ms[2][2] = {}; // (looking again, kept; under the limits, past one)
    const auto drawn = [](const ta::Triangle &t) { return !t.params; };
    for (uint32_t seed = firstSeed; seed < firstSeed + scenes; seed++) {
        const std::vector<ta::Triangle> tris = Scene(seed);
        const Order start = FirstOrder(tris);
        Order want = start;
        const auto from = std::chrono::steady_clock::now();
        again.Sort(tris, want, drawn);
        const double againMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
        const auto took = again.Took();
        ms[0][took.over] += againMs;
        over += took.over, left += took.left, moved += took.wrong > 0;
        Order got = start;
        const auto begun = std::chrono::steady_clock::now();
        kept.Sort(tris, got, drawn);
        ms[1][took.over] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
        const auto its = kept.Took();
        if (got.size() != want.size() || (!want.empty() && std::memcmp(got.data(), want.data(), want.size() * sizeof want[0]) != 0) || its.over != took.over ||
            its.left != took.left || its.wrong != took.wrong) {
            printf("FAILED: scene %u (%zu triangles): the order is not the one made by looking again\n", seed, tris.size());
            return 1;
        }
    }
    if (firstSeed == 1 && scenes >= 1500 && (!over || !left || moved < scenes / 4)) {
        printf("FAILED: the scenes don't reach what is to be checked (%zu past a limit, %zu left as they were, %zu with any wrong)\n", over, left, moved);
        return 1;
    }
    printf("ok: %u scenes in the same order, %zu with some to put right, %zu past a limit, %zu of them left as they were; %.0f ms looking again and %.0f kept, past a limit %.0f and %.0f\n", scenes, moved, over,
           left, ms[0][0], ms[1][0], ms[0][1], ms[1][1]);
    return 0;
}
