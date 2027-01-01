// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mare::model2 {
// The sort already knows the front-to-back order. Keep that order in each
// 64-pixel strip so a thread can stop at the first opaque polygon it meets.
struct SharpList {
    int scale = 1;
    unsigned across = 0;
    std::vector<uint32_t> data;
    std::vector<std::vector<uint32_t>> bins;
    unsigned Append(const void *src, size_t bytes) {
        const auto offset = unsigned(data.size());
        data.resize(offset + bytes / 4);
        memcpy(data.data() + offset, src, bytes);
        return offset;
    }
    void Begin(int factor, int w, int h) {
        scale = factor;
        across = unsigned(w * scale + 63) / 64;
        bins.resize(across * unsigned(h * scale));
        data.assign(12, 0);
    }
    void Span(unsigned material, int y, int left, int right, float z, float u, float v, float dz, float du, float dv) {
        const auto offset = unsigned(data.size());
        data.insert(data.end(), {material, unsigned(left), unsigned(right), std::bit_cast<unsigned>(z), std::bit_cast<unsigned>(u), std::bit_cast<unsigned>(v),
                                 std::bit_cast<unsigned>(dz), std::bit_cast<unsigned>(du), std::bit_cast<unsigned>(dv)});
        for (int x = left / 64; x <= (right - 1) / 64; ++x) {
            bins[unsigned(y) * across + unsigned(x)].push_back(offset);
        }
    }
    void Finish(int w, int h) {
        const auto table = unsigned(data.size());
        data[0] = table;
        data.resize(table + 2 * bins.size());
        unsigned i = table;
        for (auto &bin : bins) {
            data[i++] = unsigned(data.size());
            data[i++] = unsigned(bin.size());
            data.insert(data.end(), bin.begin(), bin.end());
            bin.clear();
        }
        data[1] = unsigned(data.size());
        data.resize(data.size() + size_t(w * h) * 2);
    }
};
} // namespace mare::model2
