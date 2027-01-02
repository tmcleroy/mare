// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "gpu_render.h"
#include "waits.h"

#include "png_write.h"
#include "backdrop.h"
#include "../video/wide.h"

#include "../machine/pvr.h"
#include "../video/ta_scene.h"

#include <vector>
#include <cstdlib>
#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace naomicomp {

namespace {
#include "../video/shaders.inc"
#ifdef _WIN32
#include "../video/shaders_d3d.inc"
#define GPU_DXBC(name) name##_dxbc, sizeof name##_dxbc
#else
#define GPU_DXBC(name) nullptr, 0
#endif

    enum : uint32_t {
        kParamBase = 0x020,
        kFbWSof1 = 0x060,
        kFbRSof1 = 0x050,
        kFbXClip = 0x068,
        kFbYClip = 0x06C,
        kIspBackgroundDepth = 0x088,
        kIspBackgroundTag = 0x08C,
        kIspFeedCfg = 0x098,
        kPtAlphaRef = 0x11C,
        kShadowScale = 0x074,
        kFogColour = 0x0B0,
        kFogVertex = 0x0B4,
        kFogDensity = 0x0B8,
        kClampMax = 0x0BC,
        kClampMin = 0x0C0,
        kFogTable = 0x200,
        kGlobTileClip = 0x13C,
        kPalRamCtrl = 0x108,
    };
    constexpr uint32_t kFlagTextured = 4, kFlagOffset = 8, kFlagIgnoreTexAlpha = 16, kFlagPunch = 32, kFlagFog = 6, kFlagClamp = 256, kFlagSecondPass = 512, kFlagHides = 1024, kFlagBias = 11, kFlagLevels = 1u << 15, kFlagBetween = 1u << 16, kFlagSmooth = 1u << 17;

    SDL_GPUBlendFactor Factor(unsigned instruction, bool source) {
        switch (instruction) {
        case 0: return SDL_GPU_BLENDFACTOR_ZERO;
        case 1: return SDL_GPU_BLENDFACTOR_ONE;
        case 2: return source ? SDL_GPU_BLENDFACTOR_DST_COLOR : SDL_GPU_BLENDFACTOR_SRC_COLOR;
        case 3: return source ? SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
        case 4: return SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        case 5: return SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        case 6: return SDL_GPU_BLENDFACTOR_DST_ALPHA;
        default: return SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA;
        }
    }
    // Whether the chip puts the see-through polygons in order, or the game has: said for the whole picture by a register, or, with
    // region headers of six words, by each tile's own (video/board_raster.cpp). Here the first tile's that has any, for all of
    // them. (Psyvariar 2 says it there alone: its ship showed through the flashes painted over it)
    bool SortedByChip(const Pvr &pvr) {
        constexpr uint32_t kParamCfg = 0x07C, kRegionBase = 0x02C;
        if (pvr.regs[kParamCfg >> 2] & (1u << 21)) {
            uint32_t at = pvr.regs[kRegionBase >> 2] & 0xFFFFFC;
            for (int n = 0; n < 4096; n++, at += 24) {
                const uint32_t word = pvr.Read32(at);
                if (!(pvr.Read32(at + 12) >> 31)) { // (its see-through list)
                    return !(word & (1u << 29));
                }
                if (word >> 31) {
                    break;
                }
            }
        }
        return !(pvr.regs[kIspFeedCfg >> 2] & 1);
    }

    SDL_GPUCompareOp Compare(unsigned mode) {
        static const SDL_GPUCompareOp kOps[8] = {SDL_GPU_COMPAREOP_NEVER,   SDL_GPU_COMPAREOP_LESS,         SDL_GPU_COMPAREOP_EQUAL,
                                                 SDL_GPU_COMPAREOP_LESS_OR_EQUAL, SDL_GPU_COMPAREOP_GREATER, SDL_GPU_COMPAREOP_NOT_EQUAL,
                                                 SDL_GPU_COMPAREOP_GREATER_OR_EQUAL, SDL_GPU_COMPAREOP_ALWAYS};
        return kOps[mode & 7];
    }
} // namespace

namespace {
    // (a line for each scene past a limit, and every 600 scenes the most of each so far)
    void TellOrder(const video::SeeThroughOrder::Work &took, uint64_t ns) {
        static size_t scenes = 0, over = 0, left = 0, triangles = 0, looks = 0, tests = 0;
        static double sum = 0, most = 0;
        const double ms = static_cast<double>(ns) / 1e6;
        scenes++, over += took.over, left += took.left, sum += ms, most = std::max(most, ms);
        triangles = std::max(triangles, took.triangles), looks = std::max(looks, took.looks), tests = std::max(tests, took.tests);
        if (took.over) {
            fprintf(stderr, "order: OVER at scene %zu: %zu triangles, %zu looks, %zu tests, %zu wrong, %.2f ms%s\n", scenes, took.triangles, took.looks, took.tests, took.wrong, ms,
                    took.left ? ", left as it was" : "");
        }
        if (scenes % 600 == 0) {
            fprintf(stderr, "order: %zu scenes, %zu over, %zu left as they were; the most: %zu triangles, %zu looks, %zu tests, %.2f ms; %.3f ms each\n", scenes, over, left, triangles,
                    looks, tests, most, sum / static_cast<double>(scenes));
        }
    }
} // namespace

struct TextureKey {
    ta::Texture tex;
    uint32_t tsp = 0, tcw = 0;
    uint64_t hash = 0;
};

GpuRenderer::~GpuRenderer() {
    m_listsMaker.Wait();
    if (!m_device) {
        return;
    }
    SDL_WaitForGPUIdle(m_device);
    for (auto &[k, p] : m_pipelines) {
        SDL_ReleaseGPUGraphicsPipeline(m_device, p);
    }
    for (auto &[k, s] : m_samplers) {
        SDL_ReleaseGPUSampler(m_device, s);
    }
    for (auto &[k, t] : m_decoded) {
        SDL_ReleaseGPUTexture(m_device, t.texture);
    }
    for (auto &[k, spare] : m_spare) {
        for (const Spare &t : spare) {
            SDL_ReleaseGPUTexture(m_device, t.texture);
        }
    }
    for (auto &[k, t] : m_targets) {
        SDL_ReleaseGPUTexture(m_device, t.colour);
    }
    auto release = [&](SDL_GPUTexture *t) {
        if (t) {
            SDL_ReleaseGPUTexture(m_device, t);
        }
    };
    release(m_depth);
    release(m_white);
    if (m_stage) {
        SDL_ReleaseGPUTransferBuffer(m_device, m_stage);
    }
    for (SDL_GPUTexture *t : m_flickHistory) {
        release(t);
    }
    release(m_flickOut);
    if (m_deflickerPipeline) {
        SDL_ReleaseGPUGraphicsPipeline(m_device, m_deflickerPipeline);
    }
    release(m_fallback);
    release(m_hud);
    for (ReadBack &r : m_reads) {
        for (SDL_GPUTexture *step : r.steps) {
            release(step);
        }
        if (r.buffer) {
            SDL_ReleaseGPUTransferBuffer(m_device, r.buffer);
        }
    }
    if (m_hudUpload) {
        SDL_ReleaseGPUTransferBuffer(m_device, m_hudUpload);
    }
    SetWindow(nullptr);
    for (SDL_GPUSampler *s : {m_presentSampler, m_sharpSampler}) {
        if (s) {
            SDL_ReleaseGPUSampler(m_device, s);
        }
    }
    if (m_indexBuffer) {
        SDL_ReleaseGPUBuffer(m_device, m_indexBuffer);
    }
    if (m_vertexBuffer) {
        SDL_ReleaseGPUBuffer(m_device, m_vertexBuffer);
    }
    if (m_sides) {
        SDL_ReleaseGPUTexture(m_device, m_sides);
    }
    if (m_upload) {
        SDL_ReleaseGPUTransferBuffer(m_device, m_upload);
    }
    for (SDL_GPUShader *s : {m_pvrVert, m_pvrFrag, m_presentVert, m_presentFrag, m_hudFrag, m_backdropFrag}) {
        if (s) {
            SDL_ReleaseGPUShader(m_device, s);
        }
    }
    SDL_DestroyGPUDevice(m_device);
}

SDL_GPUShader *GpuRenderer::Shader(SDL_GPUShaderStage stage, const unsigned char *spirv, size_t spirvSize, const char *msl,
                                   const unsigned char *dxbc, size_t dxbcSize,
                                   uint32_t samplers, uint32_t uniforms) {
    SDL_GPUShaderCreateInfo info{};
    info.stage = stage;
    info.num_samplers = samplers;
    info.num_uniform_buffers = uniforms;
    if (SDL_GetGPUShaderFormats(m_device) & SDL_GPU_SHADERFORMAT_MSL) {
        info.format = SDL_GPU_SHADERFORMAT_MSL;
        info.code = reinterpret_cast<const Uint8 *>(msl);
        info.code_size = strlen(msl);
        info.entrypoint = "main0";
    } else if (dxbc && (SDL_GetGPUShaderFormats(m_device) & SDL_GPU_SHADERFORMAT_DXBC)) {
        info.format = SDL_GPU_SHADERFORMAT_DXBC;
        info.code = dxbc;
        info.code_size = dxbcSize;
        info.entrypoint = "main";
    } else {
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.code = spirv;
        info.code_size = spirvSize;
        info.entrypoint = "main";
    }
    SDL_GPUShader *shader = SDL_CreateGPUShader(m_device, &info);
    if (!shader) {
        fprintf(stderr, "gpu: shader: %s\n", SDL_GetError());
    }
    return shader;
}

bool GpuRenderer::Init(SDL_Window *window, unsigned renderScale) {
    m_window = window;
    scale = std::max(1u, renderScale);
#ifdef _WIN32
    constexpr SDL_GPUShaderFormat formats = SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXBC; // (Direct3D 12, where there is no Vulkan)
#else
    constexpr SDL_GPUShaderFormat formats = SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV;
#endif
    m_device = SDL_CreateGPUDevice(formats, false, nullptr);
    m_window = nullptr;
    if (!m_device) {
        fprintf(stderr, "gpu: %s\n", SDL_GetError());
        return false;
    }
#ifdef _WIN32
    printf("gpu: %s\n", SDL_GetGPUDeviceDriver(m_device)); // (Vulkan or Direct3D 12: for a player's log)
    fflush(stdout);
#endif
    m_pvrVert = Shader(SDL_GPU_SHADERSTAGE_VERTEX, k_pvr_vert_spirv, sizeof(k_pvr_vert_spirv), k_pvr_vert_msl, GPU_DXBC(k_pvr_vert), 0, 1);
    m_pvrFrag = Shader(SDL_GPU_SHADERSTAGE_FRAGMENT, k_pvr_frag_spirv, sizeof(k_pvr_frag_spirv), k_pvr_frag_msl, GPU_DXBC(k_pvr_frag), 1, 1);
    m_presentVert = Shader(SDL_GPU_SHADERSTAGE_VERTEX, k_present_vert_spirv, sizeof(k_present_vert_spirv), k_present_vert_msl, GPU_DXBC(k_present_vert), 0, 1);
    m_presentFrag = Shader(SDL_GPU_SHADERSTAGE_FRAGMENT, k_present_frag_spirv, sizeof(k_present_frag_spirv), k_present_frag_msl, GPU_DXBC(k_present_frag), 1, 0);
    m_hudFrag = Shader(SDL_GPU_SHADERSTAGE_FRAGMENT, k_hud_frag_spirv, sizeof(k_hud_frag_spirv), k_hud_frag_msl, GPU_DXBC(k_hud_frag), 1, 0);
    m_backdropFrag = Shader(SDL_GPU_SHADERSTAGE_FRAGMENT, k_backdrop_frag_spirv, sizeof(k_backdrop_frag_spirv), k_backdrop_frag_msl, GPU_DXBC(k_backdrop_frag), 1, 1);
    m_deflickerFrag = Shader(SDL_GPU_SHADERSTAGE_FRAGMENT, k_deflicker_frag_spirv, sizeof(k_deflicker_frag_spirv), k_deflicker_frag_msl, GPU_DXBC(k_deflicker_frag), 3, 0);
    if (m_deflickerFrag && m_presentVert) {
        // (Flicker blend's pass: into a texture of the pictures' own format)
        SDL_GPUColorTargetDescription target{};
        target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = m_presentVert;
        info.fragment_shader = m_deflickerFrag;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.target_info.num_color_targets = 1;
        info.target_info.color_target_descriptions = &target;
        m_deflickerPipeline = SDL_CreateGPUGraphicsPipeline(m_device, &info);
    }
    if (SDL_GPUTextureSupportsFormat(m_device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) {
        m_depthFormat = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
    }
    if (!m_pvrVert || !m_pvrFrag || !m_presentVert || !m_presentFrag || !m_hudFrag || !SetWindow(window)) {
        return false;
    }
    SDL_GPUSamplerCreateInfo s{};
    s.min_filter = s.mag_filter = SDL_GPU_FILTER_LINEAR;
    s.address_mode_u = s.address_mode_v = s.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    m_presentSampler = SDL_CreateGPUSampler(m_device, &s);
    s.min_filter = s.mag_filter = SDL_GPU_FILTER_NEAREST;
    m_sharpSampler = SDL_CreateGPUSampler(m_device, &s);
    // A white texel for untextured polygons
    SDL_GPUTextureCreateInfo t{};
    t.type = SDL_GPU_TEXTURETYPE_2D;
    t.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    t.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    t.width = t.height = 1;
    t.layer_count_or_depth = 1;
    t.num_levels = 1;
    m_white = SDL_CreateGPUTexture(m_device, &t);
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    const uint32_t white = 0xFFFFFFFFu;
    Upload(cmd, m_white, &white, 1, 1);
    SDL_SubmitGPUCommandBuffer(cmd);
    return m_presentSampler && m_sharpSampler && m_white;
}

std::string GpuRenderer::CardName() const {
    if (!m_device) {
        return "";
    }
    const char *const driver = SDL_GetGPUDeviceDriver(m_device);
    return std::string(driver ? driver : "") + " " + SDL_GetStringProperty(SDL_GetGPUDeviceProperties(m_device), SDL_PROP_GPU_DEVICE_NAME_STRING, "");
}

void GpuRenderer::SetVsync(bool on) {
    if (on != m_vsync) {
        m_vsync = on;
        ApplyVsync();
    }
}

void GpuRenderer::ApplyVsync() {
    if (!m_device || !m_window) {
        return;
    }
    SDL_GPUPresentMode mode = SDL_GPU_PRESENTMODE_VSYNC;
    for (const SDL_GPUPresentMode other : {SDL_GPU_PRESENTMODE_IMMEDIATE, SDL_GPU_PRESENTMODE_MAILBOX}) {
        if (!m_vsync && mode == SDL_GPU_PRESENTMODE_VSYNC && SDL_WindowSupportsGPUPresentMode(m_device, m_window, other)) {
            mode = other;
        }
    }
    SDL_SetGPUSwapchainParameters(m_device, m_window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode);
}

bool GpuRenderer::SetWindow(SDL_Window *window) {
    if (!m_device) {
        return false;
    }
    if (m_window && m_window != window) {
        SDL_WaitForGPUIdle(m_device);
        ReleaseBackdropTextures();
        for (SDL_GPUGraphicsPipeline **p : {&m_present, &m_hudPipeline, &m_backdropPipeline}) {
            if (*p) {
                SDL_ReleaseGPUGraphicsPipeline(m_device, *p);
                *p = nullptr;
            }
        }
        SDL_ReleaseWindowFromGPUDevice(m_device, m_window);
        m_window = nullptr;
    }
    if (!window || m_window == window) {
        return true;
    }
    if (!SDL_ClaimWindowForGPUDevice(m_device, window)) {
        fprintf(stderr, "gpu: %s\n", SDL_GetError());
        return false;
    }
    m_window = window;
    ApplyVsync();
    // The picture onto the window, and the readouts over it (their alpha as how much shows)
    SDL_GPUColorTargetDescription target{};
    target.format = SDL_GetGPUSwapchainTextureFormat(m_device, window);
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = m_presentVert;
    info.fragment_shader = m_presentFrag;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.target_info.num_color_targets = 1;
    info.target_info.color_target_descriptions = &target;
    m_present = SDL_CreateGPUGraphicsPipeline(m_device, &info);
    info.fragment_shader = m_hudFrag;
    target.blend_state.enable_blend = true;
    target.blend_state.src_color_blendfactor = target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    target.blend_state.dst_color_blendfactor = target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    target.blend_state.color_blend_op = target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    m_hudPipeline = SDL_CreateGPUGraphicsPipeline(m_device, &info);
    // The backdrop's passes (no blending), into textures in the window's format and then into the window
    m_swapFormat = target.format;
    target.blend_state = {};
    info.fragment_shader = m_backdropFrag;
    m_backdropPipeline = SDL_CreateGPUGraphicsPipeline(m_device, &info);
    return m_present && m_hudPipeline && m_backdropPipeline;
}

SDL_GPUGraphicsPipeline *GpuRenderer::Pipeline(uint32_t key) {
    const unsigned src = key & 7, dst = (key >> 3) & 7, depthMode = (key >> 6) & 7, stage = key >> kStage;
    const bool depthWrite = key & (1u << 9), blend = key & (1u << 10);
    if (const auto it = m_pipelines.find(key); it != m_pipelines.end()) {
        return it->second;
    }
    SDL_GPUVertexAttribute attributes[8] = {
        {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(Vertex, x)},
        {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Vertex, u)},
        {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, base)},
        {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(Vertex, offs)},
        {4, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, offsetof(Vertex, flags)},
        {5, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, offsetof(Vertex, clip)},
        {6, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 0},
        {7, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 4 * sizeof(float)},
    };
    SDL_GPUVertexBufferDescription buffers[2] = {};
    buffers[0].slot = 0;
    buffers[0].pitch = sizeof(Vertex);
    buffers[0].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    buffers[1].slot = 1;
    buffers[1].pitch = sizeof(Plane);
    buffers[1].input_rate = fineDepth ? SDL_GPU_VERTEXINPUTRATE_VERTEX : SDL_GPU_VERTEXINPUTRATE_INSTANCE; // (one for all)
    SDL_GPUColorTargetDescription target{};
    target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    if (blend) {
        target.blend_state.enable_blend = true;
        target.blend_state.src_color_blendfactor = Factor(src, true);
        target.blend_state.dst_color_blendfactor = Factor(dst, false);
        target.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        target.blend_state.src_alpha_blendfactor = Factor(src, true);
        target.blend_state.dst_alpha_blendfactor = Factor(dst, false);
        target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = m_pvrVert;
    info.fragment_shader = m_pvrFrag;
    info.vertex_input_state.vertex_buffer_descriptions = buffers;
    info.vertex_input_state.num_vertex_buffers = 2;
    info.vertex_input_state.vertex_attributes = attributes;
    info.vertex_input_state.num_vertex_attributes = 8;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE; // (culled before, as the ISP says)
    info.rasterizer_state.enable_depth_clip = false;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = depthWrite;
    info.depth_stencil_state.compare_op = Compare(depthMode);
    info.target_info.num_color_targets = 1;
    info.target_info.color_target_descriptions = &target;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = m_depthFormat;
    if (stage == kDepthFirst) {
        target.blend_state.enable_color_write_mask = true;
        target.blend_state.color_write_mask = 0;
    } else if (stage != kPolygons) {
        // A pixel is in a volume when an odd number of its sides are in front of what is seen there: bit 1 turned round by
        // each side, and made into bit 0 (it is in one of them) at the volume's end
        SDL_GPUDepthStencilState &d = info.depth_stencil_state;
        d.enable_stencil_test = true;
        d.compare_mask = stage == kInVolume ? 1 : 2;
        d.write_mask = stage == kVolumeEnd ? 3 : stage == kInVolume ? 0 : 2;
        SDL_GPUStencilOpState &s = d.front_stencil_state;
        s.fail_op = s.depth_fail_op = s.pass_op = SDL_GPU_STENCILOP_KEEP;
        s.compare_op = stage == kVolumeSide ? SDL_GPU_COMPAREOP_ALWAYS : stage == kInVolume ? SDL_GPU_COMPAREOP_EQUAL : SDL_GPU_COMPAREOP_NOT_EQUAL;
        if (stage != kInVolume) {
            s.pass_op = stage == kVolumeSide ? SDL_GPU_STENCILOP_INVERT : SDL_GPU_STENCILOP_REPLACE; // (by the reference, 1)
            target.blend_state.enable_color_write_mask = true;
            target.blend_state.color_write_mask = 0;
        }
        d.back_stencil_state = s;
    }
    const uint64_t from = SDL_GetTicksNS();
    SDL_GPUGraphicsPipeline *pipeline = SDL_CreateGPUGraphicsPipeline(m_device, &info);
    if (static const bool told = getenv("NAOMICOMP_FRAME_TIMES") != nullptr; told) { // (checks: main.cpp's frame times)
        fprintf(stderr, "gpu: pipeline %x made in %.1f ms, drawn picture %llu\n", key, static_cast<double>(SDL_GetTicksNS() - from) / 1e6,
                static_cast<unsigned long long>(m_frame));
    }
    if (!pipeline) {
        fprintf(stderr, "gpu: pipeline: %s\n", SDL_GetError());
    }
    m_pipelines[key] = pipeline;
    return pipeline;
}

