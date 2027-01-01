// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Two passes sent to the tile accelerator, TA_LIST_CONT between them (machine/ta_passes.h): a render draws those its
// region array points at, and both when it points at both or at none
#include "../machine/pvr.h"
#include "../video/ta_scene.h"

#include <cstdio>
#include <cstring>
#include <memory>

using namespace naomicomp;

namespace {
uint32_t Bits(float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

// An opaque triangle with its first corner at `x`, and the list's end
void Send(Pvr &pvr, float x) {
    std::vector<unsigned> ends;
    const uint32_t header[8] = {4u << 29, 7u << 29, 0x20800000u, 0, 0, 0, 0, 0};
    pvr.TaWrite(header, ends);
    for (int i = 0; i < 3; i++) {
        const uint32_t v[8] = {7u << 29 | (i == 2 ? 1u << 28 : 0), Bits(x + (i == 1 ? 50.f : 0.f)), Bits(i == 2 ? 60.f : 10.f), Bits(1.f), 0, 0, 0xFFFFFFFFu, 0};
        pvr.TaWrite(v, ends);
    }
    const uint32_t end[8] = {};
    pvr.TaWrite(end, ends);
}

// The region array: one tile an opaque list pointer (0x80000000: none)
void Region(Pvr &pvr, std::initializer_list<uint32_t> pointers) {
    uint32_t at = 0x100000;
    size_t n = 0;
    for (const uint32_t pointer : pointers) {
        const uint32_t words[6] = {++n == pointers.size() ? 0x80000000u : 0, pointer, 0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u};
        for (const uint32_t w : words) {
            std::memcpy(&pvr.vram[Pvr::Map32(at)], &w, 4);
            at += 4;
        }
    }
}

int wrong = 0;
void Expect(Pvr &pvr, const char *what, std::initializer_list<float> at) {
    pvr.WriteRegister(0x014, 0xFFFFFFFFu);
    ta::Scene scene(pvr);
    scene.Parse(pvr.renderData);
    bool good = scene.lists[0].size() == at.size();
    for (size_t i = 0; good && i < at.size(); i++) {
        good = scene.lists[0][i].v[0].x == at.begin()[i];
    }
    printf("%s: %s (%zu triangles)\n", what, good ? "ok" : "WRONG", scene.lists[0].size());
    wrong += !good;
}
} // namespace

int main() {
    auto pvr = std::make_unique<Pvr>();
    pvr->WriteRegister(0x07C, 1u << 21); // (six words a tile)
    pvr->WriteRegister(0x02C, 0x100000);
    pvr->WriteRegister(0x140, 0x00111313);
    pvr->WriteRegister(0x13C, 0x000E0013);
    pvr->WriteRegister(0x124, 0x250000);
    pvr->WriteRegister(0x144, 0x80000000u);
    Send(*pvr, 100);
    Region(*pvr, {0x250000});
    Expect(*pvr, "one pass", {100});
    pvr->WriteRegister(0x13C, 0x0007000F);
    pvr->WriteRegister(0x124, 0x26A000); // (its lists: 128 tiles of 352 bytes, to 0x275000)
    pvr->WriteRegister(0x160, 0x80000000u);
    Send(*pvr, 200);
    Region(*pvr, {0x80000000u, 0x252080});
    Expect(*pvr, "the first of two", {100});
    Region(*pvr, {0x26A000, 0x274F80});
    Expect(*pvr, "the second of two", {200});
    Region(*pvr, {0x252080, 0x26A000});
    Expect(*pvr, "both", {100, 200});
    Region(*pvr, {0x275000});
    Expect(*pvr, "past the second's lists", {100});
    Region(*pvr, {0x80000000u});
    Expect(*pvr, "none pointed at: both, as before", {100, 200});
    return wrong != 0;
}
