// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Only the comparison executable reads the result back. Replay the words kept
// by SharpPicture, including the same starting state on a restore.
#pragma once
#include "../frontend/gpu_picture.h"
#include "../frontend/png_write.h"

struct SharpCheck {
    mare::GpuPicture gpu{256, 240};
    mare::zn::Gpu copy;
    mare::zn::SharpList list;
    std::unique_ptr<mare::zn::SharpPicture> card;
    std::vector<uint32_t> got, unused;
    const std::vector<uint64_t> *words = nullptr;
    unsigned compared = 0, changed = 0;
    uint64_t differences = 0;
    size_t worst = 0;
    uint64_t worstFrame = 0;
    bool Start(int scale) {
        if (scale < 1 || scale > 4 || !SDL_Init(SDL_INIT_VIDEO) || (scale > 1 && (!gpu.Init(nullptr) || !gpu.CanDrawSharp()))) {
            return false;
        }
        if (scale > 1) {
            card = std::make_unique<mare::zn::SharpPicture>(scale, 1, &list);
        }
        return true;
    }
    std::unique_ptr<mare::GpuPicture> native;
    int nativeWidth = 0, nativeHeight = 0;
    bool Native(const mare::zn::Gpu &board, uint64_t frame) {
        int w, h;
        board.Show(unused, w, h);
        if (!native || w != nativeWidth || h != nativeHeight) {
            native = std::make_unique<mare::GpuPicture>(w, h);
            if (!native->Init(nullptr)) {
                return false;
            }
            nativeWidth = w;
            nativeHeight = h;
        }
        native->Render(unused.data());
        got.resize(unused.size());
        native->ReadScreen(got.data());
        ++compared;
        if (got != unused) {
            WritePng("failed-native.png", got.data(), w, h);
        }
        return got == unused;
    }
    void Begin(const mare::zn::Gpu &board) {
        words = board.record;
        copy = board;
        copy.record = nullptr;
        card->Begin(copy);
    }
    bool Check(const mare::zn::Gpu &board, const std::vector<uint32_t> &want, int width, int height, uint64_t frame) {
        if (!words) {
            return false;
        }
        *copy.record = *words;
        card->End(copy);
        int w, h;
        card->Show(board, unused, w, h);
        if (w != width || h != height || !gpu.DrawSharp(list)) {
            return false;
        }
        // Check the exact texture, without the window's resampling or rotation.
        got.resize(want.size());
        gpu.ReadSharpCheck(got.data());
        size_t delta = 0;
        int peak = 0;
        for (size_t i = 0; i < want.size(); i++) {
            if (want[i] == got[i]) {
                continue;
            }
            delta++;
            for (int shift : {0, 8, 16}) {
                peak = std::max(peak, std::abs(int((want[i] >> shift) & 255) - int((got[i] >> shift) & 255)));
            }
        }
        compared++;
        differences += delta;
        changed += delta != 0;
        if (delta) {
            printf("frame %llu: %zu of %zu differ, peak %d\n", (unsigned long long)frame, delta, want.size(), peak);
        }
        // Bound disk use independently of how long the comparison runs.
        if (delta > worst) {
            if (!WritePng("worst-gpu.png", got.data(), w, h) || !WritePng("worst-cpu.png", want.data(), w, h)) {
                return false;
            }
            worst = delta;
            worstFrame = frame;
        }
        return true;
    }
    void Report() const {
        if (worst) {
            printf("worst frame %llu\n", (unsigned long long)worstFrame);
        }
        printf("compared %u frames, %u changed, %llu different pixels, worst %zu\n", compared, changed, (unsigned long long)differences, worst);
    }
};
