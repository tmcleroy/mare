// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A file or a folder as a file:// address, for the system to open in its own program (SDL_OpenURL)
#pragma once

#include <SDL3/SDL_misc.h>

#include <filesystem>
#include <string>
#include <system_error>

namespace naomicomp {

// (its bytes outside the plain ones as %XX)
inline std::string FileUrl(const std::filesystem::path &path) {
    std::string url = "file://";
#ifdef _WIN32
    url += '/'; // (file:///C:/...)
#endif
    std::error_code error;
    for (const auto letter : std::filesystem::absolute(path, error).generic_u8string()) {
        const unsigned char c = static_cast<unsigned char>(letter);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_' ||
            c == '.' || c == '~' || c == ':') {
            url += static_cast<char>(c);
        } else {
            static const char kHex[] = "0123456789ABCDEF";
            url += '%';
            url += kHex[c >> 4];
            url += kHex[c & 15];
        }
    }
    return url;
}
// False if the system would not open it
inline bool OpenInSystem(const std::filesystem::path &path) {
    return SDL_OpenURL(FileUrl(path).c_str());
}

} // namespace naomicomp
