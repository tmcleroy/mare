// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once

#include "../../runtime/romset.h"

#include "../../chips/sega_5881.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mare::stv {
struct Roms {
    std::vector<uint8_t> bios;                        // 512 KiB
    std::shared_ptr<const std::vector<uint8_t>> cart; // the cartridge's 48 MiB, FF where it has no ROM; bytes as the CPUs see them
    std::vector<uint8_t> eeprom;                      // what the cabinet's settings start as (128 bytes, or none)
    std::shared_ptr<const Sega5881> cipher;           // the cartridge's 315-5881 with its key, or none
};
// The set named in game.cfg, looked for in `where` (a folder of sets, or the set's own archive or folder). False with
// `error` saying what is missing.
bool LoadRoms(const GameConfig &game, const std::string &where, Roms &roms, std::string &error);
// What a new board's EEPROM holds: the set's own, or nothing written (128 bytes)
void NewEeprom(const Roms &roms, uint8_t *bytes);
} // namespace mare::stv
