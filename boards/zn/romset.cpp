// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "romset.h"

#include "../../runtime/chd.h"
#include "../../runtime/romset_source.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace mare::zn {
namespace {
std::string Value(const GameConfig &game, const char *key) {
    const auto it = game.find(key);
    return it == game.end() ? std::string() : it->second;
}
} // namespace

bool BoardConfig(const GameConfig &game, Config &config, std::string &error) {
    const std::string board = Value(game, "board"), cart = Value(game, "cart");
    if (board != "zn1" && board != "zn2" && board != "system11" && board != "system12") {
        error = "game.cfg: no board is called " + board;
        return false;
    }
    config.zn2 = board != "zn1" && board != "system11";
    if (board == "system12") { // (Namco's: the ZN-2's CPU and GPU on a board of its own)
        config.cart = Cart::kNamco12;
        config.keyed = Value(game, "key") == "kc044";
        config.portButtons = 3;
    } else if (board == "system11") { // (and the one before it: a console's CPU, and either of its first two video chips)
        config.cart = Cart::kNamco11;
        config.oldVideo = Value(game, "video") == "old";
        config.keycus = std::atoi(Value(game, "key").c_str());
        config.portButtons = 3;
        std::istringstream pins(Value(game, "converter"));
        for (int i = 0, pin = 0; i < 2 && pins >> pin; i++) {
            config.converter[static_cast<size_t>(i)] = static_cast<uint8_t>(pin & 7);
        }
    } else if (cart == "videosystem") {
        config.cart = Cart::kVideoSystem;
    } else if (cart == "capcom") {
        config.cart = Cart::kCapcom;
        config.portButtons = 3;
    } else if (cart == "tecmo") {
        config.cart = Cart::kTecmo;
        config.portButtons = 3;
    } else if (cart == "raizing") {
        config.cart = Cart::kRaizing;
        config.portButtons = 3;
    } else if (cart == "taito") {
        config.cart = Cart::kTaito;
    } else if (cart == "taito_fx1a") {
        config.cart = Cart::kTaitoFx1a;
        config.portButtons = 4;
    } else if (cart == "gnet") {
        config.cart = Cart::kGNet;
        config.zoom = Value(game, "zoom") != "no";
    } else {
        error = "game.cfg: unknown cart = " + cart;
        return false;
    }
    if (const std::string buttons = Value(game, "port_buttons"); !buttons.empty()) {
        config.portButtons = std::atoi(buttons.c_str());
    }
    // (credits = ADDRESS [HOW MANY A START COSTS])
    if (std::istringstream credits(Value(game, "credits")); credits >> std::hex >> config.credits) {
        credits >> std::dec >> config.startCosts;
        config.startCosts = std::max(1, config.startCosts);
    }
    // (stacks = ADDRESS SIZE, both in hexadecimal)
    if (std::istringstream stacks(Value(game, "stacks")); stacks >> std::hex >> config.stacks) {
        stacks >> config.stacksSize;
    }
    config.watchdog = std::atof(Value(game, "watchdog").c_str());
    std::istringstream wires(Value(game, "wires"));
    for (size_t n = 0, button = 0; n < config.wires.size() && wires >> button; n++) {
        config.wires[n] = static_cast<uint8_t>(std::clamp<size_t>(button, 1, 6) - 1);
    }
    if (const std::string loudness = Value(game, "loudness"); !loudness.empty()) { // (in %)
        config.loudness = std::atoi(loudness.c_str());
    }
    if (const std::string ram = Value(game, "video_ram"); !ram.empty()) { // (MB)
        config.videoRam = std::atoi(ram.c_str());
    }
    if (const std::string at = Value(game, "new_restart"); !at.empty()) {
        config.newRestart = static_cast<uint32_t>(std::atoi(at.c_str()));
    }
    return true;
}

