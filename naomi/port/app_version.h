// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The app's version, which two players of a match must have the same of. It is read from version.txt, beside the program or
// in the app's Resources (macOS), and not compiled in: a game that a new version doesn't change is then the same file, and an
// update doesn't download it (../docs/UPDATES.md). A copy of frontend/app_version.h.
#pragma once

#include <SDL3/SDL_filesystem.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace port {

inline const std::string &AppVersion() {
    static const std::string version = [] {
        std::string text;
        if (const char *base = SDL_GetBasePath()) {
            const std::filesystem::path program = std::filesystem::u8path(base);
            for (const std::filesystem::path &at : {program / "version.txt", program / ".." / "Resources" / "version.txt"}) {
                std::ifstream in(at);
                if (std::getline(in, text) && !text.empty()) {
                    break;
                }
            }
        }
        while (!text.empty() && (text.back() == '\r' || text.back() == ' ')) {
            text.pop_back();
        }
        return text.empty() ? std::string("unknown") : text;
    }();
    return version;
}

// Which build this is: build.txt, beside version.txt, where a package has one; else the version
inline const std::string &AppBuild() {
    static const std::string build = [] {
        std::string text;
        if (const char *base = SDL_GetBasePath()) {
            const std::filesystem::path program = std::filesystem::u8path(base);
            for (const std::filesystem::path &at : {program / "build.txt", program / ".." / "Resources" / "build.txt"}) {
                std::ifstream in(at);
                if (std::getline(in, text) && !text.empty()) {
                    break;
                }
            }
        }
        while (!text.empty() && (text.back() == '\r' || text.back() == ' ')) {
            text.pop_back();
        }
        return text.empty() ? AppVersion() : text;
    }();
    return build;
}

} // namespace port