SDL_GPUSampler *GpuRenderer::Sampler(uint32_t key) {
    const bool linear = key & 1;
    const unsigned u = (key >> 1) & 3, v = (key >> 3) & 3;
    if (const auto it = m_samplers.find(key); it != m_samplers.end()) {
        return it->second;
    }
    auto mode = [](unsigned m) {
        return m == 1 ? SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE : m == 2 ? SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    };
    SDL_GPUSamplerCreateInfo info{};
    info.min_filter = info.mag_filter = linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
    info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    if (key & 32) {
        info.max_lod = 16; // (the pixel shader says which)
    }
    info.address_mode_u = mode(u);
    info.address_mode_v = mode(v);
    info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    SDL_GPUSampler *sampler = SDL_CreateGPUSampler(m_device, &info);
    m_samplers[key] = sampler;
    return sampler;
}

void GpuRenderer::Upload(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture, const void *pixels, uint32_t width, uint32_t height, uint32_t level) {
    // Rows of 256 bytes' multiples under Direct3D 12, as Stage has them: a widescreen picture's (854 across) aren't, and SDL then
    // reads them back out of the card's upload memory, which is slow, into a buffer of its own
    static const bool whole = std::strcmp(SDL_GetGPUDeviceDriver(m_device), "direct3d12") == 0;
    const uint32_t row = whole ? (width + 63) & ~63u : width, bytes = row * height * 4;
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = bytes;
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(m_device, &info);
    void *map = SDL_MapGPUTransferBuffer(m_device, transfer, false);
    if (row == width) {
        std::memcpy(map, pixels, bytes);
    } else {
        const uint32_t *const from = static_cast<const uint32_t *>(pixels);
        for (uint32_t y = 0; y < height; y++) {
            std::copy_n(from + static_cast<size_t>(y) * width, width, static_cast<uint32_t *>(map) + static_cast<size_t>(y) * row);
        }
    }
    SDL_UnmapGPUTransferBuffer(m_device, transfer);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureTransferInfo src{};
    src.transfer_buffer = transfer;
    src.pixels_per_row = row;
    src.rows_per_layer = height;
    SDL_GPUTextureRegion dst{};
    dst.texture = texture;
    dst.mip_level = level;
    dst.w = width;
    dst.h = height;
    dst.d = 1;
    SDL_UploadToGPUTexture(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    SDL_ReleaseGPUTransferBuffer(m_device, transfer);
}

// The parts of a picture that changed, into its texture: one buffer for them all, each part's rows together and of its own
// width (SDL keeps to no other on Metal), 256 bytes' multiples under Direct3D 12 as Upload has them
void GpuRenderer::UploadParts(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture, const uint32_t *pixels, uint32_t width, const port::LayerParts &parts) {
    static const bool whole = std::strcmp(SDL_GetGPUDeviceDriver(m_device), "direct3d12") == 0;
    const auto rowOf = [&](int w) { return whole ? (static_cast<uint32_t>(w) + 63) & ~63u : static_cast<uint32_t>(w); };
    std::vector<uint32_t> starts;
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    for (const port::LayerParts::Part &p : parts.parts) {
        starts.push_back(info.size);
        info.size += (rowOf(p.w) * static_cast<uint32_t>(p.h) * 4 + 511) & ~511u;
    }
    if (!info.size) {
        return;
    }
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(m_device, &info);
    auto *map = static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(m_device, transfer, false));
    for (size_t i = 0; i < starts.size(); i++) {
        const port::LayerParts::Part &p = parts.parts[i];
        for (int y = 0; y < p.h; y++) {
            std::memcpy(map + starts[i] + static_cast<size_t>(y) * rowOf(p.w) * 4, pixels + static_cast<size_t>(p.y + y) * width + p.x,
                        static_cast<size_t>(p.w) * 4);
        }
    }
    SDL_UnmapGPUTransferBuffer(m_device, transfer);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    for (size_t i = 0; i < starts.size(); i++) {
        const port::LayerParts::Part &p = parts.parts[i];
        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = transfer;
        src.offset = starts[i];
        src.pixels_per_row = rowOf(p.w);
        src.rows_per_layer = static_cast<uint32_t>(p.h);
        SDL_GPUTextureRegion dst{};
        dst.texture = texture;
        dst.x = static_cast<uint32_t>(p.x);
        dst.y = static_cast<uint32_t>(p.y);
        dst.w = static_cast<uint32_t>(p.w);
        dst.h = static_cast<uint32_t>(p.h);
        dst.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &dst, false); // (never "cycled": the rest of the texture is kept)
    }
    SDL_EndGPUCopyPass(copy);
    SDL_ReleaseGPUTransferBuffer(m_device, transfer);
}

// (checks: what the picture's new textures took, by the part of the work; TexturesOf tells them)
static struct {
    double reading = 0, decoding = 0, making = 0, sending = 0;
    unsigned textures = 0, levels = 0, buffers = 0;
    size_t bytes = 0;
} g_newTextures;
static double MsSince(uint64_t from) {
    return static_cast<double>(SDL_GetTicksNS() - from) / 1e6;
}

// A new texture's level, sent with the picture's others: all of them in one buffer, kept from picture to picture, and one
// copy (SendStaged). A scene's first picture has hundreds, and a buffer made for each stopped the game for a third of a
// second under Direct3D 12. Each has a place of its own there, so none is written over before it is copied; rows of 256
// bytes and places of 512 are what Direct3D 12 copies from as they are (others SDL copies once more, by a buffer made for it)
void GpuRenderer::Stage(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture, const uint32_t *pixels, uint32_t width, uint32_t height, uint32_t level) {
    // Rows of 256 bytes' multiples, which Direct3D 12 copies as they are (others SDL first copies into a buffer of its own). Not
    // on Metal: SDL (3.4) ignores an upload's pixels_per_row there and reads the rows close together, so textures narrower than
    // 64 pixels came out scrambled (Dead or Alive 2's health bars)
    static const bool close = std::strcmp(SDL_GetGPUDeviceDriver(m_device), "metal") == 0;
    const uint32_t row = close ? width : (width + 63) & ~63u, bytes = (row * height * 4 + 511) & ~511u;
    if (m_stagedMap && m_stagedBytes + bytes > m_stageSize) {
        SendStaged(cmd);
    }
    if (!m_stage || bytes > m_stageSize) {
        if (m_stage) {
            SDL_ReleaseGPUTransferBuffer(m_device, m_stage); // (gone once what is still copied from it has been)
        }
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = m_stageSize = std::max(bytes, 8u << 20);
        m_stage = SDL_CreateGPUTransferBuffer(m_device, &info);
    }
    if (!m_stagedMap) {
        // (cycled: another in its place while the GPU still copies from it)
        m_stagedMap = m_stage ? static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(m_device, m_stage, true)) : nullptr;
        m_stagedBytes = 0;
        g_newTextures.buffers++;
        if (!m_stagedMap) {
            fprintf(stderr, "gpu: textures' buffer: %s\n", SDL_GetError());
            return;
        }
    }
    uint8_t *to = m_stagedMap + m_stagedBytes;
    if (row == width) {
        std::memcpy(to, pixels, static_cast<size_t>(width) * height * 4);
    } else {
        for (uint32_t y = 0; y < height; y++) {
            std::memcpy(to + static_cast<size_t>(y) * row * 4, pixels + static_cast<size_t>(y) * width, static_cast<size_t>(width) * 4);
        }
    }
    m_staged.push_back({texture, m_stagedBytes, row, width, height, level});
    m_stagedBytes += bytes;
}

void GpuRenderer::SendStaged(SDL_GPUCommandBuffer *cmd) {
    if (!m_stagedMap) {
        return;
    }
    SDL_UnmapGPUTransferBuffer(m_device, m_stage);
    m_stagedMap = nullptr;
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    for (const Staged &s : m_staged) {
        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = m_stage;
        src.offset = s.at;
        src.pixels_per_row = s.row; // (ignored on Metal, SDL 3.4: Stage has it the texture's own width there)
        src.rows_per_layer = s.height;
        SDL_GPUTextureRegion dst{};
        dst.texture = s.texture;
        dst.mip_level = s.level;
        dst.w = s.width;
        dst.h = s.height;
        dst.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &dst, false);
    }
    SDL_EndGPUCopyPass(copy);
    m_staged.clear();
}

namespace {
    // (a hash of what a texture is decoded from: 64-bit words multiplied to 128 and folded, as wyhash does)
    uint64_t Fold(uint64_t a, uint64_t b) {
        const unsigned __int128 m = static_cast<unsigned __int128>(a) * b;
        return static_cast<uint64_t>(m) ^ static_cast<uint64_t>(m >> 64);
    }
    void MixWord(uint64_t &h, uint64_t v) {
        h = Fold(h ^ v ^ 0xA0761D6478BD642Full, 0xE7037ED1A0B428DBull ^ (h >> 32));
    }
    void MixMemory(uint64_t &h, const std::vector<uint8_t> &vram, uint32_t from, size_t size) {
        MixWord(h, size);
        while (size) {
            from &= Pvr::kVramSize - 1; // (round the end, as the decoding reads)
            const size_t n = std::min<size_t>(size, Pvr::kVramSize - from);
            const uint8_t *p = vram.data() + from;
            size_t i = 0;
            for (; i + 16 <= n; i += 16) {
                uint64_t w[2];
                std::memcpy(w, p + i, 16);
                h = Fold(w[0] ^ 0xA0761D6478BD642Full ^ h, w[1] ^ 0xE7037ED1A0B428DBull) ^ (h << 7 | h >> 57);
            }
            for (; i < n; i++) {
                MixWord(h, p[i]);
            }
            from += static_cast<uint32_t>(n);
            size -= n;
        }
    }
} // namespace

namespace {
    // What a texture takes of the card's memory: Direct3D 12 gives none less than 64 KB, and most of a game's are smaller
    size_t SpareSize(size_t bytes) {
        return std::max<size_t>(bytes, 64u << 10);
    }
} // namespace

SDL_GPUTexture *GpuRenderer::TextureFor(Pvr &pvr, const TextureKey &key, SDL_GPUCommandBuffer *cmd) {
    const ta::Texture &t = key.tex;
    const bool palette = t.format == 5 || t.format == 6;
    // The video memory it is read from (and so whether that has changed since)
    const uint32_t texels = t.width * (t.twiddled ? t.height : t.height);
    uint32_t bytes = t.vq ? texels / 4 + 0x800 : t.format == 5 ? texels / 2 : t.format == 6 ? texels : (t.twiddled ? texels : t.stride * t.height) * 2;
    const uint32_t start = std::min(t.address, t.codebook) & (Pvr::kVramSize - 1);
    const uint32_t end = std::min<uint32_t>(start + bytes + (t.address - std::min(t.address, t.codebook)), Pvr::kVramSize);
    uint64_t sum = 0;
    for (uint32_t p = start >> 12; p <= (end - 1) >> 12 && p < pvr.pageGen.size(); p++) {
        sum = sum * 31 + pvr.pageGen[p];
    }
    CachedTexture &entry = m_textures[key.hash];
    entry.lastUsed = m_frame;
    if (entry.decoded && entry.pageSum == sum && (!palette || entry.paletteGen == pvr.paletteGen)) {
        entry.decoded->lastUsed = m_frame;
        return entry.decoded->texture;
    }
    entry.pageSum = sum;
    entry.paletteGen = pvr.paletteGen;
    entry.usesPalette = palette;
    // (written since, or put back: the same bytes again, as often as not)
    const uint64_t read = SDL_GetTicksNS();
    uint64_t content = 0x9E3779B97F4A7C15ull;
    MixWord(content, (static_cast<uint64_t>(t.width) << 32) | (static_cast<uint64_t>(t.height) << 16) | (t.format << 4) | (t.vq ? 2u : 0) | (t.twiddled ? 1u : 0));
    MixWord(content, t.stride);
    if (t.vq) {
        MixMemory(content, pvr.vram, t.codebook, 0x800);
        MixMemory(content, pvr.vram, t.address, static_cast<size_t>(t.width) * t.height / 4);
    } else if (t.twiddled || palette) {
        const size_t count = static_cast<size_t>(t.width) * t.height;
        MixMemory(content, pvr.vram, t.address, t.format == 5 ? (count + 1) / 2 : t.format == 6 ? count : count * 2);
    } else {
        MixMemory(content, pvr.vram, t.address, (static_cast<size_t>(t.stride) * (t.height - 1) + t.width + 1) * 2);
    }
    // (a mipmapped one's smaller levels, down to 1 x 1, are before its largest: the board's own, not made here)
    const unsigned levels = t.mipmapped ? static_cast<unsigned>(std::countr_zero(t.width)) + 1 : 1;
    if (levels > 1) {
        MixWord(content, levels);
        MixMemory(content, pvr.vram, start, t.address - start);
    }
    if (palette) {
        MixWord(content, pvr.regs[kPalRamCtrl >> 2] & 3);
        for (uint32_t i = 0; i < (t.format == 5 ? 16u : 256u); i++) {
            MixWord(content, pvr.regs[(ta::kPalette >> 2) + ((t.paletteBase + i) & 1023)]);
        }
    }
    g_newTextures.reading += MsSince(read);
    Decoded &decoded = m_decoded[content];
    entry.decoded = &decoded; // (an unordered_map's values stay where they are)
    decoded.lastUsed = m_frame;
    if (decoded.texture) {
        return decoded.texture;
    }
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = t.width;
        info.height = t.height;
        info.layer_count_or_depth = 1;
        info.num_levels = levels;
        decoded.size = static_cast<size_t>(t.width) * t.height * (levels > 1 ? 5 : 4);
        decoded.shape = static_cast<uint64_t>(t.width) << 32 | static_cast<uint64_t>(t.height) << 8 | levels;
        if (const auto spare = m_spare.find(decoded.shape); spare != m_spare.end() && !spare->second.empty()) {
            // (every level is written below, in the order of the commands: a picture still being drawn with it has it as it was)
            decoded.texture = spare->second.back().texture;
            m_spareBytes -= spare->second.back().bytes;
            spare->second.pop_back();
        } else {
            const uint64_t from = SDL_GetTicksNS();
            decoded.texture = SDL_CreateGPUTexture(m_device, &info);
            g_newTextures.making += MsSince(from);
            g_newTextures.textures++;
        }
        m_decodedBytes += decoded.size;
    }
    // Read out as the software renderer reads it
    ta::Scene scene(pvr);
    std::vector<uint32_t> rgba(static_cast<size_t>(t.width) * t.height);
    const auto send = [&](uint32_t width, uint32_t height, unsigned level) {
        const uint64_t at = SDL_GetTicksNS();
        if (static const bool each = getenv("NAOMICOMP_TEXTURES_EACH") != nullptr; each) { // (a buffer for each, to compare)
            Upload(cmd, decoded.texture, rgba.data(), width, height, level);
        } else {
            Stage(cmd, decoded.texture, rgba.data(), width, height, level);
        }
        g_newTextures.sending += MsSince(at);
        g_newTextures.levels++;
        g_newTextures.bytes += static_cast<size_t>(width) * height * 4;
    };
    for (unsigned level = 0; level < levels; level++) {
        const uint64_t began = SDL_GetTicksNS();
        if (const uint32_t size = t.width >> level; level && size < 8) {
            for (uint32_t i = 0; i < size * size; i++) {
                const uint32_t c = scene.SmallestTexel(t, key.tcw, size, i % size, i / size);
                rgba[i] = (c & 0xFF00FF00u) | ((c >> 16) & 0xFF) | ((c & 0xFF) << 16);
            }
            g_newTextures.decoding += MsSince(began);
            send(size, size, level);
            continue;
        }
        const ta::Texture from = level ? scene.Smaller(key.tsp, key.tcw, level) : t;
        // (a large one by several threads; the lists' are done, or not begun: Render)
        const unsigned rows = std::max(1u, 32768 / from.width), pieces = (from.height + rows - 1) / rows;
        Together(pieces, pieces < 2, [&](size_t i) {
            const unsigned row = static_cast<unsigned>(i) * rows;
            scene.ReadOut(from, rgba.data(), row, std::min(row + rows, from.height));
        });
        g_newTextures.decoding += MsSince(began);
        send(from.width, from.height, level);
    }
    return decoded.texture;
}

