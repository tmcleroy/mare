#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#
# The one change the Windows build makes to SDL's source (windows.sh runs it on the unpacked archive): the shaders SDL has of its
# own for Direct3D 12, which it makes a pipeline of for every window, as DXBC (shader model 5.1) and not DXIL (6.0). Some drivers
# say they take DXIL and end the program as they compile it: AMD's 24.20.11016.4 of 2018 does (a breakpoint in amdxc64.dll).
# Every driver with Direct3D 12 takes DXBC, and the games' own shaders are DXBC too.
#   tools/release/patch_sdl.py path/to/SDL3-source
import pathlib
import shutil
import sys

d3d12 = pathlib.Path(sys.argv[1], "src/gpu/d3d12")
shutil.copyfile(pathlib.Path(__file__).parent / "sdl/D3D12_Blit.h", d3d12 / "D3D12_Blit.h")
path = d3d12 / "SDL_gpu_d3d12.c"
text = path.read_text(encoding="utf-8")
old, new = "shaderCreateInfo.format = SDL_GPU_SHADERFORMAT_DXIL;", "shaderCreateInfo.format = SDL_GPU_SHADERFORMAT_DXBC; // (MARE: patch_sdl.py)"
if new not in text:
    if text.count(old) != 1:
        sys.exit(f"patch_sdl.py: {path} is not as expected: look at the change again for this SDL")
    path.write_text(text.replace(old, new), encoding="utf-8")
