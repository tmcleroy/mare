// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// The board's picture as its software model made it, sent to the GPU each frame and turned and stretched to the window
// there (screen_tp2.frag in frontend/shaders.inc).
#pragma once

#include "gpu_base.h"

#include <vector>

namespace mare {
namespace model2 {
struct SharpList;
}
namespace zn {
struct SharpList;
}

class GpuPicture : public GpuBase {
public:
    GpuPicture(int width, int height)
        : m_w(width)
        , m_h(height) {}
    ~GpuPicture();
    bool Init(SDL_Window *window);
    void Shutdown();

    // The picture as the board made it (the size given: 320 x 240 for the GP9001; 32 bits each, red in the low byte)
    void Render(const uint32_t *pixels);
    // The same picture with more pixels, for the window alone (the Internal resolution setting); none of it: null
#ifdef MARE_COMPARE_SHARP
    void ReadSharpCheck(uint32_t *out) { Download(m_sharp, 0, 0, m_sharpW, m_sharpH, out, m_sharpW * m_sharpH * 4); }
#endif
#ifdef MARE_BOARD_ZN
    bool CanDrawSharp();
    bool DrawSharp(const zn::SharpList &list);
#elif defined(MARE_BOARD_MODEL2)
    bool CanDrawModel2();
    bool DrawModel2(const model2::SharpList &list);
#endif
    void RenderSharp(const uint32_t *pixels, int width, int height);
    bool ShowingSharp() const { return m_showSharp; }
    uint64_t SharpNs() const { return m_sharpNs; } // (the time all of those took)

    void PresentScreen(int turn, const SDL_FRect &to);
    void ScreenToPixels(int turn, int width, int height, std::vector<uint32_t> &out);
    void ReadScreen(uint32_t *out);
    void StartScreenRead(int which);
    bool EndScreenRead(int which, uint32_t *out);

    uint32_t spritesDrawn = 0;

private:
#if defined(MARE_BOARD_ZN) || defined(MARE_BOARD_MODEL2)
    SDL_GPUComputePipeline *m_compute = nullptr;
    SDL_GPUBuffer *m_words = nullptr;
    Uint32 m_capacity = 0;
    bool m_tried = false, m_failed = false;
#endif
#ifdef MARE_BOARD_ZN
    SDL_GPUBuffer *m_large = nullptr;
    int m_factor = 0;
#endif
    int m_w, m_h;
    SDL_GPUTexture *m_picture = nullptr, *m_sharp = nullptr;
    int m_sharpW = 0, m_sharpH = 0;
    bool m_showSharp = false;
    uint64_t m_sharpNs = 0;
};

} // namespace mare
