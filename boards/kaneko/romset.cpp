// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "romset.h"

#include "../../runtime/romset_source.h"

#include <algorithm>
#include <sstream>

namespace mare::kaneko {
namespace {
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
        struct Region {
            const char *name;
            std::vector<uint8_t> *bytes;
            size_t size;
        };
        const Region regions[] = {{"main", &roms.main, 0x20000}, {"sub", &roms.sub, 0x10000}, {"sound", &roms.sound, 0x10000},
                                  {"mcu", &roms.mcu, 0x1000},    {"sprites", &roms.sprites, 0x200000}, {"tiles", &roms.tiles, 0x80000}};
        for (const Region &r : regions) {
            r.bytes->assign(r.size, 0);
        }
        std::string missing;
        for (const File &f : files) {
            std::vector<uint8_t> data;
            if (!source.Find(f.crc, f.size, data)) {
                missing = f.name;
                break;
            }
            const auto to = std::find_if(std::begin(regions), std::end(regions), [&](const Region &r) { return f.region == r.name; });
            if (to == std::end(regions)) {
                error = "game.cfg: no part of the board is called " + f.region;
                return false;
            }
            if (f.offset > to->size || data.size() > to->size - f.offset) {
                error = "game.cfg: " + f.name + " does not fit";
                return false;
            }
            std::copy(data.begin(), data.end(), to->bytes->begin() + f.offset);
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

} // namespace mare::kaneko
