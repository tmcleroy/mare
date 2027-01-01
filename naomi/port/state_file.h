// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Save-state compression: zlib at Z_BEST_SPEED behind an 8-byte magic + 8-byte uncompressed size,
// with transparent fallback to older uncompressed save states on load.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <zlib.h>

#include "../runtime/state.h"

namespace naomicomp {

inline constexpr char kPackedStateMagic[8] = {'R', 'E', 'C', 'O', 'M', 'P', 'S', 'Z'};

inline bool PackState(const std::vector<uint8_t> &raw, std::vector<uint8_t> &out) {
    uLongf packed = compressBound(static_cast<uLong>(raw.size()));
    out.resize(16 + static_cast<size_t>(packed));
    std::memcpy(out.data(), kPackedStateMagic, 8);
    const uint64_t rawSize = raw.size();
    std::memcpy(out.data() + 8, &rawSize, sizeof(rawSize));
    if (compress2(out.data() + 16, &packed, raw.data(), static_cast<uLong>(raw.size()), Z_BEST_SPEED) != Z_OK) {
        out.clear();
        return false;
    }
    out.resize(16 + static_cast<size_t>(packed));
    return true;
}

inline bool UnpackState(std::vector<uint8_t> &data) {
    if (data.size() < 16 || std::memcmp(data.data(), kPackedStateMagic, 8) != 0) {
        return true; // older uncompressed state
    }
    uint64_t rawSize = 0;
    std::memcpy(&rawSize, data.data() + 8, sizeof(rawSize));
    if (rawSize > (256ull << 20)) {
        return false;
    }
    std::vector<uint8_t> raw(static_cast<size_t>(rawSize));
    uLongf size = static_cast<uLongf>(rawSize);
    if (uncompress(raw.data(), &size, data.data() + 16, static_cast<uLong>(data.size() - 16)) != Z_OK || size != rawSize) {
        return false;
    }
    data = std::move(raw);
    return true;
}

// What a state the game's program writes starts with, before the board: "naomicomp state N ID", its length first. (The
// windowless program's own --save-state files start with the board.)
inline constexpr char kStateHead[] = "naomicomp state ";
inline bool HasStateHead(const std::vector<uint8_t> &data) {
    constexpr size_t words = sizeof(kStateHead) - 1;
    return data.size() >= sizeof(uint64_t) + words && std::memcmp(data.data() + sizeof(uint64_t), kStateHead, words) == 0;
}
// It read, `ar` left at the board: the state's version, or 0 when it is another game's, a later version's or none
inline uint32_t ReadStateHead(Archive &ar, const std::string &game) {
    uint64_t length = 0;
    ar.Pod(length);
    std::string head(length < 256 ? static_cast<size_t>(length) : 0, ' ');
    ar.Bytes(head.data(), head.size());
    for (uint32_t v = 1; ar.Ok() && v <= kStateVersion; v++) {
        if (head == kStateHead + std::to_string(v) + " " + game) {
            return v;
        }
    }
    return 0;
}

// A state just written as it is, packed on a thread of its own and put in the file's place. Either file loads, so a load
// meanwhile, or a game closed before it is done, finds a whole state
class StatePacking {
public:
    ~StatePacking() {
        Wait();
    }
    void Wait() {
        if (m_thread.joinable()) {
            m_thread.join();
        }
    }
    void Start(const std::string &path, std::vector<uint8_t> raw) {
        Wait();
        m_thread = std::thread([path, raw = std::move(raw)] {
            std::vector<uint8_t> packed;
            if (!PackState(raw, packed)) {
                return;
            }
            const std::string temp = path + ".pack";
            std::FILE *f = std::fopen(temp.c_str(), "wb");
            if (!f) {
                return;
            }
            bool ok = std::fwrite(packed.data(), 1, packed.size(), f) == packed.size();
            ok = std::fclose(f) == 0 && ok;
            std::error_code error;
            if (ok && std::filesystem::exists(path, error)) { // (not a state deleted meanwhile)
                std::filesystem::rename(temp, path, error);
            }
            std::filesystem::remove(temp, error); // (gone already where it was put in place)
        });
    }

private:
    std::thread m_thread;
};

} // namespace naomicomp