// The target for the frame buffer a render goes to
GpuRenderer::Target &GpuRenderer::TargetFor(uint32_t buffer, uint32_t width, uint32_t height, uint32_t side) {
    Target &target = m_targets[buffer];
    target.pixels.reset();
    target.lastUsed = m_frame;
    target.run = run;
    if (!target.colour || target.width != width || target.height != height) {
        if (target.colour) {
            SDL_ReleaseGPUTexture(m_device, target.colour);
        }
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        target.colour = SDL_CreateGPUTexture(m_device, &info);
        target.width = width;
        target.side = side;
        target.height = height;
    }
    return target;
}

// The board's resolution: the picture by the board's rules, worked out on the CPU
void GpuRenderer::RenderBoard(Pvr &pvr) {
    Settle(pvr);
    m_boardBuffer = pvr.regs[kFbWSof1 >> 2] & (Pvr::kVramSize - 1);
    m_boardFrame = m_frame;
    m_boardRun = run;
    m_boardDrawing = true;
    const Uint64 from = SDL_GetPerformanceCounter();
    m_boardNow = std::make_shared<BoardPicture>();
    m_boardNow->pvr = &pvr;
    m_board.Start(pvr, m_boardPixels);
    if (static const bool atOnce = getenv("NAOMICOMP_DRAW_AT_ONCE") != nullptr; atOnce) { // (to compare)
        m_board.Finish(pvr);
    }
    m_boardWait = SDL_GetPerformanceCounter() - from;
}

// (on whichever thread wants it first)
void GpuRenderer::FinishBoard(BoardPicture &picture) {
    std::lock_guard lock(picture.lock);
    if (picture.done) {
        return;
    }
    m_board.Finish(*picture.pvr);
    picture.width = static_cast<uint32_t>(m_boardPixels.width), picture.height = static_cast<uint32_t>(m_boardPixels.height);
    picture.side = static_cast<uint32_t>(m_boardPixels.side);
    picture.pixels = std::make_shared<const std::vector<uint32_t>>(std::move(m_boardPixels.pixels));
    m_boardPixels.pixels = {};
    picture.done = true;
}

// The picture being drawn, finished and in its target. The games show a picture a frame after they send it, so it is
// nearly always done by the time the window wants it
void GpuRenderer::Settle(Pvr &pvr) {
    if (m_listsDrawing) {
        m_listsMaker.Wait();
        m_listsDrawing = false;
    }
    if (!m_boardDrawing) {
        return;
    }
    m_boardDrawing = false;
    const Uint64 from = SDL_GetPerformanceCounter();
    const std::shared_ptr<BoardPicture> now = std::move(m_boardNow);
    FinishBoard(*now);
    m_boardWait += SDL_GetPerformanceCounter() - from;
    if (static const bool told = getenv("NAOMICOMP_DRAW_TIMES") != nullptr; told) {
        // (how long the game stood still for its pictures: the last 300, in ms)
        static std::vector<double> waits;
        waits.push_back(static_cast<double>(m_boardWait) * 1000 / static_cast<double>(SDL_GetPerformanceFrequency()));
        if (waits.size() == 300) {
            std::sort(waits.begin(), waits.end());
            fprintf(stderr, "pictures: waited %.2f ms at the median, %.2f for 1 in 20, %.2f at most\n", waits[150], waits[285], waits[299]);
            waits.clear();
        }
    }
    const uint32_t width = now->width, height = now->height;
    Target &target = TargetFor(m_boardBuffer, width, height, now->side);
    target.lastUsed = m_boardFrame;
    target.run = m_boardRun;
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    Upload(cmd, target.colour, now->pixels->data(), width, height);
    SDL_SubmitGPUCommandBuffer(cmd);
    target.pixels = now->pixels; // (kept, to be handed on without asking the GPU for them back: Capture)
}

uint32_t GpuRenderer::ShownBuffer(const Pvr &pvr) const {
    // (a frame or two with nothing new drawn, as the game slows down: still the newest, until the display has come to it)
    return oneFrameLess && m_newestRun && run - m_newestRun < newestFor ? m_newest : pvr.regs[kFbRSof1 >> 2] & (Pvr::kVramSize - 1);
}

uint64_t GpuRenderer::ShownRun(Pvr &pvr) {
    const uint32_t shown = ShownBuffer(pvr);
    if (m_boardDrawing && m_boardBuffer == shown) {
        return m_boardRun;
    }
    const auto it = m_targets.find(shown);
    return it != m_targets.end() ? it->second.run : 0;
}

// (checks, with main.cpp's frame times: what a step of the drawing takes, the mean and the longest of each 300 pictures, and
// each that takes over 20 ms. A step is always done by the same thread)
template <typename Work> static void Step(const char *name, uint64_t picture, Work &&work) {
    static const bool told = getenv("NAOMICOMP_FRAME_TIMES") != nullptr;
    if (!told) {
        work();
        return;
    }
    static uint64_t count = 0; // (one of each for each step: Work is each call's own type)
    static double sum = 0, most = 0;
    const uint64_t from = SDL_GetTicksNS();
    work();
    const double ms = static_cast<double>(SDL_GetTicksNS() - from) / 1e6;
    sum += ms, most = std::max(most, ms);
    if (ms > 20) {
        fprintf(stderr, "gpu: %s took %.1f ms, drawn picture %llu\n", name, ms, static_cast<unsigned long long>(picture));
    }
    if (++count == 300) {
        fprintf(stderr, "gpu: %s to drawn picture %llu: %.2f ms at the mean, %.1f at most\n", name, static_cast<unsigned long long>(picture), sum / 300, most);
        count = 0, sum = most = 0;
    }
}

void GpuRenderer::Render(Pvr &pvr) {
    if (skipDrawing) {
        return;
    }
    m_frame++;
    if (const uint32_t to = pvr.regs[kFbWSof1 >> 2]; !(to & 0x01000000u)) { // (not into a texture)
        m_newest = to & (Pvr::kVramSize - 1);
        m_newestRun = run;
    }
    if (scale == 1 && boardPicture) {
        RenderBoard(pvr);
        return;
    }
    Step("waiting for the picture before", m_frame, [&] { Settle(pvr); });
    // What is read of the board is read now: the registers the drawing needs, and every texture the lists name (decoded
    // as the video memory has it now). The lists are then made into the GPU's triangles and drawn on a thread beside the
    // game's, read where they are (the board waits for that before it replaces them: ReleaseScene); the picture is
    // waited for when it is wanted (Settle): the game goes on meanwhile
    Lists &l = m_listsNow;
    l.data = &pvr.renderData;
    l.pvr = &pvr;
    l.rounding = std::fegetround(); // (the game's thread's, which machine/sh4.cpp sets: the lists' floats as they were made here)
    l.view = pvr.wide;
    l.textControl = pvr.regs[ta::kTextControl >> 2];
    PixelsOf(pvr);
    l.sorted = SortedByChip(pvr);
    l.fineDepth = fineDepth;
    l.side = pvr.wide.pillarbox ? 0 : static_cast<uint32_t>(std::max(0, pvr.wide.side));
    const uint32_t tiles = pvr.regs[kGlobTileClip >> 2];
    l.width = std::min<uint32_t>(((tiles & 0x3F) + 1) * 32, 1280);
    l.height = std::min<uint32_t>((((tiles >> 16) & 0xF) + 1) * 32, 1024);
    l.tw = (l.width + 2 * l.side) * scale, l.th = l.height * scale;
    l.scale = scale;
    l.pixel.params[2] = static_cast<float>(scale), l.pixel.params[3] = static_cast<float>(l.side);
    l.pixel.fogColour[3] = static_cast<float>(tiles & 0x3F);
    l.buffer = pvr.regs[kFbWSof1 >> 2] & (Pvr::kVramSize - 1);
    TargetFor(l.buffer, l.tw, l.th, l.side);
    BackgroundOf(pvr);
    l.backgroundZ = ta::BackgroundDepth(pvr.regs[kIspBackgroundDepth >> 2]);
    l.xclip = pvr.regs[kFbXClip >> 2], l.yclip = pvr.regs[kFbYClip >> 2];
    {
        SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
        Step("textures", m_frame, [&] { TexturesOf(pvr, cmd); });
        SDL_SubmitGPUCommandBuffer(cmd);
    }
    if (static const bool atOnce = getenv("NAOMICOMP_DRAW_AT_ONCE") != nullptr; atOnce) { // (to compare)
        MakeLists();
        DrawLists();
        return;
    }
    // (made and drawn there: the GPU's commands are given on that thread. Until Settle the game's thread leaves alone
    // what DrawLists uses and changes: the lists, the vertices, the depth buffer, the decoded textures, the pipelines and
    // samplers; the targets it only reads, as Present does)
    m_listsDrawing = true;
    m_listsMaker.Start([this, picture = m_frame] {
        Step("lists", picture, [this] { MakeLists(); });
        Step("drawing", picture, [this] { DrawLists(); });
    });
}

// The background plane, the polygon ISP_BACKGND_T points at: its third corner's colour behind all, and where its corners'
// colours differ, those over the screen (BackgroundPolygon). (Not its texture: no game seen has one there)
void GpuRenderer::BackgroundOf(Pvr &pvr) {
    Lists &l = m_listsNow;
    const uint32_t tag = pvr.regs[kIspBackgroundTag >> 2], at = ta::BackgroundAt(pvr.regs[kParamBase >> 2], tag);
    const unsigned size = 3 + ((tag >> 24) & 7);
    for (unsigned i = 0; i < 3; i++) {
        l.backgroundWords[i] = pvr.Read32(at + i * 4);
    }
    const uint32_t isp = l.backgroundWords[0];
    const bool texture = (isp >> 25) & 1;
    uint32_t base[3];
    for (unsigned i = 0; i < 3; i++) {
        const uint32_t w = at + 12 + i * size * 4;
        ta::Vertex &v = l.backgroundCorners[i];
        v = {};
        v.x = ta::F(pvr.Read32(w)), v.y = ta::F(pvr.Read32(w + 4)), v.z = ta::F(pvr.Read32(w + 8));
        base[i] = pvr.Read32(w + 12 + (texture ? (isp & (1u << 22)) ? 4 : 8 : 0));
        v.base = ta::Unpack(base[i]);
    }
    l.background = base[2];
    static const bool flat = getenv("NAOMICOMP_BACKGROUND_FLAT") != nullptr; // (one colour, as before: to compare)
    l.backgroundPlane = !flat && !texture && ((isp >> 23) & 1) && (base[0] != base[1] || base[1] != base[2]);
}

// That plane carried on to the edges of the picture, as two triangles (the board's columns, before the picture is widened)
bool GpuRenderer::BackgroundPolygon(ta::Triangle (&out)[2]) const {
    const Lists &l = m_listsNow;
    const ta::Vertex *v = l.backgroundCorners;
    const double x1 = double(v[1].x) - v[0].x, y1 = double(v[1].y) - v[0].y, x2 = double(v[2].x) - v[0].x, y2 = double(v[2].y) - v[0].y;
    const double area = x1 * y2 - x2 * y1;
    if (!l.backgroundPlane || area == 0 || !std::isfinite(area)) {
        return false;
    }
    ta::Vertex corner[4];
    for (int i = 0; i < 4; i++) {
        ta::Vertex &c = corner[i];
        c.x = i & 1 ? static_cast<float>(l.width + l.side) : -static_cast<float>(l.side), c.y = i & 2 ? static_cast<float>(l.height) : 0;
        const double dx = double(c.x) - v[0].x, dy = double(c.y) - v[0].y, b = (dx * y2 - x2 * dy) / area, d = (x1 * dy - dx * y1) / area;
        const double part[3] = {(1 - b - d) * v[0].z, b * v[1].z, d * v[2].z}, z = part[0] + part[1] + part[2];
        if (!(z > 0) || !std::isfinite(z)) {
            return false;
        }
        c.z = static_cast<float>(z);
        for (float ta::Colour::*f : {&ta::Colour::a, &ta::Colour::r, &ta::Colour::g, &ta::Colour::b}) {
            c.base.*f = static_cast<float>((part[0] * (v[0].base.*f) + part[1] * (v[1].base.*f) + part[2] * (v[2].base.*f)) / z);
        }
    }
    for (int i = 0; i < 2; i++) {
        out[i] = {};
        for (int k = 0; k < 3; k++) {
            out[i].v[k] = corner[i + k];
        }
    }
    return true;
}

// The registers the pixel shader needs, as it has them
void GpuRenderer::PixelsOf(Pvr &pvr) {
    Lists &l = m_listsNow;
    auto colour = [&](uint32_t reg, float (&out)[4]) {
        const uint32_t c = pvr.regs[reg >> 2];
        for (unsigned i = 0; i < 4; i++) {
            out[i] = ((c >> (i == 3 ? 24 : 16 - 8 * i)) & 0xFF) / 255.0f;
        }
    };
    colour(kFogColour, l.pixel.fogColour);
    colour(kFogVertex, l.pixel.fogVertex);
    colour(kClampMax, l.pixel.clampMost);
    colour(kClampMin, l.pixel.clampLeast);
    const uint32_t density = pvr.regs[kFogDensity >> 2];
    l.pixel.params[0] = (pvr.regs[kPtAlphaRef >> 2] & 0xFF) / 255.0f;
    l.pixel.params[1] = std::ldexp(static_cast<float>((density >> 8) & 0xFF), static_cast<int8_t>(density & 0xFF) - 7);
    std::copy_n(&pvr.regs[kFogTable >> 2], std::size(l.pixel.fogTable), l.pixel.fogTable);
    const uint32_t shadow = pvr.regs[kShadowScale >> 2];
    l.darker = shadow & 0x100;
    l.shadowScale = (shadow & 0xFF) / 256.0f;
}

