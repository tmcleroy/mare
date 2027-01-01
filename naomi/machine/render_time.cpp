// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "render_time.h"

#include <algorithm>
#include <bit>
#include <cfenv>
#include <cmath>

namespace naomicomp {

namespace {
    // Clocks, from polly2-rtl's docs/timing.md (measured on a Dreamcast)
    constexpr unsigned kTriangle = 16, kStripTriangle = 17, kSprite = 19, kCulled = 15;
    constexpr unsigned kFreeLines = 16;     // (the rasterizer does a line a clock, beside the next triangle's set-up)
    constexpr unsigned kListPointer = 28;   // a list's first block fetched
    constexpr unsigned kRepass = 3;         // a sorted layer's pass over the list, in sixteenths of the first (fitted)
    constexpr unsigned kEmptyPass = 300;    // a punch-through pass, whatever it finds
    constexpr unsigned kVolume = 32;        // a modifier volume's triangle
    constexpr unsigned kQueueRuns = 440;    // runs found by the ISP and not yet shaded
    constexpr unsigned kQueueTiles = 16, kFirst = 200;
    // (what the soonest time counts for a primitive or volume triangle in a tile: no more than any of these)
    static_assert(RenderTime::kLeast <= kCulled && RenderTime::kLeast <= kTriangle && RenderTime::kLeast <= kVolume);
    constexpr uint32_t kBackground = 0xFFFFFFFFu, kNone = 0xFFFFFFFEu;

