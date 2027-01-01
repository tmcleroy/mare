// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// FSCA's sine and cosine (an angle in 65536ths of a turn, two floats), computed here rather than by the host's
// libm, whose last bits differ from system to system (Windows' differed from macOS's and glibc's on 3 of the
// 65,536 angles, and the games keep the results in RAM). Every angle gives the same bits as macOS's and glibc's
// sin and cos rounded to float (checked over all 65,536). The quarter-turn reduction is exact; the polynomials'
// coefficients are fdlibm's (k_sin.c, k_cos.c; see THIRD_PARTY_NOTICES.md).
#pragma once

#include <cstdint>
namespace naomicomp::fsca {
inline double KernelSin(double x) {
    const double z = x * x;
    const double r = 8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * (2.75573137070700676789e-06 +
                     z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)));
    return x + x * z * (-1.66666666666666324348e-01 + z * r);
}
inline double KernelCos(double x) {
    const double z = x * x;
    const double r = z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * (2.48015872894767294178e-05 +
                     z * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11)))));
    const double hz = 0.5 * z;
    const double w = 1.0 - hz;
    return w + (((1.0 - w) - hz) + z * r);
}
inline void SinCos(uint32_t a, float &s, float &c) {
    a &= 0xFFFF;
    const double angle = static_cast<double>(a) * (2.0 * 3.14159265358979323846 / 65536.0);
    const int k = static_cast<int>((a + 8192) >> 14);  // nearest quarter turn
    const double r = ((angle - k * 1.57079632673412561417e+00) - k * 6.07710050630396597660e-11) - k * 2.02226624879595063154e-21;
    const double sr = KernelSin(r), cr = KernelCos(r);
    double sv, cv;
    switch (k & 3) {
    case 0: sv = sr; cv = cr; break;
    case 1: sv = cr; cv = -sr; break;
    case 2: sv = -sr; cv = -cr; break;
    default: sv = -cr; cv = sr; break;
    }
    s = static_cast<float>(sv);
    c = static_cast<float>(cv);
}
}
