// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The order the GPU paints the see-through triangles in. The chip sorts them at each pixel; the GPU's go whole, one after
// another, and by their farthest corner alone a long one is painted too early: Cannon Spike's shadow of a truck, under the
// street's white stripes. Here two that cover each other are put in the order of their depths where they do. (What only a
// pixel's own order can say stays as it was: triangles that pass through each other, and three that go round in a ring.)
// The work for a scene has a limit. Past it, the pairs found wrong so far are put right and those not looked at closely
// stay in the order they had.
//
// What two triangles are to each other is worked out once for both halves of the work (`lookAgain`: anew in the second, as it
// was; the order is the same, tests/see_through_order_test.cpp).
#pragma once

#include "ta_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <queue>
#include <utility>
#include <vector>

namespace naomicomp::video {

class SeeThroughOrder {
public:
    // order: (its farthest corner's 1/w, its place in the list), farthest first. After: painted in that order, and each one's
    // number the farthest corner of it and of all after it. drawn: whether a triangle is painted at all (not culled)
    template <typename Drawn> void Sort(const std::vector<ta::Triangle> &tris, std::vector<std::pair<float, uint32_t>> &order, Drawn drawn) {
        const size_t count = order.size();
        m_shapes.resize(count);
        for (size_t i = 0; i < count; i++) {
            m_shapes[i] = ShapeOf(tris[order[i].second], order[i].second, drawn);
        }
        // Those the order has wrong, and the stretches of it they span. (Looked for in each part of the picture by itself: a
        // NAOMI 2 scene has thousands of them, few in one place)
        m_spans.clear();
        for (std::vector<uint32_t> &cell : m_cells) {
            cell.clear();
        }
        for (size_t i = 0; i < count; i++) {
            const Shape &a = m_shapes[i];
            for (int y = Cell(a.y0, kRows); a.drawn && y <= Cell(a.y1, kRows); y++) {
                for (int x = Cell(a.x0, kColumns); x <= Cell(a.x1, kColumns); x++) {
                    m_cells[static_cast<size_t>(y * kColumns + x)].push_back(static_cast<uint32_t>(i));
                }
            }
        }
        m_bounds.resize(count);
        for (size_t i = 0; i < count; i++) {
            m_bounds[i] = {m_shapes[i].x0, m_shapes[i].y0, m_shapes[i].x1, m_shapes[i].y1};
        }
        m_looks = m_tests = 0;
        m_over = m_left = false;
        for (int at = 0; at < kRows * kColumns && !m_over; at++) {
            const std::vector<uint32_t> &cell = m_cells[static_cast<size_t>(at)];
            Found &found = m_found[static_cast<size_t>(at)];
            found.pairs.clear(), found.of.clear();
            for (size_t k = 0; k < cell.size() && !m_over; k++) {
                const Shape &a = m_shapes[cell[k]];
                const size_t from = found.pairs.size();
                size_t n = k + 1;
                for (; n < cell.size() && order[cell[n]].first <= a.nearest; n++) {
                    if (++m_looks > kMostLooks) {
                        m_over = true;
                        break;
                    }
                    if (Apart(cell[k], cell[n])) {
                        continue;
                    }
                    const Shape &b = m_shapes[cell[n]];
                    if (First(a, b) != at) {
                        continue;
                    }
                    if (++m_tests > kMostTests) {
                        m_over = true;
                        break;
                    }
                    const int front = InFront(a, b);
                    found.pairs.push_back({static_cast<uint32_t>(n), front});
                    if (front > 0) {
                        m_spans.emplace_back(cell[k], cell[n]);
                    }
                }
                found.of.push_back({from, found.pairs.size(), n});
            }
        }
        m_known = !m_over && !lookAgain;
        std::sort(m_spans.begin(), m_spans.end());
        m_firstLooks = std::exchange(m_looks, 0), m_firstTests = std::exchange(m_tests, 0);
        for (size_t s = 0; s < m_spans.size();) {
            size_t first = m_spans[s].first, last = m_spans[s].second;
            for (s++; s < m_spans.size() && m_spans[s].first <= last; s++) {
                last = std::max(last, m_spans[s].second);
            }
            Stretch(order, first, last + 1);
        }
        Finish(order);
    }

    // What the last one took, to see how near the limits the games come
    struct Work {
        size_t triangles, looks, tests, wrong; // (looks and tests: the larger of the two parts')
        bool over, left;                       // (past a limit; a stretch left as it was)
    };
    Work Took() const {
        return {m_shapes.size(), std::max(m_looks, m_firstLooks), std::max(m_tests, m_firstTests), m_spans.size(), m_over, m_left};
    }

