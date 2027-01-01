// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Include after the compute shader sources in a private namespace.
SDL_GPUComputePipeline *SharpPipeline(SDL_GPUDevice *device, unsigned x, unsigned y, unsigned buffers) {
    SDL_GPUComputePipelineCreateInfo p{};
    p.threadcount_x = x;
    p.threadcount_y = y;
    p.threadcount_z = 1;
    p.num_readonly_storage_buffers = p.num_readwrite_storage_textures = p.num_uniform_buffers = 1;
    p.num_readwrite_storage_buffers = buffers;
    const auto formats = SDL_GetGPUShaderFormats(device);
    if (formats & SDL_GPU_SHADERFORMAT_MSL) {
        p.code = reinterpret_cast<const Uint8 *>(k_msl);
        p.code_size = sizeof(k_msl) - 1;
        p.format = SDL_GPU_SHADERFORMAT_MSL;
        p.entrypoint = "main0";
    } else if (formats & SDL_GPU_SHADERFORMAT_SPIRV) {
        p.code = k_spirv;
        p.code_size = sizeof k_spirv;
        p.format = SDL_GPU_SHADERFORMAT_SPIRV;
        p.entrypoint = "main";
    }
#ifdef _WIN32
    else if (formats & SDL_GPU_SHADERFORMAT_DXBC) {
        auto *dll = SDL_LoadObject("d3dcompiler_47.dll");
        if (!dll) {
            return nullptr;
        }
        auto compile = reinterpret_cast<decltype(&D3DCompile)>(SDL_LoadFunction(dll, "D3DCompile"));
        ID3DBlob *bytes = nullptr, *errors = nullptr;
        SDL_GPUComputePipeline *pipe = nullptr;
        if (compile &&
            SUCCEEDED(compile(k_hlsl, sizeof(k_hlsl) - 1, nullptr, nullptr, nullptr, "main", "cs_5_1", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &bytes, &errors))) {
            p.code = static_cast<const Uint8 *>(bytes->GetBufferPointer());
            p.code_size = bytes->GetBufferSize();
            p.format = SDL_GPU_SHADERFORMAT_DXBC;
            p.entrypoint = "main";
            pipe = SDL_CreateGPUComputePipeline(device, &p);
        }
        if (errors) {
            fprintf(stderr, "sharp: %s\n", static_cast<const char *>(errors->GetBufferPointer()));
            errors->Release();
        }
        if (bytes) {
            bytes->Release();
        }
        SDL_UnloadObject(dll);
        return pipe;
    }
#endif
    else
        return nullptr;
    return SDL_CreateGPUComputePipeline(device, &p);
}
