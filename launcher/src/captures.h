// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The videos and pictures a game saved, listed for the Captures page: what is in its saves folder's videos/, screenshots/
// and exports/ (GIFs, and folders of pictures, each of which is one). Its recordings and 3D scenes are listed elsewhere
// (description.cpp, recomp-common/scene_page.h), and what is in their folders is none of these.
#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace mare::captures {

namespace fs = std::filesystem;

struct Made {
    enum Kind { Video, Picture, Folder } kind = Picture;
    fs::path path;       // (the file; of a folder of pictures, the folder)
    fs::path opens;      // (what Open shows: the file; of a folder, its GIF, else the folder)
    fs::path shows;      // (a PNG to show it by; "": none)
    std::string name;
    size_t pictures = 0; // (a folder's)
    bool gif = false;
    std::time_t when = 0;
};

inline std::string Ending(const fs::path &file) {
    std::string text = file.extension().u8string();
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char one) { return static_cast<char>(std::tolower(one)); });
    return text;
}
inline bool IsVideo(const fs::path &file) {
    const std::string is = Ending(file);
    return is == ".mp4" || is == ".mkv" || is == ".webm" || is == ".mov" || is == ".avi";
}
inline bool IsPicture(const fs::path &file) {
    const std::string is = Ending(file);
    return is == ".png" || is == ".gif" || is == ".jpg" || is == ".jpeg" || is == ".svg";
}
inline bool Hidden(const fs::path &file) { return file.filename().u8string().rfind('.', 0) == 0; }
inline std::time_t When(const fs::path &file) {
    std::error_code error;
    const auto written = fs::last_write_time(file, error);
    // (C++17 has no other way from the file system's clock to the calendar's)
    return error ? 0 : std::time(nullptr) - static_cast<std::time_t>(std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now() - written).count());
}
inline Made File(const fs::path &file) {
    Made one;
    one.kind = IsVideo(file) ? Made::Video : Made::Picture;
    one.path = one.opens = file;
    one.name = file.stem().u8string();
    one.gif = Ending(file) == ".gif";
    one.shows = Ending(file) == ".png" ? file : fs::path();
    one.when = When(file);
    return one;
}
// A folder of pictures, and those in it
inline void Folders(const fs::path &folder, std::vector<Made> &list, int deep = 0) {
    Made one;
    one.kind = Made::Folder;
    one.path = one.opens = folder;
    one.name = folder.filename().u8string();
    std::vector<fs::path> pngs;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        const fs::path path = it->path();
        if (Hidden(path)) {
            continue;
        }
        if (it->is_directory(ignored)) {
            if (deep < 4) {
                Folders(path, list, deep + 1);
            }
        } else if (IsVideo(path)) {
            list.push_back(File(path));
        } else if (IsPicture(path)) {
            one.pictures++;
            one.when = std::max(one.when, When(path));
            if (Ending(path) == ".gif") {
                one.gif = true;
                one.opens = path;
            } else if (Ending(path) == ".png") {
                pngs.push_back(path);
            }
        }
    }
    if (!one.pictures) {
        return;
    }
    // (the one that has the folder's name is an animation whole; else the first)
    std::sort(pngs.begin(), pngs.end());
    for (const fs::path &png : pngs) {
        if (one.shows.empty() || png.stem() == folder.filename()) {
            one.shows = png;
        }
    }
    list.push_back(std::move(one));
}
// Those of one saves folder
inline std::vector<Made> List(const fs::path &saves) {
    std::vector<Made> list;
    for (const char *under : {"videos", "screenshots", "exports"}) {
        const bool exports = std::string(under) == "exports";
        std::error_code error;
        for (fs::directory_iterator it(saves / under, error), end; !error && it != end; it.increment(error)) {
            std::error_code ignored;
            const fs::path path = it->path();
            const std::string name = path.filename().u8string();
            if (Hidden(path)) {
                continue;
            }
            if (it->is_directory(ignored)) {
                if (!exports || (name != "scenes" && name != "stages" && name != "replays")) {
                    Folders(path, list);
                }
            } else if (IsVideo(path) || IsPicture(path)) {
                list.push_back(File(path));
            }
        }
    }
    return list;
}

// A path as the address the system opens
inline std::string Address(const fs::path &path) {
    const std::string text = path.generic_u8string();
    std::string url = text.empty() || text[0] != '/' ? "file:///" : "file://"; // (C:/...)
    for (const unsigned char one : text) {
        if (one < 0x80 && (std::isalnum(one) || std::string("/-_.~:").find(static_cast<char>(one)) != std::string::npos)) {
            url += static_cast<char>(one);
        } else {
            constexpr char kHex[] = "0123456789ABCDEF";
            url += '%';
            url += kHex[one >> 4];
            url += kHex[one & 15];
        }
    }
    return url;
}

} // namespace mare::captures
