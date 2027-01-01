// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "board_raster.h"

#include <algorithm>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

#ifdef __linux__
#include <sched.h>
#endif

namespace naomicomp {

using namespace ta;

namespace {
    constexpr int kSize = 32, kPixels = kSize * kSize; // (a tile)
    enum : uint32_t { kCullValue = 0x078, kHalfOffset = 0x080, kPerpendicular = 0x084, kShadowScale = 0x074, kRegionBase = 0x02C, kParamCfg = 0x07C, kFogColour = 0x0B0, kFogVertex = 0x0B4, kFogDensity = 0x0B8, kClampMax = 0x0BC, kClampMin = 0x0C0, kFogTable = 0x200 };

    // The chip's numbers, in doubles (which hold a product of two of its mantissas whole).
    // 24 bits from the leading one, cut towards zero: the plane setup's
    double Cut24(double v) {
        return std::bit_cast<double>(std::bit_cast<uint64_t>(v) & ~((1ull << 29) - 1));
    }
    // 8 bits: the mipmap level's numbers
    double Cut8(double v) {
        return std::bit_cast<double>(std::bit_cast<uint64_t>(v) & ~((1ull << 45) - 1));
    }
    double Cut20(double v) {
        return std::bit_cast<double>(std::bit_cast<uint64_t>(v) & ~((1ull << 33) - 1));
    }
    double Cut19(double v) {
        return std::bit_cast<double>(std::bit_cast<uint64_t>(v) & ~((1ull << 34) - 1));
    }
    double Toward16(double v) {
        return std::bit_cast<double>(std::bit_cast<uint64_t>(v) & ~((1ull << 37) - 1));
    }
    int32_t Floor(double v) {
        const int32_t t = static_cast<int32_t>(v);
        return t - (v < t);
    }
    // v < 2^Top(v), v a number other than 0
    int Top(double v) {
        return static_cast<int>((std::bit_cast<uint64_t>(v) >> 52) & 0x7FF) - 1022;
    }
    double Power(int e) {
        return std::bit_cast<double>(static_cast<uint64_t>(std::clamp(e + 1023, 1, 2046)) << 52);
    }
    // What is too large for the chip is infinite, what is too small is nothing
    constexpr double kInfinite = std::numeric_limits<double>::infinity(), kTooLarge = 0x1p128, kSmallest = 0x1p-126;
    double Mul(double a, double b) {
        const double p = Cut24(a * b), size = std::fabs(p);
        if (size >= kSmallest && size < kTooLarge) [[likely]] {
            return p;
        }
        return a == 0 || b == 0 || size < kSmallest ? (std::signbit(a) != std::signbit(b) ? -0.0 : 0.0) : std::copysign(kInfinite, p);
    }
    double Sum(double a, double b) {
        if (a != 0 && b != 0) {
            const int apart = Top(a) - Top(b);
            if (apart >= 25) {
                return a;
            }
            if (apart <= -25) {
                return b;
            }
        }
        const double s = Cut24(a + b), size = std::fabs(s);
        if (size >= kSmallest && size < kTooLarge) [[likely]] {
            return s;
        }
        return size >= kTooLarge ? std::copysign(kInfinite, s) : 0.0; // (an infinity less another: 0)
    }

    // The divider's table: 32768/d for a 16-bit mantissa, as a console's every entry was read
    const std::vector<uint16_t> &Reciprocals() {
        static const std::vector<uint16_t> table = [] {
            static const char kExtra[] =
                "0111111111111111" "1111111110110111" "1111111111111011" "1101100100111111"
                "1110011111110011" "1010111111111011" "1111111011011111" "1111121010111111"
                "1011111111001111" "1111111111011111" "0111010111111100" "1111111111001101"
                "0111111111111111" "1112101111101001" "0111111111100111" "0001111111001111"
                "1111111111111011" "0111101110011112" "1000111100111111" "1122100011111111"
                "0110010110100011" "1101000111110111" "1011111111010001" "1111111121110001"
                "0111111111011111" "1111110111111111" "1111121100111010" "0110100111111111"
                "1011101101111111" "1111101110101111" "1011111100110011" "1111111111111110";
            auto t = [](uint32_t i) { return static_cast<uint32_t>(((1ull << 32) + 64 * (512 + i) - 1) / (64 * (512 + i))); };
            std::vector<uint16_t> r(32768);
            for (uint32_t d = 0; d < 32768; d++) {
                const uint32_t i = d >> 6, n = t(i) - t(i + 1) + static_cast<uint32_t>(kExtra[i] - '0');
                r[d] = static_cast<uint16_t>((64 * t(i) - 1 - n * (d & 63)) >> 7);
            }
            return r;
        }();
        return table;
    }

    // A plane's value at a pixel as the chip keeps it: 16 bits of it from the leading one, cut towards minus infinity,
    // and the power of two it is under
    struct Value {
        uint32_t mantissa; // (32768 to 65535; 0 for zero)
        int top;
        bool negative;
    };
    inline Value Kept(int32_t units, int unit) {
        if (units > 0) {
            const int bits = 32 - std::countl_zero(static_cast<uint32_t>(units));
            return {bits > 16 ? static_cast<uint32_t>(units) >> (bits - 16) : static_cast<uint32_t>(units) << (16 - bits), unit + bits, false};
        }
        if (units == 0) {
            return {0, -127, false};
        }
        if (units == -1) {
            return {32768, -142, true}; // (no leading bit to find: the smallest number)
        }
        const uint32_t size = static_cast<uint32_t>(-units);
        int bits = 32 - std::countl_zero(size);
        uint32_t mantissa = bits > 16 ? (size + (1u << (bits - 16)) - 1) >> (bits - 16) : size << (16 - bits);
        if (mantissa == 65536) {
            mantissa = 32768;
            bits++;
        }
        return {mantissa, unit + bits, true};
    }

    // (a coordinate far off: only its sign and its low 26 bits are ever looked at)
    int32_t Far(uint32_t q, int up) {
        const uint64_t whole = up < 40 ? static_cast<uint64_t>(q) << up : uint64_t{q != 0} << 40;
        return whole < (1u << 30) ? static_cast<int32_t>(whole) : static_cast<int32_t>((1u << 30) + (whole & ((1u << 26) - 1)));
    }
    // One over a pixel's 1/w, then each of its values over it
    struct Over {
        uint32_t reciprocal;
        int top;
        Over() = default;
        template <class Run>
        Over(const Run &w, int n) {
            static const uint16_t *const table = Reciprocals().data();
            const Value v = Kept(w.start + n * w.step, w.unit);
            uint32_t m = v.mantissa & 32767;
            if (v.negative) {
                m = v.top == -142 ? 32767 : (32768 - m) & 32767;
            }
            reciprocal = table[m];
            top = v.top == -142 ? -127 : v.top;
        }
        // The value over it, times 2^scale, cut towards minus infinity
        template <class Run>
        int32_t operator()(const Run &f, int n, int scale) const {
            const Value v = Kept(f.start + n * f.step, f.unit);
            const uint32_t product = v.mantissa * reciprocal;
            // (the product is cut to 17 bits first, then to whole numbers)
            const int shift = 16 - scale - v.top + top;
            if (!v.negative) {
                const uint32_t q = product >> 15;
                return shift >= 0 ? static_cast<int32_t>(shift < 32 ? q >> shift : 0) : Far(q, -shift);
            }
            const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(product) + 32767) >> 15);
            if (shift >= 0) {
                return shift < 31 ? -static_cast<int32_t>((q + (1u << shift) - 1) >> shift) : -1;
            }
            return -Far(q, -shift);
        }
    };

    // How many bits a number has, in a way that compilers do for several at once
    inline uint32_t Bits(uint32_t v) {
#if defined(__aarch64__)
        return 32 - static_cast<uint32_t>(std::countl_zero(v));
#else
        // (a float's exponent; every other bit out first, so that nothing rounds up)
        const uint32_t exponent = std::bit_cast<uint32_t>(static_cast<float>(static_cast<int32_t>(v & ~(v >> 1)))) >> 23;
        return exponent > 126 ? exponent - 126 : 0;
#endif
    }

    // The same for a run's pixels together
    struct Overs {
        uint32_t reciprocal[32], mantissa[32];
        int32_t top[32];
        bool same, plain; // (one 1/w for all of them; every one above zero)
        template <class Run>
        Overs(const Run &w, int count) : same(w.step == 0) {
            const int32_t last = w.start + (count - 1) * w.step;
            plain = w.start > 0 && last > 0;
            if (same) {
                const Over over(w, 0);
                std::fill(reciprocal, reciprocal + count, over.reciprocal);
                std::fill(top, top + count, over.top);
                std::fill(mantissa, mantissa + count, Kept(w.start, w.unit).mantissa);
                return;
            }
            if (!plain) {
                for (int i = 0; i < count; i++) {
                    const Over over(w, i);
                    reciprocal[i] = over.reciprocal, top[i] = over.top;
                }
                return;
            }
            const int32_t start = w.start, step = w.step, unit = w.unit;
            for (int i = 0; i < count; i++) {
                const uint32_t k = static_cast<uint32_t>(start + i * step), bits = Bits(k);
                mantissa[i] = (k << (32 - bits)) >> 16;
                top[i] = unit + static_cast<int32_t>(bits);
            }
            const uint16_t *const table = Reciprocals().data();
            for (int i = 0; i < count; i++) {
                reciprocal[i] = table[mantissa[i] & 32767];
            }
        }
        Over At(int i) const {
            Over over;
            over.reciprocal = reciprocal[i], over.top = top[i];
            return over;
        }
        // Over::operator() for each
        template <class Run>
        void operator()(const Run &f, int count, int scale, int32_t *out) const {
            if (same && f.step == 0) {
                std::fill(out, out + count, At(0)(f, 0, scale));
                return;
            }
            const int32_t start = f.start, step = f.step, from = 16 - scale - f.unit;
            int32_t odd = !plain; // (what the short way is not for: a value of -1 step, a coordinate far off)
            for (int i = 0; i < count; i++) {
                const int32_t k = start + i * step;
                const uint32_t below = static_cast<uint32_t>(k >> 31), size = (static_cast<uint32_t>(k) ^ below) - below, bits = Bits(size);
                const uint32_t drop = bits > 16 ? bits - 16 : 0, lift = bits > 16 ? 0 : 16 - bits;
                const uint32_t mantissa = ((size + (below & ((1u << drop) - 1))) >> drop) << lift;
                const uint32_t q = (mantissa * reciprocal[i] + (below & 32767)) >> 15;
                const int32_t shift = from - static_cast<int32_t>(bits) + top[i];
                const uint32_t right = static_cast<uint32_t>(std::clamp(shift, 0, 31)), left = static_cast<uint32_t>(std::clamp(-shift, 0, 12));
                const uint32_t whole = ((q + (below & ((1u << right) - 1))) >> right) << left;
                out[i] = static_cast<int32_t>((whole ^ below) - below);
                odd |= (k == -1) | (shift < -12);
            }
            if (odd) [[unlikely]] {
                for (int i = 0; i < count; i++) {
                    out[i] = At(i)(f, i, scale);
                }
            }
        }
    };

    // A colour's four planes over a run, over 1/w, to the nearest of 256. `flat`: the channels that are one value all over
    template <class Run>
    void Whole(const Overs &over, const Run *f, int count, unsigned flat, uint32_t value, uint32_t *out) {
        uint32_t known = 0;
        for (int c = 0; c < 4; c++) {
            if (flat & (1u << c)) {
                known |= value & (0xFF000000u >> (8 * c));
            }
        }
        std::fill(out, out + count, known);
        for (int c = 0; c < 4; c++) {
            if (!(flat & (1u << c))) {
                int32_t v[32];
                over(f[c], count, 9, v);
                const int shift = 24 - 8 * c;
                for (int i = 0; i < count; i++) {
                    out[i] |= static_cast<uint32_t>(std::clamp((v[i] + 1) >> 1, 0, 255)) << shift;
                }
            }
        }
    }

    uint32_t Channel(uint32_t c, unsigned shift) {
        return (c >> shift) & 0xFF;
    }
    // Two channels at a time, 16 bits each: every channel times f (at most 256), the product cut by `down`
    constexpr uint32_t kTwo = 0x00FF00FF;
    uint32_t Times(uint32_t c, uint32_t f) {
        return ((((c >> 8) & kTwo) * f) & ~kTwo) | ((((c & kTwo) * f) >> 8) & kTwo);
    }
    // Every channel added, 255 at most
    uint32_t Added(uint32_t a, uint32_t b) {
        auto half = [](uint32_t sum) {
            const uint32_t over = sum & 0x01000100;
            return (sum | (over - (over >> 8))) & kTwo;
        };
        return half((a & kTwo) + (b & kTwo)) | half(((a >> 8) & kTwo) + ((b >> 8) & kTwo)) << 8;
    }
    // Between two texels, f 32nds of the way
    uint32_t Between(uint32_t a, uint32_t b, uint32_t f) {
        const uint32_t low = ((a & kTwo) * (32 - f) + (b & kTwo) * f) >> 5 & kTwo;
        const uint32_t high = (((a >> 8) & kTwo) * (32 - f) + ((b >> 8) & kTwo) * f) >> 5 & kTwo;
        return low | high << 8;
    }
    uint32_t Up(uint32_t v) { // (255 counts as 256)
        return v + (v == 255);
    }
    // A texel's colour times another, each product cut by itself (255 times 255 is 254)
    uint32_t Modulated(uint32_t c, uint32_t by) {
        return ((Channel(c, 16) * Channel(by, 16)) & 0xFF00) << 8 | ((Channel(c, 8) * Channel(by, 8)) & 0xFF00) | (Channel(c, 0) * Channel(by, 0)) >> 8;
    }
    uint32_t Byte(const Colour &c) {
        auto b = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return b(c.a) << 24 | b(c.r) << 16 | b(c.g) << 8 | b(c.b);
    }
} // namespace

