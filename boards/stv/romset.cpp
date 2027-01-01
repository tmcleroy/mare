// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "romset.h"

#include "../../runtime/romset_source.h"

#include <sstream>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread/qos.h>
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace mare::stv {
namespace {
std::string Value(const GameConfig &game, const char *key) {
    const auto it = game.find(key);
    return it == game.end() ? std::string() : it->second;
}
constexpr size_t kBios = 0x80000, kCart = 0x3000000;

// A search thread's priority: below the game's, so that it takes only the time the game leaves
void Quiet() {
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#elif defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#elif defined(__linux__)
    setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 19); // (a thread's own, there)
#endif
}

// ... and back up as the game waits for it (no thread may raise its own on Linux: there it stays, the cores the game
// leaves being free then)
void Loud() {
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
#elif defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INITIATED, 0);
#endif
}

// The chip's key is not kept here: it is worked out from the player's own set, by what the first words of streams the game
// has deciphered must be (game.cfg's cipher_streams, `at:subkey` each, the place in the cartridge in hex): a header, whose
// top bits are the same in all, and what follows it. Searched for once a run
bool SolveCipher(const GameConfig &game, const std::vector<uint8_t> &cart, Roms &roms, std::string &error) {
    std::vector<Sega5881::Sample> samples;
    std::vector<uint32_t> from;
    std::istringstream in(Value(game, "cipher_streams"));
    for (std::string item; in >> item;) {
        unsigned long at = 0;
        unsigned subkey = 0, plain = 0, mask = 0xFFFF;
        if (sscanf(item.c_str(), "%lx:%x:%x:%x", &at, &subkey, &plain, &mask) < 3 || at + 1 >= cart.size()) {
            error = "game.cfg: cannot read cipher_streams: " + item;
            return false;
        }
        Sega5881::Sample s;
        s.subkey = static_cast<uint16_t>(subkey);
        s.word = static_cast<uint16_t>(cart[at] | cart[at + 1] << 8);
        s.counter = static_cast<uint16_t>(at / 2);
        s.plain = static_cast<uint16_t>(plain);
        s.mask = static_cast<uint16_t>(mask);
        samples.push_back(s);
        from.insert(from.end(), {s.subkey, s.word, s.counter, s.plain, s.mask});
    }
    auto chip = std::make_shared<Sega5881>();
    if (!samples.empty()) {
        // (searched for while the board starts: the first stream is asked for many seconds later, and waits for it. A board
        // made again for the same set, as Reset and each online match do, shares the search. On every thread but one from
        // the start, each below the game's priority: a quarter of them, as before, had not finished when Radiant Silvergun
        // asks at frame 1278 and Final Fight Revenge at 1331, ~21 s in, and the game stood still seconds for the rest)
        static std::mutex lock;
        static std::shared_future<std::vector<uint32_t>> last;
        static std::vector<uint32_t> lastFrom;
        static std::weak_ptr<Sega5881::Search> lastSearch;
        const std::lock_guard<std::mutex> held(lock);
        chip->search = lastSearch.lock();
        const bool done = last.valid() && last.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        if (from != lastFrom || !(done || chip->search)) {
            chip->search = std::make_shared<Sega5881::Search>();
            last = std::async(std::launch::async, [samples, pace = chip->search->pace] {
                       const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
                       const auto from = std::chrono::steady_clock::now();
                       std::vector<uint32_t> keys = Sega5881::SolveKey(samples, threads, std::max(1u, threads - 1), pace.get(), Quiet, Loud);
                       fprintf(stderr, "315-5881: the key's search took %.1f s%s\n",
                               std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(),
                               *pace == Sega5881::Search::Hurried ? ", the game waiting at its end" : "");
                       return keys;
                   }).share();
            lastFrom = from;
            lastSearch = chip->search;
        }
        chip->solving = last;
    }
    roms.cipher = std::move(chip);
    return true;
}
} // namespace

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
        source.OpenParents(place, where, parents);
        roms = {};
        roms.bios.assign(kBios, 0xFF);
        auto cart = std::make_shared<std::vector<uint8_t>>(kCart, uint8_t{0xFF});
        std::string missing;
        for (const File &f : files) {
            std::vector<uint8_t> data;
            if (!source.Find(f.crc, f.size, data)) {
                missing = f.name;
                break;
            }
            // (bios, cart: a ROM of 16 bits, its bytes the other way round; cart/odd: one of 8 bits, on the lower half of the bus;
            // cart/plain: that one's bytes again as they are, one after another, where the cartridge shows it so)
            const bool odd = f.region == "cart/odd", plain = f.region == "cart/plain";
            std::vector<uint8_t> *region = f.region == "bios" ? &roms.bios : f.region == "cart" || odd || plain ? cart.get() : f.region == "eeprom" ? &roms.eeprom : nullptr;
            if (!region) {
                error = "game.cfg: no part of the board is called " + f.region;
                return false;
            }
            if (region == &roms.eeprom) {
                roms.eeprom = data;
                continue;
            }
            if (f.offset + data.size() * (odd ? 2 : 1) > region->size()) {
                error = "game.cfg: " + f.name + " does not fit";
                return false;
            }
            for (size_t i = 0; i < data.size(); i++) {
                (*region)[f.offset + (odd ? i * 2 + 1 : plain ? i : i ^ 1)] = data[i];
            }
        }
        if (missing.empty()) {
            if (Value(game, "cart_chip") == "315-5881" && !SolveCipher(game, *cart, roms, error)) {
                return false;
            }
            roms.cart = std::move(cart);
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

void NewEeprom(const Roms &roms, uint8_t *bytes) {
    for (size_t i = 0; i < 128; i++) {
        bytes[i] = i < roms.eeprom.size() ? roms.eeprom[i] : 0xFF;
    }
}

} // namespace mare::stv
