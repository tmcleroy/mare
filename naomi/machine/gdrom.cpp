// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "gdrom.h"

#include "chd.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace naomicomp {

GdRom::GdRom()
    : m_chd(std::make_unique<Chd>()) {}

GdRom::~GdRom() = default;

// A GDI dump: its first line the number of tracks, then a line a track: its number, its first sector (LBA), its type
// (4 data, 0 audio), its sector size (2352 or 2048), its file (quoted when it has spaces, beside the .gdi), and 0
bool GdRom::OpenGdi(const std::string &path, std::string &error) {
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line)) {
        error = path + " could not be read";
        return false;
    }
    const std::filesystem::path folder = std::filesystem::path(path).parent_path();
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        int number = 0, type = 0;
        uint32_t lba = 0, sectorBytes = 0;
        if (!(fields >> number >> lba >> type >> sectorBytes)) {
            continue;
        }
        fields >> std::ws;
        std::string file;
        if (fields.peek() == '"') {
            fields.get();
            std::getline(fields, file, '"');
        } else {
            fields >> file;
        }
        if (type != 4 || (sectorBytes != 2352 && sectorBytes != 2048)) {
            continue; // (audio: no files there)
        }
        std::error_code ec;
        const std::filesystem::path trackPath = folder / file;
        const uintmax_t bytes = std::filesystem::file_size(trackPath, ec);
        if (ec) {
            error = trackPath.string() + " (named by " + std::filesystem::path(path).filename().string() + ") is not there";
            return false;
        }
        Track t;
        t.lba = lba;
        t.frames = static_cast<uint32_t>(bytes / sectorBytes);
        t.raw = sectorBytes == 2352;
        t.file = trackPath.string();
        m_tracks.push_back(t);
    }
    if (m_tracks.empty()) {
        error = path + " names no data track";
        return false;
    }
    return true;
}

bool GdRom::Open(const std::string &path, std::string &error) {
    std::string extension = std::filesystem::path(path).extension().string();
    for (char &c : extension) {
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }
    if (extension == ".gdi") {
        return OpenGdi(path, error);
    }
    if (!m_chd->Open(path, error)) {
        return false;
    }
    m_hunk.resize(m_chd->HunkBytes());
    m_framesPerHunk = m_chd->HunkBytes() / m_frameBytes;
    // The tracks, from the image's GD-ROM metadata. In the image each track's sectors follow the last's, padded to a
    // multiple of 4; on the disc the high-density area (track 3 on) starts at LBA 45000
    uint32_t chdFrame = 0, lba = 0;
    for (const std::string &entry : m_chd->Metadata(('C' << 24) | ('H' << 16) | ('G' << 8) | 'D')) {
        const char *meta = entry.c_str();
        int number = 0, frames = 0, pad = 0, pregap = 0, postgap = 0;
        char type[32] = {}, subtype[32] = {}, pgtype[32] = {}, pgsub[32] = {};
        if (sscanf(meta, "TRACK:%d TYPE:%31s SUBTYPE:%31s FRAMES:%d PAD:%d PREGAP:%d PGTYPE:%31s PGSUB:%31s POSTGAP:%d", &number, type, subtype, &frames, &pad, &pregap, pgtype, pgsub, &postgap) < 5) {
            continue;
        }
        // In the image: each track's frames (a pregap it holds first) padded to a multiple of 4. On the disc: PAD
        // frames of nothing after a track, and the high-density area (track 3 on) from LBA 45000
        Track t;
        if (number == 3) {
            lba = 45000;
        }
        const uint32_t storedPregap = (pgtype[0] == 'V') ? static_cast<uint32_t>(pregap) : 0;
        t.lba = lba + static_cast<uint32_t>(pregap);
        t.frames = static_cast<uint32_t>(frames) - storedPregap;
        t.chdFrame = chdFrame + storedPregap;
        t.raw = strcmp(type, "MODE1_RAW") == 0 || strcmp(type, "MODE2_RAW") == 0;
        m_tracks.push_back(t);
        lba = t.lba + t.frames + static_cast<uint32_t>(postgap) + static_cast<uint32_t>(pad);
        chdFrame += (static_cast<uint32_t>(frames) + 3) & ~3u;
    }
    if (getenv("NAOMICOMP_TRACE_GDROM")) {
        for (const Track &t : m_tracks) {
            fprintf(stderr, "gdrom: track lba %u frames %u chd frame %u raw %d\n", t.lba, t.frames, t.chdFrame, t.raw);
        }
        for (const std::string &m : m_chd->Metadata(('C' << 24) | ('H' << 16) | ('G' << 8) | 'D')) {
            fprintf(stderr, "gdrom: %s\n", m.c_str());
        }
    }
    if (m_tracks.empty()) {
        error = path + " is not a GD-ROM image";
        return false;
    }
    return true;
}

