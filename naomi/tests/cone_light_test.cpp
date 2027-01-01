// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A light with a cone (machine/elan.cpp) lights what is in front of it. The one here takes opacity away: Virtua Fighter 4's,
// which stands behind the camera and makes what comes between it and the fighters see-through
#include "../machine/elan.h"

#include <cstdio>
#include <cstring>
#include <vector>

using namespace naomicomp;

namespace {
uint32_t Bits(float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

struct Board : Elan::Host {
    std::vector<uint32_t> bases; // (each vertex's colour)
    void ElanTaPacket(const uint32_t *packet) override {
        if (packet[0] >> 29 == 7) {
            bases.push_back(packet[6]);
        }
    }
    bool ElanTaSecondHalf() const override {
        return false;
    }
    int ElanTaListType() const override {
        return 2;
    }
    void ElanListEnd(unsigned) override {
    }
    void ElanToVideo(uint32_t, const uint8_t *, uint32_t) override {
    }
    const uint8_t *ElanMainRam(uint32_t, uint32_t) override {
        return nullptr;
    }
    uint32_t ElanDmaSource() const override {
        return 0;
    }
};

// The opacity a small triangle at (x, 0), `away` in front of the camera, comes out with; -1: not drawn, or not one for all of it
int Opacity(float x, float away) {
    static Elan elan;
    Board board;
    elan.Power();
    const auto command = [&](const std::vector<uint32_t> &words) {
        for (uint32_t i = 0; i < 8; i++) {
            elan.WindowWrite(board, i * 4, words[i]);
        }
    };
    command({0x08000400, 0x000002B0, 0x40004000, 0xFFFFFFFF, 0, 0x40004000, 0xFFFFFFFF, 0});                                       // the light model: light 14
    command({0x080004E0, 0x7F7F7F6E, 0x7C001A80, 0, Bits(0.21f), Bits(5.f), 0x4339C1A8, 0xC1AA3F98});                             // the light
    std::vector<uint32_t> list = {0x888C070E, 0x80800000, 0x9418A4ED, 0, 0, 0, 0x00A, 3};
    for (int i = 0; i < 3; i++) {
        const std::vector<uint32_t> v = {(7u << 29 | (i == 2 ? 1u << 28 : 0)) | 0x7F0000u, Bits(x + (i == 1 ? 0.01f : 0.f)), Bits(i == 2 ? 0.01f : 0.f), Bits(away), 0, 0};
        list.insert(list.end(), v.begin(), v.end());
    }
    list.resize((list.size() + 7) / 8 * 8);
    std::memcpy(elan.ram.data() + 0x1000, list.data(), list.size() * 4);
    command({0x08000800, 1u << 27, 0, 0, 0x1000, 0, static_cast<uint32_t>(32 + 24 * 3), 0});
    if (board.bases.empty()) {
        return -1;
    }
    for (const uint32_t base : board.bases) {
        if (base >> 24 != board.bases[0] >> 24) {
            return -1;
        }
    }
    return static_cast<int>(board.bases[0] >> 24);
}
} // namespace

int main() {
    int bad = 0;
    const auto check = [&](const char *what, int got, bool ok) {
        printf("%s: opacity %d%s\n", what, got, ok ? "" : " WRONG");
        bad += !ok;
    };
    const int close = Opacity(0, 1), far = Opacity(0, 20), aside = Opacity(3, 1);
    check("in the cone, close", close, close >= 0 && close <= 2);
    check("in the cone, past its reach", far, far == 255);
    check("beside the cone", aside, aside == 255);
    printf(bad ? "cone light: %d WRONG\n" : "cone light: all right\n", bad);
    return bad != 0;
}