// The textures the lists name (each polygon header's TSP and TCW words), decoded now: by the time the lists are made,
// the game may have written others where they are
void GpuRenderer::TexturesOf(Pvr &pvr, SDL_GPUCommandBuffer *cmd) {
    Lists &l = m_listsNow;
    l.textures.clear();
    ta::Scene scene(pvr);
    const std::vector<uint32_t> &data = *l.data;
    const uint32_t palette = pvr.regs[kPalRamCtrl >> 2] & 3;
    int list = -1;
    uint32_t pcw = 0;
    bool sprite = false, modVolume = false;
    uint64_t last = UINT64_MAX;
    bool marks = false; // (a pass's mark is in them: machine/ta_passes.h)
    // (the parameters stepped through as ta::Scene::Parse steps through them)
    for (size_t at = 0; at + 8 <= data.size();) {
        const uint32_t *d = &data[at];
        const unsigned type = d[0] >> 29;
        unsigned words = 8;
        if (type == 0) {
            list = -1;
        } else if (type == 4 || type == 5) {
            if (list < 0) {
                list = static_cast<int>((d[0] >> 24) & 7);
                if (list > 4) {
                    list = 0;
                }
            }
            pcw = d[0];
            sprite = type == 5;
            modVolume = list == 1 || list == 3;
            if (!modVolume) {
                const unsigned colour = (pcw >> 4) & 3;
                const bool texture = pcw & (1u << 3), offset = texture && (pcw & (1u << 2)), volume = pcw & (1u << 6);
                if (!sprite && colour == 2 && (offset || volume)) {
                    words = 16;
                    if (at + 16 > data.size()) {
                        break;
                    }
                }
                const uint64_t key = static_cast<uint64_t>(d[2]) << 32 | d[3];
                auto find = [&](uint32_t tsp, uint32_t tcw) {
                    TextureKey k;
                    k.tex = scene.MakeTexture(tsp, tcw);
                    k.tsp = tsp, k.tcw = tcw;
                    const ta::Texture &t = k.tex;
                    // (each of what it is made of mixed in by itself: put side by side in one number, an address and a size
                    // came out as another texture's, and Akatsuki Blitzkampf's health bars had the empty bar's picture)
                    k.hash = 0x9E3779B97F4A7C15ull;
                    MixWord(k.hash, static_cast<uint64_t>(t.address) << 32 | t.codebook);
                    MixWord(k.hash, static_cast<uint64_t>(t.width) << 32 | t.height);
                    MixWord(k.hash, static_cast<uint64_t>(t.stride) << 32 | t.paletteBase);
                    MixWord(k.hash, t.format | (t.vq ? 16u : 0) | (t.twiddled ? 32u : 0) | (t.mipmapped ? 64u : 0) | static_cast<uint64_t>(palette) << 8);
                    l.textures[static_cast<uint64_t>(tsp) << 32 | tcw] = TextureFor(pvr, k, cmd);
                };
                if (texture && key != last && !l.textures.contains(key)) {
                    find(d[2], d[3]);
                }
                if (texture && volume && !sprite && !l.textures.contains(static_cast<uint64_t>(d[4]) << 32 | d[5])) {
                    find(d[4], d[5]); // (its second, inside a modifier volume)
                }
                last = texture ? key : last;
            }
        } else if (type == 7 && list >= 0) {
            const bool texture = pcw & (1u << 3), volume = pcw & (1u << 6);
            const unsigned colour = (pcw >> 4) & 3;
            if (modVolume || sprite || (texture && (colour == 1 || volume))) {
                words = 16;
                if (at + 16 > data.size()) {
                    break;
                }
            } else {
                // (a strip's vertices: nothing in them but that they are more of the same)
                do {
                    at += 8;
                } while (at + 8 <= data.size() && data[at] >> 29 == 7);
                continue;
            }
        } else {
            marks |= ta::IsPassMark(d);
        }
        marks |= words == 16 && ta::IsPassMark(d + 8);
        at += words;
    }
    // (looked for in the one walk: the scene is megabytes, and this is the game's thread)
    l.passesLeftOut.clear();
    if (marks) {
        l.passesLeftOut = ta::Scene::PassesOut(data, pvr);
    }
    const uint64_t from = SDL_GetTicksNS();
    SendStaged(cmd);
    auto &made = g_newTextures;
    made.sending += MsSince(from);
    if (static const bool told = getenv("NAOMICOMP_FRAME_TIMES") != nullptr; told && made.reading + made.decoding + made.making + made.sending > 10) {
        fprintf(stderr, "gpu: new textures, drawn picture %llu: %u (%u levels, %.1f MB, %u buffers); looked at in %.1f ms, decoded in %.1f ms, made in %.1f, sent in %.1f\n",
                static_cast<unsigned long long>(m_frame), made.textures, made.levels, static_cast<double>(made.bytes) / 1e6, made.buffers,
                made.reading, made.decoding, made.making, made.sending);
    }
    made = {};
}

// A power of two that brings the scene's 1/w to 0-1 for the depth buffer. A float's whole range does not fit there (its
// numbers under 2 to the -126th are none), so it goes by the nearest there is: the board's games send what they like, Samurai
// Shodown VI 0.00001 for its sky and 4 times 10 to the 30th for its HUD. The farthest are kept in any case, down to 2 to the
// -40th: past that range the nearest come out equal
float GpuRenderer::DepthScale(float least, float most, float background) {
    if (background > 0 && background <= std::numeric_limits<float>::max()) {
        least = std::min(least, background), most = std::max(most, background);
    }
    if (most == 0) {
        return 1;
    }
    const int nearest = std::ilogb(most) + 1, farthest = std::max(std::ilogb(least), -40);
    return std::ldexp(1.0f, std::clamp(std::max(-nearest, -126 - farthest), -126, 126));
}

// A triangle's 1/w as a plane, from a place within both it and the picture (so that the numbers stay small), for its three vertices
void GpuRenderer::PlaneOf(const ta::Vertex (&v)[3], float width, float height, Plane &out) {
    const double x1 = double(v[1].x) - v[0].x, y1 = double(v[1].y) - v[0].y, x2 = double(v[2].x) - v[0].x, y2 = double(v[2].y) - v[0].y;
    const double z1 = double(v[1].z) - v[0].z, z2 = double(v[2].z) - v[0].z, area = x1 * y2 - x2 * y1;
    const double right = (z1 * y2 - z2 * y1) / area, down = (z2 * x1 - z1 * x2) / area;
    auto middle = [](float a, float b, float c, float most) {
        const float low = std::max(std::min({a, b, c}), 0.0f), high = std::min(std::max({a, b, c}), most);
        return std::floor(std::clamp((low + high) / 2, 0.0f, most));
    };
    const float x = middle(v[0].x, v[1].x, v[2].x, width), y = middle(v[0].y, v[1].y, v[2].y, height);
    out[0] = x, out[1] = y;
    out[2] = static_cast<float>(v[0].z + right * (double(x) - v[0].x) + down * (double(y) - v[0].y));
    out[3] = static_cast<float>(right), out[4] = static_cast<float>(down);
    out[5] = std::min({v[0].z, v[1].z, v[2].z}), out[6] = std::max({v[0].z, v[1].z, v[2].z});
}

namespace {
    // A triangle with corners very far from the picture (a game's own cut at the eye puts them at hundreds of millions of
    // pixels), cut down to a square around it: a GPU's own cut is too rough for those, and The Typing of the Dead's walls had
    // pieces missing. Each value over the picture is that of the whole triangle: 1/w goes evenly over it, and so do the others
    // times 1/w. Gives the corners left, up to 7, `corners` as they come and go
    struct Corner {
        double x, y, z, rest[10]; // (rest: u, v, the two colours, each times z)
    };
    constexpr double kRoom = 4096;
    bool Far(const ta::Vertex &v) {
        return std::abs(v.x) > kRoom || std::abs(v.y) > kRoom;
    }
    size_t CutDown(Corner (&corners)[8], size_t count) {
        Corner next[8];
        for (int side = 0; side < 4 && count; side++) {
            auto inside = [&](const Corner &c) { return kRoom - (side & 1 ? -1 : 1) * (side & 2 ? c.y : c.x); };
            size_t made = 0;
            for (size_t i = 0; i < count; i++) {
                const Corner &a = corners[i], &b = corners[(i + 1) % count];
                const double from = inside(a), to = inside(b);
                if (from >= 0) {
                    next[made++] = a;
                }
                if ((from >= 0) != (to >= 0) && made < 8) {
                    const double part = from / (from - to);
                    Corner &c = next[made++];
                    c.x = a.x + (b.x - a.x) * part, c.y = a.y + (b.y - a.y) * part, c.z = a.z + (b.z - a.z) * part;
                    for (int k = 0; k < 10; k++) {
                        c.rest[k] = a.rest[k] + (b.rest[k] - a.rest[k]) * part;
                    }
                }
            }
            std::copy_n(next, made, corners);
            count = made;
        }
        return count;
    }
} // namespace

// (a polygon as it is where a modifier volume covers it, where that makes it darker)
static void Darken(ta::Triangle &t, float scale) {
    for (ta::Vertex &v : t.v) {
        for (ta::Colour *c : {&v.base, &v.offset}) {
            for (float *f : {&c->r, &c->g, &c->b}) {
                *f = std::clamp(*f, 0.0f, 1.0f) * scale;
            }
        }
    }
}

