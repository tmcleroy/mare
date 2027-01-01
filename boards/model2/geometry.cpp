// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE. From MAME's model2_v.cpp (BSD-3-Clause): video.h.
//
// The display list: matrices, lights, objects. An object is a strip: each polygon shares an edge with the one before it. The
// geometry processor hands its points on to the sort as the upper 24 bits of floating numbers, which is what Push takes.
#include "romset.h"
#include "video.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace mare::model2 {

namespace {
float F(uint32_t v) {
    float f;
    memcpy(&f, &v, 4);
    return f;
}
uint32_t U(float f) {
    uint32_t v;
    memcpy(&v, &f, 4);
    return v;
}
int16_t Signed12(uint32_t v) { return static_cast<int16_t>(static_cast<int32_t>(v << 20) >> 20); }
struct V3 { float x, y, z; };
float Dot(const V3 &a, const V3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
} // namespace

void Video::Attach(const Roms &roms) {
    m_polygonRom = roms.polygons.data();
    m_polygonMask = static_cast<uint32_t>(roms.polygons.size()) - 1;
    m_textureRom = roms.textures.data();
    m_textureMask = static_cast<uint32_t>(roms.textures.size()) - 1;
    for (int i = 0; i < 256; i++) { // (the monitor as MAME has it)
        // (MAME's curve, then as bright as one of three boards' captures, z0hV6ObNARs, the user's choice of 2026-12-28: docs/MODEL2.md)
        const int level = static_cast<int>(std::max((i - 64) * 255.0 / 191.0, 0.0));
        m_gamma[i] = static_cast<uint8_t>(level ? std::min((level * 6 + 77) / 5, 255) : 0);
    }
}

void Video::Reset() {
    m_geo = {};
    m_sort = {};
    m_polygons.clear();
    std::fill(m_first.begin(), m_first.end(), -1);
    m_list = ++m_lists;
    HoldNone();
    std::fill(m_solid.begin(), m_solid.end(), 0u);
    xOffset = 84;
    yOffset = 130;
    zClip = 0xFF;
    testMode = false;
}

// ---- The list ----

void Video::Hold(bool another) {
    std::swap(m_held[1], m_held[0]);
    if (another) {
        for (const Polygon &p : m_polygons) {
            m_first[p.depth] = -1;
        }
        std::swap(m_held[0].polygons, m_polygons);
        m_polygons.clear();
    } else {
        m_held[0].polygons = m_polygons;
    }
    m_held[0].windows = m_sort.window;
    m_held[0].number = m_list;
}

void Video::HoldNone() {
    for (List &l : m_held) {
        l.polygons = m_polygons;
        l.windows = m_sort.window;
        l.number = m_list;
    }
}

void Video::Parse(const uint32_t *buffer, uint32_t start) {
    for (const Polygon &p : m_polygons) {
        m_first[p.depth] = -1;
    }
    m_polygons.clear();
    m_sort.lastDepth = 1e10f; // (a first polygon that says "as the one before" is behind everything)
    m_sort.window = 0;
    m_list = ++m_lists;

    constexpr uint32_t kWords = 0x8000;
    uint32_t at = (start & 0x1FFFF) / 4;
    const auto next = [&] { return buffer[at++ & (kWords - 1)]; };
    for (int commands = 0; at < kWords && commands < 0x8000; commands++) {
        const uint32_t op = next();
        if (op & 0x80000000) {
            at = (op & 0x1FFFF) / 4;
            continue;
        }
        const uint32_t function = op >> 23 & 0x1F;
        switch (function) {
        case 0x00: Push(op >> 23); break;
        case 0x01: case 0x11: { // an object
            const uint32_t points = next(), headers = next(), object = next(), count = next();
            Push(op >> 23);
            Push(points);
            Push(headers);
            const uint32_t *memory = object & 0x01000000 ? m_geo.fast : object & 0x00800000 ? m_polygonRom : m_geo.slow;
            const uint32_t mask = memory == m_polygonRom ? m_polygonMask : 0x7FFF;
            ParseObject(memory + (object & mask), memory + mask + 1, count ? count : 0xFFFFF);
            break;
        }
        case 0x02: case 0x12: { // polygons that are in the list itself, their points already transformed
            Push((op >> 23) - 1);
            Push(next());
            Push(next());
            for (int i = 0; i < 6; i++) {
                Push(next() >> 8);
            }
            for (uint32_t attributes; at < kWords && ((attributes = next()) & 3);) {
                Push(attributes & 0xFFFFFF);
                for (int i = attributes & 1 ? 8 : 5; i; i--) {
                    Push(next() >> 8);
                }
            }
            Push(0);
            break;
        }
        case 0x03: case 0x13: // a window
            Push(op >> 23);
            m_sort.window++;
            for (int i = 0; i < 6; i++) {
                const uint32_t v = next();
                Push((v & 0x0FFF0000) >> 4 | (v & 0xFFF));
            }
            break;
        case 0x04: { // texture coordinates and headers for the sort's RAM
            Push(op >> 23);
            Push(next());
            const uint32_t count = next();
            Push(count);
            for (uint32_t i = 0; i < count && at < kWords; i++) {
                Push(next());
            }
            break;
        }
        case 0x14: { // the logarithms the detail goes by
            Push(op >> 23);
            Push(next());
            const uint32_t count = next();
            Push(count << 2);
            for (uint32_t i = 0; i < count && at < kWords; i++) {
                const uint32_t v = next();
                for (int b = 0; b < 32; b += 8) {
                    Push(v >> b & 0xFF);
                }
            }
            break;
        }
        case 0x05: case 0x15: { // points for its own RAM
            const uint32_t to = next(), count = next();
            uint32_t *memory = to & 0x01000000 ? m_geo.fast : m_geo.slow;
            for (uint32_t i = 0; i < count && at < kWords; i++) {
                memory[(to + i) & 0x7FFF] = next();
            }
            break;
        }
        case 0x06: { // materials
            uint32_t index = next() >> 2 & 31;
            const uint32_t count = next();
            for (uint32_t i = 0; i < count && at < kWords; i++) {
                const uint32_t v = next();
                m_geo.materials[index] = {static_cast<float>(v & 0xFF), static_cast<float>(v >> 8 & 0xFF), static_cast<float>(v >> 16 & 0xFF), v >> 24};
                m_geo.distance[index] = F(next());
                index = (index + 1) & 31;
            }
            break;
        }
        case 0x07: case 0x17: m_geo.mode = next(); break;
        case 0x08: case 0x18:
            Push(op >> 23);
            Push(next() >> 8);
            break;
        case 0x09: case 0x19: m_geo.focusX = F(next()); m_geo.focusY = F(next()); break;
        case 0x0A: case 0x1A: m_geo.lightX = F(next()); m_geo.lightY = F(next()); m_geo.lightZ = F(next()); break;
        case 0x0B: case 0x1B:
            for (float &m : m_geo.matrix) {
                m = F(next());
            }
            break;
        case 0x0C: case 0x1C:
            for (int i = 9; i < 12; i++) {
                m_geo.matrix[i] = F(next());
            }
            break;
        case 0x0D: at += 2; break; // (its RAM to the sort: no game known does)
        case 0x0E: {               // its test: 32 words, then sums over the polygon ROMs
            at += 32;
            const uint32_t blocks = next();
            at += std::min(blocks, kWords) * 3;
            break;
        }
        case 0x10: at++; break;
        case 0x16: m_geo.detail = F(next()); break;
        case 0x1D: { // (a program for it: a workshop's tool)
            at++;
            const uint32_t count = next();
            at += std::min(count, kWords) * 3;
            break;
        }
        case 0x1E: at++; break;
        case 0x0F: case 0x1F:
            Push(0xFF000000);
            return;
        }
    }
}

// ---- One object ----

void Video::ParseObject(const uint32_t *in, const uint32_t *end, uint32_t count) {
    const float *m = m_geo.matrix;
    const auto place = [&] {
        const float x = F(in[0]), y = F(in[1]), z = F(in[2]);
        in += 3;
        return V3{x * m[0] + y * m[3] + z * m[6] + m[9], x * m[1] + y * m[4] + z * m[7] + m[10], x * m[2] + y * m[5] + z * m[8] + m[11]};
    };
    const auto give = [&](const V3 &p) {
        Push(U(p.x * m_geo.focusX) >> 8);
        Push(U(p.y * m_geo.focusY) >> 8);
        Push(U(p.z) >> 8);
    };
    if (end - in < 6) {
        Push(0);
        return;
    }
    const V3 light{m_geo.lightX, m_geo.lightY, m_geo.lightZ};
    const bool ownNormals = !(m_geo.mode & 2), shines = m_geo.mode & 1;
    V3 p0 = place(); // (the edge the next polygon goes on from)
    give(p0);
    V3 p1 = place();
    give(p1);
    for (uint32_t i = 0; i < count && end - in >= 10; i++) {
        const uint32_t attributes = *in++;
        Push(attributes & 0x3FFFF);
        if (!(attributes & 3)) {
            return; // (that word was the end)
        }
        const V3 raw{F(in[0]), F(in[1]), F(in[2])};
        in += 3;
        const V3 p2 = place();
        V3 normal;
        if (ownNormals) {
            normal = {raw.x * m[0] + raw.y * m[3] + raw.z * m[6], raw.x * m[1] + raw.y * m[4] + raw.z * m[7], raw.x * m[2] + raw.y * m[5] + raw.z * m[8]};
        } else {
            const V3 a{p1.x - p0.x, p1.y - p0.y, p1.z - p0.z}, b{p2.x - p0.x, p2.y - p0.y, p2.z - p0.z};
            normal = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
            if (const float length = std::sqrt(Dot(normal, normal)); length != 0.0f) {
                const float over = 1.0f / length;
                normal = {normal.x * over, normal.y * over, normal.z * over};
            }
        }
        const float toLight = Dot(normal, light), toEye = Dot(normal, p2);
        const Material &material = m_geo.materials[attributes >> 18 & 31];
        float lit = toLight * toEye < 0 ? 0.0f : std::fabs(toLight);
        lit = lit * material.diffuse + material.ambient;
        if (shines) {
            const uint32_t kind = material.shineKind;
            float shine = 2 * toLight * normal.z - light.z;
            if (shine < 0 || !kind) {
                shine = 0;
            }
            if (kind >> 1) {
                shine *= shine;
            }
            if (kind >> 2) {
                shine *= shine;
            }
            if ((kind + 1) >> 3) {
                shine *= shine;
            }
            lit += shine * material.shine;
        }
        const uint32_t level = lit >= 0.0f ? static_cast<uint32_t>(std::min(lit, 255.0f)) : 0;
        Push((level + (toEye >= 0 ? 0 : 0x100)) << 15); // (100: its back is seen)
        Push(U(m_geo.distance[attributes >> 27] * std::fabs(toEye) * m_geo.detail) >> 8);
        give(p2);
        V3 p3 = p2;
        if (attributes & 1) {
            p3 = place();
            give(p3);
        } else {
            in += 3;
        }
        switch (attributes >> 8 & 3) {
        case 0: case 2: p0 = p2; p1 = p3; break;
        case 1: p1 = p2; break;
        case 3: p0 = p3; break;
        }
    }
    Push(0);
}

// ---- The sort ----

void Video::Push(uint32_t value) {
    if (!m_sort.command) {
        m_sort.command = value & 15;
        m_sort.count = 0;
        if (m_sort.command == 1) {
            m_sort.eye = value >> 6 & 3;
        }
        return;
    }
    uint32_t *w = m_sort.words;
    w[m_sort.count++] = value;
    switch (m_sort.command) {
    case 1: // polygons: where their texture points and headers are, an edge, then each polygon
        if (m_sort.count < 9) {
            return;
        }
        if (!(w[8] & 3)) {
            m_sort.command = 0;
        } else if (w[8] & 1) {
            if (m_sort.count == 17) {
                AddPolygon<4>(w[8]);
                m_sort.count = 8;
            }
        } else if (m_sort.count == 14) {
            AddPolygon<3>(w[8]);
            m_sort.count = 8;
        }
        return;
    case 3:
        if (m_sort.count == 6) {
            SetWindow();
            m_sort.command = 0;
        }
        return;
    case 4: // a place, a count, and the words
        if (m_sort.count < 2) {
            return;
        }
        if (m_sort.count == 3 && w[1]) {
            if (w[0] & 0x800000) {
                m_sort.points[w[0] & 0xFFFF] = static_cast<uint16_t>(value);
            } else {
                m_sort.logs[w[0] & 0x7FFF] = static_cast<uint16_t>(value);
            }
            w[0]++;
            w[1]--;
            m_sort.count = 2;
        }
        if (!w[1]) {
            m_sort.command = 0;
        }
        return;
    case 8:
        m_sort.adjust = w[0] << 8;
        m_sort.command = 0;
        return;
    default: m_sort.command = 0; return;
    }
}

void Video::SetWindow() {
    const uint32_t *w = m_sort.words;
    int16_t *view = m_sort.viewport;
    view[0] = Signed12(w[0] >> 12);
    view[1] = Signed12(w[0]);
    view[2] = Signed12(w[1] >> 12);
    view[3] = Signed12(w[1]);
    for (int i = 0; i < 4; i++) {
        const int16_t x = m_sort.center[i][0] = Signed12(w[2 + i] >> 12);
        const int16_t y = m_sort.center[i][1] = Signed12(w[2 + i]);
        const auto plane = [](float sign, float size) {
            const float length = std::sqrt(1.0f + size * size);
            return std::pair<float, float>{sign / length, size / length};
        };
        const auto left = plane(1, static_cast<float>(x - view[0])), right = plane(-1, static_cast<float>(view[2] - x));
        const auto top = plane(-1, static_cast<float>(view[3] - y)), bottom = plane(1, static_cast<float>(y - view[1]));
        m_sort.planes[i][0] = {left.first, 0, left.second};
        m_sort.planes[i][1] = {right.first, 0, right.second};
        m_sort.planes[i][2] = {0, top.first, top.second};
        m_sort.planes[i][3] = {0, bottom.first, bottom.second};
    }
}

// The number the sort goes by: four bits of exponent, twelve of mantissa (Aaron Giles's, in MAME)
uint16_t Video::Depth(float z) const {
    const uint32_t bits = U(z);
    int exponent = static_cast<int>(bits >> 23 & 0xFF) - static_cast<int>(m_sort.adjust >> 23 & 0xFF);
    uint32_t mantissa = (bits & 0x7FFFFF) + 0x400;
    if (mantissa > 0x7FFFFF) {
        exponent++;
        mantissa = (mantissa & 0x7FFFFF) >> 1;
    }
    mantissa >>= 11;
    if (bits >> 31 || exponent < -12) {
        return 0;
    }
    return static_cast<uint16_t>(exponent < 0 ? (mantissa | 0x1000) >> -exponent : exponent < 15 ? static_cast<uint32_t>(exponent + 1) << 12 | mantissa : 0xFFFF);
}

int Video::Clip(const Point *in, int count, Point *out, const Plane &plane) {
    int n = 0;
    const auto side = [&](const Point &p) { return p.x * plane.x + p.y * plane.y + p.z * plane.z; };
    float here = count ? side(in[0]) : 0;
    for (int i = 0; i < count; i++) {
        const Point &a = in[i], &b = in[i + 1 == count ? 0 : i + 1];
        const float there = side(b);
        if (here >= 0) {
            out[n++] = a;
        }
        if ((here >= 0) != (there >= 0) && !std::isnan(here) && !std::isnan(there)) {
            const float t = -here / (there - here);
            out[n++] = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t};
        }
        here = there;
    }
    return n;
}

