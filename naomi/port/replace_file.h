// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A file written whole beside its place put there, over the one before
#pragma once

#include <cstdio>
#include <string>

#ifdef _WIN32
// (as windows.h has it, without the rest of windows.h)
extern "C" __declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);
#endif

namespace naomicomp {

// (Not std::rename on Windows: there it fails where there is a file already, so only the first of a game's saves would
// ever be kept. The names are read as fopen reads them, in the system's code page)
inline bool ReplaceFileWith(const std::string &fresh, const std::string &path) {
#ifdef _WIN32
    return MoveFileExA(fresh.c_str(), path.c_str(), 1 /* MOVEFILE_REPLACE_EXISTING */) != 0;
#else
    return std::rename(fresh.c_str(), path.c_str()) == 0;
#endif
}

} // namespace naomicomp
