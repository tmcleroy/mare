// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A MAME CHD image (version 5), read only: its hunks, with the CD codecs MAME writes GD-ROMs with (cdlz: LZMA,
// cdzl: deflate, cdfl: FLAC), and its metadata. Written from the format as
// MAME's chd.cpp and chdcodec.cpp describe it.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace naomicomp {

class Chd {
public:
    ~Chd();
    bool Open(const std::string &path, std::string &error);
    uint32_t HunkBytes() const {
        return m_hunkBytes;
    }
    // A hunk, decompressed (hunkBytes() bytes); false if it cannot be read
    bool ReadHunk(uint32_t hunk, std::vector<uint8_t> &out);
    // The metadata entries with this tag, in order
    std::vector<std::string> Metadata(uint32_t tag);
    // The data's SHA-1 as the header records it (20 bytes)
    const uint8_t *Sha1() const {
        return m_sha1;
    }

private:
    FILE *m_file = nullptr;
    uint32_t m_codecs[4] = {};
    uint64_t m_logicalBytes = 0, m_mapOffset = 0, m_metaOffset = 0;
    uint32_t m_hunkBytes = 0, m_unitBytes = 0, m_hunkCount = 0;
    uint8_t m_sha1[20] = {};
    struct Entry {
        uint8_t type = 0;
        uint32_t length = 0;
        uint64_t offset = 0;
    };
    std::vector<Entry> m_map;

    bool ReadAt(uint64_t offset, void *data, size_t size);
    bool DecodeMap(std::string &error);
    bool Decompress(uint32_t codec, const uint8_t *src, uint32_t length, std::vector<uint8_t> &out);
};

} // namespace naomicomp
