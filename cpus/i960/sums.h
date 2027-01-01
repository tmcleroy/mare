// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The i960's logarithms, powers and angles, worked out here rather than by the system's library: each system's own differs in the last
// bit, and a game that keeps such a number would then go on differently on a Mac, Linux and Windows, and an online match apart. Only
// + - * / and what is exact everywhere (frexp, ldexp, floor), so the same bits on each (built with -ffp-contract=off, as all of it is).
// Within two or three units of a double's last place; what the chip itself gives there is not known.
#pragma once

#include <cmath>
#include <limits>

namespace mare::sums {

inline constexpr double kPi = 3.14159265358979323846, kHalfPi = kPi / 2, kLn2 = 0.693147180559945309417;

inline double Log2(double x) {
    if (std::isnan(x) || x < 0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (x == 0) {
        return -std::numeric_limits<double>::infinity();
    }
    if (std::isinf(x)) {
        return x;
    }
    int whole;
    double m = std::frexp(x, &whole); // 0.5 to 1; then from the root of a half to that of two
    if (m < 0.70710678118654752440) {
        m *= 2;
        whole--;
    }
    // ln m = 2 (s + s^3/3 + s^5/5 ...), s = (m - 1) / (m + 1), at most 0.172
    const double s = (m - 1) / (m + 1), t = s * s;
    double sum = 0;
    for (int n = 25; n >= 3; n -= 2) {
        sum = (sum + 1.0 / n) * t;
    }
    return whole + (s * 2 + s * 2 * sum) / kLn2;
}

inline double Exp2(double x) {
    if (std::isnan(x)) {
        return x;
    }
    if (x > 1100) {
        return std::numeric_limits<double>::infinity();
    }
    if (x < -1200) {
        return 0;
    }
    const double whole = std::floor(x + 0.5), y = (x - whole) * kLn2; // (at most 0.347)
    double sum = 1;
    for (int n = 16; n >= 1; n--) {
        sum = 1 + sum * y / n;
    }
    return std::ldexp(sum, static_cast<int>(whole));
}

inline double Atan(double x) { // of any size
    if (std::isnan(x)) {
        return x;
    }
    const bool minus = std::signbit(x);
    double a = minus ? -x : x, base = 0;
    const bool over = a > 1; // the angle left to a right one
    if (over) {
        a = 1 / a;
    }
    // (less the angles whose tangents are 1/2 and 1/8, until it is small)
    if (a > 0.3) {
        base = 0.46364760900080611621;
        a = (a - 0.5) / (1 + a * 0.5);
    }
    if (a > 0.07 || a < -0.07) {
        const double by = a > 0 ? 0.125 : -0.125;
        base += a > 0 ? 0.12435499454676143503 : -0.12435499454676143503;
        a = (a - by) / (1 + a * by);
    }
    const double t = a * a;
    double sum = 0;
    for (int n = 25; n >= 3; n -= 2) {
        sum = ((n & 2 ? -1.0 : 1.0) / n + sum) * t;
    }
    double angle = base + (a + a * sum);
    if (over) {
        angle = kHalfPi - angle;
    }
    return minus ? -angle : angle;
}
inline double Atan2(double y, double x) {
    if (std::isnan(x) || std::isnan(y)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double up = std::signbit(y) ? -1.0 : 1.0;
    if (y == 0) {
        return std::signbit(x) ? up * kPi : y;
    }
    if (x == 0) {
        return up * kHalfPi;
    }
    if (std::isinf(x) || std::isinf(y)) {
        const double angle = !std::isinf(x) ? kHalfPi : std::isinf(y) ? kPi / 4 : 0.0;
        return up * (x < 0 ? kPi - angle : angle);
    }
    const double angle = Atan(std::fabs(y / x));
    return up * (x < 0 ? kPi - angle : angle);
}

// The sine and cosine: of what is left of the nearest quarter turn (at most 0.786)
struct Turn {
    double sine, cosine;
};
inline Turn SineCosine(double x) {
    if (std::isnan(x) || std::isinf(x)) {
        return {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()};
    }
    const double quarters = std::floor(x * (2 / kPi) + 0.5);
    // (a quarter turn in three parts, the first two with zeros at their ends, so that their products are exact)
    const double r = ((x - quarters * 1.57079632673412561417e+00) - quarters * 6.07710050630396597660e-11) - quarters * 2.02226624879595063154e-21;
    const double t = r * r;
    double sine = 0, cosine = 0;
    for (int n = 20; n >= 2; n -= 2) {
        cosine = -(1 + cosine) * t / (n * (n - 1));
        sine = -(1 + sine) * t / (n * (n + 1));
    }
    sine = r + r * sine;
    cosine = 1 + cosine;
    switch (static_cast<int>(quarters - std::floor(quarters / 4) * 4)) {
    case 0: return {sine, cosine};
    case 1: return {cosine, -sine};
    case 2: return {-sine, -cosine};
    default: return {-cosine, sine};
    }
}
inline double Sin(double x) { return x == 0 ? x : SineCosine(x).sine; }
inline double Cos(double x) { return SineCosine(x).cosine; }
inline double Tan(double x) {
    const Turn t = SineCosine(x);
    return x == 0 ? x : t.sine / t.cosine;
}

} // namespace mare::sums
