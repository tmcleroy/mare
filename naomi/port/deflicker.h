// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Flicker blend (the feature "flicker_blend"), for pictures the CPU has: a pixel that changed since the picture before and
// is back to what it was the picture before that (A, B, A: something a game draws only every other frame, as Zombie
// Revenge's countdown on its character select) shown as the mean of the last two; any other pixel as it is. The GPU's
// pictures have the same in video/shaders/deflicker.frag
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace port {

class Deflicker {
public:
    // The next picture shown (`pixels`, 32-bit, `width` x `height`): its blend into `out`, and it kept for the next. The
    // first two after a size change are as they are
    void Next(const std::vector<uint32_t> &pixels, int width, int height, std::vector<uint32_t> &out) {
        const size_t count = static_cast<size_t>(width) * height;
        if (width <= 0 || height <= 0 || pixels.size() < count) {
            out = pixels;
            return;
        }
        if (width != m_width || height != m_height) {
            m_width = width, m_height = height;
            m_have = 0;
        }
        Blend(pixels, width, height, out);
        m_twoBefore.swap(m_before);
        m_before.assign(pixels.begin(), pixels.begin() + static_cast<std::ptrdiff_t>(count));
        m_have = m_have < 2 ? m_have + 1 : 2;
    }
    // The same without keeping it (a picture to be shown next, as a check's shot takes it before it is shown)
    void Blend(const std::vector<uint32_t> &pixels, int width, int height, std::vector<uint32_t> &out) const {
        const size_t count = static_cast<size_t>(width) * height;
        out.assign(pixels.begin(), pixels.begin() + static_cast<std::ptrdiff_t>(std::min(count, pixels.size())));
        if (m_have < 2 || width != m_width || height != m_height || pixels.size() < count) {
            return;
        }
        for (size_t i = 0; i < count; i++) {
            const uint32_t a = pixels[i], b = m_before[i];
            const int change = Distance(a, b);
            if (change > 32 && Distance(a, m_twoBefore[i]) * 4 < change) {
                // (the mean of each 8-bit part, alpha kept)
                out[i] = (a & 0xFF000000u) | ((((a & 0xFEFEFEu) >> 1) + ((b & 0xFEFEFEu) >> 1) + (a & b & 0x010101u)) & 0xFFFFFFu);
            }
        }
    }
    void Reset() {
        m_have = 0;
    }

private:
    // (the most any of the three 8-bit parts differ by. Changed: by more than 32; back: to within a quarter of that change, so a
    // background that shimmers a little under what comes and goes still counts; as video/shaders/deflicker.frag)
    static int Distance(uint32_t a, uint32_t b) {
        int most = 0;
        for (int s = 0; s < 24; s += 8) {
            most = std::max(most, std::abs(static_cast<int>((a >> s) & 0xFF) - static_cast<int>((b >> s) & 0xFF)));
        }
        return most;
    }
    std::vector<uint32_t> m_before, m_twoBefore;
    int m_width = 0, m_height = 0, m_have = 0;
};

} // namespace port