bool FillFlashes(Roms &roms, const Config &config, const std::string &file, const std::function<bool(Board &)> &shown, std::string &error) {
    if (config.cart != Cart::kGNet) {
        return true;
    }
    constexpr size_t kFirst = 0x200000, kSound = 0x80000, kSamples = 0x600000, kHeader = 32;
    // ("mare gnet 1", the card's mark, and the chips' checksum)
    const auto header = [&](const uint8_t *chips) {
        char text[kHeader + 1];
        snprintf(text, sizeof text, "mare gnet 1 %08x %08x  \n", ChdMark(roms.card.data(), roms.card.size()),
                 static_cast<unsigned>(crc32(0, chips, static_cast<uInt>(kFirst + kSound + kSamples))));
        return std::string(text, kHeader);
    };
    std::vector<uint8_t> kept;
    if (file.empty() || !ReadWholeFile(file, kept) || kept.size() != kHeader + kFirst + kSound + kSamples ||
        header(&kept[kHeader]) != std::string(kept.begin(), kept.begin() + kHeader)) {
        const auto board = std::make_unique<Board>(roms, config);
        if (!board->Fill(shown)) {
            error = board->problem.empty() ? "the card was not copied" : board->problem;
            return false;
        }
        const Roms &made = board->Flashes();
        kept.assign(kHeader, 0);
        for (const auto *part : {&made.first, &made.sound, &made.samples}) {
            kept.insert(kept.end(), part->begin(), part->end());
        }
        const std::string head = header(&kept[kHeader]);
        std::copy(head.begin(), head.end(), kept.begin());
        if (!file.empty()) {
            const std::string temp = file + ".new";
            if (FILE *out = OpenFile(temp, "wb")) {
                const bool wrote = fwrite(kept.data(), 1, kept.size(), out) == kept.size();
                if (fclose(out) == 0 && wrote) {
                    ReplaceFileWith(temp, file);
                }
            }
        }
    }
    const auto at = kept.begin() + kHeader;
    roms.first.assign(at, at + kFirst);
    roms.sound.assign(at + kFirst, at + kFirst + kSound);
    roms.samples.assign(at + kFirst + kSound, at + kFirst + kSound + kSamples);
    return true;
}

bool LoadRoms(const GameConfig &game, const std::string &where, Roms &roms, std::string &error) {
    // file = <region> <offset> <size> <name>:<crc>
    struct File {
        std::string region, name;
        uint32_t offset, size, crc;
    };
    std::vector<File> files;
    std::istringstream lines(Value(game, "file"));
    for (std::string line; std::getline(lines, line);) {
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
        const bool qsound = Value(game, "cart") == "capcom";
        source.OpenParents(place, where, qsound ? parents + " qsound qsound_hle" : parents);
        roms = {};
        if (qsound) {
            source.Find(0xD6CF5EF5, 0x6000, roms.chip);
        }
        std::string missing;
        for (const File &f : files) {
            std::vector<uint8_t> data;
            if (f.region == "card") { // (known by its SHA-1's first four bytes)
                if (!source.FindCard(f.crc, roms.card)) {
                    missing = f.name;
                    break;
                }
                continue;
            }
            if (!source.Find(f.crc, f.size, data)) {
                missing = f.name;
                break;
            }
            if (f.region == "key1" || f.region == "key2") {
                if (data.size() == 8) {
                    memcpy(roms.key[f.region == "key2"], data.data(), 8);
                }
                continue;
            }
            // (and the System 12's second processor has the higher byte first)
            if ((f.region == "samples" && Value(game, "cart") == "capcom") || (f.region == "sound" && Value(game, "board") == "system12")) { // (16-bit ROMs, their bytes the other way round)
                for (size_t i = 0; i + 1 < data.size(); i += 2) {
                    std::swap(data[i], data[i + 1]);
                }
            }
            const std::pair<const char *, std::vector<uint8_t> *> regions[] = {{"bios", &roms.bios},       {"fixed", &roms.fixed}, {"banked", &roms.banked},
                                                                               {"country", &roms.country}, {"sound", &roms.sound}, {"samples", &roms.samples}, {"inside", &roms.inside}, {"first", &roms.first}, {"eeprom", &roms.eeprom}};
            std::vector<uint8_t> *found = nullptr;
            for (const auto &[name, data] : regions) {
                found = f.region.substr(0, f.region.find('/')) == name ? data : found;
            }
            if (!found) {
                error = "game.cfg: no part of the board is called " + f.region;
                return false;
            }
            std::vector<uint8_t> &region = *found;
            // (region/2: every other byte, two ROMs side by side on a 16-bit bus; region/4: every fourth, four on one of 32 bits;
            // region/4w: every other half word, two ROMs of 16 bits)
            const bool halves = f.region.ends_with("/4w");
            const uint32_t step = f.region.ends_with("/2") || halves ? 2 : f.region.ends_with("/4") ? 4 : 1, wide = halves ? 4 : step;
            const uint32_t end = (f.offset & ~(wide - 1)) + f.size * step;
            if (region.size() < end) {
                region.resize(end, 0xFF);
            }
            for (size_t i = 0; i < data.size(); i++) {
                region[f.offset + (halves ? i / 2 * 4 + i % 2 : i * step)] = data[i];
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

} // namespace mare::zn
