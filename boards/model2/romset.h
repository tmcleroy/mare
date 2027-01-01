// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once

#include "../../runtime/romset.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mare::model2 {
struct Roms {
    std::vector<uint8_t> program;   // 2 MiB at 00000000
    std::vector<uint8_t> data;      // 32 MiB at 02000000
    std::vector<uint32_t> polygons; // 32 MiB
    std::vector<uint16_t> textures; // 16 MiB: the polygons' headers and texture coordinates
    std::vector<uint32_t> tables;   // 256 KiB: the TGP's sines, arctangents, reciprocals and roots
    std::vector<uint8_t> sound;     // 512 KiB: the sound processor's program, bytes as it sees them
    std::vector<uint8_t> samples;   // 8 MiB
};
// The set named in game.cfg, looked for in `where` (a folder of sets, or the set's own archive or folder). False with
// `error` saying what is missing.
bool LoadRoms(const GameConfig &game, const std::string &where, Roms &roms, std::string &error);
} // namespace mare::model2
