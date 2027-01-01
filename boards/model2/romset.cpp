// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "romset.h"

#include "../../runtime/romset_source.h"

#include <bit>
#include <sstream>

namespace mare::model2 {
namespace {
static_assert(std::endian::native == std::endian::little, "the board's memories are read as the host's words");
std::string Value(const GameConfig &game, const char *key) {
    const auto it = game.find(key);
    return it == game.end() ? std::string() : it->second;
}
} // namespace

bool LoadRoms(const GameConfig &game, const std::string &where, Roms &roms, std::string &error) {
    struct File {
        std::string region, name;
        uint32_t offset, size, crc;
    };
    std::vector<File> files;
    std::istringstream lines(Value(game, "file"));
    for (std::string line; std::getline(lines, line);) { // file = <region> <offset> <size> <name>:<crc>
        std::istringstream in(line);
        std::string offset, size, file;
        File f;
        if (!(in >> f.region >> offset >> size >> file) || !romset::ParseFile(file, f.name, f.crc)) {
            error = "game.cfg: cannot read file = " + line;
            return false;
        }
        f.offset = static_cast<uint32_t>(std::stoul(offset, nullptr, 16));
        f.size = static_cast<uint32_t>(std::stoul(size, nullptr, 16));
        files.push_back(f);
    }
    const std::string set = Value(game, "rom_set"), parents = Value(game, "rom_parent");
    error = "no ROM set " + set + " in " + where;
    for (const std::string &place : romset::Places(where, set, parents)) {
        romset::Source source;
        if (!source.Open(place)) {
            continue;
        }
        source.OpenParents(place, where, parents);
        roms = {};
        roms.program.assign(0x200000, 0);
        roms.data.assign(0x2000000, 0);
        roms.polygons.assign(0x2000000 / 4, 0);
        roms.textures.assign(0x1000000 / 2, 0xFFFF);
        roms.tables.assign(0x40000 / 4, 0);
        roms.sound.assign(0x80000, 0);
        roms.samples.assign(0x800000, 0);
        struct Region {
            const char *name;
            uint8_t *bytes;
            size_t size;
            bool pair; // (two ROMs of 16 bits side by side; otherwise one, its bytes the other way round for the 68000)
        };
        const Region regions[] = {{"program", roms.program.data(), roms.program.size(), true},
                                  {"data", roms.data.data(), roms.data.size(), true},
                                  {"polygons", reinterpret_cast<uint8_t *>(roms.polygons.data()), roms.polygons.size() * 4, true},
                                  {"textures", reinterpret_cast<uint8_t *>(roms.textures.data()), roms.textures.size() * 2, true},
                                  {"tables", reinterpret_cast<uint8_t *>(roms.tables.data()), roms.tables.size() * 4, true},
                                  {"sound", roms.sound.data(), roms.sound.size(), false},
                                  {"samples", roms.samples.data(), roms.samples.size(), false}};
        std::string missing;
        for (const File &f : files) {
            std::vector<uint8_t> data;
            if (!source.Find(f.crc, f.size, data)) {
                missing = f.name;
                break;
            }
            const Region *to = nullptr;
            for (const Region &r : regions) {
                to = f.region == r.name ? &r : to;
            }
            if (!to) {
                error = "game.cfg: no part of the board is called " + f.region;
                return false;
            }
            if (f.offset + data.size() * (to->pair ? 2 : 1) - (to->pair ? 2 : 0) > to->size) {
                error = "game.cfg: " + f.name + " does not fit";
                return false;
            }
            for (size_t i = 0; i < data.size(); i++) {
                to->bytes[f.offset + (to->pair ? (i >> 1) * 4 + (i & 1) : i ^ 1)] = data[i];
            }
        }
        if (missing.empty()) {
            error.clear();
            return true;
        }
        error = place + " has no " + missing + romset::ParentsNeeded(parents);
        if (place != where) {
            return false;
        }
    }
    return false;
}

} // namespace mare::model2