    bool lookAgain = false;

private:
    static constexpr size_t kMostTests = 30000, kMostLooks = 600000; // (a millisecond or two)
    static constexpr int kColumns = 16, kRows = 8, kCell = 64;                       // (what is beyond the last is in it)
    static int Cell(float at, int most) { return static_cast<int>(std::clamp(at / kCell, 0.0f, static_cast<float>(most - 1))); }
    struct Point {
        double x, y;
    };
    struct Shape {
        bool drawn = false;
        uint32_t place = 0;
        float x0, y0, x1, y1, nearest;
        std::array<Point, 3> at; // (turned the same way round, all of them)
        double a, b, c;          // (1/w at a pixel: a x + b y + c)
    };
    std::vector<Shape> m_shapes;
    std::vector<std::pair<size_t, size_t>> m_spans;
    std::array<std::vector<uint32_t>, kColumns * kRows> m_cells;
    size_t m_looks = 0, m_tests = 0, m_firstLooks = 0, m_firstTests = 0; // (one scene's: finding the wrong ones, then putting them right)
    bool m_over = false, m_left = false;
    std::vector<std::array<float, 4>> m_bounds; // (each shape's x0, y0, x1, y1: most looks need no more)
    // What the first half found in each part of the picture, for the second
    struct Pair {
        uint32_t n; // (the other's place in the part's list)
        int front;  // (InFront's)
    };
    struct Looked { // (one of the list: its pairs, and the first after it that was not looked at)
        size_t from, to, next;
    };
    struct Found {
        std::vector<Pair> pairs;
        std::vector<Looked> of;
    };
    std::array<Found, kColumns * kRows> m_found;
    bool m_known = false; // (all of it, under the limits)
    std::vector<std::vector<uint32_t>> m_after;
    std::vector<uint32_t> m_before;
    std::vector<std::pair<float, uint32_t>> m_was;

    template <typename Drawn> static Shape ShapeOf(const ta::Triangle &t, uint32_t place, Drawn drawn) {
        Shape s;
        const ta::Vertex &p = t.v[0], &q = t.v[1], &r = t.v[2];
        const double x1 = double(q.x) - p.x, y1 = double(q.y) - p.y, x2 = double(r.x) - p.x, y2 = double(r.y) - p.y, area = x1 * y2 - x2 * y1;
        s.place = place;
        s.nearest = std::max({p.z, q.z, r.z});
        if (area == 0 || !std::isfinite(area) || !std::isfinite(p.z) || !std::isfinite(q.z) || !std::isfinite(r.z) || !drawn(t)) {
            return s;
        }
        s.drawn = true;
        s.x0 = std::min({p.x, q.x, r.x}), s.x1 = std::max({p.x, q.x, r.x}), s.y0 = std::min({p.y, q.y, r.y}), s.y1 = std::max({p.y, q.y, r.y});
        s.at = {Point{p.x, p.y}, Point{q.x, q.y}, Point{r.x, r.y}};
        if (area < 0) {
            std::swap(s.at[1], s.at[2]);
        }
        const double z1 = double(q.z) - p.z, z2 = double(r.z) - p.z;
        s.a = (z1 * y2 - z2 * y1) / area, s.b = (z2 * x1 - z1 * x2) / area, s.c = p.z - s.a * p.x - s.b * p.y;
        return s;
    }

    // (two of the lists: all in them are painted)
    bool Apart(uint32_t one, uint32_t other) const {
        const std::array<float, 4> &a = m_bounds[one], &b = m_bounds[other];
        return a[2] <= b[0] || b[2] <= a[0] || a[3] <= b[1] || b[3] <= a[1];
    }

    // (two that are in several parts of the picture together are looked at once, in the first of them)
    static int First(const Shape &a, const Shape &b) {
        return Cell(std::max(a.y0, b.y0), kRows) * kColumns + Cell(std::max(a.x0, b.x0), kColumns);
    }

    // Whether all of a is beyond one side of b
    static bool Beside(const Shape &a, const Shape &b) {
        for (size_t e = 0; e < 3; e++) {
            const Point &p = b.at[e], &q = b.at[e == 2 ? 0 : e + 1];
            const double dx = q.x - p.x, dy = q.y - p.y, from = dx * p.y - dy * p.x;
            if (dx * a.at[0].y - dy * a.at[0].x <= from && dx * a.at[1].y - dy * a.at[1].x <= from && dx * a.at[2].y - dy * a.at[2].x <= from) {
                return true;
            }
        }
        return false;
    }

    // Where both are: 1 with a in front, -1 with b, 0 when they don't cover each other
    static int InFront(const Shape &a, const Shape &b) {
        if (Beside(a, b) || Beside(b, a)) { // (most of them, and quicker told than by cutting one down to the other)
            return 0;
        }
        std::array<Point, 9> from, to;
        size_t n = 3;
        std::copy(a.at.begin(), a.at.end(), from.begin());
        for (int e = 0; e < 3 && n; e++) {
            const Point p = b.at[e], q = b.at[(e + 1) % 3];
            auto side = [&](const Point &o) { return (q.x - p.x) * (o.y - p.y) - (q.y - p.y) * (o.x - p.x); };
            size_t m = 0;
            for (size_t i = 0; i < n; i++) {
                const Point &c = from[i], &d = from[(i + 1) % n];
                const double sc = side(c), sd = side(d);
                if (sc >= 0) {
                    to[m++] = c;
                }
                if ((sc > 0 && sd < 0) || (sc < 0 && sd > 0)) {
                    const double f = sc / (sc - sd);
                    to[m++] = {c.x + (d.x - c.x) * f, c.y + (d.y - c.y) * f};
                }
            }
            from = to, n = m;
        }
        double area = 0, x = 0, y = 0;
        for (size_t i = 0; i < n; i++) {
            const Point &c = from[i], &d = from[(i + 1) % n];
            area += c.x * d.y - d.x * c.y;
            x += c.x, y += c.y;
        }
        if (n < 3 || area < 1) { // (half a pixel: neighbours of one strip)
            return 0;
        }
        x /= static_cast<double>(n), y /= static_cast<double>(n);
        const double za = a.a * x + a.b * y + a.c, zb = b.a * x + b.b * y + b.c;
        if (std::fabs(za - zb) <= 1e-7 * std::max(std::fabs(za), std::fabs(zb))) {
            return a.place > b.place ? 1 : -1; // (at one depth: the later in the list is over the other, as on the chip)
        }
        return za > zb ? 1 : -1;
    }