// The lists into triangles, and those into the GPU's vertices in batches of one state (on the lists' thread: it reads
// only m_listsNow, and writes only the triangles, the vertices and the batches)
void GpuRenderer::MakeLists() {
    Lists &l = m_listsNow;
    if (std::fegetround() != l.rounding) {
        std::fesetround(l.rounding);
    }
    // (the lists' memory is kept from one render to the next: a NAOMI 2 scene's are megabytes)
    ta::Scene scene(*l.pvr, l.textControl);
    for (size_t i = 0; i < std::size(m_lists); i++) {
        m_lists[i].clear();
        scene.lists[i].swap(m_lists[i]);
    }
    scene.measure = true;
    scene.seenOnly = l.view.pillarbox || (l.view.side <= 0 && l.view.squeeze == 1.0f); // (widened, the corners are moved first)
    scene.passesLeftOut = &l.passesLeftOut;
    const float scaled = static_cast<float>(l.scale), wide = static_cast<float>(l.width + 2 * l.side), high = static_cast<float>(l.height);
    // (NAOMICOMP_RTT_POINT=1: read as the polygon asks, point sampled, as before: to compare)
    static const bool rttPoint = getenv("NAOMICOMP_RTT_POINT") != nullptr;
    const uint32_t textureRenderAt = rttPoint ? 0 : l.pvr->textureRenderAt, textureRenderEnd = rttPoint ? 0 : l.pvr->textureRenderEnd;
    // (its user clip, as video/shaders/pvr.frag has it)
    auto clipOf = [&](uint32_t tiles) {
        if (!tiles) {
            return 0u; // (none)
        }
        const ta::TileSet &s = scene.tileSets[tiles];
        return static_cast<uint32_t>(s.clip[0] | s.clip[1] << 6 | s.clip[2] << 10 | s.clip[3] << 16 | s.mode << 20) |
               (s.left ? 1u << 22 : 0) | (s.right ? 1u << 23 : 0);
    };
    // (what a polygon is drawn with, and its vertices' flags)
    auto stateOf = [&](const ta::Params &p, int list, bool inVolume, Batch &state, uint32_t &flags) {
        const bool translucent = list == 2;
        // (the chip takes the punch-through ones from the nearest on, by their depth alone, and keeps the depth of the one
        // seen: Akatsuki Blitzkampf's ask to be drawn over all, and its health bars were under their frame)
        const bool punch = list == 4;
        // (the see-through ones too, where the chip sorts them; where the game has, each by its own words)
        const bool byDepth = punch || (translucent && l.sorted);
        const unsigned depthMode = byDepth ? 6 : (p.isp >> 29) & 7;
        const bool depthWrite = punch || (!byDepth && !(p.isp & (1u << 26)));
        state.pipeline = ((p.tsp >> 29) & 7) | (((p.tsp >> 26) & 7) << 3) | (depthMode << 6) | (depthWrite ? 1u << 9 : 0) | (translucent ? 1u << 10 : 0);
        if (inVolume) { // (drawn again where it is what is seen)
            state.pipeline = 2u << 6 | static_cast<uint32_t>(kInVolume) << kStage;
        }
        state.textured = false;
        state.texture = 0;
        state.sampler = 0;
        flags = ((p.tsp >> 6) & 3) | ((p.tsp >> 22) & 3) << kFlagFog | ((p.tsp & (1u << 21)) ? kFlagClamp : 0);
        if (p.texture) {
            const ta::Texture &t = p.tex;
            state.textured = true;
            state.texture = static_cast<uint64_t>(p.tsp) << 32 | p.tcw;
            // (a picture the game rendered into a texture, at the board's resolution, read smoothly when the
            // GPU draws at more than that: a replay's motion blur as soft as at 1x, not in blocks)
            const bool rendered = scaled > 1 && t.address >= textureRenderAt && t.address < textureRenderEnd;
            state.sampler = (t.bilinear || rendered ? 1u : 0) | ((t.clampU ? 1u : t.flipU ? 2u : 0) << 1) | ((t.clampV ? 1u : t.flipV ? 2u : 0) << 3);
            if (t.mipmapped) {
                const unsigned filter = (p.tsp >> 13) & 3;
                state.sampler |= 32u; // (which level: the pixel shader, by the board's rule)
                flags |= kFlagLevels | ((p.tsp >> 8) & 15) << kFlagBias | (filter >= 2 ? kFlagBetween : 0) |
                         (filter == 3 ? kFlagSecondPass : 0);
            }
            flags |= kFlagTextured | (state.sampler & 1 ? kFlagSmooth : 0);
            if (p.offset) {
                flags |= kFlagOffset;
            }
            if (p.tsp & (1u << 19)) {
                flags |= kFlagIgnoreTexAlpha;
            }
        }
        if (list == 4) {
            flags |= kFlagPunch;
        }
        if (p.tsp >> 26 == (1u << 3 | 0u)) { // (what is there is left out: 1 and 0)
            flags |= kFlagHides;
        }
    };
    // (only reads the scene, and writes only its part: several at a time)
    auto add = [&](Part &part, const std::vector<ta::Triangle> &tris, size_t from, size_t to, int list, const std::vector<std::pair<float, uint32_t>> *order, bool inVolume) {
        std::vector<Vertex> &vertices = part.vertices;
        std::vector<Plane> &planes = part.planes;
        std::vector<Batch> &batches = part.batches;
        // (what a polygon is drawn with, worked out once for its triangles that come together)
        uint32_t known = UINT32_MAX;
        Batch state{};
        uint32_t flags = 0;
        for (size_t at = from; at < to; at++) {
            const ta::Triangle &tri = tris[order ? (*order)[at].second : at];
            const ta::Params &p = scene.params[tri.params];
            const ta::Vertex &a = tri.v[0], &b = tri.v[1], &c = tri.v[2];
            const double area = ta::AreaOf(a, b, c);
            if (area == 0 || !std::isfinite(area)) {
                continue;
            }
            const unsigned cull = (p.isp >> 27) & 3;
            if ((cull == 2 && area < 0) || (cull == 3 && area > 0)) {
                continue;
            }
            if (tri.params != known) {
                known = tri.params;
                stateOf(p, list, inVolume, state, flags);
            }
            // The chip sorts the see-through polygons at each pixel; here whole triangles are, by their farthest corner, so
            // one that comes nearer than the next one's farthest corner may be painted over by what is behind it (NeoGeo
            // Battle Coliseum's castle: the sky over the room). Where such a one is solid, what is behind it cannot be seen:
            // those are drawn first into the depth buffer alone, where they are solid (pvr.frag), and the depth test
            // leaves out the rest. (Two that are both see-through there are still in their triangles' order)
            state.hides = false;
            if (list == 2 && order && at + 1 < tris.size() && std::max({a.z, b.z, c.z}) > (*order)[at + 1].first) {
                const uint32_t blend = p.tsp >> 26; // (source and destination; not what goes to the chip's second buffer)
                state.hides = !((p.tsp >> 24) & 3) && (blend == (4u << 3 | 5u) || blend == (1u << 3 | 0u));
            }
            if (batches.empty() || batches.back().hides != state.hides || batches.back().pipeline != state.pipeline || batches.back().textured != state.textured ||
                batches.back().texture != state.texture || batches.back().sampler != state.sampler) {
                state.first = static_cast<uint32_t>(vertices.size());
                state.count = 0;
                batches.push_back(state);
            }
            const uint32_t clip = clipOf(tri.tiles);
            Plane plane;
            if (l.fineDepth) { // (or else mixed from its corners by the GPU)
                PlaneOf(tri.v, wide, high, plane);
                planes.insert(planes.end(), 3, plane);
            }
            for (int k = 0; k < 3; k++) {
                const ta::Vertex &src = p.gouraud ? tri.v[k] : c;
                const ta::Vertex &pos = tri.v[k];
                Vertex v{};
                v.x = pos.x * scaled;
                v.y = pos.y * scaled;
                v.z = pos.z;
                v.u = pos.u;
                v.v = pos.v;
                // (a colour sent as numbers past 1 is held to it at each vertex: Crazy Taxi's sky was too white low down)
                auto held = [](const ta::Colour &from, float (&to)[4]) {
                    const float rgba[4] = {from.r, from.g, from.b, from.a};
                    for (int i = 0; i < 4; i++) {
                        to[i] = std::clamp(rgba[i], 0.0f, 1.0f);
                    }
                };
                held(src.base, v.base);
                held(src.offset, v.offs);
                v.flags = flags;
                v.clip = clip;
                vertices.push_back(v);
            }
            if (Far(a) || Far(b) || Far(c)) [[unlikely]] {
                Corner corners[8];
                const Vertex *made = &vertices[vertices.size() - 3];
                for (int k = 0; k < 3; k++) {
                    const Vertex &v = made[k];
                    const double z = v.z;
                    corners[k] = {tri.v[k].x, tri.v[k].y, z, {v.u * z, v.v * z}};
                    for (int n = 0; n < 4; n++) {
                        corners[k].rest[2 + n] = v.base[n] * z, corners[k].rest[6 + n] = v.offs[n] * z;
                    }
                }
                const size_t left = CutDown(corners, 3);
                vertices.resize(vertices.size() - 3);
                if (l.fineDepth) {
                    planes.resize(planes.size() - 3);
                }
                for (size_t k = 1; k + 1 < left; k++) {
                    for (const size_t from : {size_t{0}, k, k + 1}) {
                        const Corner &at = corners[from];
                        Vertex v{};
                        v.x = static_cast<float>(at.x * scaled), v.y = static_cast<float>(at.y * scaled), v.z = static_cast<float>(at.z);
                        const double over = at.z != 0 ? 1 / at.z : 0;
                        v.u = static_cast<float>(at.rest[0] * over), v.v = static_cast<float>(at.rest[1] * over);
                        for (int n = 0; n < 4; n++) {
                            v.base[n] = static_cast<float>(at.rest[2 + n] * over), v.offs[n] = static_cast<float>(at.rest[6 + n] * over);
                        }
                        v.flags = flags;
                        v.clip = clip;
                        vertices.push_back(v);
                        if (l.fineDepth) {
                            planes.push_back(plane);
                        }
                    }
                    batches.back().count += 3;
                }
                continue;
            }
            batches.back().count += 3;
        }
    };
    // Each strip's vertices made once, as the lists are read: no triangles of theirs are kept (ta::Scene::Parse's `strips`)
    struct Taker {
        enum : bool { kTakes = true };
        static bool Far(float x, float y) {
            return std::abs(x) > kRoom || std::abs(y) > kRoom;
        }
        decltype(stateOf) &state;
        decltype(clipOf) &clip;
        decltype(add) &one;
        Strips (&out)[3];
        std::vector<Shaded> &shaded;
        std::vector<ta::Triangle> &insideOnes;
        std::vector<Dark> &darkOnes;
        const float *shadowScale; // (null: no darker copies)
        Part &part;
        std::vector<ta::Triangle> &triangle;
        float scaled;
        struct Now {
            uint32_t params = UINT32_MAX, tiles = 0, flags = 0, clip = 0;
            bool alpha = false;
            Batch batch{};
        } now[2] = {};
        Strips *to = nullptr;
        Now *of = nullptr;
        bool shading = false; // (the last of `shaded` still goes on)
        void Shade(bool on, const Batch &b) {
            const Strips &s = out[0];
            if (shading) {
                shaded.back().indexEnd = s.indexCount, shaded.back().vertexEnd = s.vertexCount;
            }
            shading = on;
            if (on) {
                shaded.push_back({s.indexCount, s.indexCount, s.vertexCount, s.vertexCount, b});
            }
        }
        static void Batched(Strips &s, const Batch &b) {
            if (s.batches.empty() || s.batches.back().pipeline != b.pipeline || s.batches.back().textured != b.textured || s.batches.back().texture != b.texture ||
                s.batches.back().sampler != b.sampler) {
                s.batches.push_back(b);
                s.batches.back().first = static_cast<uint32_t>(s.indexCount), s.batches.back().count = 0;
                s.batches.back().indexed = true;
            }
        }
        static void Room(Strips &s, size_t more) {
            if (s.vertexCount + more > s.vertices.size()) {
                s.vertices.resize(std::max(s.vertices.size() * 2, s.vertexCount + more + 4096));
            }
            if (s.indexCount + more > s.indices.size()) {
                s.indices.resize(std::max(s.indices.size() * 2, s.indexCount + more + 12288));
            }
        }
        void Strip(ta::Scene &scene, int list, uint32_t params, uint32_t tiles, bool shadow) {
            to = &out[list == 4], of = &now[list == 4];
            if (of->params != params || of->tiles != tiles) {
                const ta::Params &p = scene.params[params];
                of->params = params, of->tiles = tiles;
                state(p, list, false, of->batch, of->flags);
                of->clip = clip(tiles);
                of->alpha = p.tsp & (1u << 20);
                Batched(*to, of->batch);
                if (list == 0) {
                    Shade(shadow, of->batch);
                }
            }
            Room(*to, 3);
        }
        void More() {
            Room(*to, 3);
        }
        static bool Plain(uint32_t pcw) { // (the Elan's all are: its colours 8 bits a channel)
            return ((pcw >> 4) & 3) == 0;
        }
        uint32_t Corner(const ta::Vertex &from, float x) {
            Vertex &v = to->vertices[to->vertexCount];
            v.x = x * scaled, v.y = from.y * scaled, v.z = from.z, v.u = from.u, v.v = from.v;
            v.flags = of->flags, v.clip = of->clip;
            const float base[4] = {from.base.r, from.base.g, from.base.b, from.base.a}, offs[4] = {from.offset.r, from.offset.g, from.offset.b, from.offset.a};
            for (int i = 0; i < 4; i++) {
                v.base[i] = std::clamp(base[i], 0.0f, 1.0f), v.offs[i] = std::clamp(offs[i], 0.0f, 1.0f);
            }
            return static_cast<uint32_t>(to->vertexCount++);
        }
        uint32_t Corner(const uint32_t *d, float x, uint32_t pcw) {
            static const std::array<float, 256> kByte = [] {
                std::array<float, 256> t{};
                for (size_t i = 0; i < t.size(); i++) {
                    t[i] = static_cast<float>(i) / 255.0f; // (ta::Unpack's)
                }
                return t;
            }();
            // (each field written where it stays: a copy of a vertex just written in pieces waits on all its writes)
            Vertex &v = to->vertices[to->vertexCount];
            v.x = x * scaled, v.y = ta::F(d[2]) * scaled, v.z = ta::F(d[3]);
            v.flags = of->flags, v.clip = of->clip;
            const uint32_t base = d[6];
            v.base[0] = kByte[(base >> 16) & 0xFF], v.base[1] = kByte[(base >> 8) & 0xFF], v.base[2] = kByte[base & 0xFF];
            v.base[3] = of->alpha ? kByte[base >> 24] : 1.0f;
            if (pcw & (1u << 3)) {
                const uint32_t offset = d[7];
                const bool small = pcw & 1;
                v.u = ta::F(small ? d[4] & 0xFFFF0000u : d[4]), v.v = ta::F(small ? d[4] << 16 : d[5]);
                v.offs[0] = kByte[(offset >> 16) & 0xFF], v.offs[1] = kByte[(offset >> 8) & 0xFF], v.offs[2] = kByte[offset & 0xFF], v.offs[3] = kByte[offset >> 24];
            } else {
                v.u = v.v = 0;
                v.offs[0] = v.offs[1] = v.offs[2] = v.offs[3] = 0;
            }
            return static_cast<uint32_t>(to->vertexCount++);
        }
        void Triangle(uint32_t a, uint32_t b, uint32_t c) {
            uint32_t *const at = &to->indices[to->indexCount];
            at[0] = a, at[1] = b, at[2] = c;
            to->indexCount += 3;
            to->batches.back().count += 3;
        }
        void Whole(ta::Scene &scene, int list) {
            Strips &s = out[list == 4];
            triangle.assign(1, scene.lists[list].back());
            if (list == 0 && triangle[0].inside) {
                insideOnes.push_back(triangle[0]);
            }
            part.vertices.clear(), part.planes.clear(), part.batches.clear();
            one(part, triangle, 0, 1, list, nullptr, false);
            const size_t count = part.vertices.size();
            if (!count || part.batches.empty()) {
                return;
            }
            now[list == 4].params = UINT32_MAX;
            Room(s, count);
            Batched(s, part.batches.back());
            if (list == 0) {
                Shade(triangle[0].shadow, part.batches.back());
            }
            for (size_t i = 0; i < count; i++) {
                s.vertices[s.vertexCount + i] = part.vertices[i];
                s.indices[s.indexCount + i] = static_cast<uint32_t>(s.vertexCount + i);
            }
            if (list == 0 && triangle[0].shadow && shadowScale) {
                // (its darker copy: darkened before it is cut to size, as by itself: after it, the cut corners' colours round another way)
                Darken(triangle[0], *shadowScale);
                part.vertices.clear(), part.planes.clear(), part.batches.clear();
                one(part, triangle, 0, 1, list, nullptr, true);
                for (size_t i = 0; i < count && part.vertices.size() == count; i++) {
                    Dark &d = darkOnes.emplace_back();
                    d.vertex = s.vertexCount + i;
                    std::copy_n(part.vertices[i].base, 3, d.base), std::copy_n(part.vertices[i].offs, 3, d.offs);
                }
            }
            s.vertexCount += count, s.indexCount += count;
            s.batches.back().count += static_cast<uint32_t>(count);
        }
    };
    // (not where a triangle's vertices hold something of its own, nor where parts of the picture are moved by themselves)
    static const bool never = getenv("NAOMICOMP_TRIANGLES") != nullptr; // (every triangle with its own three, as before: to compare)
    const bool slid = l.view.side > 0 && !l.view.pillarbox && l.view.squeeze == 1.0f && l.view.shifts.empty();
    const bool asStrips = !never && !l.fineDepth && (scene.seenOnly || slid);
    if (asStrips) {
        for (Strips &s : m_strips) {
            s.vertexCount = s.indexCount = 0;
            s.batches.clear();
        }
        m_shaded.clear(), m_insideOnes.clear(), m_darkOnes.clear();
        scene.slide = slid ? static_cast<float>(l.view.side) + l.view.slide : 0;
        Taker taker{stateOf, clipOf, add, m_strips, m_shaded, m_insideOnes, m_darkOnes, l.darker ? &l.shadowScale : nullptr, m_onePart, m_oneTriangle, scaled};
        scene.Parse(*l.data, taker);
        taker.Shade(false, {});
    } else {
        scene.Parse(*l.data);
    }
    l.depthScale = DepthScale(scene.least, scene.most, l.backgroundZ);
    // (widescreen, video/wide.h: `side` more columns each side, the scene moved over by that; pillarboxed: the board's)
    scene.Widen(l.view);

    // The parts, in the order they are drawn in: the background's plane, the opaque triangles, the modifier volumes and what is
    // in them, the punch-through and the see-through ones. The long lists in stretches, for several threads to make at once
    struct Stretch {
        const std::vector<ta::Triangle> *tris;
        size_t from, to;
        int list;
        const std::vector<std::pair<float, uint32_t>> *order;
        bool inVolume;
        size_t part;
    };
    std::vector<Stretch> stretches;
    m_partCount = 0;
    auto newPart = [&]() -> Part & {
        if (m_partCount == m_parts.size()) {
            m_parts.emplace_back();
        }
        Part &part = m_parts[m_partCount++];
        part.vertices.clear(), part.planes.clear(), part.batches.clear();
        part.strips = nullptr;
        return part;
    };
    size_t triangles = 0;
    auto later = [&](const std::vector<ta::Triangle> &tris, int list, const std::vector<std::pair<float, uint32_t>> *order = nullptr, bool inVolume = false) {
        constexpr size_t kStretch = 3000;
        for (size_t from = 0; from < tris.size(); from += kStretch) {
            newPart();
            stretches.push_back({&tris, from, std::min(from + kStretch, tris.size()), list, order, inVolume, m_partCount - 1});
        }
        triangles += tris.size();
    };
    if (ta::Triangle plane[2]; BackgroundPolygon(plane)) {
        Part &part = newPart();
        auto &vertices = part.vertices;
        // (over the whole picture, its depth not written: the clear has it)
        Batch b{};
        b.first = static_cast<uint32_t>(vertices.size()), b.count = 6;
        b.pipeline = 1u | 7u << 6;
        const uint32_t tsp = l.backgroundWords[1];
        for (const ta::Triangle &t : plane) {
            for (const ta::Vertex &from : t.v) {
                Vertex v{};
                v.x = (from.x + static_cast<float>(l.side)) * scaled, v.y = from.y * scaled, v.z = from.z;
                v.base[0] = from.base.r, v.base[1] = from.base.g, v.base[2] = from.base.b, v.base[3] = from.base.a;
                v.flags = ((tsp >> 22) & 3) << kFlagFog | ((tsp & (1u << 21)) ? kFlagClamp : 0);
                vertices.push_back(v);
            }
        }
        part.batches.push_back(b);
        part.planes.resize(vertices.size()); // (none)
    }
    if (asStrips) {
        newPart().strips = &m_strips[0];
    }
    later(scene.lists[0], 0);
    if (!scene.volumes[0].empty() && m_depthFormat == SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT) {
        // The modifier volumes over the opaque polygons: which pixels are in one, and there the polygons they change drawn
        // again, darker or with their second colours and texture. (Not done: those over the translucent polygons, and a
        // volume that says what is outside it)
        m_shadowed.clear();
        uint32_t of = UINT32_MAX, made = 0;
        Strips &dark = m_strips[2];
        if (asStrips && l.darker) { // (the same vertices, darker)
            size_t indices = 0, vertices = 0;
            for (const Shaded &s : m_shaded) {
                indices += s.indexEnd - s.index, vertices += s.vertexEnd - s.vertex;
            }
            if (dark.indices.size() < indices) {
                dark.indices.resize(indices + indices / 2);
            }
            if (dark.vertices.size() < vertices) {
                dark.vertices.resize(vertices + vertices / 2);
            }
            auto known = m_darkOnes.cbegin();
            for (const Shaded &s : m_shaded) {
                if (s.index == s.indexEnd) {
                    continue;
                }
                Batch b = s.batch;
                b.pipeline = 2u << 6 | static_cast<uint32_t>(kInVolume) << kStage;
                Taker::Batched(dark, b);
                dark.batches.back().count += static_cast<uint32_t>(s.indexEnd - s.index);
                const uint32_t moved = static_cast<uint32_t>(dark.vertexCount - s.vertex);
                for (size_t i = s.index; i < s.indexEnd; i++) {
                    dark.indices[dark.indexCount++] = m_strips[0].indices[i] + moved;
                }
                const Vertex *const from = m_strips[0].vertices.data();
                for (size_t i = s.vertex; i < s.vertexEnd; i++) {
                    Vertex &v = dark.vertices[dark.vertexCount++];
                    v = from[i];
                    while (known != m_darkOnes.cend() && known->vertex < i) {
                        ++known;
                    }
                    if (known != m_darkOnes.cend() && known->vertex == i) [[unlikely]] {
                        std::copy_n(known->base, 3, v.base), std::copy_n(known->offs, 3, v.offs);
                        continue;
                    }
                    for (int c = 0; c < 3; c++) {
                        v.base[c] = from[i].base[c] * l.shadowScale, v.offs[c] = from[i].offs[c] * l.shadowScale;
                    }
                }
            }
        }
        for (const ta::Triangle &t : asStrips ? m_insideOnes : scene.lists[0]) {
            if (asStrips && l.darker) {
                break; // (above)
            }
            if (!t.shadow || (!l.darker && !t.inside)) {
                continue;
            }
            ta::Triangle &s = m_shadowed.emplace_back(t);
            if (l.darker) {
                Darken(s, l.shadowScale);
                continue;
            }
            const ta::Inside &in = scene.insides[t.inside];
            if (t.params != of) {
                of = t.params;
                made = static_cast<uint32_t>(scene.params.size());
                ta::Params q = scene.params[of];
                q.tsp = in.tsp, q.tcw = in.tcw;
                if (q.texture) {
                    q.tex = scene.MakeTexture(q.tsp, q.tcw);
                }
                scene.params.push_back(q);
            }
            s.params = made;
            for (int k = 0; k < 3; k++) {
                s.v[k].u = in.v[k].u, s.v[k].v = in.v[k].v, s.v[k].base = in.v[k].base, s.v[k].offset = in.v[k].offset;
                if (!(in.tsp & (1u << 20))) {
                    s.v[k].base.a = 1;
                }
            }
        }
        if (!m_shadowed.empty() || dark.indexCount) {
            const std::vector<ta::VolumeTriangle> &sides = scene.volumes[0];
            Part &part = newPart();
            auto &vertices = part.vertices;
            auto &planes = part.planes;
            auto &batches = part.batches;
            for (size_t i = 0; i < sides.size();) {
                Batch volume{};
                volume.first = static_cast<uint32_t>(vertices.size());
                volume.pipeline = 4u << 6 | static_cast<uint32_t>(kVolumeSide) << kStage;
                const uint32_t number = sides[i].volume;
                for (; i < sides.size() && sides[i].volume == number; i++) {
                    const ta::VolumeTriangle &t = sides[i];
                    const ta::Vertex &a = t.v[0], &b = t.v[1], &c = t.v[2];
                    const double area = ta::AreaOf(a, b, c);
                    const unsigned cull = (t.isp >> 27) & 3;
                    if (area == 0 || !std::isfinite(area) || (cull == 2 && area < 0) || (cull == 3 && area > 0)) {
                        continue;
                    }
                    if (l.fineDepth) {
                        Plane plane;
                        PlaneOf(t.v, wide, high, plane);
                        planes.insert(planes.end(), 3, plane);
                    }
                    for (const ta::Vertex &from : t.v) {
                        Vertex v{};
                        v.x = from.x * scaled, v.y = from.y * scaled, v.z = from.z;
                        v.flags = 2u << kFlagFog;
                        v.clip = clipOf(t.tiles);
                        vertices.push_back(v);
                    }
                    volume.count += 3;
                }
                if (volume.count) {
                    batches.push_back(volume);
                    volume.pipeline = 7u << 6 | static_cast<uint32_t>(scene.volumeModes[number] == 1 ? kVolumeEnd : kVolumeDropped) << kStage;
                    batches.push_back(volume);
                }
            }
            if (dark.indexCount) {
                newPart().strips = &dark;
            }
            later(m_shadowed, 0, nullptr, true);
        }
    }
    if (asStrips) {
        newPart().strips = &m_strips[1];
    }
    later(scene.lists[4], 4);
    const std::vector<ta::Triangle> &translucent = scene.lists[2];
    const size_t seeThrough = m_partCount;
    if (l.sorted) {
        // (their places sorted, not the triangles themselves: those are large)
        m_order.clear();
        for (const ta::Triangle &t : translucent) {
            m_order.emplace_back(std::min({t.v[0].z, t.v[1].z, t.v[2].z}), static_cast<uint32_t>(m_order.size()));
        }
        std::stable_sort(m_order.begin(), m_order.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
        static const bool byCorner = getenv("NAOMICOMP_CORNER_ORDER") != nullptr; // (that alone, as before: to compare)
        if (!byCorner && l.fineDepth) {
            static const bool told = getenv("NAOMICOMP_ORDER_LOG") != nullptr; // (checks: which scenes are past its limits, and its time)
            const uint64_t from = told ? SDL_GetTicksNS() : 0;
            m_seeThroughOrder.Sort(translucent, m_order, [&](const ta::Triangle &t) {
                const ta::Vertex &a = t.v[0], &b = t.v[1], &c = t.v[2];
                const double area = ta::AreaOf(a, b, c);
                const unsigned cull = (scene.params[t.params].isp >> 27) & 3;
                return !(cull == 2 && area < 0) && !(cull == 3 && area > 0);
            });
            if (told) {
                TellOrder(m_seeThroughOrder.Took(), SDL_GetTicksNS() - from);
            }
        }
        later(translucent, 2, &m_order);
    } else {
        later(translucent, 2);
    }
    Together(stretches.size(), triangles < 5000, [&](size_t i) {
        if (std::fegetround() != l.rounding) {
            std::fesetround(l.rounding);
        }
        const Stretch &s = stretches[i];
        add(m_parts[s.part], *s.tris, s.from, s.to, s.list, s.order, s.inVolume);
    });
    l.batches.clear();
    m_vertexCount = m_indexCount = 0;
    for (size_t i = 0; i < m_partCount; i++) {
        if (i == seeThrough) {
            l.seeThrough = l.batches.size();
        }
        Part &part = m_parts[i];
        part.first = static_cast<uint32_t>(m_vertexCount);
        if (Strips *const s = part.strips) {
            s->firstIndex = static_cast<uint32_t>(m_indexCount);
            for (Batch &b : s->batches) {
                b.first += s->firstIndex, b.base = part.first;
                l.batches.push_back(b);
            }
            m_vertexCount += s->vertexCount, m_indexCount += s->indexCount;
            continue;
        }
        for (Batch &b : part.batches) {
            b.first += part.first;
            l.batches.push_back(b);
        }
        m_vertexCount += part.vertices.size();
    }
    if (seeThrough == m_partCount) {
        l.seeThrough = l.batches.size();
    }
    for (size_t i = 0; i < std::size(m_lists); i++) {
        m_lists[i].swap(scene.lists[i]);
    }
}

void GpuRenderer::Together(size_t count, bool few, const std::function<void(size_t)> &work) {
    std::atomic<size_t> next{0};
    auto some = [&] {
        for (size_t i; (i = next.fetch_add(1)) < count;) {
            work(i);
        }
    };
    static const bool alone = getenv("NAOMICOMP_LISTS_ALONE") != nullptr; // (to compare: the picture is the same)
    const size_t helpers = few || alone || count < 2 ? 0 : std::min(count - 1, std::size(m_helpers));
    for (size_t i = 0; i < helpers; i++) {
        m_helpers[i].Start(some);
    }
    some();
    for (size_t i = 0; i < helpers; i++) {
        m_helpers[i].Wait();
    }
}

// The lists made, drawn into their target
void GpuRenderer::DrawLists() {
    Lists &l = m_listsNow;
    const auto found = m_targets.find(l.buffer);
    if (found == m_targets.end()) {
        return;
    }
    Target &target = found->second;
    const uint32_t tw = l.tw, th = l.th, side = l.side, width = l.width, height = l.height;
    if (!m_depth || m_depthWidth != tw || m_depthHeight != th) {
        if (m_depth) {
            SDL_ReleaseGPUTexture(m_device, m_depth);
        }
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = m_depthFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        info.width = tw;
        info.height = th;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        m_depth = SDL_CreateGPUTexture(m_device, &info);
        m_depthWidth = tw;
        m_depthHeight = th;
    }

    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    // (each batch's state looked up; those next to each other that come to the same are drawn as one)
    std::vector<Draw> &draws = m_draws;
    draws.clear();
    // (the see-through ones that hide what is behind them, first into the depth buffer: MakeLists)
    static const bool asBefore = getenv("NAOMICOMP_TRIANGLE_ORDER") != nullptr; // (without that, to compare)
    auto draw = [&](const Batch &b, bool depthOnly) {
        SDL_GPUGraphicsPipeline *pipeline = Pipeline(depthOnly ? 6u << 6 | 1u << 9 | static_cast<uint32_t>(kDepthFirst) << kStage : b.pipeline);
        SDL_GPUTexture *texture = m_white;
        SDL_GPUSampler *sampler = Sampler(b.sampler);
        if (b.textured) {
            const auto it = l.textures.find(b.texture);
            texture = it != l.textures.end() ? it->second : nullptr;
        }
        if (!draws.empty() && draws.back().depthOnly == depthOnly && draws.back().pipeline == pipeline && draws.back().texture == texture && draws.back().sampler == sampler &&
            draws.back().indexed == b.indexed && draws.back().base == b.base && draws.back().first + draws.back().count == b.first) {
            draws.back().count += b.count;
        } else {
            draws.push_back({b.first, b.count, pipeline, texture, sampler, depthOnly, b.indexed, b.base});
        }
    };
    for (size_t i = 0; i < l.batches.size(); i++) {
        if (i == l.seeThrough && !asBefore) {
            for (size_t k = i; k < l.batches.size(); k++) {
                if (l.batches[k].hides) {
                    draw(l.batches[k], true);
                }
            }
        }
        draw(l.batches[i], false);
    }

    // The vertices to the GPU
    const uint32_t planesAt = static_cast<uint32_t>(m_vertexCount * sizeof(Vertex));
    const uint32_t bytes = planesAt + static_cast<uint32_t>((l.fineDepth ? m_vertexCount : 1) * sizeof(Plane)); // (the one behind the other)
    const uint32_t indicesAt = (bytes + 15) & ~15u, indexBytes = static_cast<uint32_t>(m_indexCount * sizeof(uint32_t)); // (sent behind those, to a buffer of their own)
    if (planesAt) {
        if (indexBytes > m_indexCapacity) {
            if (m_indexBuffer) {
                SDL_ReleaseGPUBuffer(m_device, m_indexBuffer);
            }
            m_indexCapacity = std::max(indexBytes * 2, 1u << 18);
            SDL_GPUBufferCreateInfo b{};
            b.usage = SDL_GPU_BUFFERUSAGE_INDEX;
            b.size = m_indexCapacity;
            m_indexBuffer = SDL_CreateGPUBuffer(m_device, &b);
        }
        if (indicesAt + indexBytes > m_vertexCapacity) {
            if (m_vertexBuffer) {
                SDL_ReleaseGPUBuffer(m_device, m_vertexBuffer);
                SDL_ReleaseGPUTransferBuffer(m_device, m_upload);
            }
            m_vertexCapacity = std::max((indicesAt + indexBytes) * 2, 1u << 20);
            SDL_GPUBufferCreateInfo b{};
            b.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
            b.size = m_vertexCapacity;
            m_vertexBuffer = SDL_CreateGPUBuffer(m_device, &b);
            SDL_GPUTransferBufferCreateInfo t{};
            t.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            t.size = m_vertexCapacity;
            m_upload = SDL_CreateGPUTransferBuffer(m_device, &t);
        }
        void *map = SDL_MapGPUTransferBuffer(m_device, m_upload, true);
        uint8_t *to = static_cast<uint8_t *>(map);
        const Plane none{};
        std::memcpy(to + planesAt, &none, sizeof(none));
        Together(m_partCount, m_vertexCount < 15000, [&](size_t i) {
            const Part &part = m_parts[i];
            if (const Strips *const s = part.strips) {
                std::copy_n(reinterpret_cast<const uint8_t *>(s->vertices.data()), s->vertexCount * sizeof(Vertex), to + part.first * sizeof(Vertex));
                std::copy_n(reinterpret_cast<const uint8_t *>(s->indices.data()), s->indexCount * sizeof(uint32_t), to + indicesAt + s->firstIndex * sizeof(uint32_t));
                return;
            }
            std::copy_n(reinterpret_cast<const uint8_t *>(part.vertices.data()), part.vertices.size() * sizeof(Vertex), to + part.first * sizeof(Vertex));
            if (l.fineDepth) {
                std::copy_n(reinterpret_cast<const uint8_t *>(part.planes.data()), part.planes.size() * sizeof(Plane), to + planesAt + part.first * sizeof(Plane));
            }
        });
        SDL_UnmapGPUTransferBuffer(m_device, m_upload);
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTransferBufferLocation src{m_upload, 0};
        SDL_GPUBufferRegion dst{m_vertexBuffer, 0, bytes};
        SDL_UploadToGPUBuffer(copy, &src, &dst, true);
        if (indexBytes) {
            SDL_GPUTransferBufferLocation indices{m_upload, indicesAt};
            SDL_GPUBufferRegion into{m_indexBuffer, 0, indexBytes};
            SDL_UploadToGPUBuffer(copy, &indices, &into, true);
        }
        SDL_EndGPUCopyPass(copy);
    }

    const uint32_t bg = l.background;
    SDL_GPUColorTargetInfo colour{};
    colour.texture = target.colour;
    colour.load_op = SDL_GPU_LOADOP_CLEAR;
    colour.store_op = SDL_GPU_STOREOP_STORE;
    colour.clear_color = {((bg >> 16) & 0xFF) / 255.0f, ((bg >> 8) & 0xFF) / 255.0f, (bg & 0xFF) / 255.0f, (bg >> 24) / 255.0f};
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = m_depth;
    depth.load_op = SDL_GPU_LOADOP_CLEAR;
    depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth.clear_depth = l.backgroundZ > 0 ? std::min(l.backgroundZ * l.depthScale, 1.0f) : 0.0f; // (as video/shaders/pvr.vert)
    depth.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
    depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &colour, 1, &depth);
    const uint32_t xclip = l.xclip, yclip = l.yclip;
    const unsigned scale = l.scale;
    const int cx0 = xclip & 0x7FF, cx1 = std::min<int>(static_cast<int>((xclip >> 16) & 0x7FF) + 1, static_cast<int>(width));
    const int cy0 = yclip & 0x3FF, cy1 = std::min<int>(static_cast<int>((yclip >> 16) & 0x3FF) + 1, static_cast<int>(height));
    if (cx1 > cx0 && cy1 > cy0) {
        // (wide: the clip moves over with the picture, and is the whole wide picture when it was the board's whole width)
        const bool whole = side && cx0 == 0 && cx1 == static_cast<int>(width);
        const int x0 = whole ? 0 : cx0 + static_cast<int>(side), x1 = whole ? static_cast<int>(width + 2 * side) : cx1 + static_cast<int>(side);
        const SDL_Rect scissor{x0 * static_cast<int>(scale), cy0 * static_cast<int>(scale), (x1 - x0) * static_cast<int>(scale),
                               (cy1 - cy0) * static_cast<int>(scale)};
        SDL_SetGPUScissor(pass, &scissor);
    }
    const float frame[4] = {static_cast<float>(tw), static_cast<float>(th), 1.0f / tw, 1.0f / th};
    l.pixel.pass[0] = 0, l.pixel.pass[1] = l.depthScale;
    SDL_PushGPUVertexUniformData(cmd, 0, frame, sizeof(frame));
    SDL_PushGPUFragmentUniformData(cmd, 0, &l.pixel, sizeof(l.pixel));
    SDL_SetGPUStencilReference(pass, 1);
    if (planesAt) {
        SDL_GPUBufferBinding vb[2] = {{m_vertexBuffer, 0}, {m_vertexBuffer, planesAt}};
        SDL_BindGPUVertexBuffers(pass, 0, vb, 2);
        if (indexBytes) {
            SDL_GPUBufferBinding ib{m_indexBuffer, 0};
            SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        }
        SDL_GPUGraphicsPipeline *bound = nullptr;
        bool depthOnly = false;
        for (const Draw &b : draws) {
            if (!b.pipeline) {
                continue;
            }
            if (b.depthOnly != depthOnly) {
                depthOnly = b.depthOnly;
                l.pixel.pass[0] = depthOnly ? 1.0f : 0.0f;
                SDL_PushGPUFragmentUniformData(cmd, 0, &l.pixel, sizeof(l.pixel));
            }
            if (b.pipeline != bound) {
                SDL_BindGPUGraphicsPipeline(pass, b.pipeline);
                bound = b.pipeline;
            }
            SDL_GPUTextureSamplerBinding tsb{b.texture, b.sampler};
            SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
            if (b.indexed) {
                SDL_DrawGPUIndexedPrimitives(pass, b.count, 1, b.first, static_cast<Sint32>(b.base), 0);
            } else {
                SDL_DrawGPUPrimitives(pass, b.count, 1, b.first, 0);
            }
        }
    }
    SDL_EndGPURenderPass(pass);
    SDL_SubmitGPUCommandBuffer(cmd);

    // (textures not used for a while are let go, sooner while there are many: a game that streams its sprites. A place in
    // video memory has no later use than what was decoded from it, so it always goes first)
    if ((m_frame & 15) == 0) {
        constexpr size_t kMany = size_t{192} << 20;
        constexpr size_t kSpareMost = size_t{64} << 20, kStreamed = 1500;
        const uint64_t most = m_decodedBytes > kMany ? 8 : m_decoded.size() > kStreamed && !getenv("NAOMICOMP_TEXTURES_NEW") ? 60 : 600;
        std::erase_if(m_textures, [&](const auto &t) { return m_frame - t.second.lastUsed > most; });
        std::erase_if(m_decoded, [&](const auto &d) {
            if (m_frame - d.second.lastUsed <= most) {
                return false;
            }
            static const bool keep = getenv("NAOMICOMP_TEXTURES_NEW") == nullptr; // (each one made, to compare)
            if (const size_t bytes = SpareSize(d.second.size); keep && d.second.texture && m_spareBytes + bytes <= kSpareMost) {
                m_spare[d.second.shape].push_back({d.second.texture, bytes, m_frame});
                m_spareBytes += bytes;
                m_spareMost = std::max(m_spareMost, m_spareBytes);
            } else {
                SDL_ReleaseGPUTexture(m_device, d.second.texture);
            }
            m_decodedBytes -= d.second.size;
            return true;
        });
        // (those nobody took for half a minute are given back, the oldest first in each: sizes the game is done with would
        // fill the store)
        std::erase_if(m_spare, [&](auto &s) {
            std::vector<Spare> &of = s.second;
            size_t old = 0;
            for (; old < of.size() && m_frame - of[old].since > 1800; old++) {
                SDL_ReleaseGPUTexture(m_device, of[old].texture);
                m_spareBytes -= of[old].bytes;
            }
            of.erase(of.begin(), of.begin() + static_cast<std::ptrdiff_t>(old));
            return of.empty();
        });
        if (static const bool told = getenv("NAOMICOMP_FRAME_TIMES") != nullptr; told && m_frame % 240 == 0) {
            fprintf(stderr, "gpu: textures at drawn picture %llu: %zu in use, %.1f MB; kept to use again %.1f MB, the most so far %.1f\n",
                    static_cast<unsigned long long>(m_frame), m_decoded.size(), static_cast<double>(m_decodedBytes) / 1048576.0,
                    static_cast<double>(m_spareBytes) / 1048576.0, static_cast<double>(m_spareMost) / 1048576.0);
        }
    }
}

