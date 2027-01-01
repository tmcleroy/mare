// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's port/side_art.h.
//
// The game's own pictures, made from the player's own ROM set (nothing is shipped): the game program run again, unseen
// (--make-side-art-here, started by the launcher's Tools > Make side art), runs the board from the power on to the frames
// game.cfg names and keeps a part of each as a PNG in the game's saves folder (side-art/). A moment is a line:
//
//   side_art_1 = Title | 2530 | 0 16 640 462     (its name, the frame, then the part kept: x y width height, in the
//                                                  picture the board draws, 640 wide; none: all of it)
//
// The first is the game's title: the launcher shows it as the game's Library picture (Filter & Sort > Pictures > Title
// screen: Collection::title_picture "side-art/title.png"). side-art.txt is written last: the plan's key, then each
// picture and its pixel's width over its height (as the launcher reads it). Never read by or written to the board.
#pragma once

#include "png_write.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace naomicomp {

constexpr int kSideArtMost = 8; // (side_art_1 to side_art_8)

struct SideArtMoment {
    std::string name, file; // (file: the name made safe, "title.png")
    uint64_t frame = 0;
    int x = 0, y = 0, w = 0, h = 0; // (w 0: the whole picture)
};

inline std::string SideArtTrim(const std::string &s) {
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// The moments of a game.cfg (`value(n)`: the text of side_art_n, "" for none), in order; none: the game has no side art
template <class Config>
std::vector<SideArtMoment> ReadSideArtPlan(const Config &config) {
    std::vector<SideArtMoment> moments;
    for (int n = 1; n <= kSideArtMost; n++) {
        const auto it = config.find("side_art_" + std::to_string(n));
        if (it == config.end()) {
            continue;
        }
        std::vector<std::string> fields;
        std::stringstream in(it->second);
        for (std::string f; std::getline(in, f, '|');) {
            fields.push_back(SideArtTrim(f));
        }
        if (fields.size() < 2 || fields[0].empty()) {
            continue;
        }
        SideArtMoment m;
        m.name = fields[0];
        for (char c : m.name) {
            m.file += isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(tolower(static_cast<unsigned char>(c))) : '-';
        }
        m.file += ".png";
        m.frame = strtoull(fields[1].c_str(), nullptr, 0);
        if (fields.size() > 2) {
            sscanf(fields[2].c_str(), "%d %d %d %d", &m.x, &m.y, &m.w, &m.h);
        }
        moments.push_back(m);
    }
    return moments;
}

// What the pictures were made from: they are made again when it changes
inline std::string SideArtKey(const std::vector<SideArtMoment> &moments) {
    std::string key = "1";
    for (const SideArtMoment &m : moments) {
        key += "|" + m.name + ":" + std::to_string(m.frame) + ":" + std::to_string(m.x) + "," + std::to_string(m.y) + "," +
               std::to_string(m.w) + "," + std::to_string(m.h);
    }
    return key;
}

// side-art/ in the saves folder
inline std::filesystem::path SideArtFolder(const std::string &saves) {
    return std::filesystem::path(saves.empty() ? "." : saves) / "side-art";
}

// The player's own pictures in `folder` as they are now (left.png, right.png, split.png: each one's time, or none), to see
// one put there or changed after Show side art folder opened it, and show it at once
inline std::string OwnSideArtStamp(const std::filesystem::path &folder) {
    std::string stamp;
    for (const char *name : {"left.png", "right.png", "split.png"}) {
        std::error_code e;
        const auto when = std::filesystem::last_write_time(folder / name, e);
        stamp += e ? std::string("-") : std::to_string(static_cast<long long>(when.time_since_epoch().count()));
        stamp += ' ';
    }
    return stamp;
}

// Whether the folder has pictures made for this plan (side-art.txt's first line its key)
inline bool SideArtMade(const std::string &saves, const std::vector<SideArtMoment> &moments) {
    std::ifstream in(SideArtFolder(saves) / "side-art.txt");
    std::string key;
    if (!std::getline(in, key) || key != SideArtKey(moments)) {
        return false;
    }
    for (const SideArtMoment &m : moments) {
        std::error_code error;
        if (!std::filesystem::exists(SideArtFolder(saves) / m.file, error)) {
            return false;
        }
    }
    return true;
}

// The part of a picture (`pixels`, XBGR, width x height) a moment keeps, written as its file; the pixel's width over its
// height of the part as shown (the picture 4:3 whatever its pixels) is added to `text`
inline bool WriteSideArtPicture(const std::string &saves, const SideArtMoment &m, const std::vector<uint32_t> &pixels, int width, int height,
                                std::string &text, bool standing = false) {
    int x = m.x, y = m.y, w = m.w, h = m.h;
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > width || y + h > height) {
        x = y = 0;
        w = width;
        h = height;
    }
    std::vector<uint32_t> part(static_cast<size_t>(w) * h);
    for (int row = 0; row < h; row++) {
        std::copy_n(&pixels[static_cast<size_t>(y + row) * width + x], w, &part[static_cast<size_t>(row) * w]);
    }
    std::error_code error;
    std::filesystem::create_directories(SideArtFolder(saves), error);
    const std::filesystem::path path = SideArtFolder(saves) / m.file;
    const std::string temp = path.string() + ".new";
    if (!WritePng(temp.c_str(), part.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h))) {
        return false;
    }
    std::filesystem::rename(temp, path, error);
    // (4:3 over the picture's width in pixels, over 3 over its height: height / 480 for the board's 640 columns; a
    // game made for a monitor on its side, its picture stood up (`standing`): 3:4)
    char line[96];
    const double shown = standing ? 3.0 / 4.0 : 4.0 / 3.0;
    snprintf(line, sizeof line, "%s %.4f\n", m.file.c_str(), shown * height / width);
    text += line;
    return !error;
}

inline bool WriteSideArtText(const std::string &saves, const std::vector<SideArtMoment> &moments, const std::string &pictures) {
    std::ofstream out(SideArtFolder(saves) / "side-art.txt");
    out << SideArtKey(moments) << "\n" << pictures;
    return static_cast<bool>(out);
}

} // namespace naomicomp
