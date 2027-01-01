// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// A game's state as what differs from another one (the replay viewer's: replay_viewer.cpp). A state need not be as long as the other:
// a NAOMI's has lists in it that grow and shrink, and all after them lies further on or back. Each page is looked for where the page
// before it was found, then where the lengths' difference puts it, then near there.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace port {

class PackedState {
public:
    static constexpr size_t kPage = 4096;

    PackedState() = default;
    PackedState(const std::vector<uint8_t> &first, const std::vector<uint8_t> &state) : m_size(state.size()) {
        const auto whole = static_cast<int64_t>(first.size()) - static_cast<int64_t>(state.size());
        int64_t shift = 0; // (from a place in the state to the one it has in the first)
        size_t apart = 0;  // (pages in a row not found: looked for further after the 1st, the 2nd, the 4th ...)
        const auto same = [&](size_t at, size_t n, int64_t by) {
            const int64_t from = static_cast<int64_t>(at) + by;
            return from >= 0 && static_cast<size_t>(from) + n <= first.size() && std::memcmp(state.data() + at, first.data() + from, n) == 0;
        };
        for (size_t at = 0; at < state.size(); at += kPage) {
            const size_t n = std::min(kPage, state.size() - at);
            bool found = same(at, n, shift);
            if (!found && whole != 0) {
                for (const int64_t by : {int64_t{0}, whole}) {
                    if (!found && by != shift && same(at, n, by)) {
                        found = true;
                        shift = by;
                    }
                }
                if (!found) {
                    apart++;
                    found = (apart & (apart - 1)) == 0 && Near(first, state, at, n, shift);
                }
            }
            if (found) {
                apart = 0;
                const size_t from = static_cast<size_t>(static_cast<int64_t>(at) + shift);
                if (!m_runs.empty() && m_runs.back().to + m_runs.back().size == at && m_runs.back().from + m_runs.back().size == from) {
                    m_runs.back().size += n;
                } else {
                    m_runs.push_back({at, from, n});
                }
            } else {
                m_own.insert(m_own.end(), state.begin() + static_cast<ptrdiff_t>(at), state.begin() + static_cast<ptrdiff_t>(at + n));
            }
        }
        m_own.shrink_to_fit();
    }
    void Unpack(const std::vector<uint8_t> &first, std::vector<uint8_t> &out) const {
        out.resize(m_size);
        size_t at = 0;
        const uint8_t *own = m_own.data();
        const auto mine = [&](size_t to) {
            if (to > at) {
                std::memcpy(out.data() + at, own, to - at);
                own += to - at;
            }
        };
        for (const Run &run : m_runs) {
            mine(run.to);
            std::memcpy(out.data() + run.to, first.data() + run.from, run.size);
            at = run.to + run.size;
        }
        mine(m_size);
    }
    size_t Bytes() const {
        return m_own.size() + m_runs.size() * sizeof(Run);
    }

private:
    struct Run {
        size_t to, from, size;
    };
    // Whether the page is within kReach of where it would be: `shift` is then where. By its first bytes that are not all alike
    static bool Near(const std::vector<uint8_t> &first, const std::vector<uint8_t> &state, size_t at, size_t n, int64_t &shift) {
        constexpr size_t kReach = 64 * 1024, kMark = 32;
        size_t mark = 0;
        const auto plain = [&](size_t from) {
            const uint8_t *p = state.data() + at + from;
            return std::all_of(p, p + kMark, [p](uint8_t b) { return b == *p; });
        };
        while (mark + kMark <= n && plain(mark)) {
            mark += kMark;
        }
        if (mark + kMark > n) {
            return false; // (nothing in it to know it by)
        }
        const uint8_t *const sought = state.data() + at + mark;
        const int64_t middle = static_cast<int64_t>(at + mark) + shift;
        const auto low = static_cast<size_t>(std::clamp<int64_t>(middle - static_cast<int64_t>(kReach), 0, static_cast<int64_t>(first.size())));
        const auto high = static_cast<size_t>(std::clamp<int64_t>(middle + static_cast<int64_t>(kReach), 0, static_cast<int64_t>(first.size())));
        const std::boyer_moore_horspool_searcher search(sought, sought + kMark);
        for (auto from = first.data() + low; from < first.data() + high;) {
            const uint8_t *const hit = std::search(from, first.data() + high, search);
            if (hit == first.data() + high) {
                return false;
            }
            const int64_t start = (hit - first.data()) - static_cast<int64_t>(mark);
            if (start >= 0 && static_cast<size_t>(start) + n <= first.size() && std::memcmp(state.data() + at, first.data() + start, n) == 0) {
                shift = start - static_cast<int64_t>(at);
                return true;
            }
            from = hit + 1;
        }
        return false;
    }
    size_t m_size = 0;
    std::vector<Run> m_runs;
    std::vector<uint8_t> m_own;
};

} // namespace port