bool GpuRenderer::Capture(Pvr &pvr, std::vector<uint32_t> &rgba, uint32_t &width, uint32_t &height, uint32_t *boardLeft) {
    SettleShown(pvr);
    const auto it = m_targets.find(ShownBuffer(pvr));
    if (it == m_targets.end()) {
        return false;
    }
    const Target &t = it->second;
    width = t.width;
    height = t.height;
    if (t.pixels) {
        rgba = *t.pixels; // (the board's resolution: the picture as the CPU worked it out)
        uint32_t start = t.side;
        Widened(rgba, width, height, t.side, start, wideOutput);
        if (boardLeft) {
            *boardLeft = start;
        }
        return true;
    }
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = width * height * 4;
    SDL_GPUTransferBuffer *transfer = SDL_CreateGPUTransferBuffer(m_device, &info);
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src{};
    src.texture = t.colour;
    src.w = width;
    src.h = height;
    src.d = 1;
    SDL_GPUTextureTransferInfo dst{};
    dst.transfer_buffer = transfer;
    SDL_DownloadFromGPUTexture(copy, &src, &dst);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    SDL_WaitForGPUFences(m_device, true, &fence, 1);
    SDL_ReleaseGPUFence(m_device, fence);
    rgba.resize(static_cast<size_t>(width) * height);
    const void *map = SDL_MapGPUTransferBuffer(m_device, transfer, false);
    std::memcpy(rgba.data(), map, rgba.size() * 4);
    SDL_UnmapGPUTransferBuffer(m_device, transfer);
    SDL_ReleaseGPUTransferBuffer(m_device, transfer);
    uint32_t start = t.side * scale;
    Widened(rgba, width, height, t.side, start, wideOutput);
    if (boardLeft) {
        *boardLeft = start;
    }
    return true;
}

