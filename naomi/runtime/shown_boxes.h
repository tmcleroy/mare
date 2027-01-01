// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Hit boxes shown with the picture they belong to. The picture on the screen is behind the game: a game steps, sends
// what it drew to the video chip, which draws it into a frame buffer, which is shown a frame or two after. Boxes read
// from the game's memory as a frame ends are of a later step than the picture on the screen, so they would run ahead of
// whatever moves. Here each frame's boxes are kept, with how many pictures the board had drawn by then; the frame buffer
// the display reads says which of those is on the screen, and its boxes are shown. While the game slows down the picture
// stands and so do they.
#pragma once

#include "../machine/naomi.h"
#include "game.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

namespace naomicomp {

class ShownBoxes {
public:
    // `behind`: the pictures the board starts to draw from a step's own boxes to that step's own picture, 1 or 2 (a game's
    // own way of working, found by moving something in its memory and looking when it moved on the screen)
    explicit ShownBoxes(unsigned behind)
        : m_behind(behind) {}

    // After a frame: the boxes of the game's step as its memory has them now (none, where there are none to show)
    void Frame(const Naomi &naomi, std::vector<HudBox> boxes) {
        const uint64_t frame = naomi.frame;
        // (a frame run again, by a rollback or an early frame, starts from what the frame before it left)
        while (!m_frames.empty() && m_frames.back().frame >= frame) {
            m_frames.pop_back();
        }
        if (!m_frames.empty() && m_frames.back().frame + 1 != frame) {
            m_frames.clear(); // (another state put in its place: the pictures before it are not known)
        }
        Kept now;
        now.frame = frame;
        now.renders = naomi.Video().renders;
        if (!m_frames.empty()) {
            const Kept &before = m_frames.back();
            now.step = before.step;
            now.buffers = before.buffers;
            if (now.renders != before.renders) {
                now.step++;
                const uint32_t drawn = Buffer(naomi, kDrawnInto);
                now.buffers.erase(std::remove_if(now.buffers.begin(), now.buffers.end(), [&](const auto &b) { return b.first == drawn; }),
                                  now.buffers.end());
                now.buffers.push_back({drawn, now.step});
                if (now.buffers.size() > 8) {
                    now.buffers.erase(now.buffers.begin());
                }
            }
        }
        now.boxes = std::move(boxes);
        m_frames.push_back(std::move(now));
        if (m_frames.size() > kMostKept) {
            m_frames.pop_front();
        }
        const uint32_t shown = Buffer(naomi, kShown);
        const std::vector<HudBox> *found = nullptr;
        for (const auto &[buffer, step] : m_frames.back().buffers) {
            for (const Kept &k : m_frames) {
                // (the last frame of the step: a step longer than a frame is only whole then)
                if (buffer == shown && k.step + m_behind == step) {
                    found = &k.boxes;
                }
            }
        }
        if (found) {
            SetBoxes(*found);
        } else if (!Boxes().empty()) {
            SetBoxes({});
        }
    }
    // Not shown now
    void Clear() {
        m_frames.clear();
        if (!Boxes().empty()) {
            SetBoxes({});
        }
    }

private:
    // The display's registers (by word): the frame buffer the chip draws into (FB_W_SOF1), and the one shown (FB_R_SOF1)
    static constexpr uint32_t kDrawnInto = 0x060 / 4, kShown = 0x050 / 4;
    static constexpr size_t kMostKept = 32; // (frames: more than a rollback goes back, and than a slow step takes)
    static uint32_t Buffer(const Naomi &naomi, uint32_t which) {
        return naomi.PvrRegisters()[which] & (Pvr::kVramSize - 1);
    }
    struct Kept {
        uint64_t frame = 0, renders = 0, step = 0;             // (step: the frames so far with a picture started)
        std::vector<std::pair<uint32_t, uint64_t>> buffers;    // (each frame buffer, and the step its picture was started in)
        std::vector<HudBox> boxes;
    };
    unsigned m_behind;
    std::deque<Kept> m_frames;
};

} // namespace naomicomp
