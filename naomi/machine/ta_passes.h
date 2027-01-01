// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Lists sent to the tile accelerator in more than one pass. TA_LIST_CONT starts another pass after the first: its
// polygons go in the same parameter buffer, but each tile's lists in a place of their own (TA_OL_BASE), and a render draws
// only the passes its region array points at. Virtua Fighter 4 sends its stage, then its floor's mirror, and renders each
// by itself: drawn together, the mirror's posts stood in the ring. Here each later pass begins with a mark in the list's
// words, an "object list set" parameter (type 2, which draws nothing) with where that pass's tile lists are.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace naomicomp::ta {

constexpr uint32_t kPassMark = 0x40504153u, kPassMarkToo = 0x53204D4Bu;

inline bool IsPassMark(const uint32_t *d) {
    return d[0] == kPassMark && d[1] == kPassMarkToo;
}

// TA_LIST_CONT: the pass's mark, from the TA's registers (the lists' base, how much each tile's take, how many tiles)
inline void MarkPass(std::vector<uint32_t> &list, const std::array<uint32_t, 0x2000 / 4> &regs) {
    const uint32_t base = regs[0x124 >> 2] & 0xFFFFE0, tiles = regs[0x13C >> 2], blocks = regs[0x140 >> 2];
    uint32_t words = 0;
    for (unsigned l = 0; l < 5; l++) {
        const uint32_t size = (blocks >> (4 * l)) & 3;
        words += size ? 4u << size : 0;
    }
    const uint32_t count = ((tiles & 0x3F) + 1) * (((tiles >> 16) & 0xF) + 1);
    const uint32_t mark[8] = {kPassMark, kPassMarkToo, base, base + count * words * 4, 0, 0, 0, 0};
    list.insert(list.end(), mark, mark + 8);
}

// The passes of `list` a render does not draw: words [first, end) of each, in order. `read` reads video memory by the
// 32-bit path. None when every pass is pointed at, or nothing is
struct Span {
    size_t first, end;
};
template <class Read> std::vector<Span> PassesLeftOut(const std::vector<uint32_t> &list, const std::array<uint32_t, 0x2000 / 4> &regs, Read read) {
    struct Pass {
        size_t first;
        uint32_t from, to;
        bool drawn;
    };
    std::vector<Pass> passes{{0, 0, 0, false}};
    for (size_t at = 0; at + 8 <= list.size(); at += 8) {
        if (IsPassMark(&list[at])) {
            passes.push_back({at, list[at + 2], list[at + 3], false});
        }
    }
    if (passes.size() == 1) {
        return {};
    }
    const bool six = regs[0x07C >> 2] & (1u << 21);
    uint32_t at = regs[0x02C >> 2] & 0xFFFFFC;
    bool any = false;
    for (int n = 0; n < 4096; n++) {
        const uint32_t control = read(at);
        for (uint32_t l = 0; l < (six ? 5u : 4u); l++) {
            const uint32_t pointer = read(at + 4 + 4 * l);
            if (pointer >> 31) {
                continue;
            }
            // (the first pass's lists are those in no later one's place)
            size_t of = 0;
            for (size_t p = passes.size() - 1; p > 0 && of == 0; p--) {
                if ((pointer & 0xFFFFFC) >= passes[p].from && (pointer & 0xFFFFFC) < passes[p].to) {
                    of = p;
                }
            }
            passes[of].drawn = any = true;
        }
        if (control >> 31) {
            break;
        }
        at += six ? 24 : 20;
    }
    std::vector<Span> out;
    for (size_t p = 0; any && p < passes.size(); p++) {
        if (!passes[p].drawn) {
            out.push_back({passes[p].first, p + 1 < passes.size() ? passes[p + 1].first : list.size()});
        }
    }
    return out;
}

} // namespace naomicomp::ta