// A picture read back, as the window shows it: solid, and 16:9 with widescreen on (`side`: the render's own columns added)
void GpuRenderer::Widened(std::vector<uint32_t> &rgba, uint32_t &width, uint32_t &height, uint32_t side, uint32_t &boardLeft, bool wide) {
    for (uint32_t &px : rgba) {
        px |= 0xFF000000u;
    }
    if (wide && !side && height) {
        // (a 4:3 render while the window is 16:9: in the middle of a 16:9 picture, as the window shows it)
        const uint32_t pad = (height * video::kWideWidth / 480 - width) / 2;
        std::vector<uint32_t> padded(static_cast<size_t>(width + 2 * pad) * height, 0xFF000000u);
        for (uint32_t y = 0; y < height; y++) {
            std::copy_n(&rgba[static_cast<size_t>(y) * width], width, &padded[static_cast<size_t>(y) * (width + 2 * pad) + pad]);
        }
        rgba.swap(padded);
        width += 2 * pad;
        boardLeft = pad;
    }
}

GpuRenderer::Reading GpuRenderer::ReadLater(Pvr &pvr, uint32_t lines) {
    Reading reading;
    SettleShown(pvr);
    const auto it = m_targets.find(ShownBuffer(pvr));
    if (it == m_targets.end()) {
        return reading;
    }
    const Target &t = it->second;
    // (as Widened leaves a picture of this size)
    const auto sized = [&](uint32_t width, uint32_t height, uint32_t left) {
        const uint32_t pad = wideOutput && !t.side && height ? (height * video::kWideWidth / 480 - width) / 2 : 0;
        reading.width = width + 2 * pad;
        reading.height = height;
        reading.boardLeft = left + pad;
        reading.side = left;
    };
    if (t.pixels) {
        sized(t.width, t.height, t.side);
        reading.take = [pixels = t.pixels, width = t.width, height = t.height, side = t.side, wide = wideOutput](std::vector<uint32_t> &rgba) {
            rgba = *pixels;
            uint32_t w = width, h = height, left = side;
            Widened(rgba, w, h, side, left, wide);
            return true;
        };
        return reading;
    }
    ReadBack *free = nullptr;
    for (ReadBack &r : m_reads) {
        if (!r.busy.load(std::memory_order_acquire)) {
            free = &r;
            break;
        }
    }
    if (!free) {
        reading.full = true;
        return reading;
    }
    ReadBack &r = *free;
    // Made smaller in halves (each the mean of four), the last step to the size itself
    uint32_t width = t.width, height = t.height;
    SDL_GPUTexture *from = t.colour;
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    for (int step = 0; step < 4 && lines && height > lines; step++) {
        uint32_t toHeight = lines, toWidth = std::max(1u, (t.width * lines + t.height / 2) / t.height);
        if (height > 2 * lines) {
            toHeight = (height + 1) / 2, toWidth = (width + 1) / 2;
        }
        if (!r.steps[step] || r.stepWidth[step] != toWidth || r.stepHeight[step] != toHeight) {
            if (r.steps[step]) {
                SDL_ReleaseGPUTexture(m_device, r.steps[step]);
            }
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
            info.width = toWidth;
            info.height = toHeight;
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            r.steps[step] = SDL_CreateGPUTexture(m_device, &info);
            r.stepWidth[step] = toWidth;
            r.stepHeight[step] = toHeight;
        }
        if (!r.steps[step]) {
            break; // (read as large as it is so far)
        }
        SDL_GPUBlitInfo blit{};
        blit.source.texture = from;
        blit.source.w = width;
        blit.source.h = height;
        blit.destination.texture = r.steps[step];
        blit.destination.w = toWidth;
        blit.destination.h = toHeight;
        blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
        blit.filter = SDL_GPU_FILTER_LINEAR;
        SDL_BlitGPUTexture(cmd, &blit);
        from = r.steps[step];
        width = toWidth;
        height = toHeight;
    }
    const uint32_t bytes = width * height * 4;
    if (bytes > r.bufferSize) {
        if (r.buffer) {
            SDL_ReleaseGPUTransferBuffer(m_device, r.buffer);
        }
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        info.size = bytes;
        r.buffer = SDL_CreateGPUTransferBuffer(m_device, &info);
        r.bufferSize = r.buffer ? bytes : 0;
    }
    if (!r.buffer) {
        SDL_SubmitGPUCommandBuffer(cmd);
        return reading;
    }
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src{};
    src.texture = from;
    src.w = width;
    src.h = height;
    src.d = 1;
    SDL_GPUTextureTransferInfo dst{};
    dst.transfer_buffer = r.buffer;
    SDL_DownloadFromGPUTexture(copy, &src, &dst);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (!fence) {
        return reading;
    }
    r.busy.store(true, std::memory_order_release);
    // (the render's columns added each side, at the size it is read)
    const uint32_t side = t.side, left = t.side * scale * width / std::max(1u, t.width);
    const bool wide = wideOutput;
    sized(width, height, left);
    reading.take = [this, &r, fence, width, height, side, left, wide](std::vector<uint32_t> &rgba) {
        SDL_WaitForGPUFences(m_device, true, &fence, 1);
        SDL_ReleaseGPUFence(m_device, fence);
        const void *const map = SDL_MapGPUTransferBuffer(m_device, r.buffer, false);
        if (map) {
            const uint32_t *const from = static_cast<const uint32_t *>(map);
            rgba.assign(from, from + static_cast<size_t>(width) * height);
            SDL_UnmapGPUTransferBuffer(m_device, r.buffer);
        }
        r.busy.store(false, std::memory_order_release);
        if (!map) {
            return false;
        }
        uint32_t w = width, h = height, start = left;
        Widened(rgba, w, h, side, start, wide);
        return true;
    };
    return reading;
}

// (only the picture the display shows is waited for)
void GpuRenderer::SettleShown(Pvr &pvr) {
    const uint32_t shown = ShownBuffer(pvr);
    if ((m_boardDrawing && m_boardBuffer == shown) || (m_listsDrawing && m_listsNow.buffer == shown)) {
        Settle(pvr);
    }
}

// The display shows the picture being drawn, whose size is known already
bool GpuRenderer::ShownAhead(Pvr &pvr, int &width, int &height, int &side) const {
    return m_boardDrawing && m_boardBuffer == ShownBuffer(pvr) && m_board.SizeAhead(width, height, side);
}

GpuRenderer::Reading GpuRenderer::BoardLater(Pvr &pvr) {
    Reading reading;
    int width = 0, height = 0, side = 0;
    std::shared_ptr<BoardPicture> picture;
    if (ShownAhead(pvr, width, height, side)) {
        picture = m_boardNow;
    } else {
        SettleShown(pvr);
        const auto it = m_targets.find(ShownBuffer(pvr));
        if (it == m_targets.end()) {
            return reading;
        }
        if (!it->second.pixels) {
            return ReadLater(pvr, 0); // (drawn by the GPU: as it is)
        }
        picture = std::make_shared<BoardPicture>();
        picture->done = true;
        picture->pixels = it->second.pixels;
        width = static_cast<int>(it->second.width), height = static_cast<int>(it->second.height), side = static_cast<int>(it->second.side);
    }
    const uint32_t w = static_cast<uint32_t>(width), h = static_cast<uint32_t>(height), s = static_cast<uint32_t>(side);
    const uint32_t pad = wideOutput && !s && h ? (h * video::kWideWidth / 480 - w) / 2 : 0; // (as Widened leaves it)
    reading.width = w + 2 * pad, reading.height = h, reading.boardLeft = s + pad; reading.side = s;
    reading.take = [this, picture, w, h, s, wide = wideOutput](std::vector<uint32_t> &rgba) {
        FinishBoard(*picture);
        if (!picture->pixels || picture->pixels->size() != static_cast<size_t>(w) * h) {
            return false;
        }
        rgba = *picture->pixels;
        uint32_t tw = w, th = h, left = s;
        Widened(rgba, tw, th, s, left, wide);
        return true;
    };
    return reading;
}

int GpuRenderer::ShownSide(Pvr &pvr) {
    if (int width, height, side; ShownAhead(pvr, width, height, side)) {
        return side;
    }
    SettleShown(pvr);
    const auto it = m_targets.find(ShownBuffer(pvr));
    return it != m_targets.end() ? static_cast<int>(it->second.side) : 0;
}

bool GpuRenderer::HasRenderFor(Pvr &pvr) {
    if (int width, height, side; ShownAhead(pvr, width, height, side)) {
        return true;
    }
    SettleShown(pvr);
    const auto it = m_targets.find(ShownBuffer(pvr));
    return it != m_targets.end() && m_frame - it->second.lastUsed < 4;
}

void GpuRenderer::Present(Pvr &pvr, const std::vector<uint32_t> &fallback, int fw, int fh, bool onlyFallback,
                          const std::vector<HudPanel> &panels, int panelsWidth, int panelsHeight) {
    if (!m_window) {
        return;
    }
    SettleShown(pvr);
    SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(m_device);
    SDL_GPUTexture *picture = nullptr;
    if (const auto it = m_targets.find(ShownBuffer(pvr));
        !onlyFallback && it != m_targets.end() && m_frame - it->second.lastUsed < 4) {
        picture = it->second.colour;
    } else if (!fallback.empty()) {
        if (!m_fallback || m_fallbackWidth != fw || m_fallbackHeight != fh) {
            if (m_fallback) {
                SDL_ReleaseGPUTexture(m_device, m_fallback);
            }
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = static_cast<uint32_t>(fw);
            info.height = static_cast<uint32_t>(fh);
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            m_fallback = SDL_CreateGPUTexture(m_device, &info);
            m_fallbackWidth = fw;
            m_fallbackHeight = fh;
        }
        Upload(cmd, m_fallback, fallback.data(), static_cast<uint32_t>(fw), static_cast<uint32_t>(fh));
        picture = m_fallback;
    }
    const bool fallbackPicture = picture && picture == m_fallback;
    // (Flicker blend: the board's pictures; one the CPU hands over, as the menu's, as it is)
    if (picture && flickerBlend && m_deflickerPipeline && !fallbackPicture) {
        const Target &t = m_targets.find(ShownBuffer(pvr))->second;
        picture = Deflicker(cmd, picture, t.width, t.height);
    } else if (!flickerBlend) {
        m_flickHave = 0;
    }
    const bool anyPanels = PlacePanels(cmd, panels);
    if (m_sidesStale && !m_sidesParts.whole) {
        m_sidesStale = false;
        if (m_sides) {
            UploadParts(cmd, m_sides, m_sidesPixels.data(), m_sidesWidth, m_sidesParts);
        }
        m_sidesParts.Handed();
    }
    if (m_sidesStale) {
        m_sidesStale = false;
        m_sidesParts.Handed();
        if (m_sides) {
            SDL_ReleaseGPUTexture(m_device, m_sides);
            m_sides = nullptr;
        }
        if (!m_sidesPixels.empty()) {
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = m_sidesWidth;
            info.height = m_sidesHeight;
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            m_sides = SDL_CreateGPUTexture(m_device, &info);
            if (m_sides) {
                Upload(cmd, m_sides, m_sidesPixels.data(), m_sidesWidth, m_sidesHeight);
            }
        }
    }
    SDL_GPUTexture *swapchain = nullptr;
    Uint32 sw = 0, sh = 0;
    const bool taken = [&] {
        const port::waits::Shown time; // (the display's wait: not work)
        return SDL_WaitAndAcquireGPUSwapchainTexture(cmd, m_window, &swapchain, &sw, &sh);
    }();
    if (!taken || !swapchain) {
        SDL_SubmitGPUCommandBuffer(cmd);
        return;
    }
    // Where the picture goes: 4:3, as large as fits, in the middle (16:9 with widescreen: a wide render fills it, a 4:3 one is in
    // its middle); w and h are its half width and height of the window's, in clip space
    float boardShare = 1; // (the part of the picture's width that is the board's: the readout goes there)
    float w = 1, h = 1, times = 1;
    const float quarters = static_cast<float>(asShown ? 0 : turn & 3); // (a game made for a monitor on its side: port/turn.h)
    bool sharp = false, covers = true; // (covers: the picture fills the window, with no room beside it)
    if (picture) {
        bool wideRender = false;
        if (const auto it = m_targets.find(ShownBuffer(pvr)); !fallbackPicture && it != m_targets.end() && it->second.side) {
            wideRender = true;
            boardShare = static_cast<float>(it->second.width - 2 * it->second.side * scale) / static_cast<float>(it->second.width);
        }
        const bool sideways = turn % 2 != 0;
        const float aspect = sideways ? 3.0f / 4.0f : wideOutput ? static_cast<float>(video::kWideWidth) / 480.0f : 4.0f / 3.0f;
        // (an arcade resolution: the screen is 4:3 whatever its pixels, 640 x 480 or a super resolution's 2560 x 480)
        const float screen = fill ? 4.0f / 3.0f : static_cast<float>(sw) / sh;
        if (screen > aspect) {
            w = aspect / screen;
        } else {
            h = screen / aspect;
        }
        // (Whole pixels: the board's lines a whole number of the screen's each, its columns too; turned, the board's
        // lines are the screen's columns)
        const float columns = sideways ? 480.0f : wideOutput ? static_cast<float>(video::kWideWidth) : 640.0f;
        const float rows = sideways ? 640.0f : 480.0f;
        times = std::floor(std::min(static_cast<float>(sh) / rows, static_cast<float>(sw) / columns));
        sharp = whole && !fill && times >= 1;
        if (sharp) {
            w = columns * times / static_cast<float>(sw);
            h = rows * times / static_cast<float>(sh);
        }
        if (wideOutput && !wideRender && !sideways) {
            w *= 640.0f / static_cast<float>(video::kWideWidth);
        }
        covers = fill || (w >= 0.999f && h >= 0.999f);
        shownAt = {(1 - w) / 2 * static_cast<float>(sw), (1 - h) / 2 * static_cast<float>(sh), w * static_cast<float>(sw), h * static_cast<float>(sh)};
    }
    // Side art: Blurred game, built before the window's pass (its own passes cannot be inside it); only where there is room
    const bool backdrop = picture && backdropStrength >= 0 && !covers &&
                          BuildBackdrop(cmd, picture, w * static_cast<float>(sw), h * static_cast<float>(sh));
    // (--window-shot: drawn into a texture of its own, read back after, the window's cleared)
    SDL_GPUTexture *shotTexture = nullptr;
    if (!windowShot.empty()) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = m_swapFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = sw;
        info.height = sh;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        shotTexture = SDL_CreateGPUTexture(m_device, &info);
        if (shotTexture) {
            SDL_GPUColorTargetInfo clear{};
            clear.texture = swapchain;
            clear.load_op = SDL_GPU_LOADOP_CLEAR;
            clear.store_op = SDL_GPU_STOREOP_STORE;
            clear.clear_color = {0, 0, 0, 1};
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cmd, &clear, 1, nullptr));
        }
    }
    SDL_GPUColorTargetInfo target{};
    target.texture = shotTexture ? shotTexture : swapchain;
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    target.clear_color = {0, 0, 0, 1};
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
    if (backdrop) {
        float map[4];
        port::BackdropCover(w * static_cast<float>(sw), h * static_cast<float>(sh), static_cast<float>(sw), static_cast<float>(sh), map);
        const float place[8] = {-1, 1, 1, -1, map[2], map[3], map[2] + map[0], map[3] + map[1]};
        BackdropPass(cmd, pass, nullptr, m_bd[2], 0, 0, port::kBackdropBright, place);
    }
    if (picture && m_sides && !covers) {
        const float place[12] = {-1, 1, 1, -1, 0, 0, 1, 1, 0, 0, 0, 0};
        SDL_BindGPUGraphicsPipeline(pass, m_hudPipeline);
        SDL_PushGPUVertexUniformData(cmd, 0, place, sizeof(place));
        SDL_GPUTextureSamplerBinding sides{m_sides, m_sidesSharp ? m_sharpSampler : m_presentSampler};
        SDL_BindGPUFragmentSamplers(pass, 0, &sides, 1);
        SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
    }
    if (picture) {
        const float place[12] = {-w, h, w, -h, 0, 0, 1, 1, quarters, 0, 0, 0};
        SDL_BindGPUGraphicsPipeline(pass, m_present);
        SDL_PushGPUVertexUniformData(cmd, 0, place, sizeof(place));
        SDL_GPUTextureSamplerBinding tsb{picture, sharp && (fallbackPicture || static_cast<unsigned>(times) % std::max(1u, scale) == 0) ? m_sharpSampler : m_presentSampler};
        SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
        SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
        // The readout's panels over it, each where it is on a picture of panelsWidth x panelsHeight
        // (the readout is placed on the board's part of the picture)
        w *= boardShare;
        if (anyPanels && panelsWidth > 0 && panelsHeight > 0) {
            SDL_BindGPUGraphicsPipeline(pass, m_hudPipeline);
            SDL_GPUTextureSamplerBinding hud{m_hud, m_presentSampler};
            SDL_BindGPUFragmentSamplers(pass, 0, &hud, 1);
            const float pw = static_cast<float>(panelsWidth), ph = static_cast<float>(panelsHeight);
            const float aw = static_cast<float>(m_hudWidth), ah = static_cast<float>(m_hudHeight);
            for (size_t i = 0; i < panels.size(); i++) {
                const HudPanel &p = panels[i];
                if (m_hudSpots[i].first < 0) {
                    continue;
                }
                const float px = static_cast<float>(p.x), py = static_cast<float>(p.y);
                const float pwid = static_cast<float>(p.width), phei = static_cast<float>(p.height);
                // (a plain colour's panel: the middle of its colour's cell, all over)
                const bool plain = !p.Pixels();
                const float sx = static_cast<float>(m_hudSpots[i].first) + (plain ? 0.5f : 0), sy = static_cast<float>(m_hudSpots[i].second) + (plain ? 0.5f : 0);
                const float tw = plain ? 0 : pwid, th = plain ? 0 : phei;
                // (the panel's place on the picture as shown, 0 to 1: a turned game's readouts are laid out upright on it)
                const float x0 = px / pw, y0 = py / ph, x1 = (px + pwid) / pw, y1 = (py + phei) / ph;
                const float panel[12] = {-w + 2 * w * x0, h - 2 * h * y0, -w + 2 * w * x1, h - 2 * h * y1,
                                         sx / aw, sy / ah, (sx + tw) / aw, (sy + th) / ah, 0, 0, 0, 0};
                SDL_PushGPUVertexUniformData(cmd, 0, panel, sizeof(panel));
                SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
            }
        }
    }
    SDL_EndGPURenderPass(pass);
    if (shotTexture) {
        WriteWindowShot(cmd, shotTexture, sw, sh); // (submits cmd)
        SDL_ReleaseGPUTexture(m_device, shotTexture);
        windowShot.clear();
        return;
    }
    SDL_SubmitGPUCommandBuffer(cmd);
}