    bool Passes(unsigned mode, float z, float old) {
        switch (mode) {
        case 0: return false;
        case 1: return z < old;
        case 2: return z == old;
        case 3: return z <= old;
        case 4: return z > old;
        case 5: return z != old;
        case 6: return z >= old;
        default: return true;
        }
    }
} // namespace

unsigned RenderTime::WriteOutClocks(uint32_t fbWCtrl) {
    switch (fbWCtrl & 7) {
    case 4: return 1105;         // 888
    case 5: case 6: return 1357; // 0888, 8888
    default: return 1045;        // the 16-bit ones
    }
}

void RenderTime::Costs(Prim &p, uint32_t tsp, uint32_t tcw, uint32_t palRamCtrl, bool offsetSeen, unsigned step, List list) {
    const bool textured = p.isp & (1u << 25);
    p.setup = textured ? 48 : 39;
    p.runStart = textured ? 67 : 62;
    p.pixel = 16;
    if (textured && offsetSeen) {
        p.setup = 64;
        p.runStart = 101;
    }
    if (list == kPunchThrough) {
        p.setup += 10;
    }
    if (p.isp & (1u << 20)) {
        p.setup += 5; // (DCalcCtrl)
    }
    if (!textured) {
        return;
    }
    const unsigned format = (tcw >> 27) & 7, filter = (tsp >> 13) & 3;
    const bool palette = format == 5 || format == 6, mip = tcw & (1u << 31);
    const bool twiddled = palette || !(tcw & (1u << 26)), bilinear = filter != 0, yuv = format == 3;
    unsigned rate = 16;
    if (palette && (palRamCtrl & 3) == 3) {
        rate = 32;
    } else if (bilinear && yuv) {
        rate = 32;
    } else if (bilinear && !twiddled) {
        rate = 33;
    } else if (bilinear && mip) {
        rate = 22;
    } else if (bilinear) {
        rate = palette ? 17 : 18;
    }
    // (texels stepped over: what is read for one pixel is used less for the next. A mipmap keeps the step
    // about one)
    if (mip) {
        step = std::min(step, 16u);
    }
    if (step > 16) {
        const unsigned s = std::min(step, 128u), at2 = bilinear ? 27 : palette ? 20 : 25;
        const unsigned near = rate < 18 ? rate : 18;
        const unsigned far = s <= 32 ? near + (s - 16) * (at2 - near) / 16 : s <= 64 ? at2 + (s - 32) * (34 - at2) / 32 : 34 + (s - 64) * 18 / 64;
        rate = std::max(rate, far);
    }
    p.pixel = static_cast<uint16_t>(rate);
}

void RenderTime::Start() {
    m_work.cost.assign(prims.size(), 0);
    m_work.seen.clear();
    m_work.runs = 0;
    m_queue.clear();
    m_ispEnd = m_tspEnd = m_writeEnd = 0;
    m_lastWrite = 0;
    sumIsp = sumTsp = sumWrite = tiles = 0;
}

// The pixels of a tile a primitive covers: row(line, first, end) with first < end, and how many lines it spans. The
// corners in sixteenths of a pixel (the edges' exact rule is not needed for a time)
template <class F>
void RenderTime::Rows(const Prim &p, int x0, int y0, F &&row) const {
    // (the corners in sixteenths of a pixel from the tile's corner; kept within what 32 bits multiply)
    const int n = p.corners;
    int32_t px[4], py[4];
    for (int i = 0; i < n; i++) {
        px[i] = static_cast<int32_t>(std::clamp((p.x[i] - static_cast<float>(x0)) * 16.0f, -262144.0f, 262144.0f));
        py[i] = static_cast<int32_t>(std::clamp((p.y[i] - static_cast<float>(y0)) * 16.0f, -262144.0f, 262144.0f));
    }
    int32_t left[kLines], right[kLines];
    std::fill_n(left, kLines, INT32_MAX);
    std::fill_n(right, kLines, INT32_MIN);
    for (int e = 0; e < n; e++) {
        int a = e, b = (e + 1) % n;
        if (py[a] == py[b]) {
            continue;
        }
        if (py[a] > py[b]) {
            std::swap(a, b);
        }
        // (the lines looked at whose middles the edge passes: k * kLineStep * 16 + kMiddle in [top, bottom))
        constexpr int32_t pitch = kLineStep * 16, kMiddle = (kLineStep / 2) * 16 + 8;
        const int from = py[a] <= kMiddle ? 0 : (py[a] - kMiddle + pitch - 1) / pitch;
        const int to = py[b] <= kMiddle ? 0 : std::min<int>(kLines, (py[b] - kMiddle + pitch - 1) / pitch);
        if (from >= to) {
            continue;
        }
        const int64_t slope = (static_cast<int64_t>(px[b] - px[a]) << 16) / (py[b] - py[a]);
        int64_t at = (static_cast<int64_t>(px[a]) << 16) + slope * (from * pitch + kMiddle - py[a]);
        for (int k = from; k < to; k++, at += slope * pitch) {
            const int32_t x = static_cast<int32_t>(at >> 16);
            left[k] = std::min(left[k], x);
            right[k] = std::max(right[k], x);
        }
    }
    for (int k = 0; k < kLines; k++) {
        if (left[k] < right[k]) {
            const int first = std::clamp((left[k] + 7) >> 4, 0, 32), end = std::clamp((right[k] + 7) >> 4, 0, 32);
            if (first < end) {
                row(k, first, end);
            }
        }
    }
}

void RenderTime::Work::Count(const RenderTime &rt, uint32_t prim, unsigned run) {
    runs += kLineStep;
    if (prim == kBackground) {
        return; // (added by Shade's caller)
    }
    const Prim &p = rt.prims[prim];
    if (!cost[prim]) {
        seen.push_back(prim);
    }
    cost[prim] += std::max<uint32_t>(p.runStart, run * p.pixel) * kLineStep;
}

// The TSP's time over the runs counted: each primitive takes the larger of its set-up and its runs
unsigned RenderTime::Work::Shade(const RenderTime &rt) {
    unsigned clocks = 0;
    for (const uint32_t i : seen) {
        clocks += std::max<unsigned>(rt.prims[i].setup, (cost[i] + 15) / 16);
        cost[i] = 0;
    }
    seen.clear();
    return clocks;
}

void RenderTime::Add(const Tile &tile) {
    Place(Measure(tile, m_work));
}

RenderTime::Cost RenderTime::Measure(const Tile &tile, Work &w) const {
    const int x0 = tile.x * 32, y0 = tile.y * 32;
    unsigned isp = kTileFixed, tsp = 0, background = 0;
    if (!tile.keepDepth) {
        w.depth.fill(backgroundDepth);
        w.tag.fill(kBackground);
    } else {
        w.tag.fill(kNone);
        isp = 0;
    }
    for (const auto &list : tile.lists) {
        isp += list.empty() ? 0 : kListPointer;
    }
    // What the ISP spends on a primitive; whether it goes on to its pixels
    const auto listed = [&](const Prim &p, unsigned &clocks) {
        const unsigned cull = (p.isp >> 27) & 3;
        if (cull >= 2 && p.corners == 3) {
            const float area = (p.x[1] - p.x[0]) * (p.y[2] - p.y[0]) - (p.x[2] - p.x[0]) * (p.y[1] - p.y[0]);
            const bool negative = p.turned ? area > 0 : area < 0;
            if (cull == 2 ? negative : !negative) {
                clocks += kCulled;
                return false;
            }
        }
        float top = p.y[0], bottom = p.y[0];
        for (int i = 1; i < p.corners; i++) {
            top = std::min(top, p.y[i]), bottom = std::max(bottom, p.y[i]);
        }
        const float from = std::max(top, static_cast<float>(y0)), to = std::min(bottom, static_cast<float>(y0 + 32));
        const unsigned lines = to > from ? static_cast<unsigned>(to - from + 1.0f) : 0;
        const unsigned base = p.corners == 4 ? kSprite : p.follows ? kStripTriangle : kTriangle;
        clocks += base + (lines > kFreeLines ? std::min(lines, 32u) - kFreeLines : 0);
        return true;
    };
    // (the depth over a primitive: a plane, stepped along a line)
    struct Plane {
        float z0, dx, dy;
    };
    const auto plane = [&](const Prim &p) {
        const float ax = p.x[1] - p.x[0], ay = p.y[1] - p.y[0], az = p.z[1] - p.z[0];
        const float bx = p.x[2] - p.x[0], by = p.y[2] - p.y[0], bz = p.z[2] - p.z[0];
        const float det = ax * by - bx * ay;
        Plane r{p.z[0], 0, 0};
        if (det != 0 && (az != 0 || bz != 0)) {
            r.dx = (az * by - bz * ay) / det;
            r.dy = (bz * ax - az * bx) / det;
            r.z0 = p.z[0] + (static_cast<float>(x0) + 0.5f - p.x[0]) * r.dx + (static_cast<float>(y0) + 0.5f - p.y[0]) * r.dy;
        }
        return r;
    };

    for (const uint32_t i : tile.lists[kOpaque]) {
        const Prim &p = prims[i];
        if (!listed(p, isp)) {
            continue;
        }
        const Plane d = plane(p);
        const unsigned mode = (p.isp >> 29) & 7;
        const bool write = !(p.isp & (1u << 26));
        Rows(p, x0, y0, [&](int line, int first, int end) {
            float z = d.z0 + static_cast<float>(line * kLineStep + kLineStep / 2) * d.dy + static_cast<float>(first) * d.dx;
            for (int x = first; x < end; x++, z += d.dx) {
                const size_t at = static_cast<size_t>(line) * 32 + x;
                if (Passes(mode, z, w.depth[at])) {
                    w.tag[at] = i;
                    if (write) {
                        w.depth[at] = z;
                    }
                }
            }
        });
    }
    for (const List v : {kOpaqueVolume, kTranslucentVolume}) {
        isp += static_cast<unsigned>(tile.lists[v].size()) * kVolume;
    }
    const auto cut = [&] {
        for (unsigned line = 0; line < kLines; line++) {
            for (unsigned x = 0; x < 32;) {
                const uint32_t tag = w.tag[line * 32 + x];
                unsigned end = x + 1;
                while (end < 32 && w.tag[line * 32 + end] == tag) {
                    end++;
                }
                if (tag == kBackground) {
                    background += std::max(4u, end - x) * kLineStep;
                } else if (tag != kNone) {
                    w.Count(*this, tag, end - x);
                }
                isp += tag != kNone ? kLineStep : 0;
                x = end;
            }
        }
    };
    cut();
    tsp += background + w.Shade(*this);

    if (!tile.lists[kPunchThrough].empty()) {
        // The front one first at each pixel; where the alpha test fails it, the next behind, and so on, a pass for each
        // layer and one more that finds nothing. Which texels pass is not looked at here: every layer counts
        w.layers.fill(0);
        unsigned pass = 0;
        for (const uint32_t i : tile.lists[kPunchThrough]) {
            const Prim &p = prims[i];
            if (!listed(p, pass)) {
                continue;
            }
            const Plane d = plane(p);
            Rows(p, x0, y0, [&](int line, int first, int end) {
                float z = d.z0 + static_cast<float>(line * kLineStep + kLineStep / 2) * d.dy + static_cast<float>(first) * d.dx;
                unsigned run = 0;
                for (int x = first; x < end; x++, z += d.dx) {
                    const size_t at = static_cast<size_t>(line) * 32 + x;
                    if (z >= w.depth[at]) {
                        w.layers[at] = static_cast<uint8_t>(std::min(w.layers[at] + 1, 255));
                        run++;
                    } else if (run) {
                        w.Count(*this, i, run);
                        isp += kLineStep;
                        run = 0;
                    }
                }
                if (run) {
                    w.Count(*this, i, run);
                    isp += kLineStep;
                }
            });
        }
        const unsigned layers = *std::max_element(w.layers.begin(), w.layers.end());
        isp += pass * (layers + 1);
        tsp += w.Shade(*this) + kEmptyPass * (layers + 1);
    }

    if (!tile.lists[kTranslucent].empty()) {
        // Every layer not hidden by the opaque ones is shaded. Sorted by the chip, it goes through the whole list once
        // for each layer (and once more to find there is none left)
        w.layers.fill(0);
        unsigned pass = 0;
        for (const uint32_t i : tile.lists[kTranslucent]) {
            const Prim &p = prims[i];
            if (!listed(p, pass)) {
                continue;
            }
            const Plane d = plane(p);
            const unsigned mode = tile.presorted ? (p.isp >> 29) & 7 : 6;
            Rows(p, x0, y0, [&](int line, int first, int end) {
                float z = d.z0 + static_cast<float>(line * kLineStep + kLineStep / 2) * d.dy + static_cast<float>(first) * d.dx;
                unsigned run = 0;
                for (int x = first; x < end; x++, z += d.dx) {
                    const size_t at = static_cast<size_t>(line) * 32 + x;
                    if (Passes(mode, z, w.depth[at])) {
                        w.layers[at] = static_cast<uint8_t>(std::min(w.layers[at] + 1, 255));
                        run++;
                    } else if (run) {
                        w.Count(*this, i, run);
                        isp += kLineStep;
                        run = 0;
                    }
                }
                if (run) {
                    w.Count(*this, i, run);
                    isp += kLineStep;
                }
            });
        }
        const unsigned layers = *std::max_element(w.layers.begin(), w.layers.end());
        isp += tile.presorted ? pass : pass + static_cast<unsigned>(static_cast<uint64_t>(pass) * layers * kRepass / 16);
        tsp += w.Shade(*this);
    }

    const unsigned write = tile.noWriteOut ? 0 : writeOut;
    const Cost c{isp, tsp, write, w.runs};
    w.runs = 0;
    return c;
}

void RenderTime::Place(const Cost &c) {
    const unsigned isp = c.isp, tsp = c.tsp, write = c.write;
    sumIsp += isp, sumTsp += tsp, sumWrite += write, tiles++;
    // The three stages, each on its own tile: the ISP ahead by as many runs of pixels as its queue holds; the TSP once
    // there is something to shade, and into the tile buffer that is not being written out
    uint64_t ispEnd = m_ispEnd + isp;
    if (m_queue.size() >= kQueueTiles) {
        m_queue.erase(m_queue.begin());
    }
    const uint64_t tspStart = std::max({m_tspEnd, m_writeEnd, m_ispEnd + kFirst});
    const uint64_t tspEnd = std::max(tspStart + tsp, ispEnd);
    unsigned ahead = c.runs;
    for (size_t k = m_queue.size(); k-- > 0;) {
        if (ahead > kQueueRuns) {
            ispEnd = std::max(ispEnd, m_queue[k].tspEnd);
            break;
        }
        ahead += m_queue[k].runs;
    }
    m_queue.push_back({c.runs, tspEnd});
    // (the tile before starts being written out as this one is begun)
    m_writeEnd = tspStart + m_lastWrite;
    m_lastWrite = write;
    m_ispEnd = ispEnd;
    m_tspEnd = tspEnd;
}

RenderTime::~RenderTime() {
    m_beside.Wait();
    {
        std::lock_guard lock(m_mutex);
        m_over = true;
    }
    m_given.notify_all();
    for (std::thread &t : m_crew) {
        t.join();
    }
}

void RenderTime::Together(unsigned parts, const std::function<void(unsigned)> &piece) {
    if (parts <= 1 || !threads) {
        for (unsigned k = 0; k < parts; k++) {
            piece(k);
        }
        return;
    }
    // (the caller's rounding, which the SH4's code sets, on every thread: a time's sums are of floats)
    const int rounding = std::fegetround();
    while (m_crew.size() < threads) {
        m_crew.emplace_back([this, n = static_cast<unsigned>(m_crew.size()) + 1, seen = m_jobNumber]() mutable {
            std::unique_lock lock(m_mutex);
            while (true) {
                m_given.wait(lock, [&] { return m_over || m_jobNumber != seen; });
                if (m_over) {
                    return;
                }
                seen = m_jobNumber;
                const std::function<void(unsigned)> job = m_job;
                lock.unlock();
                job(n);
                lock.lock();
                if (--m_busy == 0) {
                    m_done.notify_all();
                }
            }
        });
    }
    {
        std::lock_guard lock(m_mutex);
        m_job = [&, parts, rounding](unsigned n) {
            if (std::fegetround() != rounding) {
                std::fesetround(rounding);
            }
            // (more pieces than threads: each thread takes every so many)
            for (unsigned k = n; k < parts; k += threads + 1) {
                piece(k);
            }
        };
        m_busy = threads;
        m_jobNumber++;
    }
    m_given.notify_all();
    for (unsigned k = 0; k < parts; k += threads + 1) {
        piece(k);
    }
    std::unique_lock lock(m_mutex);
    m_done.wait(lock, [&] { return m_busy == 0; });
    m_job = nullptr;
}

void RenderTime::Shared(size_t count) {
    // (runs of about even length, each starting at a tile that clears its depths, so none needs the one before's)
    const unsigned parts = threads + 1;
    std::vector<size_t> starts{0};
    for (unsigned k = 1; k < parts; k++) {
        size_t at = std::max(starts.back() + 1, count * k / parts);
        while (at < count && m_tiles[at].keepDepth) {
            at++;
        }
        if (at < count) {
            starts.push_back(at);
        }
    }
    starts.push_back(count);
    const unsigned runs = static_cast<unsigned>(starts.size() - 1);
    m_costs.resize(count);
    while (m_works.size() < runs) {
        m_works.push_back(std::make_unique<Work>());
    }
    const auto run = [&](unsigned r) {
        // (the first run goes on from the last scene's depths, as one after another would)
        Work &w = r == 0 ? m_work : *m_works[r];
        if (r != 0) {
            w.cost.assign(prims.size(), 0);
            w.seen.clear();
            w.runs = 0;
        }
        for (size_t i = starts[r]; i < starts[r + 1]; i++) {
            m_costs[i] = Measure(m_tiles[i], w);
        }
    };
    Together(runs, run);
    if (runs > 1) {
        // (the depths the last tile left, for a next scene that starts by drawing onto them)
        m_work.depth = m_works[runs - 1]->depth;
    }
    for (size_t i = 0; i < count; i++) {
        Place(m_costs[i]);
    }
}

RenderTime::Result RenderTime::Finish() const {
    Result r;
    r.tsp = kRenderFixed + std::max(m_tspEnd, m_writeEnd) + m_lastWrite;
    r.isp = kRenderFixed + m_ispEnd;
    if (displayStall) {
        r.tsp = r.tsp * lineClocks / (lineClocks - displayStall);
        r.isp = r.isp * lineClocks / (lineClocks - displayStall);
    }
    r.video = r.tsp - 90;
    return r;
}

} // namespace naomicomp
