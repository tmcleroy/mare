// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once

#include "../../runtime/romset.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mare::kaneko {
struct Roms {
    std::vector<uint8_t> main;    // 128 KiB: 8 banks of 16 KiB, the first two also at 0000
    std::vector<uint8_t> sub;     // 64 KiB: 4 banks, the same
    std::vector<uint8_t> sound;   // 64 KiB: 4 banks, the same
    std::vector<uint8_t> mcu;     // the microcontroller's 4 KiB
    std::vector<uint8_t> sprites; // 2 MiB: 16 x 16 in 128 bytes
    std::vector<uint8_t> tiles;   // 512 KiB: the same
};
// The set named in game.cfg, looked for in `where` (a folder of sets, or the set's own archive or folder). False with
// `error` saying what is missing.
bool LoadRoms(const GameConfig &game, const std::string &where, Roms &roms, std::string &error);
} // namespace mare::kaneko
