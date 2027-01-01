// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
#include "gpu_picture.h"

#include "shaders_zn.inc"
#ifdef _WIN32
#include "shaders_d3d.inc"
#endif

#include <cstdio>
#include <cstring>

#ifdef MARE_BOARD_ZN
#include "gpu_sharp.inc"
#elif defined(MARE_BOARD_MODEL2)
#include "gpu_model2.inc"
#endif
namespace mare {

GpuPicture::~GpuPicture() {
    Shutdown();
}

void GpuPicture::Shutdown() {
    if (!m_device) {
        return;
    }
    SDL_WaitForGPUIdle(m_device);
#if defined(MARE_BOARD_ZN) || defined(MARE_BOARD_MODEL2)
    if (m_compute) {
        SDL_ReleaseGPUComputePipeline(m_device, m_compute);
    }
    if (m_words) {
        SDL_ReleaseGPUBuffer(m_device, m_words);
    }
#ifdef MARE_BOARD_ZN
    if (m_large) {
        SDL_ReleaseGPUBuffer(m_device, m_large);
    }
    m_large = nullptr;
#endif
    m_compute = nullptr;
    m_words = nullptr;
    m_tried = m_failed = false;
#endif
    if (m_picture) {
        SDL_ReleaseGPUTexture(m_device, m_picture);
    }
    if (m_sharp) {
        SDL_ReleaseGPUTexture(m_device, m_sharp);
    }
    m_picture = m_sharp = nullptr;
    m_sharpW = m_sharpH = 0;
    m_showSharp = false;
    Close();
}

bool GpuPicture::Init(SDL_Window *window) {
    if (!Open(window)) {
        return false;
    }
    m_picture = MakeTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, m_w, m_h, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    SDL_GPUShader *screen = MakeShader(k_screen_zn_frag_spirv, sizeof k_screen_zn_frag_spirv, k_screen_zn_frag_msl, GPU_DXBC(k_screen_zn_frag), true, 1, 1);
    // (the base keeps the screen's shader: the window's pipeline, made again for another window)
    const bool ok = m_picture && screen && SetScreenShader(screen);
    if (!ok) {
        fprintf(stderr, "gpu: could not be set up: %s\n", SDL_GetError());
        Shutdown();
        return false;
    }
    return true;
}

void GpuPicture::Render(const uint32_t *pixels) {
    WritePicture(pixels, m_w, m_h);
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    UploadRows(copy, m_picture, 0, 0, m_w, m_h);
    SDL_EndGPUCopyPass(copy);
    SubmitWork(cmd);
}

void GpuPicture::RenderSharp(const uint32_t *pixels, int width, int height) {
    m_showSharp = false;
    if (!pixels || width <= 0 || height <= 0) {
        return;
    }
    const uint64_t from = SDL_GetTicksNS();
    if (!m_sharp || width != m_sharpW || height != m_sharpH) {
        if (m_sharp) {
            SDL_ReleaseGPUTexture(m_device, m_sharp);
        }
        m_sharp = MakeTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, width, height, SDL_GPU_TEXTUREUSAGE_SAMPLER);
        m_sharpW = width;
        m_sharpH = height;
        if (m_sharp && getenv("MARE_SHARP_TRACE")) {
            fprintf(stderr, "sharp: CPU %dx%d\n", width, height);
        }
    }
    if (!m_sharp) {
        return;
    }
    WritePicture(pixels, width, height);
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    UploadRows(copy, m_sharp, 0, 0, width, height);
    SDL_EndGPUCopyPass(copy);
    SubmitWork(cmd);
    m_showSharp = true;
    m_sharpNs += SDL_GetTicksNS() - from;
}

void GpuPicture::PresentScreen(int turn, const SDL_FRect &to) {
    const int32_t params[4] = {turn, m_showSharp, 0, 0};
    Present(m_screenPipeline, m_showSharp ? m_sharp : m_picture, params, to, true);
}

void GpuPicture::ScreenToPixels(int turn, int width, int height, std::vector<uint32_t> &out) {
    const int32_t params[4] = {turn, m_showSharp, 0, 0};
    PresentToPixels(m_screenPipeline, m_showSharp ? m_sharp : m_picture, params, width, height, out);
}

void GpuPicture::ReadScreen(uint32_t *out) {
    Download(m_picture, 0, 0, m_w, m_h, out, m_w * m_h * 4);
}

void GpuPicture::StartScreenRead(int which) {
    StartRead(which, m_picture, 0, 0, m_w, m_h, m_w * m_h * 4);
}

bool GpuPicture::EndScreenRead(int which, uint32_t *out) {
    return EndRead(which, out, m_w * m_h * 4);
}

} // namespace mare
