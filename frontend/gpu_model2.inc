// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "../boards/model2/sharp_list.h"
#ifdef _WIN32
#include <d3dcompiler.h>
#endif

namespace mare {
namespace {
#include "shaders_model2.inc"

#include "sharp_pipeline.inc"
} // namespace

bool GpuPicture::CanDrawModel2() {
    if (!m_tried && m_device) {
        m_tried = true;
        if (!getenv("MARE_SHARP_CPU")) {
            m_compute = SharpPipeline(m_device, 64, 1, 0);
            if (!m_compute) {
                fprintf(stderr, "sharp: using software (%s)\n", SDL_GetError());
            }
        }
    }
    return m_compute != nullptr && !m_failed;
}

bool GpuPicture::DrawModel2(const model2::SharpList &list) {
    m_showSharp = false;
    if (!CanDrawModel2()) {
        return false;
    }
    auto start = SDL_GetTicksNS();
    const int scale = list.scale, w = m_w * scale, h = m_h * scale;
    if (w <= 0 || h <= 0 || list.data.size() > UINT32_MAX / 4) {
        return false;
    }
    const Uint32 bytes = Uint32(list.data.size() * 4);
    auto allocate = [&](SDL_GPUBuffer *&buffer, Uint32 size, SDL_GPUBufferUsageFlags usage) {
        if (buffer) {
            SDL_ReleaseGPUBuffer(m_device, buffer);
        }
        SDL_GPUBufferCreateInfo info{};
        info.size = size;
        info.usage = usage;
        buffer = SDL_CreateGPUBuffer(m_device, &info);
    };
    if (!m_words || bytes > m_capacity) {
        m_capacity = std::max(bytes, 4u << 20);
        allocate(m_words, m_capacity, SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ);
    }
    if (!m_sharp || w != m_sharpW || h != m_sharpH) {
        if (m_sharp) {
            SDL_ReleaseGPUTexture(m_device, m_sharp);
        }
        m_sharp = MakeTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, w, h, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE);
        m_sharpW = w;
        m_sharpH = h;
        if (m_sharp && getenv("MARE_SHARP_TRACE")) {
            fprintf(stderr, "sharp: GPU %dx%d\n", w, h);
        }
    }
    auto fail = [&] {
        m_failed = true;
        fprintf(stderr, "sharp: falling back to software: %s\n", SDL_GetError());
        return false;
    };
    if (!m_words || !m_sharp) {
        return fail();
    }
    auto *mapped = MapUpload(bytes);
    if (!mapped) {
        return fail();
    }
    memcpy(mapped, list.data.data(), bytes);
    SDL_UnmapGPUTransferBuffer(m_device, m_upload);
    auto *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    if (!cmd) {
        return fail();
    }
    auto *copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation src{m_upload, m_uploadOffset};
    SDL_GPUBufferRegion dest{m_words, 0, bytes};
    SDL_UploadToGPUBuffer(copy, &src, &dest, true);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUStorageTextureReadWriteBinding target{};
    target.texture = m_sharp;
    int32_t params[4] = {scale, m_w, m_h, int(list.across)};
    SDL_PushGPUComputeUniformData(cmd, 0, params, sizeof params);
    auto *pass = SDL_BeginGPUComputePass(cmd, &target, 1, nullptr, 0);
    SDL_BindGPUComputePipeline(pass, m_compute);
    SDL_BindGPUComputeStorageBuffers(pass, 0, &m_words, 1);
    SDL_DispatchGPUCompute(pass, list.across, unsigned(h), 1);
    SDL_EndGPUComputePass(pass);
    SubmitWork(cmd);
    m_sharpNs += SDL_GetTicksNS() - start;
    m_showSharp = true;
    return true;
}
} // namespace mare
