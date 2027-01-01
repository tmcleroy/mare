/* dsp_float.h -- AICA DSP 16-bit memory float format, shared by the model and the console test cases.
 * Measured: tests/dsp_basic (C2, A), tests/dsp_unpack (all 65536 words), tests/dsp_pack (all 2^24 inputs). */
#ifndef CAIQUE_DSP_FLOAT_H
#define CAIQUE_DSP_FLOAT_H
#include <stdint.h>

/* 24-bit value -> 16-bit float: sign, 4-bit exponent = number of leading sign-copies (max 12), 11 mantissa bits. */
static inline uint16_t dsp_pack(int32_t val) {
    int sign = (val >> 23) & 1;
    uint32_t temp = (uint32_t)(val ^ (val << 1)) & 0xFFFFFF;
    int exponent = 0;
    for (int k = 0; k < 12; k++) {
        if (temp & 0x800000) break;
        temp <<= 1;
        exponent++;
    }
    if (exponent < 12) val = (int32_t)(((uint32_t)val << exponent) & 0x3FFFFF);
    else val = (int32_t)((uint32_t)val << 11);
    val >>= 11;
    val &= 0x7FF;
    return (uint16_t)(val | (sign << 15) | (exponent << 11));
}

/* 16-bit float -> 24-bit value (sign-extended in an int32).  Exponents above 11 act as 11 with no hidden bit:
 * bit 22 is the sign (minicast/MAME put 0 there). */
static inline int32_t dsp_unpack(uint16_t f) {
    int sign = (f >> 15) & 1, exponent = (f >> 11) & 0xF, mantissa = f & 0x7FF;
    int32_t v = (sign << 23) | (mantissa << 11);
    if (exponent > 11) {
        exponent = 11;
        v |= sign << 22;
    } else {
        v |= (sign ^ 1) << 22;
    }
    v = (int32_t)((uint32_t)v << 8) >> 8;
    return v >> exponent;
}
#endif

/*
caique-rtl (https://github.com/skmp/caique-rtl, 2d9898f), MIT licence:

Copyright 2026 Stefanos Kornilios Mitsis Poiitidis

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/