bool BoardRaster::WhollyOutside(const Triangle &t, const Vertex *fourth, int columns, int rows) const {
    double lowX = t.v[0].x, highX = lowX, lowY = t.v[0].y, highY = lowY;
    bool finite = true;
    auto corner = [&](const Vertex &v) {
        finite &= std::isfinite(v.x) && std::isfinite(v.y);
        lowX = std::min<double>(lowX, v.x), highX = std::max<double>(highX, v.x);
        lowY = std::min<double>(lowY, v.y), highY = std::max<double>(highY, v.y);
    };
    corner(t.v[0]), corner(t.v[1]), corner(t.v[2]);
    if (fourth) {
        corner(*fourth);
    }
    if (!finite) {
        return true; // (Setup gives those up too)
    }
    const double from = m_firstTile * 32, to = from + columns * 32, bottom = rows * 32;
    auto empty = [](double low, double high, double first, double last) {
        return std::clamp(std::floor(low), first, last) >= std::clamp(std::floor(high) + 1, first, last);
    };
    return empty(lowX, highX, from, to) || empty(lowY, highY, 0, bottom);
}

// A corner's part of the chip's sums: the determinant's, and the 1/w plane's three
struct BoardRaster::Corners {
    double e[3], za[3], zb[3], zc[3];
    double determinant;
    explicit Corners(const Vertex *const *v) {
        for (int k = 0; k < 3; k++) {
            const Vertex &j = *v[(k + 1) % 3], &l = *v[(k + 2) % 3];
            e[k] = Sum(Mul(j.x, l.y), -Mul(l.x, j.y));
        }
        determinant = Sum(Sum(e[0], e[1]), e[2]);
    }
    void Depths(const Vertex *const *v) {
        for (int k = 0; k < 3; k++) {
            const Vertex &j = *v[(k + 1) % 3], &l = *v[(k + 2) % 3];
            za[k] = Mul(v[k]->z, Sum(j.y, -static_cast<double>(l.y)));
            zb[k] = Mul(v[k]->z, Sum(l.x, -static_cast<double>(j.x)));
            zc[k] = Mul(v[k]->z, e[k]);
        }
    }
};

// (what most of them need first: whether it is in the picture at all, and which way it faces. A record is large, and written
// only for one that is kept)
bool BoardRaster::Setup(const Triangle &t, const Vertex *fourth, const Params &p, Prim &out, Outside outside) const {
    const Vertex *v[4] = {&t.v[0], &t.v[1], &t.v[2], fourth};
    const unsigned corners = fourth ? 4 : 3;
    double lowX = v[0]->x, highX = lowX, lowY = v[0]->y, highY = lowY;
    bool finite = true;
    for (unsigned i = 0; i < corners; i++) {
        finite &= std::isfinite(v[i]->x) && std::isfinite(v[i]->y);
        lowX = std::min<double>(lowX, v[i]->x), highX = std::max<double>(highX, v[i]->x);
        lowY = std::min<double>(lowY, v[i]->y), highY = std::max<double>(highY, v[i]->y);
    }
    const bool counts = outside == Outside::LeftOnceCulled;
    if (!finite) {
        if (counts) {
            out.culled = false;
        }
        return false;
    }
    auto limit = [](double f, int lo, int hi) { return static_cast<int>(std::clamp(f, static_cast<double>(lo), static_cast<double>(hi))); };
    const int from = m_firstTile * 32, to = from + m_columns * 32;
    const int x0 = limit(std::floor(lowX), from, to), x1 = limit(std::floor(highX) + 1, from, to);
    const int y0 = limit(std::floor(lowY), 0, m_rows * 32), y1 = limit(std::floor(highY) + 1, 0, m_rows * 32);
    const bool empty = x0 >= x1 || y0 >= y1;
    if (empty && outside == Outside::Left) {
        return false;
    }
    Corners sums(v);
    double determinant = sums.determinant;
    const unsigned cull = (p.isp >> 27) & 3;
    const uint32_t least = m_cull & 0x7FFFFFFF;
    const bool culled = cull && (least >= 0x7F800000 || std::fabs(determinant) <= F(least) || (cull == 2 && determinant < 0) || (cull == 3 && determinant > 0));
    if ((culled || empty) && outside != Outside::Worked && !(culled && counts)) {
        if (counts) {
            out.culled = false;
        }
        return false;
    }
    static_cast<Place &>(out) = Place{};
    out.ink = Prim::kNone;
    out.corners = corners;
    out.params = &p;
    out.x0 = x0, out.x1 = x1, out.y0 = y0, out.y1 = y1;
    out.culled = culled;
    if (culled) {
        return false;
    }
    out.rowFirst = limit(std::floor(lowY), -(1 << 20), 1 << 20), out.rowLast = limit(std::floor(highY + 0.5), -(1 << 20), 1 << 20);
    for (unsigned i = 0; i < corners; i++) {
        const Vertex &a = *v[i], &b = *v[(i + 1) % corners];
        out.edge[i] = {Sum(a.x, -static_cast<double>(b.x)), Sum(a.y, -static_cast<double>(b.y)), Sum(Mul(b.x, a.y), -Mul(a.x, b.y))};
    }
    out.turned = determinant >= 0;
    if (const uint32_t flat = m_perpendicular & 0x7FFFFFFF; flat && (flat >= 0x7F800000 || std::fabs(determinant) <= F(flat))) {
        determinant = 0; // (as good as seen from its edge: flat)
    }
    if (determinant != 0) {
        sums.Depths(v);
        out.za = Sum(Sum(sums.za[0], sums.za[1]), sums.za[2]), out.zb = Sum(Sum(sums.zb[0], sums.zb[1]), sums.zb[2]);
        out.zc = Sum(Sum(sums.zc[0], sums.zc[2]), sums.zc[1]);
        out.zInverse = std::fabs(determinant) < 0x1p126 ? Cut24(1 / determinant) : std::copysign(0.0, determinant);
    } else {
        out.za = out.zb = 0, out.zc = Mul(Sum(Sum(v[0]->z, v[1]->z), v[2]->z), 0xAAAAAB * Power(-25)), out.zInverse = 1;
    }
    return true;
}

void BoardRaster::Paint(const Triangle &t, const Vertex *fourth, Prim &out) const {
    static_cast<Colours &>(out) = Colours{};
    const Params &p = *out.params;
    const Vertex *v[4] = {&t.v[0], &t.v[1], &t.v[2], fourth};
    const double x0 = v[0]->x, y0 = v[0]->y;
    const double dx1 = v[1]->x - x0, dy1 = v[1]->y - y0, dx2 = v[2]->x - x0, dy2 = v[2]->y - y0;
    const double area = dx1 * dy2 - dx2 * dy1;
    double lowX = x0, highX = x0, lowY = y0, highY = y0;
    for (unsigned i = 0; i < out.corners; i++) {
        lowX = std::min<double>(lowX, v[i]->x), highX = std::max<double>(highX, v[i]->x);
        lowY = std::min<double>(lowY, v[i]->y), highY = std::max<double>(highY, v[i]->y);
    }
    if (area != 0) {
        const double d1 = static_cast<double>(v[1]->z) - v[0]->z, d2 = static_cast<double>(v[2]->z) - v[0]->z;
        out.depth.a = (d1 * dy2 - d2 * dy1) / area;
        out.depth.b = (d2 * dx1 - d1 * dx2) / area;
    }
    out.depth.c = v[0]->z - out.depth.a * x0 - out.depth.b * y0;

    // The planes the colours come from: in the chip's own 24-bit steps, kept in 16
    Corners corner(v);
    corner.Depths(v);
    const double(&za)[3] = corner.za, (&zb)[3] = corner.zb, (&zc)[3] = corner.zc;
    double determinant = corner.determinant;
    const double whole24 = determinant;
    if (const uint32_t least = m_perpendicular & 0x7FFFFFFF; least && (least >= 0x7F800000 || std::fabs(determinant) <= F(least))) {
        determinant = 0; // (Setup's)
    }
    const double inverse = out.zInverse, mean = out.zc; // (the mean: with no determinant)
    if (determinant != 0) {
        out.w = {Toward16(Mul(out.za, inverse)), Toward16(Mul(out.zb, inverse)), Toward16(Mul(out.zc, inverse))};
    } else {
        out.w = {0, 0, Toward16(mean)};
    }
    auto plane = [&](double f0, double f1, double f2) {
        if (determinant == 0) {
            return Plane{0, 0, Toward16(Mul(f2, mean))};
        }
        auto over = [&](const double *z) { return Toward16(Mul(Sum(Sum(Mul(f0, z[0]), Mul(f1, z[1])), Mul(f2, z[2])), inverse)); };
        return Plane{over(za), over(zb), over(zc)};
    };
    if (p.texture) {
        auto load = [](float f) { return std::fabs(f) < std::numeric_limits<float>::min() ? std::copysign(0.0f, f) : f; };
        out.u = plane(load(v[0]->u), load(v[1]->u), load(v[2]->u));
        out.v = plane(load(v[0]->v), load(v[1]->v), load(v[2]->v));
    }
    // (whether the planes' short numbers are still good for a colour: not a sliver's, nor one far off)
    const double farX = std::max(std::fabs(lowX), std::fabs(highX)), farY = std::max(std::fabs(lowY), std::fabs(highY));
    const bool large = std::fabs(area) > 256 && farX < 2048 && farY < 2048 && std::fabs(area) * 2048 > farX * farY &&
                       std::fabs(out.w.a) * 1024 + std::fabs(out.w.b) * 512 + std::fabs(out.w.c) < 16.0 * std::min({v[0]->z, v[1]->z, v[2]->z});
    out.flatBase = Byte(v[2]->base);
    out.flatOffset = Byte(v[2]->offset);
    out.levelScale = 0;
    if (p.texture && (p.tcw >> 31) && p.tex.twiddled) {
        // How far the texture moves a pixel right and a pixel down, the larger of the two squared; one over 1/w to the
        // fourth goes with it at each pixel
        struct Sums {
            double a, b, c;
        };
        auto sums = [&](double f0, double f1, double f2) {
            return Sums{Sum(Sum(Mul(f0, za[0]), Mul(f1, za[1])), Mul(f2, za[2])), Sum(Sum(Mul(f0, zb[0]), Mul(f1, zb[1])), Mul(f2, zb[2])),
                        Sum(Sum(Mul(f0, zc[0]), Mul(f1, zc[1])), Mul(f2, zc[2]))};
        };
        const Sums w{Sum(Sum(za[0], za[1]), za[2]), Sum(Sum(zb[0], zb[1]), zb[2]), Sum(Sum(zc[0], zc[2]), zc[1])};
        const Sums u = sums(v[0]->u, v[1]->u, v[2]->u), vs = sums(v[0]->v, v[1]->v, v[2]->v);
        // (where the planes are taken: at the screen's corner, or the polygon's first one)
        auto taken = [&](const Sums &s) { return (p.isp & (1u << 20)) ? Cut24(Cut24(Mul(s.a, v[0]->x) + Mul(s.b, v[0]->y)) + s.c) : s.c; };
        const double sw = taken(w);
        // (the inverse here has no limit but the numbers' own: a huge polygon's square is nothing, and so is the level)
        const double one = whole24 != 0 && std::isfinite(whole24) ? Cut24(1 / whole24) : 0, over = std::fabs(one) < kSmallest ? 0 : Mul(one, one);
        auto apart = [&](double a, double b, double c, double d) {
            const double p = Mul(a, b), q = Mul(c, d);
            if (!std::isfinite(p) || !std::isfinite(q)) {
                return !std::isfinite(p) && !std::isfinite(q) && std::signbit(p) == std::signbit(q) ? 0.0 : kInfinite;
            }
            const double n = std::fabs(Cut24(p - q));
            return n * over < kSmallest ? 0 : n * over >= kTooLarge ? kInfinite : n;
        };
        auto across = [&](const Sums &s) { return apart(taken(s), w.a, s.a, sw); };
        auto down = [&](const Sums &s) { return apart(s.b, sw, taken(s), w.b); };
        auto length = [](double a, double b) {
            const double high = std::max(a, b), low = std::min(a, b);
            return low == 0 || !std::isfinite(high) ? high : Sum(Sum(high, low), -Mul(low, 0x95F612 * Power(-24)));
        };
        const double best = Mul(std::max(length(across(u), across(vs)), length(down(u), down(vs))), over), size = p.tex.width;
        const unsigned bias = (p.tsp >> 8) & 15;
        out.levelScale = whole24 == 0 ? Cut8(0xFFFFFF * Power(-23) * (bias ? bias : 4) * (size / 4)) : !std::isfinite(best) ? Power(-128) * size
                         : best == 0 ? Power(-127) * size : Cut8(best * (bias ? bias : 4) * (size / 4));
        out.lastLevel = whole24 == 0;
    }
    {
        // (a flat polygon's colour goes through the same planes, the third corner's at all three)
        uint32_t b[3], o[3];
        for (int i = 0; i < 3; i++) {
            const Vertex &from = *v[p.gouraud ? i : 2];
            b[i] = Byte(from.base), o[i] = Byte(from.offset);
        }
        const bool same = large && b[0] == b[2] && b[1] == b[2] && (!p.offset || (o[0] == o[2] && o[1] == o[2]));
        for (int c = 0; c < 4 && (!same || !whole); c++) {
            auto value = [&](const uint32_t *from, int i) { return Channel(from[i], 24 - 8 * c) / 256.0; };
            out.base[c] = plane(value(b, 0), value(b, 1), value(b, 2));
            if (p.offset) {
                out.offset[c] = plane(value(o, 0), value(o, 1), value(o, 2));
            }
        }
    }
    out.flatChannels = out.flatOffsets = 0;
    for (unsigned c = 0; c < 4 && large; c++) {
        const unsigned shift = 24 - 8 * c;
        auto same = [&](Colour Vertex::*of) { return !p.gouraud || (Channel(Byte(v[0]->*of), shift) == Channel(Byte(v[2]->*of), shift) && Channel(Byte(v[1]->*of), shift) == Channel(Byte(v[2]->*of), shift)); };
        out.flatChannels |= same(&Vertex::base) ? 1u << c : 0, out.flatOffsets |= same(&Vertex::offset) ? 1u << c : 0;
    }
    // (one colour at all the corners is that colour at every pixel, but for slivers: there the planes' 24-bit sums lose
    // enough for it to come out a step off, on a console too)
    out.flatColour = large && (!p.gouraud || (Byte(v[0]->base) == out.flatBase && Byte(v[1]->base) == out.flatBase &&
                                    (!p.offset || (Byte(v[0]->offset) == out.flatOffset && Byte(v[1]->offset) == out.flatOffset))));
}