bool GdRom::ReadSector(uint32_t lba, uint8_t *out) {
    // (the last track that covers it: the high-density area's start overrides the low-density area's end)
    for (auto it = m_tracks.rbegin(); it != m_tracks.rend(); ++it) {
        const Track &t = *it;
        if (lba < t.lba || lba >= t.lba + t.frames) {
            continue;
        }
        if (!t.file.empty()) {
            std::ifstream in(t.file, std::ios::binary);
            const uint32_t sectorBytes = t.raw ? 2352 : 2048;
            in.seekg(static_cast<std::streamoff>(lba - t.lba) * sectorBytes + (t.raw ? 16 : 0));
            return static_cast<bool>(in.read(reinterpret_cast<char *>(out), 2048));
        }
        const uint32_t frame = t.chdFrame + (lba - t.lba);
        const int64_t hunk = frame / m_framesPerHunk;
        if (hunk != m_hunkNumber) {
            if (!m_chd->ReadHunk(static_cast<uint32_t>(hunk), m_hunk)) {
                return false;
            }
            m_hunkNumber = hunk;
        }
        const uint8_t *sector = m_hunk.data() + (frame % m_framesPerHunk) * m_frameBytes;
        std::memcpy(out, sector + (t.raw ? 16 : 0), 2048);
        return true;
    }
    return false;
}

bool GdRom::FindFile(uint32_t directoryLba, const std::string &name, uint32_t &lba, uint32_t &size, uint32_t directoryBytes) {
    std::string wanted = name;
    for (auto &c : wanted) {
        c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    }
    const uint32_t sectors = directoryBytes ? (directoryBytes + 2047) / 2048 : 1;
    uint8_t dir[2048];
    for (uint32_t s = 0; s < sectors; s++) {
        if (!ReadSector(directoryLba + s, dir)) {
            return false;
        }
        // (records do not cross a sector: a 0 ends the sector's)
        for (uint32_t at = 0; at < 2048 && dir[at];) {
            const uint8_t length = dir[at];
            const uint8_t nameLength = dir[at + 32];
            std::string entry(reinterpret_cast<const char *>(&dir[at + 33]), nameLength);
            const size_t semi = entry.find(';');
            if (semi != std::string::npos) {
                entry.resize(semi);
            }
            if (entry == wanted) {
                lba = dir[at + 2] | (dir[at + 3] << 8) | (dir[at + 4] << 16) | (static_cast<uint32_t>(dir[at + 5]) << 24);
                size = dir[at + 10] | (dir[at + 11] << 8) | (dir[at + 12] << 16) | (static_cast<uint32_t>(dir[at + 13]) << 24);
                return true;
            }
            at += length;
        }
    }
    return false;
}

bool GdRom::FindRootFile(const std::string &name, uint32_t &lba, uint32_t &size) {
    uint8_t pvd[2048];
    if (!ReadSector(45000 + 16, pvd) || std::memcmp(&pvd[1], "CD001", 5) != 0) {
        return false;
    }
    const uint8_t *root = pvd + 156;
    const uint32_t rootLba = root[2] | (root[3] << 8) | (root[4] << 16) | (static_cast<uint32_t>(root[5]) << 24);
    const uint32_t rootBytes = root[10] | (root[11] << 8) | (root[12] << 16) | (static_cast<uint32_t>(root[13]) << 24);
    return FindFile(rootLba, name, lba, size, rootBytes);
}

bool GdRom::ReadFile(uint32_t lba, uint32_t size, std::vector<uint8_t> &out) {
    out.assign((static_cast<size_t>(size) + 2047) / 2048 * 2048, 0);
    for (uint32_t s = 0; s < out.size() / 2048; s++) {
        if (!ReadSector(lba + s, &out[s * 2048])) {
            return false;
        }
    }
    out.resize(size);
    return true;
}

} // namespace naomicomp