template <int N> void Video::AddPolygon(uint32_t attributes) {
    uint32_t *w = m_sort.words;
    Point v[10], other[10];
    const auto point = [&](int i, uint32_t *from) {
        v[i].x = F(from[0] << 8);
        v[i].y = F(from[1] << 8);
        v[i].z = F(from[2] << 8);
    };
    point(1, w + 2);
    point(0, w + 5);
    point(2, w + 11);
    if (N == 4) {
        point(3, w + 14);
    } else {
        memcpy(w + 14, w + 11, 12);
    }
    float nearest = v[0].z, farthest = v[0].z;
    for (int i = 1; i < N; i++) {
        nearest = std::min(nearest, v[i].z);
        farthest = std::max(farthest, v[i].z);
    }
    const auto word = [&](uint32_t at) { return at & 0x800000 ? m_sort.points[at & 0xFFFF] : m_textureRom[at & m_textureMask]; };
    for (uint32_t i = 0; i < N; i++) {
        v[i].v = word(w[0] + i * 2);
        v[i].u = word(w[0] + i * 2 + 1);
    }
    w[0] += N * 2;
    uint16_t header[4];
    for (uint32_t i = 0; i < 4; i++) {
        header[i] = word(w[1] + i);
    }
    w[1] += static_cast<uint32_t>((static_cast<int32_t>(attributes << 15) >> 27) * 4);

    switch (attributes >> 10 & 3) { // what it is sorted by: as the one before, its nearest point, its farthest
    case 0: break;
    case 1: m_sort.lastDepth = nearest; break;
    case 2: m_sort.lastDepth = farthest; break;
    case 3: m_sort.lastDepth = 1e10f; break;
    }
    const bool hidden = (!(attributes >> 17 & 1) && (w[9] & 0x00800000)) // its back, and it has none
                        || !(attributes >> 8 & 3)                        // it only starts a strip again
                        || (zClip != 0xFF && 1.0 / nearest > static_cast<double>(zClip) + 1.0 - 1e-9) || farthest < 0;
    if (!hidden) {
        int count = N;
        for (const Plane &plane : m_sort.planes[m_sort.eye]) {
            count = Clip(v, count, other, plane);
            memcpy(v, other, sizeof(Point) * static_cast<size_t>(count));
        }
        if (count > 2) {
            Polygon &p = m_polygons.emplace_back();
            memcpy(p.points, v, sizeof(Point) * static_cast<size_t>(count));
            p.count = count;
            memcpy(p.header, header, sizeof header);
            p.depth = Depth(m_sort.lastDepth);
            p.luma = static_cast<uint8_t>(w[9] >> 15);
            p.window = static_cast<uint8_t>(m_sort.window);
            p.detail = static_cast<int32_t>(w[10] >> 8 & 0x7F80) - 0x3F80 + m_sort.logs[w[10] & 0x7FFF];
            memcpy(p.viewport, m_sort.viewport, sizeof p.viewport);
            memcpy(p.center, m_sort.center[m_sort.eye], sizeof p.center);
            p.next = m_first[p.depth];
            m_first[p.depth] = static_cast<int32_t>(m_polygons.size()) - 1;
        }
    }
    switch (attributes >> 8 & 3) { // the edge the next one goes on from
    case 0: case 2: memmove(w + 2, w + 11, 24); break;
    case 1: memmove(w + 5, w + 11, 12); break;
    case 3: memmove(w + 2, w + 14, 12); break;
    }
}

