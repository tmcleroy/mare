// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The moments lately of a replay watched (../../frontend/replay_viewer.h), for a frame back and rewind: rewind's states
// (state_ring.h), each with the frame it is before. A whole copy of the board, 73 MB, was made for every frame shown: a third
// of the work of a Capcom vs. SNK 2 frame, which ordinary play has not.
#pragma once

#include "state_ring.h"
#include "../../frontend/replay_viewer.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iterator>
#include <memory>
#include <utility>

namespace port {

class KeptLately : public ReplayViewer::Host::Lately {
public:
    static constexpr size_t kMost = 600; // (ten seconds, if they fit)
    static constexpr size_t kMostBytes = size_t{320} << 20; // (each over a megabyte: enough to reach the one kept for good before)
    explicit KeptLately(std::function<naomicomp::Naomi &()> board)
        : m_board(std::move(board)) {}

    void Clear() override {
        m_ring.reset(); // (with its room: a whole board's)
        m_frames.clear();
    }
    void Keep(uint32_t frame) override {
        if (!m_ring) {
            m_ring = std::make_unique<StateRing>(kMost, kMostBytes);
        }
        if (!m_frames.empty() && frame == m_frames.back()) {
            return; // (gone back to it: it is there)
        }
        if (!m_frames.empty() && frame < m_frames.back()) {
            m_ring->Clear(); // (gone back past them all)
            m_frames.clear();
        }
        m_ring->Keep(m_board());
        m_frames.push_back(frame);
        while (m_frames.size() > m_ring->Size()) {
            m_frames.pop_front();
        }
    }
    bool Nearest(uint32_t most, uint32_t &frame) const override {
        const auto after = std::upper_bound(m_frames.begin(), m_frames.end(), most);
        if (after == m_frames.begin()) {
            return false;
        }
        frame = *std::prev(after);
        return true;
    }
    bool PutBack(uint32_t frame) override {
        while (!m_frames.empty() && m_frames.back() > frame && m_ring->Back()) {
            m_frames.pop_back();
        }
        return !m_frames.empty() && m_frames.back() == frame && naomicomp::rollback::PutBack(m_board(), *m_ring->Newest());
    }
    size_t Count() const override {
        return m_frames.size();
    }

private:
    std::function<naomicomp::Naomi &()> m_board; // (a reset puts a new one in its place)
    std::unique_ptr<StateRing> m_ring;
    std::deque<uint32_t> m_frames; // (each state's, the oldest first)
};

} // namespace port