__attribute__((noinline)) void BoardRaster::MakeInk(Prim &p) const {
    uint8_t none = Prim::kNone;
    if (!__atomic_compare_exchange_n(&p.ink, &none, Prim::kBegun, false, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) {
        // (another tile's thread is at it: less than a microsecond's work)
        while (__atomic_load_n(&p.ink, __ATOMIC_ACQUIRE) != Prim::kMade) {
            std::this_thread::yield();
        }
        return;
    }
    std::fenv_t own;
    std::fegetenv(&own);
    std::fesetenv(&m_rounding);
    if (p.dark) {
        auto dark = [scale = m_shadowScale](ta::Colour &c) {
            const uint32_t b = Byte(c);
            c = Unpack((b & 0xFF000000u) | ((Channel(b, 16) * scale) & 0xFF00) << 8 | ((Channel(b, 8) * scale) & 0xFF00) | (Channel(b, 0) * scale) >> 8);
        };
        Triangle other = *p.from;
        for (Vertex &v : other.v) {
            dark(v.base), dark(v.offset);
        }
        Paint(other, p.fourth, p);
    } else {
        Paint(*p.from, p.fourth, p);
    }
    std::fesetenv(&own);
    __atomic_store_n(&p.ink, Prim::kMade, __ATOMIC_RELEASE);
}

// What the chip works out for a polygon in a tile. Its numbers are short, so an edge is not where the corners put it but
// up to a fraction of a pixel away, its own way in each tile. False: not in the tile at all
bool BoardRaster::Start(const Prim &p, int left, int top, Cover &out) const {
    // (a polygon whose top is in the tile's last line starts a line early there)
    const int first = p.rowFirst - top;
    out.y0 = std::max(first - (first == 31), 0), out.y1 = std::min(p.rowLast - top + 1, kSize);
    if (out.y0 >= out.y1) {
        return false;
    }
    const double x0 = left + m_half, y0 = top + m_half;
    out.edges = 0;
    for (unsigned i = 0; i < p.corners; i++) {
        const Prim::Edge &e = p.edge[i];
        double start = Sum(Sum(Mul(e.across, y0), -Mul(e.down, x0)), e.through), right = -e.down, down = e.across;
        if (p.turned) {
            start = -start, right = -right, down = -down;
        }
        constexpr int kNone = -1022;
        const int steps = std::max(right != 0 ? Top(right) : kNone, down != 0 ? Top(down) : kNone), at = start != 0 ? Top(start) : kNone;
        if (steps == kNone) {
            if (start < 0) {
                return false;
            }
            continue; // (two corners in one place: no edge)
        }
        const int whole = std::max(steps + 6, at + 1), unit = steps - 21;
        if (whole - unit > 56) { // (so far off that the tile is all on one side)
            if (start < 0) {
                return false;
            }
            continue;
        }
        const double per = Power(-unit);
        auto toward = [&](double v) { return static_cast<int64_t>(Cut20(v) * per); };
        const double s = Cut20(start) * per, floor = std::floor(s);
        Cover::Edge &o = out.edge[out.edges];
        o = {2 * static_cast<int64_t>(floor) + (floor != s), 2 * toward(right), 2 * toward(down), int64_t{2} << (whole - 21 - unit)};
        // (the edge is nowhere near the tile: nothing to ask at its pixels)
        const int64_t least = o.start + 31 * std::min<int64_t>(o.right, 0) + 31 * std::min<int64_t>(o.down, 0);
        const int64_t most = o.start + 31 * std::max<int64_t>(o.right, 0) + 31 * std::max<int64_t>(o.down, 0);
        if (most < -o.zero) {
            return false;
        }
        out.edges += least <= o.zero;
    }
    // The depth: as the edges, a start and two steps
    const double start = Mul(Sum(Sum(Mul(p.za, x0), Mul(p.zb, y0)), p.zc), p.zInverse), a = Mul(p.za, p.zInverse), b = Mul(p.zb, p.zInverse);
    out.flat = a == 0 && b == 0;
    if (out.flat) {
        out.value = static_cast<float>(Cut19(start));
        return true;
    }
    const int pair = std::max(a != 0 ? Top(a) : -1022, b != 0 ? Top(b) : -1022);
    auto below = [](double v, int e) { return std::trunc(v * Power(-e)) * Power(e); };
    const double kept = below(Cut20(start), pair - 21);
    const int unit = (kept != 0 ? Top(start) : pair + 5) - 26;
    auto step = [&](double v) { return static_cast<int64_t>(below(Cut20(v), pair - 21) * Power(-unit)); };
    if (pair - unit > 50) { // (slopes past all reason beside the start)
        out.flat = true;
        out.value = static_cast<float>(Cut19(start));
        return true;
    }
    out.depth = 2 * static_cast<int64_t>(kept * Power(-unit)), out.right = step(a), out.down = step(b);
    out.unit = Power(unit - 1);
    const int block = std::max(pair + 5, unit + 26);
    out.negative = block - 16 - unit + 1;
    out.below = Power(block - 16);
    if (out.right == 0 && out.down == 0) {
        out.flat = true;
        out.value = Steps(out, out.depth);
    }
    return true;
}

inline float BoardRaster::Steps(const Cover &c, int64_t t) {
    return t >= 0 ? static_cast<float>(Cut19(static_cast<double>(t) * c.unit)) : static_cast<float>(static_cast<double>(t >> c.negative) * c.below);
}

inline float BoardRaster::Cover::Depth(int x, int y) const {
    return flat ? value : Steps(*this, depth + 2 * (x * right + y * down));
}

// `count` pixels of a line
inline void BoardRaster::Cover::Depths(int x, int y, int count, float *out) const {
    if (flat) {
        std::fill(out, out + count, value);
        return;
    }
    const int64_t from = depth + 2 * (x * right + y * down), step = 2 * right;
    if (from >= 0 && from + (count - 1) * step >= 0) {
        for (int i = 0; i < count; i++) {
            out[i] = static_cast<float>(Cut19(static_cast<double>(from + i * step) * unit));
        }
    } else {
        for (int i = 0; i < count; i++) {
            out[i] = Steps(*this, from + i * step);
        }
    }
}

// The pixels of one of the tile's lines that are inside: from, and to past the last. A value so near zero that the chip
// takes it for zero is inside when the next pixel is not outside; a line that starts at zero goes by the steps alone
inline bool BoardRaster::Cover::Line(int y, int &from, int &to) const {
    from = 0, to = kSize;
    for (unsigned i = 0; i < edges; i++) {
        const Edge &e = edge[i];
        const int64_t r = e.start + e.down * y;
        if (r >= -e.zero && r <= e.zero) {
            if (!((e.right >= -e.zero && e.right <= e.zero) ? e.down > 0 : e.right > 0)) {
                return false;
            }
        } else if (r > 0) {
            if (e.right < 0) {
                // (the last one above zero, or the one before the last that is not below it)
                const int64_t step = -e.right;
                const int64_t above = (r - e.zero - 1) / step + 1;                 // (how many are above)
                const int64_t near = std::min<int64_t>((r + e.zero) / step, kSize - 1); // (how many have a next one not below)
                to = static_cast<int>(std::min<int64_t>(to, std::max(above, near)));
            }
        } else if (e.right <= 0) {
            return false;
        } else {
            from = static_cast<int>(std::max<int64_t>(from, std::min<int64_t>((-e.zero - r + e.right - 1) / e.right, kSize)));
        }
    }
    return from < to;
}

BoardRaster::Run BoardRaster::Begin(const Plane &p, int tileLeft, int tileTop, double x, double y, int point) {
    // (the chip has no zero: a coefficient of 0 is 2^-127)
    auto seen = [](double v) { return v != 0 ? v : std::signbit(v) ? -Power(-127) : Power(-127); };
    const double a = seen(p.a), b = seen(p.b), c = seen(p.c);
    const int grid = std::max({Top(c), Top(a) + Top(std::abs(tileLeft + 16)) - 1, Top(b) + Top(tileTop + 16) - 1}) - 22;
    const double perUnit = Power(-grid);
    auto units = [&](double v) { return static_cast<int32_t>(std::floor(v * perUnit)); };
    auto product = [&](double v, double at) { return at != 0 ? units(v * at) : std::signbit(v) ? -1 : 0; };
    Run r;
    r.unit = grid;
    r.step = units(a);
    r.start = units(c) + product(a, x) + product(b, y);
    if (point >= 0) { // (half a pixel right, half a line down)
        const int half = units(a / 2);
        r.step = 2 * half;
        r.start += (point & 1) * half;
        if (point & 2) {
            r.start += static_cast<int32_t>(std::floor((c + b / 2) * perUnit)) - units(c);
        }
    }
    return r;
}

// What a plane's runs in a tile have in common
void BoardRaster::Ready(const Plane &p, int tileLeft, int tileTop, InTile &out) {
    auto seen = [](double v) { return v != 0 ? v : std::signbit(v) ? -Power(-127) : Power(-127); };
    const double a = seen(p.a), b = seen(p.b), c = seen(p.c);
    out.unit = std::max({Top(c), Top(a) + Top(std::abs(tileLeft + 16)) - 1, Top(b) + Top(tileTop + 16) - 1}) - 22;
    const double per = Power(-out.unit);
    out.across = a * per, out.down = b * per;
    out.step = Floor(out.across), out.start = Floor(c * per);
}

// Begin, from what the tile's other runs of the polygon left
void BoardRaster::Begin(const Prim &p, Planes &planes, int left, int top, int x, int y, Runs &out) const {
    const bool texture = p.params->texture, offset = texture && p.params->offset;
    if (planes.p != &p) {
        planes.p = &p;
        Ready(p.w, left, top, planes.w);
        for (int c = 0; c < 4 && !p.flatColour; c++) {
            if (!(p.flatChannels & (1u << c))) {
                Ready(p.base[c], left, top, planes.base[c]);
            }
            if (offset && !(p.flatOffsets & (1u << c))) {
                Ready(p.offset[c], left, top, planes.offset[c]);
            }
        }
        if (texture) {
            Ready(p.u, left, top, planes.u), Ready(p.v, left, top, planes.v);
        }
    }
    const double atX = x + m_shadeHalf, atY = y + m_shadeHalf;
    auto run = [&](const InTile &f) {
        auto product = [](double v, double at) { return at != 0 ? Floor(v * at) : std::signbit(v) ? -1 : 0; };
        return Run{f.start + product(f.across, atX) + product(f.down, atY), f.step, f.unit};
    };
    out.w = run(planes.w);
    for (int c = 0; c < 4 && !p.flatColour; c++) {
        if (!(p.flatChannels & (1u << c))) {
            out.base[c] = run(planes.base[c]);
        }
        if (offset && !(p.flatOffsets & (1u << c))) {
            out.offset[c] = run(planes.offset[c]);
        }
    }
    if (texture) {
        out.u = run(planes.u), out.v = run(planes.v);
    }
}

void BoardRaster::Begin(const Prim &p, int left, int top, int x, int y, Runs &out, int point) const {
    auto run = [&](const Plane &f) { return Begin(f, left, top, x + m_shadeHalf, y + m_shadeHalf, point); };
    out.w = run(p.w);
    for (int c = 0; c < 4 && !p.flatColour; c++) {
        out.base[c] = run(p.base[c]);
    }
    if (p.params->texture) {
        out.u = run(p.u), out.v = run(p.v);
        if (p.params->offset && !p.flatColour) {
            for (int c = 0; c < 4; c++) {
                out.offset[c] = run(p.offset[c]);
            }
        }
    }
}

// Whether what a texture was read from has changed is told by its pages' counts (Pvr::pageGen)
const BoardRaster::Decoded *BoardRaster::Read(const Scene &scene, const Texture &t, uint32_t start, int level) {
    const Pvr &pvr = scene.pvr;
    const bool palette = t.format == 5 || t.format == 6;
    // (a mipmapped texture: its levels one after another from the 1x1, each square)
    const uint32_t width = std::max(t.width >> std::max(level, 0), 1u), height = level >= 0 ? width : t.height, texels = width * height;
    uint32_t first = 0;
    if (level >= 0) {
        first = 3;
        for (uint32_t size = 1; size < width; size *= 2) {
            first += size * size;
        }
    }
    const uint32_t bits = t.format == 5 ? 4 : t.format == 6 ? 8 : 16;
    const uint32_t bytes = t.vq ? 0x800 + (first + texels) * bits / 64 + 1 : ((t.twiddled ? first + texels : t.stride * t.height) * bits + 7) / 8;
    const uint32_t end = std::min<uint32_t>(start + bytes, Pvr::kVramSize);
    uint64_t pages = 1;
    for (uint32_t p = start >> 12; p <= (end - 1) >> 12 && p < pvr.pageGen.size(); p++) {
        pages = pages * 0x100000001B3ull + pvr.pageGen[p];
    }
    uint64_t key = (start + 1) * 0xD6E8FEB86659FD93ull;
    for (const uint64_t part : {uint64_t{first}, uint64_t{t.format} | (t.vq ? 8u : 0u) | (t.twiddled ? 16u : 0u), uint64_t{width}, uint64_t{height}, uint64_t{t.stride}}) {
        key = (key ^ part) * 0x9E3779B97F4A7C15ull;
        key ^= key >> 29;
    }
    std::unique_ptr<Decoded> &d = m_textures[key];
    if (!d) {
        d = std::make_unique<Decoded>();
    }
    if (d->pages == pages) {
        d->lastUsed = m_frame;
        return d.get();
    }
    d->pages = pages;
    d->lastUsed = m_frame;
    if (palette) {
        d->numbers.resize(texels);
    } else {
        d->colours.resize(texels);
    }
    if (!t.twiddled) {
        for (uint32_t y = 0, i = 0; y < height; y++) {
            for (uint32_t x = 0; x < width; x++, i++) {
                d->colours[i] = scene.Texel(t, x, y);
            }
        }
        return d.get();
    }
    // (twiddled: a texel's place is its column's bits and its row's put together)
    std::vector<uint32_t> columns(width);
    for (uint32_t x = 0; x < width; x++) {
        columns[x] = Twiddle(x, 0, width, height);
    }
    for (uint32_t y = 0, i = 0; y < height; y++) {
        const uint32_t row = first + Twiddle(0, y, width, height);
        for (uint32_t x = 0; x < width; x++, i++) {
            const uint32_t at = row + columns[x], kept = scene.Kept(t, start, at);
            if (palette) {
                d->numbers[i] = static_cast<uint16_t>(kept);
            } else if (t.format == 3 && width > 1) {
                d->colours[i] = Scene::FromYuv(static_cast<int>(kept >> 8), static_cast<int>(scene.Kept(t, start, at & ~2u) & 0xFF), static_cast<int>(scene.Kept(t, start, at | 2) & 0xFF));
            } else {
                d->colours[i] = Scene::Convert(t.format == 3 ? 1 : t.format, static_cast<uint16_t>(kept), 0, x);
            }
        }
    }
    return d.get();
}

void BoardRaster::Shade(const Prim &p, const Runs &runs, int count, uint32_t *out, bool fine) const {
    const Params &q = *p.params;
    auto reg = [&](uint32_t r) { return m_regs[r >> 2]; };
    const Overs over(runs.w, count);
    uint32_t base[kSize], offset[kSize], fade[kSize];
    const uint32_t opaque = (q.tsp & (1u << 20)) ? 0 : 0xFF000000u;
    Whole(over, runs.base, count, p.flatColour ? 15 : p.flatChannels | (opaque ? 1 : 0), p.flatBase | opaque, base);
    const unsigned filter = (q.tsp >> 13) & 3;
    const bool mipmapped = q.texture && (q.tcw >> 31);
    if (!q.texture) {
        std::copy(base, base + count, out);
    } else {
        const Texture &t = q.tex;
        const bool bilinear = filter == 1 || (filter >= 2 && mipmapped);
        const int half = bilinear && (reg(kHalfOffset) & 4) ? -128 : 0;
        const int wide = std::countr_zero(t.width), high = std::countr_zero(t.height);
        int32_t u[kSize], v[kSize];
        uint8_t levels[kSize] = {};
        bool oneLevel = true; // (the whole run is from one level)
        if (p.levelScale == 0) {
            over(runs.u, count, 8 + wide, u);
            over(runs.v, count, 8 + high, v);
            for (int i = 0; i < count; i++) {
                u[i] += half, v[i] += half;
            }
        } else {
            const int declared = 3 + static_cast<int>(q.tsp & 7);
            const double scale = p.levelScale;
            for (int i = 0; i < count; i++) {
                if (i > 0 && over.same) {
                    fade[i] = fade[0], levels[i] = levels[0];
                    continue;
                }
                // (how many texels a pixel goes over, squared: in 8-bit numbers)
                const double one = Cut8(over.reciprocal[i] * Power(-15 - over.top[i])), d = Cut8(scale * Cut8(one * one));
                int level = p.lastLevel ? 99 : Top(d) - 1;
                fade[i] = 0;
                if (level < 0) {
                    level = 0;
                } else {
                    const uint32_t part = static_cast<uint32_t>(std::bit_cast<uint64_t>(d) >> 45) & 127;
                    fade[i] = part == 127 ? 256 : 2 * part;
                }
                if (fine) { // (a supersampled pixel's points: a level finer)
                    if (level == 0) {
                        fade[i] = 0;
                    } else {
                        level--;
                    }
                }
                level = std::min(level + (filter == 3 ? 1 : 0), wide);
                levels[i] = static_cast<uint8_t>(level);
                oneLevel &= level == levels[0];
            }
            over(runs.u, count, 8 + wide, u);
            over(runs.v, count, 8 + (declared < wide ? wide : declared), v);
            const int32_t halfV = declared < wide ? half * (1 << (wide - declared)) : half, taller = declared < wide ? 0 : declared - wide;
            for (int i = 0; i < count; i++) {
                u[i] = (u[i] + half) >> levels[i];
                v[i] = ((v[i] + halfV) >> taller) >> levels[i];
            }
        }
        // The texels: one, or between four by 32nds
        const uint32_t *palette = m_palette + (t.paletteBase & 1023);
        const uint32_t mask = bilinear ? p.strideMask : 0xFFFFFFFFu, ignore = (q.tsp & (1u << 19)) ? 0xFF000000u : 0;
        auto wrap = [](int32_t c, int32_t size, bool clamp, bool flip) {
            if (clamp) {
                return std::clamp(c, 0, size - 1);
            }
            return (flip && (c & size) ? ~c : c) & (size - 1);
        };
        uint32_t texels[kSize];
        if (oneLevel) {
            const int32_t width = static_cast<int32_t>(t.width) >> levels[0], height = p.levelScale != 0 ? width : static_cast<int32_t>(t.height);
            const Decoded &read = *p.texels[levels[0]];
            const uint32_t *const colours = read.numbers.empty() ? read.colours.data() : nullptr;
            const uint16_t *const numbers = read.numbers.data();
            // (each of the two directions by its own rule, so that a loop has one)
            auto places = [count](int32_t *c, int32_t *near, int32_t *beside, int32_t size, bool clamp, bool flip) {
                if (clamp) {
                    for (int i = 0; i < count; i++) {
                        c[i] = std::max(c[i], 0);
                        near[i] = std::min(c[i] >> 8, size - 1), beside[i] = std::min((c[i] >> 8) + 1, size - 1);
                    }
                } else if (flip) {
                    for (int i = 0; i < count; i++) {
                        const int32_t a = c[i] >> 8, b = a + 1;
                        near[i] = ((a & size) ? ~a : a) & (size - 1), beside[i] = ((b & size) ? ~b : b) & (size - 1);
                    }
                } else {
                    for (int i = 0; i < count; i++) {
                        const int32_t a = c[i] >> 8;
                        near[i] = a & (size - 1), beside[i] = (a + 1) & (size - 1);
                    }
                }
            };
            int32_t x0[kSize], x1[kSize], y0[kSize], y1[kSize];
            places(u, x0, x1, width, t.clampU, t.flipU);
            places(v, y0, y1, height, t.clampV, t.flipV);
            auto fetch = [&](const int32_t *x, const int32_t *y, uint32_t *to) {
                if (colours) {
                    for (int i = 0; i < count; i++) {
                        to[i] = colours[y[i] * width + x[i]];
                    }
                } else {
                    for (int i = 0; i < count; i++) {
                        to[i] = palette[numbers[y[i] * width + x[i]]];
                    }
                }
            };
            fetch(x0, y0, texels);
            uint32_t fu[kSize], fv[kSize], anyU = 0, anyV = 0;
            for (int i = 0; i < count; i++) {
                fu[i] = bilinear ? (static_cast<uint32_t>(u[i]) & 255) >> 3 : 0, fv[i] = bilinear ? (static_cast<uint32_t>(v[i]) & 255) >> 3 : 0;
                anyU |= fu[i], anyV |= fv[i];
            }
            if (mask != 0xFFFFFFFFu) {
                for (int i = 0; i < count; i++) {
                    texels[i] &= mask;
                }
            }
            auto between = [&](const uint32_t *from, const int32_t *x, const int32_t *y, uint32_t *to) {
                uint32_t right[kSize];
                fetch(x, y, right);
                for (int i = 0; i < count; i++) {
                    to[i] = Between(from[i], right[i] & mask, fu[i]);
                }
            };
            if (anyU) {
                between(texels, x1, y0, texels);
            }
            if (anyV) {
                uint32_t below[kSize];
                fetch(x0, y1, below);
                for (int i = 0; i < count; i++) {
                    below[i] &= mask;
                }
                if (anyU) {
                    between(below, x1, y1, below);
                }
                for (int i = 0; i < count; i++) {
                    texels[i] = Between(texels[i], below[i], fv[i]);
                }
            }
            for (int i = 0; i < count; i++) {
                texels[i] |= ignore;
            }
        } else {
            for (int i = 0; i < count; i++) {
                const int32_t width = static_cast<int32_t>(t.width) >> levels[i], height = width;
                const int32_t ui = t.clampU ? std::max(u[i], 0) : u[i], vi = t.clampV ? std::max(v[i], 0) : v[i];
                const Decoded &read = *p.texels[levels[i]];
                const int32_t x0 = wrap(ui >> 8, width, t.clampU, t.flipU), y0 = wrap(vi >> 8, height, t.clampV, t.flipV) * width;
                auto texel = [&](int32_t at) { return (read.numbers.empty() ? read.colours[at] : palette[read.numbers[at]]) & mask; };
                uint32_t c = texel(y0 + x0);
                if (bilinear) {
                    const uint32_t fu = (ui & 255) >> 3, fv = (vi & 255) >> 3;
                    if (fu | fv) {
                        const int32_t x1 = wrap((ui >> 8) + 1, width, t.clampU, t.flipU), y1 = wrap((vi >> 8) + 1, height, t.clampV, t.flipV) * width;
                        c = Between(Between(c, texel(y0 + x1), fu), Between(texel(y1 + x0), texel(y1 + x1), fu), fv);
                    }
                }
                texels[i] = c | ignore;
            }
        }
        switch ((q.tsp >> 6) & 3) {
        case 0: std::copy(texels, texels + count, out); break;
        case 1:
            for (int i = 0; i < count; i++) {
                out[i] = (texels[i] & 0xFF000000u) | Modulated(texels[i], base[i]);
            }
            break;
        case 2:
            for (int i = 0; i < count; i++) {
                const uint32_t ta = Up(texels[i] >> 24);
                out[i] = (Added(Times(texels[i], ta), Times(base[i], 256 - ta)) & 0xFFFFFF) | (base[i] & 0xFF000000u);
            }
            break;
        default:
            for (int i = 0; i < count; i++) {
                out[i] = std::min((Up(texels[i] >> 24) * Up(base[i] >> 24)) >> 8, 255u) << 24 | Modulated(texels[i], base[i]);
            }
        }
        if (q.offset) {
            Whole(over, runs.offset, count, p.flatColour ? 15 : p.flatOffsets, p.flatOffset, offset);
            for (int i = 0; i < count; i++) {
                out[i] = Added(out[i], offset[i] & 0xFFFFFF);
            }
        }
    }
    if (q.tsp & (1u << 21)) { // (colour clamp)
        const uint32_t most = reg(kClampMax), least = reg(kClampMin);
        for (int i = 0; i < count; i++) {
            uint32_t c = 0;
            for (unsigned s = 0; s < 32; s += 8) {
                c |= std::max(std::min(Channel(out[i], s), Channel(most, s)), Channel(least, s)) << s;
            }
            out[i] = c;
        }
    }
    const unsigned fog = (q.tsp >> 22) & 3;
    auto fogged = [](uint32_t c, uint32_t towards, uint32_t amount) { // (the two products added, then cut)
        return (c & 0xFF000000u) | ((((c & kTwo) * (256 - amount) + (towards & kTwo) * amount) >> 8) & 0x00FF00FF) |
               ((Channel(c, 8) * (256 - amount) + Channel(towards, 8) * amount) & 0xFF00);
    };
    if (fog == 0 || fog == 3) {
        const uint32_t density = reg(kFogDensity), mantissa = (density >> 8) & 0xFF;
        const int32_t places = static_cast<int8_t>(density & 0xFF) - 24;
        uint32_t index[kSize] = {}, between[kSize] = {}, amount[kSize], any = 0;
        if (over.plain && mantissa) {
            // (the distance, from 1 to 256: its exponent and 4 bits choose the entry, the next 8 how far to the one after)
            for (int i = 0; i < (over.same ? 1 : count); i++) {
                const uint32_t product = mantissa * over.mantissa[i], bits = Bits(product), part = (product << (24 - bits)) & 0x7FFFFF;
                const int32_t e = static_cast<int32_t>(bits) + over.top[i] + places;
                index[i] = e < 0 ? 0 : e > 7 ? 127 : static_cast<uint32_t>(e) << 4 | part >> 19;
                between[i] = e < 0 ? 0 : e > 7 ? 255 : (part >> 11) & 255;
            }
        }
        for (int i = 0; i < count; i++) {
            if (i > 0 && over.same) {
                amount[i] = amount[0];
                continue;
            }
            const uint32_t entry = reg(kFogTable + index[i] * 4);
            amount[i] = ((entry & 0xFF) * between[i] + ((entry >> 8) & 0xFF) * (256 - between[i])) >> 8;
            any |= amount[i];
        }
        const uint32_t towards = reg(kFogColour);
        if (fog == 3) {
            for (int i = 0; i < count; i++) {
                out[i] = amount[i] << 24 | (towards & 0xFFFFFF);
            }
        } else if (any) {
            for (int i = 0; i < count; i++) {
                out[i] = fogged(out[i], towards, amount[i]);
            }
        }
    } else if (fog == 1 && q.offset) {
        for (int i = 0; i < count; i++) {
            out[i] = fogged(out[i], reg(kFogVertex), offset[i] >> 24);
        }
    }
    if (mipmapped && filter >= 2) {
        // (trilinear: this level's part of the two, the game draws the other over it)
        for (int i = 0; i < count; i++) {
            const uint32_t part = p.levelScale != 0 ? fade[i] : 0;
            out[i] = Times(out[i], filter == 2 ? 256 - part : part);
        }
    }
}

// As a GPU works it out: floating point, the filter's weights in 256ths, the result to the nearest 1/255
uint32_t BoardRaster::ShadeFloat(const Scene &scene, const Prim &p, double x, double y) const {
    const Params &q = *p.params;
    const double over = 1 / p.depth.At(x, y);
    auto colour = [&](const Plane *f) {
        auto v = [&](int i) { return static_cast<float>(f[i].At(x, y) * over * 256 / 255); };
        return Colour{v(0), v(1), v(2), v(3)};
    };
    Colour base = q.gouraud ? colour(p.base) : Unpack(p.flatBase);
    if (!(q.tsp & (1u << 20))) {
        base.a = 1;
    }
    Colour out = base;
    if (q.texture) {
        Colour t = scene.Sample(q.tex, static_cast<float>(p.u.At(x, y) * over), static_cast<float>(p.v.At(x, y) * over));
        if (q.tsp & (1u << 19)) {
            t.a = 1;
        }
        switch ((q.tsp >> 6) & 3) {
        case 0: out = t; break;
        case 1: out = {t.a, t.r * base.r, t.g * base.g, t.b * base.b}; break;
        case 2: out = {base.a, t.r * t.a + base.r * (1 - t.a), t.g * t.a + base.g * (1 - t.a), t.b * t.a + base.b * (1 - t.a)}; break;
        default: out = {t.a * base.a, t.r * base.r, t.g * base.g, t.b * base.b}; break;
        }
        if (q.offset) {
            const Colour o = q.gouraud ? colour(p.offset) : Unpack(p.flatOffset);
            out.r += o.r, out.g += o.g, out.b += o.b;
        }
    }
    return Byte(out);
}

uint32_t BoardRaster::Blend(uint32_t src, uint32_t dst, uint32_t tsp) const {
    const unsigned si = (tsp >> 29) & 7, di = (tsp >> 26) & 7;
    const uint32_t sa = src >> 24, da = dst >> 24;
    if (whole && ((si == 1 && di == 0) || (si == 4 && di == 5 && sa == 255))) {
        return src;
    }
    if (whole && si == 4 && di == 5 && sa == 0) {
        return dst;
    }
    if (whole && (si >> 1) != 1 && (di >> 1) != 1) {
        // (a factor that is the same for every channel)
        auto factor = [&](unsigned how) {
            const uint32_t v = Up((how >> 1) == 0 ? 0 : (how >> 1) == 2 ? sa : da);
            return (how & 1) ? 256 - v : v;
        };
        return Added(Times(src, factor(si)), Times(dst, factor(di)));
    }
    uint32_t out = 0;
    for (unsigned s = 0; s < 32; s += 8) {
        const uint32_t a = Channel(src, s), b = Channel(dst, s);
        auto factor = [&](unsigned how, uint32_t other) {
            const uint32_t v = (how >> 1) == 0 ? 0 : (how >> 1) == 1 ? other : (how >> 1) == 2 ? sa : da;
            return (how & 1) ? 256 - Up(v) : Up(v);
        };
        const uint32_t fs = factor(si, b), fd = factor(di, a);
        if (whole) {
            out |= std::min(((a * fs) >> 8) + ((b * fd) >> 8), 255u) << s;
        } else {
            auto f = [&](unsigned how, uint32_t other) {
                const float v = ((how >> 1) == 0 ? 0 : (how >> 1) == 1 ? other : (how >> 1) == 2 ? sa : da) / 255.0f;
                return (how & 1) ? 1 - v : v;
            };
            out |= static_cast<uint32_t>(std::min(a * f(si, b) + b * f(di, a), 255.0f) + 0.5f) << s;
        }
    }
    return out;
}

void BoardRaster::Blend(const uint32_t *src, uint32_t *dst, int count, uint32_t tsp) const {
    const unsigned how = tsp >> 26;
    if (whole && how == (1u << 3 | 0u)) {
        std::copy(src, src + count, dst);
    } else if (whole && how == (4u << 3 | 5u)) {
        for (int i = 0; i < count; i++) {
            const uint32_t alpha = Up(src[i] >> 24);
            dst[i] = Added(Times(src[i], alpha), Times(dst[i], 256 - alpha));
        }
    } else if (whole && how == (4u << 3 | 1u)) {
        for (int i = 0; i < count; i++) {
            dst[i] = Added(Times(src[i], Up(src[i] >> 24)), dst[i]);
        }
    } else {
        for (int i = 0; i < count; i++) {
            dst[i] = Blend(src[i], dst[i], tsp);
        }
    }
}

struct BoardRaster::Work {
    struct Fragment {
        float z;
        uint32_t order;
        const Prim *p;
    };
    Planes planes[16]; // (the last few polygons drawn)
    float depth[kPixels];
    const Prim *seen[kPixels];
    uint8_t volume[kPixels]; // (1: in a modifier volume. 2 and 4: what the volume being looked at has done so far)
    bool valid[kPixels];
    // The tile's colours, and the second buffer: the tile before, which a polygon can be drawn from or into instead
    uint32_t buffers[2][kPixels] = {};
    uint32_t others[2][kPixels] = {}; // (the same over the second background: DrawPart)
    int now = 0;
    const Prim *show[kPixels];
    float against[kPixels];
    uint16_t layer[kPixels], next[kPixels], resolved[kPixels];
    const Prim *resolvedTo[kPixels];
    float resolvedDepth[kPixels];
    std::vector<Fragment> fragments[kPixels];
    std::vector<std::pair<float, uint32_t>> sorted;
    std::vector<Cover> covers;
    bool writtenBefore = false, before = false;
    int lastX = 0, lastY = 0;
};

// The entries from `first` to before `last`: each after the first is drawn onto the one before it
void BoardRaster::Chain(const Scene &scene, size_t first, size_t last, Work &work) {
    if (m_onlyLeft && m_kept[static_cast<size_t>(m_regions[first].row) * m_columns + m_regions[first].column]) {
        return; // (DrawKept's: it has this tile)
    }
    work.writtenBefore = work.before = false;
    // (the chip has the tile before in the second buffer here. Which that is would depend on the thread: nothing instead)
    work.now = 0;
    std::memset(work.buffers, 0, sizeof work.buffers);
    if (m_twice) {
        std::memset(work.others, 0, sizeof work.others);
    }
    for (size_t i = first; i < last; i++) {
        const Region &region = m_regions[i];
        const bool keep = region.control & (1u << 30), write = !(region.control & (1u << 28));
        const bool drawn = Tile(scene, region, work);
        const bool empty = keep && !drawn;
        int x = region.column, y = region.row;
        if (empty && !work.writtenBefore && work.before) { // (nothing new: what was not written out before is now)
            x = work.lastX, y = work.lastY;
        }
        const bool skip = empty && work.writtenBefore;
        if (write && !skip && m_writer[static_cast<size_t>(y) * m_columns + x] <= first) {
            const uint32_t *const out = work.buffers[work.now];
            const int left = (m_firstTile + x) * kSize, top = y * kSize;
            const int x0 = std::max(left, -m_side), x1 = std::min(left + kSize, width - m_side);
            for (int line = 0; line < kSize && x1 > x0; line++) {
                const size_t to = static_cast<size_t>(top + line) * width + (x0 + m_side), bytes = static_cast<size_t>(x1 - x0) * sizeof(uint32_t);
                std::memcpy(&colour[to], &out[line * kSize + (x0 - left)], bytes);
                if (m_twice) {
                    std::memcpy(&other[to], &work.others[work.now][line * kSize + (x0 - left)], bytes);
                }
            }
        }
        if (write) {
            work.now ^= 1;
        }
        work.writtenBefore = write && !skip;
        work.before = true;
        work.lastX = region.column, work.lastY = region.row;
    }
}

// One entry of the region array. False: not a pixel of it was drawn
bool BoardRaster::Tile(const Scene &scene, const Region &region, Work &work) {
    const int left = (m_firstTile + region.column) * kSize, top = region.row * kSize;
    const size_t bin = region.bin;
    float *const depth = work.depth;
    const Prim **const seen = work.seen;
    uint32_t *const out = work.buffers[work.now], *const second = work.buffers[work.now ^ 1];
    uint32_t *const otherOut = work.others[work.now], *const otherSecond = work.others[work.now ^ 1];
    const bool twice = m_twice;
    const bool keepDepth = region.control & (1u << 30);
    bool drawn = false;
    for (Planes &planes : work.planes) {
        planes.p = nullptr;
    }
    if (!keepDepth) {
        std::fill(depth, depth + kPixels, m_backgroundDepth);
        std::fill(seen, seen + kPixels, &m_background);
        std::fill(work.volume, work.volume + kPixels, uint8_t{0});
    }
    const bool nothing = twice && !keepDepth && m_bins[0][bin].empty() && m_bins[2][bin].empty() && m_bins[4][bin].empty();
    std::fill(work.valid, work.valid + kPixels, !keepDepth);

    // Each line's pixels of a primitive in the tile: where the first one is, and how many there are
    Cover cover;
    auto spans = [&](const Cover &c, auto &&line) {
        for (int y = c.y0, from, to; y < c.y1; y++) {
            if (c.Line(y, from, to)) {
                line(y * kSize + from, to - from);
            }
        }
    };
    auto lines = [&](const Prim &p, auto &&line) {
        if (Start(p, left, top, cover)) {
            spans(cover, line);
        }
    };
    auto passes = [](unsigned mode, float z, float old) {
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
    };
    // A run of one primitive's pixels on a line, shaded from its first
    uint32_t shaded[kSize];
    Runs runs;
    auto shade = [&](const Prim &any, int at, int count, bool inside) {
        const Prim &p = Inked(inside && any.inside ? m_inside[any.inside] : any);
        drawn = true;
        if (!whole) {
            for (int i = 0; i < count; i++) {
                shaded[i] = ShadeFloat(scene, p, left + ((at + i) & 31) + m_shadeHalf, top + (at >> 5) + m_shadeHalf);
            }
        } else if (p.params->tsp & (1u << 12)) {
            // (supersampled: four points of the pixel, each with its own everything)
            uint32_t point[4][kSize];
            for (int i = 0; i < 4; i++) {
                Begin(p, left, top, left + (at & 31), top + (at >> 5), runs, i);
                Shade(p, runs, count, point[i], true);
            }
            auto half = [](uint32_t a, uint32_t b) { return (a & b) + (((a ^ b) >> 1) & 0x7F7F7F7Fu); };
            for (int i = 0; i < count; i++) {
                shaded[i] = half(half(point[0][i], point[1][i]), half(point[2][i], point[3][i]));
            }
        } else {
            Begin(p, work.planes[(p.order ^ (p.order >> 4)) & 15], left, top, left + (at & 31), top + (at >> 5), runs);
            Shade(p, runs, count, shaded);
        }
        return p.params->tsp;
    };
    // A shaded run onto the picture: from or into the second buffer when the polygon says so (both: nothing is written)
    auto blend = [&](int at, int count, uint32_t tsp) {
        const bool from = tsp & (1u << 25), to = tsp & (1u << 24);
        if (from && to) {
            return;
        }
        Blend(from ? second + at : shaded, to ? second + at : out + at, count, tsp);
        if (twice) {
            Blend(from ? otherSecond + at : shaded, to ? otherSecond + at : otherOut + at, count, tsp);
        }
    };
    // The background plane's pixels, over two backgrounds: each picture its own colour
    auto backgrounds = [&](int at, int count) {
        for (const bool one : {true, false}) {
            const uint32_t tsp = shade(one ? m_background : m_otherBackground, at, count, false);
            const bool from = tsp & (1u << 25), to = tsp & (1u << 24);
            uint32_t *const mine = one ? out : otherOut, *const before = one ? second : otherSecond;
            if (!from || !to) {
                Blend(from ? before + at : shaded, to ? before + at : mine + at, count, tsp);
            }
        }
    };
    if (nothing) { // (a part's: only the backgrounds, each of one colour)
        backgrounds(0, kSize);
        for (int at = kSize; at < kPixels; at += kSize) {
            std::copy(out, out + kSize, out + at);
            std::copy(otherOut, otherOut + kSize, otherOut + at);
        }
        return true;
    }
    // Runs over the whole tile of work.show (null: none there), ending at a volume's edge too when `edges`
    auto allRuns = [&](bool edges, auto &&run) {
        const Prim *const *const show = work.show;
        for (int at = 0; at < kPixels;) {
            const Prim *p = show[at];
            const int first = at++;
            if (!p) {
                continue;
            }
            while ((at & 31) != 0 && show[at] == p && (!edges || ((work.volume[at] ^ work.volume[first]) & 1) == 0)) {
                at++;
            }
            run(*p, first, at - first);
        }
    };
    // The modifier volumes of a list: a pixel is in one when an odd number of its sides are in front of what is seen there
    auto volumes = [&](int list, const float *against) {
        for (uint32_t i : m_bins[list][bin]) {
            const Prim &p = m_prims[list][i];
            lines(p, [&](int first, int count) {
                for (int at = first; at < first + count; at++) {
                    if (cover.Depth(at & 31, at >> 5) > against[at]) {
                        work.volume[at] = static_cast<uint8_t>((work.volume[at] ^ 2) | 4);
                    }
                }
            });
            // (a volume's last triangle says how it ends)
            const unsigned mode = p.params->isp >> 29;
            if (mode != 1 && mode != 2) {
                continue;
            }
            for (int at = 0; at < kPixels; at++) {
                uint8_t &v = work.volume[at];
                if (v & 4) {
                    v = mode == 1 ? ((v | v >> 1) & 1) : (v & v >> 1 & 1);
                }
            }
        }
    };

    for (uint32_t i : m_bins[0][bin]) {
        const Prim &p = m_prims[0][i];
        const unsigned mode = p.params->isp >> 29;
        const bool keep = p.params->isp & (1u << 26);
        lines(p, [&](int first, int count) {
            float z[kSize];
            cover.Depths(first & 31, first >> 5, count, z);
            float *const was = depth + first;
            const Prim **const what = seen + first;
            bool *const valid = work.valid + first;
            if (mode == 6 && !keep) { // (nearly all of them)
                for (int i = 0; i < count; i++) {
                    what[i] = z[i] >= was[i] ? &p : what[i];
                }
                for (int i = 0; i < count; i++) {
                    valid[i] |= z[i] >= was[i];
                    was[i] = z[i] >= was[i] ? z[i] : was[i];
                }
                return;
            }
            for (int i = 0; i < count; i++) {
                if (passes(mode, z[i], was[i])) {
                    if (!keep) {
                        was[i] = z[i];
                    }
                    what[i] = &p;
                    valid[i] = true;
                }
            }
        });
    }
    const bool punchThrough = !m_bins[4][bin].empty(), opaqueVolumes = !m_bins[1][bin].empty();
    if (opaqueVolumes && (region.has & 1)) {
        volumes(1, depth);
    }
    for (int i = 0; i < kPixels; i++) {
        work.show[i] = work.valid[i] ? seen[i] : nullptr;
    }
    allRuns(opaqueVolumes && !punchThrough, [&](const Prim &p, int at, int count) {
        if (twice && &p == &m_background) {
            backgrounds(at, count);
            return;
        }
        const uint32_t tsp = shade(p, at, count, work.volume[at] & 1);
        if (p.inside && opaqueVolumes && punchThrough) {
            // (a run goes on over a volume's edge here: each pixel as it is)
            const uint8_t first = work.volume[at] & 1;
            uint32_t one[kSize];
            std::copy(shaded, shaded + count, one);
            if (std::any_of(work.volume + at, work.volume + at + count, [&](uint8_t v) { return (v & 1) != first; })) {
                shade(p, at, count, !first);
                for (int i = 0; i < count; i++) {
                    shaded[i] = (work.volume[at + i] & 1) == first ? one[i] : shaded[i];
                }
            }
        }
        blend(at, count, tsp);
    });
    if (m_keeping && m_whole[bin] && !(opaqueVolumes && punchThrough)) {
        // The opaque list's part alone (opaqueOut): what is drawn so far, over black and over white in the background's place.
        // Not where a polygon's colour is mixed with what is under it
        const size_t tile = static_cast<size_t>(region.row) * m_columns + region.column;
        uint32_t *const kept[2] = {&m_keptColour[tile * kPixels], &m_keptOther[tile * kPixels]};
        std::fill(kept[0], kept[0] + kPixels, 0);
        std::fill(kept[1], kept[1] + kPixels, 0);
        bool plain = true;
        allRuns(false, [&](const Prim &p, int at, int count) {
            if (&p != &m_background) {
                plain = plain && (p.params->tsp >> 26) == 8 && !(p.params->tsp & (3u << 24)) &&
                        (!p.inside || ((m_inside[p.inside].params->tsp >> 26) == 8 && !(m_inside[p.inside].params->tsp & (3u << 24))));
                std::copy(out + at, out + at + count, kept[0] + at);
                std::copy(out + at, out + at + count, kept[1] + at);
                return;
            }
            for (int i = 0; i < 2; i++) {
                const uint32_t tsp = shade(m_plain[i], at, count, false);
                plain = plain && !(tsp & (3u << 24));
                Blend(shaded, kept[i] + at, count, tsp);
            }
        });
        m_kept[tile] = plain;
    }

    // What lies over what is there at each pixel, the farthest first
    auto gather = [&](int list, size_t from, size_t to, bool covers) {
        for (auto &f : work.fragments) {
            f.clear();
        }
        for (size_t n = from; n < to; n++) {
            const Prim &p = m_prims[list][m_bins[list][bin][n]];
            auto line = [&](int first, int count, const Cover &c) {
                for (int at = first; at < first + count; at++) {
                    // (exactly as deep as what is there: in front when it is later in the parameters)
                    const float z = c.Depth(at & 31, at >> 5);
                    if (z > depth[at] || (z == depth[at] && p.order > seen[at]->order)) {
                        work.fragments[at].push_back({z, p.order, &p});
                    }
                }
            };
            if (covers) {
                spans(work.covers[n], [&](int first, int count) { line(first, count, work.covers[n]); });
            } else {
                lines(p, [&](int first, int count) { line(first, count, cover); });
            }
        }
        for (auto &f : work.fragments) {
            if (f.size() > 1) {
                std::sort(f.begin(), f.end(), [](const Work::Fragment &a, const Work::Fragment &b) { return a.z != b.z ? a.z < b.z : a.order < b.order; });
            }
        }
    };
    if (punchThrough) {
        // Punch-through: from the nearest, the first that is not holes there; so many polygons at a time, the next ones
        // over what those left
        const uint32_t reference = m_regs[kPtAlphaRef >> 2] & 0xFF;
        const int room = static_cast<int>((m_regs[kIspFeedCfg >> 2] >> 4) & 0x3FF) - 2;
        const std::vector<uint32_t> &list = m_bins[4][bin];
        std::fill(work.resolvedTo, work.resolvedTo + kPixels, nullptr);
        auto test = [&](int count) {
            for (int i = 0; i < count; i++) {
                shaded[i] = (shaded[i] & 0xFFFFFF) | ((shaded[i] >> 24) >= reference ? 0xFF000000u : 0);
            }
        };
        for (size_t from = 0, to; from < list.size(); from = to) {
            int fill = 0;
            bool quad = false;
            for (to = from; to < list.size(); to++) {
                // (a culled one takes no room, but still counts against the one after it)
                const Prim &p = m_prims[4][list[to]];
                const int corners = static_cast<int>(p.corners), culled = to > 0 && m_prims[4][list[to - 1]].culled ? 3 : 0;
                if (p.culled) {
                    continue;
                }
                if (fill > 0 && fill - quad + culled + corners > room) {
                    break;
                }
                fill += corners, quad = corners == 4;
            }
            gather(4, from, to, false);
            std::fill(work.next, work.next + kPixels, uint16_t{0});
            std::fill(work.resolved, work.resolved + kPixels, uint16_t{0}); // (the pass it was done in, from 1)
            for (uint16_t pass = 1;; pass++) {
                bool any = false, more = false;
                for (int i = 0; i < kPixels; i++) {
                    // (one done in the last pass goes on for one more, its colour kept: it still begins the runs)
                    auto &f = work.fragments[i];
                    const bool in = work.next[i] < f.size() && (!work.resolved[i] || work.resolved[i] == pass - 1);
                    work.show[i] = in ? f[f.size() - 1 - work.next[i]++].p : nullptr;
                    any |= in;
                }
                if (!any) {
                    break;
                }
                allRuns(false, [&](const Prim &p, int first, int count) {
                    const uint32_t tsp = shade(p, first, count, false);
                    test(count);
                    uint32_t kept[kSize];
                    std::copy(out + first, out + first + count, kept);
                    uint32_t otherKept[kSize];
                    if (twice) {
                        std::copy(otherOut + first, otherOut + first + count, otherKept);
                    }
                    uint32_t alpha[kSize];
                    for (int i = 0; i < count; i++) {
                        alpha[i] = shaded[i] >> 24;
                    }
                    blend(first, count, tsp);
                    for (int i = 0; i < count; i++) {
                        const int at = first + i;
                        if (work.resolved[at]) {
                            out[at] = kept[i];
                            if (twice) {
                                otherOut[at] = otherKept[i];
                            }
                        } else if (alpha[i]) {
                            const Work::Fragment &f = work.fragments[at][work.fragments[at].size() - work.next[at]];
                            work.resolved[at] = pass;
                            work.resolvedTo[at] = f.p;
                            work.resolvedDepth[at] = f.z;
                        } else {
                            more = true;
                        }
                    }
                });
                if (!more) {
                    break;
                }
            }
            for (int i = 0; i < kPixels; i++) {
                if (work.resolved[i]) {
                    depth[i] = work.resolvedDepth[i], seen[i] = work.resolvedTo[i];
                }
            }
        }
        if (opaqueVolumes) {
            // (inside a volume everything is drawn again)
            std::fill(work.volume, work.volume + kPixels, uint8_t{0});
            volumes(1, depth);
            for (int i = 0; i < kPixels; i++) {
                work.show[i] = (work.volume[i] & 1) ? seen[i] : nullptr;
            }
            allRuns(true, [&](const Prim &p, int first, int count) {
                if (twice && &p == &m_background) {
                    backgrounds(first, count);
                    return;
                }
                const uint32_t tsp = shade(p, first, count, true);
                for (int i = 0; i < count; i++) {
                    if (work.resolvedTo[first + i]) {
                        shaded[i] = (shaded[i] & 0xFFFFFF) | ((shaded[i] >> 24) >= reference ? 0xFF000000u : 0);
                    }
                }
                blend(first, count, tsp);
            });
        }
    }
    const std::vector<uint32_t> &translucent = m_bins[2][bin];
    if (translucent.empty()) {
        return drawn;
    }
    if (region.control & (1u << 29)) {
        // (in the order sent)
        for (uint32_t i : translucent) {
            const Prim &p = m_prims[2][i];
            const unsigned mode = p.params->isp >> 29;
            const bool keep = p.params->isp & (1u << 26);
            lines(p, [&](int first, int count) {
                const int end = first + count;
                for (int at = first; at < end;) {
                    const int from = at;
                    for (; at < end; at++) {
                        const float z = cover.Depth(at & 31, at >> 5);
                        if (!passes(mode, z, depth[at]) || (p.inside && ((work.volume[at] ^ work.volume[from]) & 1))) {
                            break;
                        }
                        if (!keep) {
                            depth[at] = z;
                        }
                        seen[at] = &p;
                    }
                    if (at > from) {
                        blend(from, at - from, shade(p, from, at - from, work.volume[from] & 1));
                    } else {
                        at++;
                    }
                }
            });
        }
        return drawn;
    }
    const bool translucentVolumes = !m_bins[3][bin].empty();
    work.covers.resize(translucent.size());
    bool flat = !translucentVolumes;
    for (size_t i = 0; i < translucent.size(); i++) {
        Cover &c = work.covers[i];
        if (!Start(m_prims[2][translucent[i]], left, top, c)) {
            c.y0 = c.y1 = 0;
            c.flat = true;
        }
        flat = flat && c.flat;
    }
    if (flat) {
        // Each at one depth: sorted once for the whole tile. (The chip peels a layer off every pixel at a time: a run
        // ends where the layer a polygon is at a pixel changes)
        work.sorted.clear();
        for (uint32_t i = 0; i < translucent.size(); i++) {
            if (work.covers[i].y1 > 0) {
                work.sorted.emplace_back(work.covers[i].value, i);
            }
        }
        std::sort(work.sorted.begin(), work.sorted.end());
        std::fill(work.layer, work.layer + kPixels, uint16_t{0});
        std::copy(depth, depth + kPixels, work.against);
        std::copy(seen, seen + kPixels, work.show);
        for (const auto &[z, i] : work.sorted) {
            const Prim &p = m_prims[2][translucent[i]];
            spans(work.covers[i], [&, z = z](int first, int count) {
                const int end = first + count;
                auto over = [&](int at) { return z > work.against[at] || (z == work.against[at] && p.order > work.show[at]->order); };
                for (int at = first; at < end;) {
                    if (!over(at)) {
                        at++;
                        continue;
                    }
                    const int from = at;
                    const uint16_t layer = work.layer[at];
                    for (; at < end && work.layer[at] == layer && over(at); at++) {
                        work.layer[at]++;
                        depth[at] = z;
                        seen[at] = &p;
                    }
                    blend(from, at - from, shade(p, from, at - from, false));
                }
            });
        }
        return drawn;
    }
    gather(2, 0, translucent.size(), true);
    for (size_t layer = 0;; layer++) {
        bool any = false;
        for (int i = 0; i < kPixels; i++) {
            const auto &f = work.fragments[i];
            const bool in = f.size() > layer;
            work.show[i] = in ? f[layer].p : nullptr;
            work.against[i] = in ? f[layer].z : std::numeric_limits<float>::max();
            any |= in;
            if (in) {
                depth[i] = f[layer].z, seen[i] = f[layer].p;
            }
        }
        if (!any) {
            break;
        }
        std::fill(work.volume, work.volume + kPixels, uint8_t{0});
        if (translucentVolumes) {
            volumes(3, work.against);
        }
        allRuns(translucentVolumes, [&](const Prim &p, int first, int count) {
            blend(first, count, shade(p, first, count, work.volume[first] & 1));
        });
    }
    return drawn;
}

BoardRaster::~BoardRaster() {
    {
        std::lock_guard lock(m_lock);
        m_stop = true;
    }
    m_start.notify_all();
    for (std::thread &t : m_threads) {
        t.join();
    }
}

#if NAOMICOMP_WIDE_VECTORS
// The same made again, all in one function, for a processor with AVX2 (1.3 to 1.8 times as fast). Without FMA:
// it rounds once where the rules here round twice
__attribute__((flatten, target("avx2,bmi,bmi2,lzcnt"))) void BoardRaster::ChainWide(const Scene &scene, size_t first, size_t last, Work &work) {
    Chain(scene, first, last, work);
}
#endif

// Tiles until there are none left to take
void BoardRaster::Tiles(Work &work) {
    for (;;) {
        int chain;
        {
            std::lock_guard lock(m_lock);
            if (m_next >= m_count) {
                return;
            }
            chain = m_next++;
        }
        if (pause) {
            pause();
        }
#if NAOMICOMP_WIDE_VECTORS
        if (static const bool wide = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("bmi2"); wide) {
            ChainWide(*m_scene, m_chains[chain], m_chains[chain + 1], work);
        } else
#endif
            Chain(*m_scene, m_chains[chain], m_chains[chain + 1], work);
        std::unique_lock lock(m_lock);
        if (m_left == 1 && m_after) { // (the last of them: nobody else is at work)
            lock.unlock();
            m_after();
            lock.lock();
        }
        if (--m_left == 0) {
            m_finished.notify_all();
        }
    }
}

// The tiles in the order the region array has them, and which can be drawn at the same time as others: one that keeps
// the depth goes on from the one before it
void BoardRaster::Regions(const Scene &scene) {
    m_regions.clear();
    m_insideLevels.clear();
    const size_t tiles = static_cast<size_t>(m_columns) * m_rows;
    size_t bins = tiles;
    m_lastColumn = -1;
    if (!scene.entries.empty()) {
        bins = scene.entries.size();
        for (size_t i = 0; i < bins; i++) {
            const RegionEntry &e = scene.entries[i];
            if (e.x - m_firstTile < m_columns && e.y < m_rows) {
                m_regions.push_back({e.x - m_firstTile, e.y, e.control, e.has, i});
                m_lastColumn = e.x;
            }
        }
    } else {
        const bool six = scene.pvr.regs[kParamCfg >> 2] & (1u << 21);
        const uint32_t sorted = (scene.pvr.regs[kIspFeedCfg >> 2] & 1) << 29;
        std::vector<uint32_t> control(tiles);
        std::vector<uint8_t> listed(tiles);
        uint32_t at = scene.pvr.regs[kRegionBase >> 2] & 0xFFFFFC;
        for (int n = 0; n < 4096; n++) {
            const uint32_t word = scene.pvr.Read32(at);
            const int x = static_cast<int>((word >> 2) & 63) - m_firstTile, y = static_cast<int>((word >> 8) & 63);
            bool any = false;
            for (uint32_t l = 0; l < (six ? 5u : 4u); l++) {
                any |= !(scene.pvr.Read32(at + 4 + l * 4) >> 31);
            }
            if (x < m_columns + m_firstTile && y < m_rows) {
                const size_t tile = static_cast<size_t>(y) * m_columns + x;
                // (a tile more than once: the polygons are the first's that has any)
                if (!listed[tile] || (any && listed[tile] == 1)) {
                    control[tile] = six ? word & (1u << 29) : sorted;
                    listed[tile] = any ? 2 : 1;
                }
                m_lastColumn = x + m_firstTile;
            }
            at += six ? 24 : 20;
            if (word >> 31) {
                break;
            }
        }
        for (size_t i = 0; i < tiles; i++) {
            const int x = static_cast<int>(i % m_columns), y = static_cast<int>(i / m_columns);
            // (the columns past the board's: as the one beside them)
            const int own = std::clamp(x, -m_firstTile, m_columns + m_firstTile - 1);
            const size_t from = static_cast<size_t>(y) * m_columns + own;
            m_regions.push_back({x, y, listed[from] ? control[from] : sorted, 31, i});
        }
    }
    if (m_lastColumn < 0) {
        m_lastColumn = m_columns + 2 * m_firstTile - 1;
    }
    for (auto &l : m_bins) {
        l.resize(bins);
        for (auto &b : l) {
            b.clear();
        }
    }
    m_chains.clear();
    m_writer.assign(tiles, 0);
    for (size_t i = 0; i < m_regions.size(); i++) {
        if (i == 0 || !(m_regions[i].control & (1u << 30))) {
            m_chains.push_back(i);
        }
        if (!(m_regions[i].control & (1u << 28))) {
            m_writer[static_cast<size_t>(m_regions[i].row) * m_columns + m_regions[i].column] = m_chains.back();
        }
    }
    m_chains.push_back(m_regions.size());
}

unsigned BoardRaster::Spare() {
    unsigned cores = std::thread::hardware_concurrency();
#ifdef __linux__
    cpu_set_t set;
    if (sched_getaffinity(0, sizeof set, &set) == 0) {
        cores = static_cast<unsigned>(CPU_COUNT(&set));
    }
#endif
    return std::clamp(cores, 6u, 11u) - 3;
}

void BoardRaster::StartThreads() {
    while (m_threads.size() < threads) {
        m_threads.emplace_back([this, seen = m_drawing]() mutable {
            const auto work = std::make_unique<Work>();
            for (;;) {
                bool pieces;
                {
                    std::unique_lock wait(m_lock);
                    m_start.wait(wait, [&] { return m_stop || m_drawing != seen; });
                    if (m_stop) {
                        return;
                    }
                    seen = m_drawing;
                    pieces = m_piece != nullptr;
                }
                if (pieces) {
                    Pieces();
                } else {
                    Tiles(*work);
                }
            }
        });
    }
}

void BoardRaster::Pieces() {
    for (;;) {
        const std::function<void(int)> *piece;
        int number;
        {
            std::lock_guard lock(m_lock);
            if (!m_piece || m_pieceNext >= m_pieces) {
                return;
            }
            piece = m_piece;
            number = m_pieceNext++;
        }
        if (pause) {
            pause();
        }
        (*piece)(number);
        std::lock_guard lock(m_lock);
        if (--m_pieceLeft == 0) {
            m_finished.notify_all();
        }
    }
}

void BoardRaster::Together(int pieces, const std::function<void(int)> &piece) {
    if (pieces < 3) { // (not worth waking anybody)
        for (int i = 0; i < pieces; i++) {
            piece(i);
        }
        return;
    }
    {
        std::lock_guard lock(m_lock);
        m_piece = &piece;
        m_pieceNext = 0;
        m_pieces = m_pieceLeft = pieces;
        StartThreads();
        m_drawing++;
    }
    m_start.notify_all();
    Pieces();
    std::unique_lock wait(m_lock);
    m_finished.wait(wait, [&] { return m_pieceLeft == 0; });
    m_piece = nullptr;
}

void BoardRaster::Start(const Scene &scene, int tilesX, int tilesY, int side, std::function<void()> after) {
    Finish();
    m_twice = m_onlyLeft = false;
    m_keeping = keepParts && opaqueOut;
    m_frame++;
    m_regs = scene.pvr.regs;
    m_side = side;
    m_firstTile = -((side + 31) / 32);
    m_columns = tilesX - 2 * m_firstTile;
    m_rows = tilesY;
    width = tilesX * 32 + 2 * side;
    height = tilesY * 32;
    m_fullWidth = width, m_fullHeight = height;
    colour.resize(static_cast<size_t>(width) * height);
    m_half = (scene.pvr.regs[kHalfOffset >> 2] & 1) ? 0.5 : 0.0;
    m_cull = scene.pvr.regs[kCullValue >> 2], m_perpendicular = scene.pvr.regs[kPerpendicular >> 2];
    m_shadeHalf = (scene.pvr.regs[kHalfOffset >> 2] & 2) ? 0.5 : 0.0;
    for (unsigned i = 0; i < 1024; i++) {
        m_palette[i] = scene.PaletteEntry(i);
    }
    m_levels.clear();
    m_levels.resize(scene.params.size());
    const bool darker = scene.pvr.regs[kShadowScale >> 2] & 0x100;
    size_t insides = 1; // (darker: a place in m_inside for each primitive, as in m_prims)
    if (!darker) {
        m_inside.assign(1, {});
    }
    m_polygons = 0;
    m_insideParams.clear();
    Regions(scene);
    m_shadowScale = scene.pvr.regs[kShadowScale >> 2] & 0xFF;
    std::fegetenv(&m_rounding);
    // Where its texels will be, and what is kept of them
    auto texels = [](Prim &p, const Levels &levels) {
        const Texture &tex = p.params->tex;
        p.texels = levels.level;
        if (!tex.twiddled && (p.params->tcw & (1u << 25))) {
            p.strideMask = tex.format == 1 ? 0xFFF8FCF8u : tex.format == 2 ? 0xF0F0F0F0u : tex.format == 3 ? 0xFFFFFFFFu : 0xFFF8F8F8u;
        }
    };
    // A primitive's textures, read out
    auto read = [&](const Prim &p, Levels &levels) {
        const Texture &tex = p.params->tex;
        if (!levels.level[0]) {
            const uint32_t start = (p.params->tcw & 0x1FFFFF) << 3 & (Pvr::kVramSize - 1);
            if ((p.params->tcw >> 31) && tex.twiddled) { // (as Paint has it: a level for each distance)
                for (int level = 0; tex.width >> level; level++) {
                    levels.level[level] = Read(scene, tex, start, level);
                }
            } else {
                levels.level[0] = Read(scene, tex, start, -1);
            }
        }
    };
    // A primitive into the tiles it is in (a captured scene's: the tiles say which, below)
    auto place = [&](int l, uint32_t index, const auto &p, uint32_t set) {
        for (int y = p.y0 / 32; scene.entries.empty() && y <= (p.y1 - 1) / 32; y++) {
            for (int x = (p.x0 >> 5) - m_firstTile; x <= ((p.x1 - 1) >> 5) - m_firstTile; x++) {
                if (!set || scene.tileSets[set].Has(x + m_firstTile, y)) {
                    m_bins[l][static_cast<size_t>(y) * m_columns + x].push_back(index);
                }
            }
        }
    };
    constexpr uint32_t kNone = 0xFFFFFFFF;
    std::vector<uint32_t> index[5]; // (a scene's triangle: its primitive)
    for (int l : {0, 2, 4}) {
        m_from[l].clear();
        m_allBins[l].clear();
        if (!scene.entries.empty()) {
            index[l].assign(scene.lists[l].size(), kNone);
        }
        // (a sprite comes as two triangles of one word, and is one polygon of four corners to the chip)
        const auto &list = scene.lists[l];
        auto fourthOf = [&](size_t i) { return i + 1 < list.size() && list[i + 1].word == list[i].word ? &list[i + 1].v[2] : nullptr; };
        std::vector<size_t> firsts; // (each one's first triangle)
        firsts.reserve(list.size());
        for (size_t i = 0; i < list.size(); i++) {
            firsts.push_back(i);
            i += fourthOf(i) != nullptr;
        }
        // Each worked out by itself, on all the threads (most of this function's time); then put in the tiles in their order,
        // below. Each stays in the place it is made in: they are large, and most of the time went into copying them. The sums
        // round as the game's thread has them, whatever thread does them
        std::vector<Prim> &prims = m_prims[l];
        if (prims.size() < firsts.size()) {
            prims.resize(firsts.size());
        }
        m_spots.resize(std::max(m_spots.size(), firsts.size()));
        const size_t insideFrom = insides;
        if (darker) {
            insides += firsts.size();
            if (m_inside.size() < insides) {
                m_inside.resize(insides);
            }
        }
        Together(static_cast<int>((firsts.size() + kPiece - 1) / kPiece), [&](int piece) {
            std::fenv_t own;
            std::fegetenv(&own);
            std::fesetenv(&m_rounding);
            for (size_t n = static_cast<size_t>(piece) * kPiece, end = std::min(n + kPiece, firsts.size()); n < end; n++) {
                const size_t i = firsts[n];
                const Triangle &t = list[i];
                Spot &spot = m_spots[n];
                spot.placed = spot.reads = spot.dark = false;
                Prim &p = prims[n];
                // (one outside what is drawn is left out; a culled punch-through one still counts there)
                const bool good = Setup(t, fourthOf(i), scene.params[t.params], p, l == 4 ? Outside::LeftOnceCulled : Outside::Left);
                if (!good || p.x0 >= p.x1 || p.y0 >= p.y1) {
                    if (l != 4 || !p.culled) {
                        continue;
                    }
                    p.rowFirst = 1, p.rowLast = 0; // (never drawn, but it counts in its tiles' punch-through)
                }
                p.order = t.word + 1;
                p.from = &t, p.fourth = fourthOf(i);
                spot.x0 = p.x0, spot.x1 = p.x1, spot.y0 = p.y0, spot.y1 = p.y1;
                spot.placed = true;
                spot.reads = p.params->texture && !p.culled;
                if (spot.reads) {
                    texels(p, m_levels[t.params]);
                }
                if (darker && t.shadow && good) {
                    // (the same polygon in the same place: only its colours are others)
                    Prim &within = m_inside[insideFrom + n];
                    static_cast<Place &>(within) = p;
                    within.ink = Prim::kNone;
                    within.dark = spot.dark = true;
                    p.inside = static_cast<uint32_t>(insideFrom + n);
                }
            }
            std::fesetenv(&own);
        });
        for (size_t n = 0; n < firsts.size(); n++) {
            const Spot &spot = m_spots[n];
            if (!spot.placed) {
                continue;
            }
            const size_t number = firsts[n];
            const Triangle &t = list[number];
            if (spot.reads && !m_levels[t.params].level[0]) {
                read(prims[n], m_levels[t.params]);
            }
            if (!darker && t.shadow && t.inside) {
                // (as it is inside a volume: its second colours and texture. Its own colours darker: above)
                Triangle other = t;
                const Inside &in = scene.insides[t.inside];
                for (int k = 0; k < 3; k++) {
                    other.v[k].u = in.v[k].u, other.v[k].v = in.v[k].v, other.v[k].base = in.v[k].base, other.v[k].offset = in.v[k].offset;
                }
                Params &q = m_insideParams.emplace_back(*prims[n].params);
                q.tsp = in.tsp, q.tcw = in.tcw;
                if (q.texture) {
                    q.tex = scene.MakeTexture(q.tsp, q.tcw);
                }
                Prim within;
                if (Setup(other, fourthOf(number), q, within)) {
                    Paint(other, fourthOf(number), within); // (its corners are not the scene's: now)
                    within.ink = Prim::kMade;
                    if (q.texture) {
                        Levels &levels = m_insideLevels.emplace_back();
                        texels(within, levels);
                        read(within, levels);
                    }
                    prims[n].inside = static_cast<uint32_t>(m_inside.size());
                    m_inside.push_back(within);
                }
            }
            place(l, static_cast<uint32_t>(n), spot, t.tiles);
            m_polygons++;
            if (!scene.entries.empty()) {
                index[l][number] = static_cast<uint32_t>(n);
            }
        }
        if (keepParts) {
            m_from[l].assign(firsts.begin(), firsts.end());
        }
    }
    for (int which : {0, 1}) {
        const int l = which ? 3 : 1;
        m_prims[l].clear();
        index[l].assign(scene.volumes[which].size(), kNone);
        for (size_t i = 0; i < scene.volumes[which].size(); i++) {
            const VolumeTriangle &v = scene.volumes[which][i];
            Triangle t;
            std::copy(v.v, v.v + 3, t.v);
            Params &q = m_insideParams.emplace_back();
            q.isp = v.isp;
            Prim p;
            const bool last = (v.isp >> 29) == 1 || (v.isp >> 29) == 2;
            // (a triangle of no size only says the volume's end, machine/elan.cpp: its edges, all nothing, would take in
            // every pixel of the tiles it is put in. Initial D's headlights stopped short at the picture's left, and a
            // square of its mirror was dark)
            const bool point = v.v[0].x == v.v[1].x && v.v[1].x == v.v[2].x && v.v[0].y == v.v[1].y && v.v[1].y == v.v[2].y;
            const bool good = !point && Setup(t, nullptr, q, p);
            if (!good || p.x0 >= p.x1 || p.y0 >= p.y1) {
                if (!last) {
                    continue;
                }
                p.params = &q;
                p.x0 = p.x1 = p.y0 = p.y1 = 0;
                p.rowFirst = 1, p.rowLast = 0; // (only the volume's end)
                // (not one that is only outside the part drawn: a volume's last triangle is looked at in every tile the volume is in,
                // and its short numbers can take in a pixel far from it. Virtua Fighter 4's stage 20: a pixel of its mirror)
                if (good && (wholeColumns || wholeRows) && !WhollyOutside(t, nullptr, wholeColumns - 2 * m_firstTile, wholeRows)) {
                    p.rowFirst = -(1 << 20), p.rowLast = 1 << 20;
                }
            } else {
                p.rowFirst = -(1 << 20), p.rowLast = 1 << 20; // (no first and last line, as polygons have)
            }
            p.order = v.volume;
            const uint32_t number = index[l][i] = static_cast<uint32_t>(m_prims[l].size());
            m_prims[l].push_back(p);
            place(l, number, p, v.tiles);
            for (size_t b = 0; last && b < m_bins[l].size(); b++) { // (a volume ends in every tile it is in)
                std::vector<uint32_t> &tile = m_bins[l][b];
                if (!tile.empty() && tile.back() != number && m_prims[l][tile.back()].order == v.volume) {
                    tile.push_back(number);
                }
            }
        }
    }
    for (size_t e = 0; e < scene.entries.size(); e++) {
        for (int l = 0; l < 5; l++) {
            for (uint32_t number : scene.entries[e].lists[l]) {
                if (index[l][number] != kNone) {
                    m_bins[l][e].push_back(index[l][number]);
                }
            }
        }
    }
    if (m_keeping) {
        // (each background as DrawPart has it, with words of its own: the scene's is drawn too)
        for (const int i : {0, 1}) {
            Plain(scene, i ? 0xFFFFFFFFu : 0xFF000000u);
            m_plain[i] = m_background;
            m_plainParams[i] = m_backgroundParams;
            m_plain[i].params = &m_plainParams[i];
        }
        const size_t tiles = static_cast<size_t>(m_columns) * m_rows;
        m_kept.assign(tiles, 0);
        m_keptColour.resize(tiles * kPixels);
        m_keptOther.resize(tiles * kPixels);
        m_whole.assign(m_bins[0].size(), scene.entries.empty());
        for (size_t b = 0; b < m_whole.size(); b++) {
            for (uint32_t i : m_bins[0][b]) {
                m_whole[b] = m_whole[b] && !(*opaqueOut)[m_from[0][i]];
            }
        }
    }
    Background(scene);
    Go(scene, std::move(after));
    if ((m_frame & 255) == 0) {
        m_forget = true;
    }
}

// The background: a polygon like the others, but everywhere and at the depth the register says
void BoardRaster::Background(const Scene &scene) {
    const uint32_t tag = scene.pvr.regs[kIspBackgroundTag >> 2];
    const uint32_t at = BackgroundAt(scene.pvr.regs[kParamBase >> 2], tag);
    const unsigned size = 3 + ((tag >> 24) & 7);
    Params &q = m_backgroundParams;
    q = Params{};
    q.isp = scene.pvr.Read32(at) & ~(3u << 27), q.tsp = scene.pvr.Read32(at + 4), q.tcw = scene.pvr.Read32(at + 8);
    q.texture = (q.isp >> 25) & 1, q.offset = q.texture && ((q.isp >> 24) & 1), q.gouraud = (q.isp >> 23) & 1;
    Triangle t;
    for (unsigned i = 0; i < 3; i++) {
        uint32_t w = at + 12 + i * size * 4;
        auto next = [&] { return scene.pvr.Read32((w += 4) - 4); };
        Vertex &v = t.v[i];
        v.x = F(next()), v.y = F(next()), v.z = F(next());
        if (q.texture) {
            if (q.isp & (1u << 22)) {
                const uint32_t uv = next();
                v.u = F(uv & 0xFFFF0000u), v.v = F(uv << 16);
            } else {
                v.u = F(next()), v.v = F(next());
            }
        }
        v.base = Unpack(next());
        if (q.offset) {
            v.offset = Unpack(next());
        }
    }
    m_background = Prim{};
    m_background.ink = Prim::kMade;
    m_backgroundDepth = BackgroundDepth(scene.pvr.regs[kIspBackgroundDepth >> 2]);
    if (q.texture) {
        q.tex = scene.MakeTexture(q.tsp, q.tcw);
    }
    if (plainBackground) {
        t.v[2].base = Unpack(plainColour);
        q.tsp &= ~(3u << 22); // (no fog on it)
    }
    if (plainBackground || !Setup(t, nullptr, q, m_background)) { // (no area: the third corner's colour, as a flat one)
        q.texture = q.offset = q.gouraud = false;
        m_background = Prim{};
        m_background.ink = Prim::kMade;
        m_background.params = &q;
        m_background.flatColour = true;
        m_background.depth.c = m_background.w.c = 1;
        m_background.flatBase = Byte(t.v[2].base);
        for (int c = 0; c < 4; c++) {
            m_background.base[c].c = Channel(m_background.flatBase, 24 - 8 * c) / 256.0;
        }
    } else {
        Paint(t, nullptr, m_background);
        m_background.ink = Prim::kMade;
    }
    if (q.texture) {
        m_backgroundLevels = {};
        const uint32_t start = (q.tcw & 0x1FFFFF) << 3 & (Pvr::kVramSize - 1);
        if (m_background.levelScale != 0) {
            for (int level = 0; q.tex.width >> level; level++) {
                m_backgroundLevels.level[level] = Read(scene, q.tex, start, level);
            }
        } else {
            m_backgroundLevels.level[0] = Read(scene, q.tex, start, -1);
        }
        m_background.texels = m_backgroundLevels.level;
    }
    m_background.order = scene.backgroundOrder;
}

// The threads set to the tiles
void BoardRaster::Go(const Scene &scene, std::function<void()> after) {
    {
        std::lock_guard lock(m_lock);
        m_scene = &scene;
        m_next = 0;
        m_left = m_count = static_cast<int>(m_chains.size()) - 1;
        m_after = std::move(after);
        StartThreads();
        m_drawing++;
    }
    m_start.notify_all();
    if (m_chains.size() < 2 && m_after) { // (no tiles at all)
        m_after();
    }
}

void BoardRaster::DrawPart(const Scene &scene, int list, const std::function<bool(size_t)> &part, bool plain, uint32_t first, uint32_t second) {
    Finish();
    for (int l : {0, 2, 4}) {
        if (m_allBins[l].empty()) {
            m_allBins[l] = m_bins[l];
        }
        std::vector<uint8_t> in(m_from[l].size());
        for (size_t i = 0; i < in.size(); i++) {
            in[i] = l == list && part(m_from[l][i]);
        }
        for (size_t b = 0; b < m_bins[l].size(); b++) {
            m_bins[l][b].clear();
            for (uint32_t i : m_allBins[l][b]) {
                if (in[i]) {
                    m_bins[l][b].push_back(i);
                }
            }
        }
    }
    m_twice = plain;
    if (plain) {
        Plain(scene, second);
        m_otherBackground = m_background;
        Plain(scene, first); // (the colour is all they differ in: a flat one, on the same words)
    } else {
        Background(scene);
    }
    DrawBins(scene);
}

void BoardRaster::DrawBins(const Scene &scene) {
    width = m_fullWidth, height = m_fullHeight;
    colour.resize(static_cast<size_t>(width) * height);
    if (m_twice) {
        other.resize(colour.size());
    }
    m_keeping = false;
    Go(scene, {});
    Finish();
}

void BoardRaster::DrawKept(const Scene &scene) {
    // (the tiles there are none for drawn as DrawPart draws them; then the others put in)
    m_onlyLeft = true;
    DrawPart(scene, 0, [this](size_t triangle) { return !(*opaqueOut)[triangle]; }, true, 0xFF000000u, 0xFFFFFFFFu);
    m_onlyLeft = false;
    for (int row = 0; row < m_rows; row++) {
        for (int column = 0; column < m_columns; column++) {
            const size_t tile = static_cast<size_t>(row) * m_columns + column;
            if (!m_kept[tile]) {
                continue;
            }
            const int left = (m_firstTile + column) * kSize, x0 = std::max(left, -m_side), x1 = std::min(left + kSize, width - m_side);
            for (int line = 0; line < kSize && x1 > x0; line++) {
                const size_t to = static_cast<size_t>(row * kSize + line) * width + (x0 + m_side), from = tile * kPixels + line * kSize + (x0 - left);
                std::copy_n(&m_keptColour[from], x1 - x0, &colour[to]);
                std::copy_n(&m_keptOther[from], x1 - x0, &other[to]);
            }
        }
    }
}

void BoardRaster::Plain(const Scene &scene, uint32_t one) {
    const bool was = plainBackground;
    const uint32_t colourWas = plainColour;
    plainBackground = true, plainColour = one;
    Background(scene);
    plainBackground = was, plainColour = colourWas;
}

void BoardRaster::Finish() {
    if (!m_scene) {
        return;
    }
    static thread_local std::unique_ptr<Work> mine;
    if (!mine) {
        mine = std::make_unique<Work>();
    }
    Tiles(*mine);
    {
        std::unique_lock wait(m_lock);
        m_finished.wait(wait, [&] { return m_left == 0; });
    }
    m_scene = nullptr;
    if (m_forget) {
        m_forget = false;
        std::erase_if(m_textures, [&](const auto &t) { return m_frame - t.second->lastUsed > 600; });
    }
}

void BoardRaster::Scale(uint32_t ctrl, uint32_t coefficients) {
    if (m_twice) {
        const int wide = width, high = height;
        colour.swap(other);
        ScaleOne(ctrl, coefficients);
        colour.swap(other);
        width = wide, height = high;
    }
    ScaleOne(ctrl, coefficients);
}

void BoardRaster::ScaleOne(uint32_t ctrl, uint32_t coefficients) {
    const uint32_t factor = ctrl & 0xFFFF;
    const bool filter = factor > 0x400, halve = ctrl & (1u << 16);
    if (factor == 0 || (factor == 0x400 && !halve)) {
        return;
    }
    const uint32_t beside = coefficients & 0xFF, middle = (coefficients >> 8) & 0xFF;
    const uint32_t start = filter && (ctrl & (1u << 17)) && (ctrl & (1u << 18)) ? 1024 : 0;
    // (with the filter the last line counts once more, as the one below it)
    const int lines = height + (filter ? 1 : 0), last = lines - 1 - (filter ? 1 : 0);
    const int outWidth = halve ? width / 2 : width;
    std::vector<uint32_t> out;
    auto line = [&](int i, int x) {
        auto at = [&](int l) { return colour[static_cast<size_t>(std::clamp(l, 0, height - 1)) * width + x]; };
        const uint32_t v = at(i);
        if (!filter) {
            return v;
        }
        const uint32_t above = at(i - 1), below = at(i + 1);
        uint32_t c = 0;
        for (unsigned s = 0; s < 32; s += 8) {
            c |= ((((beside * Channel(above, s)) >> 4) + ((middle * Channel(v, s)) >> 4) + ((beside * Channel(below, s)) >> 4)) >> 4 & 0xFF) << s;
        }
        return c;
    };
    std::vector<uint32_t> row(static_cast<size_t>(width));
    int rows = 0;
    for (;; rows++) {
        const uint32_t pos = static_cast<uint32_t>(rows) * factor + start, part = (pos >> 6) & 15;
        const int k = static_cast<int>(pos >> 10);
        if (!(k + 1 <= last || (k == last && (pos & 1023) == 0)) || rows >= 1024) {
            break;
        }
        for (int x = 0; x < width; x++) {
            // (a fault of the chip's: the last line of the last tile written has its first pixel all along)
            auto from = [&](int l) {
                const int tile = m_side + m_lastColumn * 32;
                return filter && l == last && x >= tile && x < tile + 32 ? tile : x;
            };
            uint32_t a = line(k, from(k));
            if (part) {
                const uint32_t b = line(k + 1, from(k + 1));
                uint32_t c = 0;
                for (unsigned s = 0; s < 32; s += 8) {
                    c |= ((Channel(a, s) * (16 - part) + Channel(b, s) * part) >> 4) << s;
                }
                a = c;
            }
            row[x] = a;
        }
        for (int x = 0; x < outWidth; x++) {
            uint32_t c = row[halve ? 2 * x : x];
            if (halve) {
                const uint32_t b = row[2 * x + 1];
                uint32_t both = 0;
                for (unsigned s = 0; s < 32; s += 8) {
                    both |= ((Channel(c, s) + Channel(b, s)) >> 1) << s;
                }
                c = both;
            }
            out.push_back(c);
        }
    }
    colour = std::move(out);
    width = outWidth;
    height = rows;
}

uint32_t BoardRaster::Packed(uint32_t c, int x, int y, uint32_t ctrl) {
    const uint32_t kept = Stored(c, x, y, ctrl, true), r = Channel(kept, 16), g = Channel(kept, 8), b = Channel(kept, 0);
    switch (ctrl & 7) {
    case 0: return (r >> 3) << 10 | (g >> 3) << 5 | b >> 3 | ((ctrl >> 8) & 0x8000);
    case 1: return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
    case 2: {
        const uint32_t a = Channel(Stored(c >> 24, x, y, ctrl, true), 0);
        return (a >> 4) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4;
    }
    case 3: return ((c >> 24) >= ((ctrl >> 16) & 0xFF) ? 0x8000u : 0u) | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3;
    default: return c;
    }
}

uint32_t BoardRaster::Stored(uint32_t c, int x, int y, uint32_t ctrl, bool whole) {
    static const uint8_t kDither[4][4] = {{5, 13, 7, 15}, {9, 1, 11, 3}, {6, 14, 4, 12}, {10, 2, 8, 0}};
    const uint32_t add = whole && (ctrl & 8) && (ctrl & 7) < 4 ? kDither[y & 3][x & 3] : 0;
    auto cut = [&](uint32_t v, unsigned n) { return std::min((v + (add >> (n - 4))) >> (8 - n), (1u << n) - 1); };
    const uint32_t r = Channel(c, 16), g = Channel(c, 8), b = Channel(c, 0);
    auto five = [](uint32_t v) { return v << 3 | v >> 2; };
    switch (ctrl & 7) {
    case 0: case 3: return five(cut(r, 5)) << 16 | five(cut(g, 5)) << 8 | five(cut(b, 5));
    case 1: { const uint32_t v = cut(g, 6); return five(cut(r, 5)) << 16 | (v << 2 | v >> 4) << 8 | five(cut(b, 5)); }
    case 2: return cut(r, 4) * 0x11 << 16 | cut(g, 4) * 0x11 << 8 | cut(b, 4) * 0x11;
    default: return c & 0xFFFFFF;
    }
}

} // namespace naomicomp
