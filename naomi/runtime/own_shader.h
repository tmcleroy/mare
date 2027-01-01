// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; after spelunkomp's.
// The Shader feature's choices by name, and its Your own, which the game (port/main.cpp) and the launcher
// (launcher/src/description.cpp: the player's presets under it, recomp-common/own_shaders.h) both name. A choice is
// kept in settings.ini by its name ([features] shader_id, recomp-common/settings.h), so the list's order is free.
#pragma once

#include <cstddef>

namespace naomicomp {

// In the order of the menu's choices (runtime/features.cpp), and of kShaderPresets after Off (port/main.cpp)
constexpr const char *kShaderIds[] = {"off",          "crt",           "crt-lottes",       "crt-royale",    "crt-guest",
                                      "crt-light",    "crt-newpixie",  "cathode", "crt-dos-clean", "crt-dos-dirty", "crt-dos-scanlines",
                                      "scanlines-light",  "scanlines-strong",
                                      "scanlines-ossc", "scanlines-dark", "xbrz",          "scalefx",       "your-own"};
constexpr size_t kShaderCount = sizeof kShaderIds / sizeof kShaderIds[0];
constexpr int kYourOwnShader = static_cast<int>(kShaderCount) - 1;
static_assert(kShaderIds[kYourOwnShader][0] == 'y', "Your own is the last choice");

} // namespace naomicomp
