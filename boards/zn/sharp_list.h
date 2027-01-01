// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once
#include "gpu.h"
#include <array>
#include <vector>

namespace mare::zn {
// A compute group owns one 8x8 square of the enlarged picture. All writes to a
// square are in chip order. A copy ends a pass because it can read other squares.
struct SharpList {
    struct Pass {
        unsigned kind, offset, count;
    };
    std::vector<Pass> passes;
    std::vector<uint32_t> data;
    int scale = 1, mask = 1023;
    Gpu::Shown shown{};
    unsigned fallback = 0;
    void Begin(int factor, int rows);
    void Finish(const Gpu &chip, const Gpu &now);
    void Reads(const Gpu &chip, int x, int y, int w, int h);
    void Dirty(int left, int top, int right, int bottom);
    void Block(int x, int y, uint32_t colour);
    void Fill(int x, int y, int w, int h, uint32_t colour);
    void Copy(unsigned sx, unsigned sy, unsigned tx, unsigned ty, unsigned w, unsigned h, unsigned flags);
    unsigned Shape(const Gpu &chip, const Gpu::Mode &mode, int l, int t, int r, int b, bool triangle);
    void Flush();

private:
    static constexpr unsigned kPages = 16 * 128;
    unsigned table = 0, upload = 0;
    std::array<uint16_t, 128> dirty{};
    std::array<std::vector<unsigned>, 128 * 128> bins;
    std::vector<unsigned> used;
    void EndUpload();
    void Add(unsigned at, int l, int t, int r, int b);
};
} // namespace mare::zn