    // From first up to end: each after all that it covers and is in front of, and otherwise in the order they had
    void Stretch(std::vector<std::pair<float, uint32_t>> &order, size_t first, size_t end) {
        const size_t count = end - first;
        if (m_after.size() < count) {
            m_after.resize(count);
        }
        for (size_t i = 0; i < count; i++) {
            m_after[i].clear();
        }
        m_before.assign(count, 0);
        // (by the parts of the picture again, whose lists are in the order: each with each was half a million looks with two
        // fighters' 1,300 triangles, more than a scene's most, and all was left as it was: Dead or Alive 2's lit floor was
        // over its dirt)
        for (int at = 0; at < kRows * kColumns; at++) {
            const std::vector<uint32_t> &cell = m_cells[static_cast<size_t>(at)];
            const auto stop = std::lower_bound(cell.begin(), cell.end(), static_cast<uint32_t>(end));
            for (auto k = std::lower_bound(cell.begin(), stop, static_cast<uint32_t>(first)); k != stop; ++k) {
                const Shape &a = m_shapes[*k];
                m_looks += static_cast<size_t>(stop - k) - 1;
                if (m_looks > kMostLooks) { // (this stretch as it was: a scene past all measure)
                    m_over = m_left = true;
                    return;
                }
                const auto pair = [&](uint32_t other, auto &&look) { // (look: InFront's, known or not)
                    int front;
                    if (++m_tests <= kMostTests) {
                        front = look();
                    } else { // (known to be wrong, or taken to be right)
                        m_over = true;
                        front = std::binary_search(m_spans.begin(), m_spans.end(), std::pair<size_t, size_t>(*k, other)) ? 1 : -1;
                    }
                    if (front) {
                        const size_t i = *k - first, j = other - first, under = front > 0 ? j : i, over = front > 0 ? i : j;
                        m_after[under].push_back(static_cast<uint32_t>(over));
                        m_before[over]++;
                    }
                };
                auto n = k + 1;
                if (m_known) {
                    const Found &found = m_found[static_cast<size_t>(at)];
                    const Looked &its = found.of[static_cast<size_t>(k - cell.begin())];
                    for (size_t p = its.from; p < its.to && cell[found.pairs[p].n] < end; p++) {
                        pair(cell[found.pairs[p].n], [&] { return found.pairs[p].front; });
                    }
                    n = std::min(stop, cell.begin() + static_cast<ptrdiff_t>(its.next));
                }
                for (; n != stop; ++n) {
                    if (Apart(*k, *n)) {
                        continue;
                    }
                    const Shape &b = m_shapes[*n];
                    if (First(a, b) == at) {
                        pair(*n, [&] { return InFront(a, b); });
                    }
                }
            }
        }
        m_was.assign(order.begin() + static_cast<ptrdiff_t>(first), order.begin() + static_cast<ptrdiff_t>(end));
        std::priority_queue<uint32_t, std::vector<uint32_t>, std::greater<>> ready;
        constexpr uint32_t kDone = UINT32_MAX;
        for (uint32_t i = 0; i < count; i++) {
            if (!m_before[i]) {
                ready.push(i);
            }
        }
        size_t rest = 0; // (all before it are painted)
        for (size_t at = first; at < end;) {
            uint32_t next;
            if (!ready.empty()) {
                next = ready.top();
                ready.pop();
            } else { // (a ring of them: the farthest left)
                while (m_before[rest] == kDone) {
                    rest++;
                }
                next = static_cast<uint32_t>(rest);
            }
            if (m_before[next] == kDone) {
                continue;
            }
            m_before[next] = kDone;
            order[at++] = m_was[next];
            for (const uint32_t over : m_after[next]) {
                if (m_before[over] != kDone && --m_before[over] == 0) {
                    ready.push(over);
                }
            }
        }
    }

    static void Finish(std::vector<std::pair<float, uint32_t>> &order) {
        for (size_t i = order.size(); i-- > 1;) {
            order[i - 1].first = std::min(order[i - 1].first, order[i].first);
        }
    }
};

} // namespace naomicomp::video