// The readout's panels' places in their texture (m_hudSpots), those not there yet sent to it: false if there is nothing to
// draw. The texture is kept from one frame to the next, and so are the words in it (HudPanel::kept) and a cell of each
// plain colour: a frame sends only what is new in it. Panels are placed in rows, left to right, each in a border of a clear
// texel so the filtering does not mix them; with no room left all are placed anew, in a texture twice as tall up to the
// largest Metal makes (16384). A panel that still does not fit is left out of that frame
bool GpuRenderer::PlacePanels(SDL_GPUCommandBuffer *cmd, const std::vector<HudPanel> &panels) {
    constexpr uint32_t kWidth = 4096, kFirst = 1024, kMost = 16384;
    m_hudSpots.assign(panels.size(), {-1, -1});
    if (panels.empty()) {
        return false;
    }
    struct Sent {
        uint32_t x, y, width, height;
        const uint32_t *pixels; // (nullptr: the cell of `colour`)
        uint32_t colour;
    };
    std::vector<Sent> sent;
    const auto forget = [&] {
        m_hudKept.clear();
        m_hudColours.clear();
        m_hudX = m_hudY = m_hudRow = 0;
    };
    // (a place for `w` x `h` and its border; its first texel inside that)
    const auto place = [&](uint32_t w, uint32_t h, std::pair<int, int> &at) {
        if (w + 2 > kWidth) {
            return false;
        }
        if (m_hudX + w + 2 > kWidth) {
            m_hudX = 0;
            m_hudY += m_hudRow;
            m_hudRow = 0;
        }
        if (m_hudY + h + 2 > m_hudHeight) {
            return false;
        }
        at = {static_cast<int>(m_hudX + 1), static_cast<int>(m_hudY + 1)};
        m_hudX += w + 2;
        m_hudRow = std::max(m_hudRow, h + 2);
        return true;
    };
    const auto placeAll = [&] {
        bool all = true;
        for (size_t i = 0; i < panels.size(); i++) {
            const HudPanel &p = panels[i];
            if (p.width <= 0 || p.height <= 0) {
                continue;
            }
            const uint32_t w = static_cast<uint32_t>(p.width), h = static_cast<uint32_t>(p.height);
            std::pair<int, int> at{-1, -1};
            if (p.kept) {
                if (const auto it = m_hudKept.find(p.kept.get()); it != m_hudKept.end()) {
                    m_hudSpots[i] = it->second.at;
                    continue;
                }
            } else if (p.pixels.empty()) {
                if (const auto it = m_hudColours.find(p.colour); it != m_hudColours.end()) {
                    m_hudSpots[i] = it->second;
                    continue;
                }
            }
            const uint32_t *const pixels = p.Pixels();
            if (!(pixels ? place(w, h, at) : place(1, 1, at))) {
                all = false;
                continue;
            }
            m_hudSpots[i] = at;
            if (p.kept) {
                m_hudKept[p.kept.get()] = {p.kept, at};
            } else if (!pixels) {
                m_hudColours[p.colour] = at;
            }
            sent.push_back({static_cast<uint32_t>(at.first), static_cast<uint32_t>(at.second), pixels ? w : 1, pixels ? h : 1, pixels, p.colour});
        }
        return all;
    };
    while (!m_hud || !placeAll()) {
        const bool again = m_hud && m_hudHeight >= kMost;
        if (again && m_hudFresh) {
            break; // (as large as it is made, and all placed anew already)
        }
        sent.clear();
        m_hudSpots.assign(panels.size(), {-1, -1});
        forget();
        if (!m_hud || m_hudFresh) {
            // (not enough for one frame's: a taller one)
            if (m_hud) {
                SDL_ReleaseGPUTexture(m_device, m_hud);
            }
            m_hudWidth = kWidth;
            m_hudHeight = m_hud ? std::min(m_hudHeight * 2, kMost) : kFirst;
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = m_hudWidth;
            info.height = m_hudHeight;
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            m_hud = SDL_CreateGPUTexture(m_device, &info);
            if (!m_hud) {
                m_hudHeight = 0;
                m_hudSpots.assign(panels.size(), {-1, -1});
                return false;
            }
        }
        m_hudFresh = true; // (placed anew for this frame)
    }
    m_hudFresh = false;
    if (sent.empty()) {
        return true;
    }
    size_t texels = 0;
    for (const Sent &s : sent) {
        texels += static_cast<size_t>(s.width + 2) * (s.height + 2);
    }
    const uint32_t bytes = static_cast<uint32_t>(texels * 4);
    if (bytes > m_hudUploadSize) {
        if (m_hudUpload) {
            SDL_ReleaseGPUTransferBuffer(m_device, m_hudUpload);
        }
        m_hudUploadSize = std::max(bytes * 2, 1u << 20);
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = m_hudUploadSize;
        m_hudUpload = SDL_CreateGPUTransferBuffer(m_device, &info);
    }
    uint32_t *const to = static_cast<uint32_t *>(SDL_MapGPUTransferBuffer(m_device, m_hudUpload, true));
    if (!to) {
        forget();
        m_hudSpots.assign(panels.size(), {-1, -1});
        return false;
    }
    size_t at = 0;
    for (const Sent &s : sent) {
        const size_t stride = s.width + 2;
        std::fill_n(to + at, stride * (s.height + 2), s.pixels ? 0 : s.colour); // (the border clear, or the colour's own)
        for (uint32_t y = 0; s.pixels && y < s.height; y++) {
            std::copy_n(s.pixels + static_cast<size_t>(y) * s.width, s.width, to + at + (y + 1) * stride + 1);
        }
        at += stride * (s.height + 2);
    }
    SDL_UnmapGPUTransferBuffer(m_device, m_hudUpload);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    at = 0;
    for (const Sent &s : sent) {
        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = m_hudUpload;
        src.offset = static_cast<uint32_t>(at * 4);
        SDL_GPUTextureRegion dst{};
        dst.texture = m_hud;
        dst.x = s.x - 1;
        dst.y = s.y - 1;
        dst.w = s.width + 2;
        dst.h = s.height + 2;
        dst.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &dst, false);
        at += static_cast<size_t>(s.width + 2) * (s.height + 2);
    }
    SDL_EndGPUCopyPass(copy);
    return true;
}

// One pass of backdrop.frag from `from` into `target` (all of it), or, with `pass`, into the window's pass as it is; `place`:
// where it goes and the part of `from` it takes (present.vert's Place); `stepX`, `stepY`: the blur's taps' distance in
// `from`'s uv (none: a plain copy), `bright` how bright
void GpuRenderer::BackdropPass(SDL_GPUCommandBuffer *cmd, SDL_GPURenderPass *pass, SDL_GPUTexture *target, SDL_GPUTexture *from, float stepX,
                               float stepY, float bright, const float *place, float quarters) {
    const bool own = pass == nullptr;
    if (own) {
        SDL_GPUColorTargetInfo info{};
        info.texture = target;
        info.load_op = SDL_GPU_LOADOP_DONT_CARE;
        info.store_op = SDL_GPU_STOREOP_STORE;
        pass = SDL_BeginGPURenderPass(cmd, &info, 1, nullptr);
    }
    SDL_BindGPUGraphicsPipeline(pass, m_backdropPipeline);
    // (the present shader's place, and its turn: only the first pass, from the board's picture, turns it)
    float place12[12] = {};
    std::copy_n(place, 8, place12);
    place12[8] = quarters;
    SDL_PushGPUVertexUniformData(cmd, 0, place12, sizeof place12);
    const SDL_GPUTextureSamplerBinding binding{from, m_presentSampler};
    SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
    const float uniforms[4] = {stepX, stepY, bright, 0};
    SDL_PushGPUFragmentUniformData(cmd, 0, uniforms, sizeof uniforms);
    SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
    if (own) {
        SDL_EndGPURenderPass(pass);
    }
}

// Flicker blend: `picture` kept with the two shown before it (a new one each render shown, not each time the same is shown
// again), and the blend of the three drawn into m_flickOut, which is returned; the picture itself until there are three
SDL_GPUTexture *GpuRenderer::Deflicker(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *picture, uint32_t width, uint32_t height) {
    if (!width || !height) {
        return picture;
    }
    if (width != m_flickWidth || height != m_flickHeight || !m_flickOut) {
        SDL_WaitForGPUIdle(m_device);
        for (SDL_GPUTexture *&t : m_flickHistory) {
            if (t) {
                SDL_ReleaseGPUTexture(m_device, t);
            }
            t = nullptr;
        }
        if (m_flickOut) {
            SDL_ReleaseGPUTexture(m_device, m_flickOut);
        }
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        for (SDL_GPUTexture *&t : m_flickHistory) {
            t = SDL_CreateGPUTexture(m_device, &info);
        }
        m_flickOut = SDL_CreateGPUTexture(m_device, &info);
        m_flickWidth = width, m_flickHeight = height;
        m_flickHave = 0;
        if (!m_flickOut || !m_flickHistory[0] || !m_flickHistory[1] || !m_flickHistory[2]) {
            m_flickWidth = m_flickHeight = 0;
            return picture;
        }
    }
    if (m_flickFrame != m_frame || m_flickHave == 0) {
        // (a new picture: the oldest's texture takes it)
        m_flickFrame = m_frame;
        std::swap(m_flickHistory[2], m_flickHistory[1]);
        std::swap(m_flickHistory[1], m_flickHistory[0]);
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureLocation from{}, to{};
        from.texture = picture;
        to.texture = m_flickHistory[0];
        SDL_CopyGPUTextureToTexture(copy, &from, &to, width, height, 1, false);
        SDL_EndGPUCopyPass(copy);
        m_flickHave = std::min(m_flickHave + 1, 3);
    }
    if (m_flickHave < 3) {
        return picture;
    }
    SDL_GPUColorTargetInfo info{};
    info.texture = m_flickOut;
    info.load_op = SDL_GPU_LOADOP_DONT_CARE;
    info.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &info, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, m_deflickerPipeline);
    const float place[12] = {-1, 1, 1, -1, 0, 0, 1, 1, 0, 0, 0, 0};
    SDL_PushGPUVertexUniformData(cmd, 0, place, sizeof place);
    const SDL_GPUTextureSamplerBinding bindings[3] = {{m_flickHistory[0], m_sharpSampler}, {m_flickHistory[1], m_sharpSampler}, {m_flickHistory[2], m_sharpSampler}};
    SDL_BindGPUFragmentSamplers(pass, 0, bindings, 3);
    SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    return m_flickOut;
}

void GpuRenderer::ReleaseBackdropTextures() {
    for (int i = 0; i < 4; i++) {
        if (m_bd[i]) {
            SDL_ReleaseGPUTexture(m_device, m_bd[i]);
        }
        m_bd[i] = nullptr;
        m_bdW[i] = m_bdH[i] = 0;
    }
}

void GpuRenderer::SetSides(const std::vector<uint32_t> &pixels, int width, int height, bool sharp, const port::LayerParts *parts) {
    m_sidesSharp = sharp;
    if (parts && parts->Fit(width, height) && !pixels.empty() && pixels.size() == m_sidesPixels.size() && static_cast<int>(m_sidesWidth) == width) {
        for (const port::LayerParts::Part &p : parts->parts) {
            for (int y = p.y; y < p.y + p.h; y++) {
                const size_t at = static_cast<size_t>(y) * width + p.x;
                std::copy_n(pixels.data() + at, p.w, m_sidesPixels.data() + at);
            }
            m_sidesParts.Add(p); // (nothing added while all of it is still to be sent)
            m_sidesStale = true;
        }
        return;
    }
    m_sidesPixels = pixels;
    m_sidesParts.Whole();
    m_sidesWidth = static_cast<uint32_t>(std::max(0, width));
    m_sidesHeight = static_cast<uint32_t>(std::max(0, height));
    m_sidesStale = true;
}

// The picture made small and blurred in m_bd[2], for the window's pass to stretch over the window (BackdropCover). Sizes: a
// quarter of the picture as the window shows it (`shownW` x `shownH`), then an eighth or less, then the size Side art blur
// blurs at (port/backdrop.h's BackdropDivisor), in its shape. The textures are small and made when the window's size
// changes, not each frame
bool GpuRenderer::BuildBackdrop(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *picture, float shownW, float shownH) {
    const int at = port::BackdropDivisor(backdropStrength);
    const int div[4] = {4, std::min(8, at), at, at};
    int bw[4], bh[4];
    for (int i = 0; i < 4; i++) {
        bw[i] = std::max(8, static_cast<int>(shownW / static_cast<float>(div[i])));
        bh[i] = std::max(8, static_cast<int>(shownH / static_cast<float>(div[i])));
        if (!m_bd[i] || m_bdW[i] != bw[i] || m_bdH[i] != bh[i]) {
            if (m_bd[i]) {
                SDL_WaitForGPUIdle(m_device); // (a size change, as the window is resized)
                SDL_ReleaseGPUTexture(m_device, m_bd[i]);
            }
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = m_swapFormat;
            info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = static_cast<uint32_t>(bw[i]);
            info.height = static_cast<uint32_t>(bh[i]);
            info.layer_count_or_depth = 1;
            info.num_levels = 1;
            m_bd[i] = SDL_CreateGPUTexture(m_device, &info);
            m_bdW[i] = bw[i];
            m_bdH[i] = bh[i];
            if (!m_bd[i]) {
                return false;
            }
        }
    }
    const float all[8] = {-1, 1, 1, -1, 0, 0, 1, 1};
    BackdropPass(cmd, nullptr, m_bd[0], picture, 0, 0, 1, all, static_cast<float>(asShown ? 0 : turn & 3)); // (upright, as the picture is shown)
    BackdropPass(cmd, nullptr, m_bd[1], m_bd[0], 0, 0, 1, all); // (each a plain halving: the mean of four texels)
    BackdropPass(cmd, nullptr, m_bd[2], m_bd[1], 0, 0, 1, all);
    // (two rounds of across and down, the taps a texel apart)
    const float sx = 1.0f / static_cast<float>(bw[2]), sy = 1.0f / static_cast<float>(bh[2]);
    BackdropPass(cmd, nullptr, m_bd[3], m_bd[2], sx, 0, 1, all);
    BackdropPass(cmd, nullptr, m_bd[2], m_bd[3], 0, sy, 1, all);
    BackdropPass(cmd, nullptr, m_bd[3], m_bd[2], sx, 0, 1, all);
    BackdropPass(cmd, nullptr, m_bd[2], m_bd[3], 0, sy, 1, all);
    return true;
}

// The texture read back (a check's window shot), and `cmd` submitted
void GpuRenderer::WriteWindowShot(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *texture, uint32_t width, uint32_t height) {
    SDL_GPUTransferBufferCreateInfo tb{};
    tb.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tb.size = width * height * 4;
    SDL_GPUTransferBuffer *buffer = SDL_CreateGPUTransferBuffer(m_device, &tb);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion region{};
    region.texture = texture;
    region.w = width;
    region.h = height;
    region.d = 1;
    SDL_GPUTextureTransferInfo to{};
    to.transfer_buffer = buffer;
    SDL_DownloadFromGPUTexture(copy, &region, &to);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    SDL_WaitForGPUFences(m_device, true, &fence, 1);
    SDL_ReleaseGPUFence(m_device, fence);
    const uint8_t *bytes = static_cast<const uint8_t *>(SDL_MapGPUTransferBuffer(m_device, buffer, false));
    if (bytes) {
        std::vector<uint32_t> rgba(static_cast<size_t>(width) * height);
        const bool bgra = m_swapFormat == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || m_swapFormat == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
        for (size_t i = 0; i < rgba.size(); i++) {
            const uint8_t *p = bytes + i * 4;
            rgba[i] = bgra ? (0xFF000000u | static_cast<uint32_t>(p[0]) << 16 | static_cast<uint32_t>(p[1]) << 8 | p[2])
                           : (0xFF000000u | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[1]) << 8 | p[0]);
        }
        WritePng(windowShot.c_str(), rgba.data(), width, height);
        SDL_UnmapGPUTransferBuffer(m_device, buffer);
    }
    SDL_ReleaseGPUTransferBuffer(m_device, buffer);
}

} // namespace naomicomp