void Video::Serialize(Archive &ar) {
    ar.Mark(0x4D325644);
    ar.Vec(tiles), ar.Vec(characters), ar.Vec(palette), ar.Vec(translation), ar.Vec(textures[0]), ar.Vec(textures[1]), ar.Vec(luma), ar.Vec(frames[0]), ar.Vec(frames[1]);
    ar.Pod(xOffset), ar.Pod(yOffset), ar.Pod(zClip), ar.Pod(testMode), ar.Pod(shownFrame), ar.Pod(m_geo), ar.Pod(m_sort);
    // (the polygons on show: a game at half speed shows them twice)
    ar.Vec(m_polygons);
    bool drawn = false; // (nothing now)
    ar.Pod(drawn);
    if (!ar.Saving()) {
        std::fill(m_first.begin(), m_first.end(), -1);
        for (size_t i = 0; i < m_polygons.size(); i++) {
            m_first[m_polygons[i].depth] = static_cast<int32_t>(i);
        }
        m_list = ++m_lists;
        texturesWritten = true;
        HoldNone();
    }
}

// (field by field and only the corners there are: half the size, and nothing in it that was never written)
void Video::SerializeHeld(Archive &ar) {
    for (List &l : m_held) {
        uint32_t count = static_cast<uint32_t>(l.polygons.size());
        ar.Pod(count);
        ar.Pod(l.windows);
        if (!ar.Saving()) {
            if (!ar.Ok() || count > 0x100000) {
                HoldNone();
                return;
            }
            l.polygons.resize(count);
            l.number = ++m_lists;
        }
        for (Polygon &p : l.polygons) {
            ar.Pod(p.count);
            if (p.count < 0 || p.count > static_cast<int>(std::size(p.points))) {
                p.count = 0;
            }
            ar.Bytes(p.points, static_cast<size_t>(p.count) * sizeof p.points[0]);
            ar.Pod(p.next), ar.Pod(p.header), ar.Pod(p.depth), ar.Pod(p.luma), ar.Pod(p.window), ar.Pod(p.detail), ar.Pod(p.viewport), ar.Pod(p.center);
        }
    }
}

} // namespace mare::model2
