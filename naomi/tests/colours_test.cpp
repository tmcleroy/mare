// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Unit tests for runtime/colours.h: PowerVR2 palette format round-trips (ARGB1555, RGB565, ARGB4444, ARGB8888) and
// RepaintRow (exact match, glow preservation, fade/flash scaling, alpha preservation).
#include "../runtime/colours.h"

#include "../video/model_view.h"

#include <cstdio>
#include <cstdlib>

using namespace naomicomp::colours;

namespace {

void Check(bool ok, const char *what) {
    if (!ok) {
        fprintf(stderr, "colours_test FAIL: %s\n", what);
        exit(1);
    }
}

void TestRoundTrips() {
    for (uint32_t raw = 0; raw <= 0xFFFF; raw++) {
        Check(Pack(Unpack(raw, Format::Argb1555), Format::Argb1555, raw) == raw, "ARGB1555 round-trip");
        Check(Pack(Unpack(raw, Format::Rgb565), Format::Rgb565, raw) == raw, "RGB565 round-trip");
        Check(Pack(Unpack(raw, Format::Argb4444), Format::Argb4444, raw) == raw, "ARGB4444 round-trip");
    }
    for (uint32_t sample : {0x00000000u, 0xFF123456u, 0x80ABCDEFu, 0xFFFFFFFFu, 0x7F00FF80u}) {
        Check(Pack(Unpack(sample, Format::Argb8888), Format::Argb8888, sample) == sample, "ARGB8888 round-trip");
    }
    // Levels round-trip
    for (Format fmt : {Format::Argb1555, Format::Rgb565, Format::Argb4444, Format::Argb8888}) {
        const uint32_t q = Quantize(0x3A9CF1u, fmt);
        const uint32_t back = FromLevels(Level(q, fmt, 0), Level(q, fmt, 1), Level(q, fmt, 2), fmt);
        Check(back == q, "Level/FromLevels round-trip");
    }
}

void TestPortraits() {
    using namespace naomicomp::video;
    // Two 4-bit pieces sharing row zero and an 8-bit texture occupying the last sixteen rows.
    std::vector<uint32_t> data(48), out;
    for (unsigned i : {0u, 16u, 32u}) {
        data[i] = 0x80000008u;
        data[i + 3] = i == 32 ? (6u << 27) | (48u << 21) : 5u << 27;
        data[i + 8] = 0xF0000000u;
    }
    Set original{}, palette{};
    original[1] = 123;
    palette[1] = 456;
    KeepPortraits(data, out, original.data(), palette.data(), [](const ModelPoly &p) { return p.index == 1; });
    Check(out.size() == data.size() && out[3] == data[3] && out[35] == data[35], "fighter and stage unchanged");
    const unsigned spare = (out[19] >> 21) & 63;
    Check(spare > 0 && spare < 48 && palette[spare * 16 + 1] == 123, "portrait borrows a free row");
    Check(palette[1] == 456 && data[19] == data[3], "edited row and original list preserved");
}

void TestRepaint() {
    uint32_t game[kInRow] = {}, own[kInRow] = {}, nowRaw[kInRow] = {}, outRaw[kInRow] = {};
    for (int i = 1; i < kInRow; i++) {
        const uint32_t v = static_cast<uint32_t>(i * 16);
        game[i] = Quantize((v << 16) | ((v / 2) << 8) | (255 - v), Format::Argb4444);
        own[i] = Quantize(((255 - v) << 16) | (v << 8) | (v / 2), Format::Argb4444);
        nowRaw[i] = Pack(game[i], Format::Argb4444, 0xA000u); // non-trivial alpha 0xA
    }
    nowRaw[0] = 0x0000u;

    // 1. Exact match preserves alpha
    Check(RepaintRow(game, own, nowRaw, Format::Argb4444, outRaw), "exact match");
    Check(outRaw[0] == 0x0000u, "entry 0 untouched");
    for (int i = 1; i < kInRow; i++) {
        Check((outRaw[i] & 0xF000u) == 0xA000u, "alpha preserved");
        Check(Unpack(outRaw[i], Format::Argb4444) == own[i], "exact own color");
    }

    // 2. Half-brightness fade scales own colors too
    uint32_t fadedRaw[kInRow] = {};
    for (int i = 1; i < kInRow; i++) {
        const uint32_t r = ((game[i] >> 16) & 0xFF) / 2;
        const uint32_t g = ((game[i] >> 8) & 0xFF) / 2;
        const uint32_t b = (game[i] & 0xFF) / 2;
        fadedRaw[i] = Pack((r << 16) | (g << 8) | b, Format::Argb4444, 0xF000u);
    }
    Check(RepaintRow(game, own, fadedRaw, Format::Argb4444, outRaw), "fade match");
    for (int i = 1; i < kInRow; i++) {
        Check((outRaw[i] & 0xF000u) == 0xF000u, "fade alpha preserved");
        const uint32_t got = Unpack(outRaw[i], Format::Argb4444);
        const int expR = static_cast<int>(((own[i] >> 16) & 0xFF) / 2);
        const int gotR = static_cast<int>((got >> 16) & 0xFF);
        Check(std::abs(gotR - expR) <= 20, "fade scaled red channel");
    }

    // 3. Glow: 2 changed entries keep live glow, others recolored
    uint32_t glowRaw[kInRow];
    std::copy_n(nowRaw, kInRow, glowRaw);
    glowRaw[14] = 0xFFFFu;
    glowRaw[15] = 0xF0F0u;
    Check(RepaintRow(game, own, glowRaw, Format::Argb4444, outRaw), "glow match");
    Check(outRaw[14] == 0xFFFFu && outRaw[15] == 0xF0F0u, "glow entries kept");
    Check(Unpack(outRaw[1], Format::Argb4444) == own[1], "non-glow entry recolored");
}

} // namespace

int main() {
    TestRoundTrips();
    TestRepaint();
    TestPortraits();
    printf("colours_test: ok\n");
    return 0;
}
