// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Which 4 KB pages of a large memory have been written, for rollback's states (port/rollback.h): a count for each page
// that every write to it moves on. Video memory has its counts already (Pvr::pageGen, for the renderers' texture
// caches). Main RAM and sound RAM have a byte a page that their writes set (one store, cheap enough for the CPU's
// stores) and that is folded into the counts when a state is kept or put back. A page whose count is the same as when
// a state was kept is the same as the state has it, so only the pages whose counts differ are copied.
//
// A fight changes some 30 of main RAM's 8,192 pages a frame, a few of sound RAM's 2,048 and of video memory's 4,096
// (NAOMICOMP_PAGE_TRACE, port/headless.cpp): copying those instead of all 73 MB is what makes rollback cheap.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace naomicomp {

// A byte a page, set by the writes (a page's written since the counts were last folded)
class DirtyPages {
public:
    static constexpr unsigned kShift = 12;
    explicit DirtyPages(size_t bytes)
        : m_dirty((bytes + 4095) >> kShift, 0), gen((bytes + 4095) >> kShift, 0) {}
    void Mark(uint32_t offset) {
        m_dirty[(offset >> kShift) & (m_dirty.size() - 1)] = 1;
    }
    void MarkRange(uint32_t offset, size_t length) {
        if (!length) {
            return;
        }
        const size_t first = offset >> kShift, last = (offset + length - 1) >> kShift;
        for (size_t p = first; p <= last; p++) {
            m_dirty[p & (m_dirty.size() - 1)] = 1;
        }
    }
    void MarkAll() {
        std::memset(m_dirty.data(), 1, m_dirty.size());
    }
    uint8_t *Bytes() {
        return m_dirty.data();
    }
    // The pages written since the last fold: their counts moved on
    void Fold() {
        const size_t n = m_dirty.size();
        for (size_t p = 0; p < n; p += 8) {
            uint64_t eight;
            std::memcpy(&eight, &m_dirty[p], 8);
            if (eight) {
                for (size_t q = p; q < p + 8; q++) {
                    if (m_dirty[q]) {
                        m_dirty[q] = 0;
                        gen[q]++;
                    }
                }
            }
        }
    }
    std::vector<uint32_t> gen; // (a count a page)

private:
    std::vector<uint8_t> m_dirty;
};

// A large memory as rollback's states see it: its bytes, its pages' counts, and who it is (a state kept from another
// board, or from before the board was made again, is put back whole)
struct PageTrack {
    uint8_t *data = nullptr;
    size_t size = 0;
    uint32_t *gen = nullptr;          // (a count for each 4 KB page)
    DirtyPages *dirty = nullptr;      // (folded into gen first, where the writes set bytes)
    uint64_t id = 0;
    void Fold() const {
        if (dirty) {
            dirty->Fold();
        }
    }
    size_t Pages() const {
        return (size + 4095) >> 12; // (the last may be short)
    }
};

// A new number for each board made (PageTrack::id)
inline uint64_t NewTrackId() {
    static std::atomic<uint64_t> next{1};
    return next.fetch_add(1) << 3;
}

} // namespace naomicomp
