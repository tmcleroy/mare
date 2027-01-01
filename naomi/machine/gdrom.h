// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A GD-ROM as the player's CHD image holds it (read with machine/chd), or a GDI dump (a .gdi file naming each track's
// file, as Dreamcast discs are often kept): its sectors by their place on the disc (LBA), and the ISO 9660 file system
// of its high-density area. Only read, never changed.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace naomicomp {

class Chd;

class GdRom {
public:
    GdRom();
    ~GdRom();
    bool Open(const std::string &path, std::string &error);
    // A data sector's 2048 bytes
    bool ReadSector(uint32_t lba, uint8_t *out);
    // A file in the directory at `directoryLba` (`directoryBytes` long: one sector if 0), by name ("NAME.BIN"); its
    // first sector and size
    bool FindFile(uint32_t directoryLba, const std::string &name, uint32_t &lba, uint32_t &size, uint32_t directoryBytes = 0);
    // A file in the root directory of the high-density area's file system (a Dreamcast disc's, from LBA 45000)
    bool FindRootFile(const std::string &name, uint32_t &lba, uint32_t &size);
    // A file's bytes
    bool ReadFile(uint32_t lba, uint32_t size, std::vector<uint8_t> &out);

private:
    struct Track {
        uint32_t lba = 0;      // where it starts on the disc
        uint32_t frames = 0;   // how many sectors
        uint32_t chdFrame = 0; // where its first sector is in the image
        bool raw = false;      // sectors of 2352 bytes (the data 16 in), else 2048
        std::string file;      // a GDI dump's: the track's own file (its sectors from its start), else in the CHD
    };
    bool OpenGdi(const std::string &path, std::string &error);
    std::unique_ptr<Chd> m_chd;
    std::vector<Track> m_tracks;
    std::vector<uint8_t> m_hunk;
    int64_t m_hunkNumber = -1;
    uint32_t m_framesPerHunk = 0, m_frameBytes = 2448;
};

} // namespace naomicomp
