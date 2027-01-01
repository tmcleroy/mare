// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "romset.h"

#include "../machine/des.h"
#include "../machine/gdrom.h"
#include "../machine/m1.h"
#include "../machine/naomi.h"

#include "../recomp-common/archive.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <mutex>
#include <sstream>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread/qos.h>
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace naomicomp {

namespace {
    // This thread only on what the others leave of the processor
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
    std::string Trim(const std::string &s) {
        const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? "" : s.substr(a, b - a + 1);
    }

    struct Wanted {
        std::string name;
        uint32_t crc = 0;
        uint32_t offset = 0;
    };
    std::vector<Wanted> ParseList(const std::string &text) {
        std::vector<Wanted> list;
        std::istringstream in(text);
        std::string item;
        while (in >> item) {
            Wanted w;
            const size_t colon = item.find(':'), at = item.find('@');
            w.name = item.substr(0, colon);
            w.crc = static_cast<uint32_t>(strtoul(item.substr(colon + 1, at - colon - 1).c_str(), nullptr, 16));
            if (at != std::string::npos) {
                w.offset = static_cast<uint32_t>(strtoul(item.c_str() + at + 1, nullptr, 0));
            }
            list.push_back(w);
        }
        return list;
    }

    struct Files {
        std::vector<recomp::Archive> archives;
        bool Find(uint32_t crc, std::vector<uint8_t> &data) const {
            for (const recomp::Archive &z : archives) {
                for (const recomp::Archive::Entry &e : z.entries) {
                    if (e.hasCrc && e.crc == crc) {
                        return z.Read(e, data);
                    }
                }
            }
            return false;
        }
    };

    // The BIOSes, newest first in each region (MAME's NAOMI_BIOS list); the first one present is used, USA first
    // (The House of the Dead 2's own BIOS, MAME's hod2bios, looked for before them: its cart has no header, and only
    // these boot it; in no other game's set. The port boots it in C++ without them: machine/boot.cpp)
    const uint32_t kHotd2Bioses[] = {
        0x9e3bfa1b, // epr-21330 (USA)
        0x065f8500, // epr-21331 (Export)
        0xd99e5b9b, // epr-21329 (Japan)
    };
    const uint32_t kBioses[] = {
        0xfdf17452, // epr-21577h (USA)
        0x7b452946, // epr-21578h (Export)
        0xd4895685, // epr-21576h (Japan)
        0x25f64af7, // epr-21577g (USA)
        0x55413214, // epr-21578g (Export)
        0xd2a1c6bf, // epr-21576g (Japan)
        0xcf36e97b, // epr-21577e (USA)
        0x087f09a3, // epr-21578e (Export)
        0x08c0add7, // epr-21576e (Japan)
    };
    const uint32_t kMieFirmware = 0x9b197e35; // 315-6146.bin

    uint32_t Le32(const uint8_t *p) {
        return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24);
    }

    // A GD-ROM game: found on the disc by the name its security PIC gives, deciphered with the key the PIC holds (as
    // MAME's naomigd.cpp does it), and served by the board like a cartridge's ROMs
    bool LoadDimmGame(const std::string &folder, const std::string &image, const std::string &picEntry, const Files &files,
                      Cartridge &cart, std::string &error) {
        std::vector<uint8_t> pic;
        const uint32_t picCrc = static_cast<uint32_t>(strtoul(picEntry.substr(picEntry.find(':') + 1).c_str(), nullptr, 16));
        if (!files.Find(picCrc, pic) || pic.size() < 0x4000) {
            error = "the DIMM board's security PIC (" + picEntry.substr(0, picEntry.find(':')) + ") is missing";
            return false;
        }
        std::string name;
        for (int i = 0; i < 7; i++) {
            name += static_cast<char>(pic[0x7C0 + i * 2]);
        }
        for (int i = 0; i < 7; i++) {
            name += static_cast<char>(pic[0x7E0 + i * 2]);
        }
        name = name.substr(0, name.find('\0'));
        uint64_t key = 0;
        for (int i = 0; i < 7; i++) {
            key |= static_cast<uint64_t>(pic[0x780 + i * 2]) << (56 - i * 8);
        }
        key |= pic[0x7A0];
        const bool netPic = pic[0x6EE] != 0;
        GdRom disc;
        if (!disc.Open(folder + "/" + image, error)) {
            return false;
        }
        uint8_t sector[2048];
        // The primary volume descriptor, the path table, the root directory
        if (!disc.ReadSector((netPic ? 0 : 45000) + 16, sector) || std::memcmp(&sector[1], "CD001", 5) != 0) {
            error = "the GD-ROM image's file system could not be read";
            return false;
        }
        if (!disc.ReadSector(Le32(&sector[0x8C]), sector)) {
            error = "the GD-ROM image's path table could not be read";
            return false;
        }
        const uint32_t directory = Le32(&sector[2]);
        uint32_t start = 0, size = 0;
        if (disc.FindFile(directory, name, start, size) && size == 0x100 && disc.ReadSector(start, sector)) {
            // (a small file that names the game's own)
            name.assign(reinterpret_cast<const char *>(sector + 0xC0), strnlen(reinterpret_cast<const char *>(sector + 0xC0), 23));
        }
        if (!disc.FindFile(directory, name, start, size)) {
            error = "the game's file is not on the GD-ROM image";
            return false;
        }
        const uint32_t rounded = (size + 2047) & ~2047u;
        uint32_t memory = 4096;
        while (memory < rounded) {
            memory <<= 1;
        }
        cart.rom.assign(memory, 0);
        for (uint32_t s = 0; s < rounded / 2048; s++) {
            if (!disc.ReadSector(start + s, &cart.rom[s * 2048])) {
                error = "the GD-ROM image could not be read";
                return false;
            }
        }
        const des::Schedule keys(__builtin_bswap64(key));
        for (uint32_t i = 0; i < rounded; i += 8) {
            uint64_t v;
            std::memcpy(&v, &cart.rom[i], 8);
            v = des::Crypt(v, keys, true);
            std::memcpy(&cart.rom[i], &v, 8);
        }
        return true;
    }
} // namespace

void ParseGameConfig(const std::string &text, GameConfig &config) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        config[Trim(line.substr(0, eq))] = Trim(line.substr(eq + 1));
    }
}

bool ReadGameConfig(const std::string &path, GameConfig &config, std::string &error) {
    std::ifstream in(path);
    if (!in) {
        error = "cannot read " + path;
        return false;
    }
    std::stringstream text;
    text << in.rdbuf();
    ParseGameConfig(text.str(), config);
    return true;
}

namespace {
    // An Atomiswave set (system = atomiswave): the BIOS from awbios.zip or .7z, the cart's ROMs where game.cfg puts them, the
    // ROM board's key worked out from the header (machine/aw_cart.h)
    template <class Get>
    bool LoadAtomiswaveSet(const Get &get, const Files &files, Naomi &naomi, std::string &error) {
        // The BIOS: Sammy's (bios1.ic23, MAME's default; bios0.ic23 the earlier one, 6 bytes apart), 128 KB of flash at
        // 0, repeated through the 2 MB the board's code reads as the BIOS's space. Needed only for the BIOS to boot the
        // board, a check (NAOMICOMP_BIOS_BOOT=1): the port boots in C++ (machine/boot.cpp, BootAtomiswave)
        std::vector<uint8_t> data;
        naomi.atomiswave = true;
        if ((files.Find(0xd3e80a9f, data) || files.Find(0x719b2b0b, data)) && data.size() == 0x20000) {
            naomi.bios.resize(0x200000);
            for (size_t at = 0; at < naomi.bios.size(); at += data.size()) {
                std::memcpy(&naomi.bios[at], data.data(), data.size());
            }
        } else if (getenv("NAOMICOMP_BIOS_BOOT")) {
            error = "no Atomiswave BIOS (awbios.zip or .7z) found";
            return false;
        }
        naomi.sram.assign(0x20000, 0); // (128 KB of battery-backed RAM at 0x00200000)
        Cartridge &cart = naomi.cart;
        cart.kind = Cartridge::Kind::Atomiswave;
        cart.rom.assign(strtoul(get("rom_size").c_str(), nullptr, 0), 0xFF);
        for (const Wanted &w : ParseList(get("rom"))) {
            if (!files.Find(w.crc, data)) {
                error = "missing " + w.name;
                return false;
            }
            if (w.offset + data.size() > cart.rom.size()) {
                error = w.name + " does not fit";
                return false;
            }
            std::memcpy(&cart.rom[w.offset], data.data(), data.size());
        }
        cart.aw.rom = &cart.rom;
        if (!cart.aw.SolveKey()) {
            error = "the cart's ROMs could not be read (is the set complete and unchanged?)";
            return false;
        }
        return true;
    }
} // namespace

CartPatch cartPatch = nullptr;
std::string playerFiles;

bool LoadNaomiSet(const std::string &where, const GameConfig &config, Naomi &naomi, std::string &error) {
    // (the set's zip or 7z, or the folder it is in: the BIOS set, naomi.zip or .7z, is looked for beside it)
    std::string folder = where;
    if (recomp::HasArchiveEnding(folder)) {
        const size_t slash = folder.find_last_of("/\\");  // (Windows takes either)
        folder = slash == std::string::npos ? "." : folder.substr(0, slash);
    }
    auto get = [&](const char *key) {
        const auto it = config.find(key);
        return it == config.end() ? std::string() : it->second;
    };
    Files files;
    const bool atomiswave = get("system") == "atomiswave";
    naomi.mapleKeyboards = static_cast<uint8_t>(atoi(get("maple_keyboards").c_str()));
    naomi.lightGuns = static_cast<uint8_t>(atoi(get("light_guns").c_str()));
    naomi.naomi2 = get("naomi2") == "yes";
    naomi.renderTimeFixed = get("render_time") == "fixed";
    naomi.hasCardReader = get("card_reader") == "sanwa";
    // (rom_parent: the sets a split set's shared files are in, or a merged set's all, beside it like the BIOS set)
    std::vector<std::string> names = {get("rom_set")};
    std::string needed;
    {
        std::istringstream parents(get("rom_parent"));
        std::string one;
        while (parents >> one) {
            names.push_back(one);
            needed += (needed.empty() ? "" : " and ") + one + ".zip or .7z";
        }
        if (!needed.empty()) {
            needed = " (a split set also needs " + needed + " beside it)";
        }
    }
    names.push_back(atomiswave ? "awbios" : "naomi");
    for (const std::string &name : names) {
        // (the .zip, else the .7z, of each)
        for (const std::string &path : recomp::ArchivePaths(folder, name)) {
            recomp::Archive archive;
            if (archive.Open(path)) {
                files.archives.push_back(std::move(archive));
                break;
            }
        }
    }
    if (files.archives.empty()) {
        error = "no " + get("rom_set") + ".zip or .7z in " + folder + needed;
        return false;
    }
    // (NAOMICOMP_NO_BIOS=1, for checks: the BIOS sets' files left out, as for a player who has only the game's own set.
    // A full set holds them too, and hides what goes wrong without them)
    if (getenv("NAOMICOMP_NO_BIOS")) {
        std::vector<uint32_t> left{kMieFirmware, 0xfea29cbbu, 0x3ea24b6au, 0xd3e80a9fu, 0x719b2b0bu};
        left.insert(left.end(), std::begin(kHotd2Bioses), std::end(kHotd2Bioses));
        left.insert(left.end(), std::begin(kBioses), std::end(kBioses));
        for (recomp::Archive &archive : files.archives) {
            std::erase_if(archive.entries, [&](const recomp::Archive::Entry &e) {
                return e.hasCrc && std::find(left.begin(), left.end(), e.crc) != left.end();
            });
        }
    }
    std::vector<uint8_t> data;
    if (atomiswave) {
        // (the frame's source and the file routines, as for a NAOMI set below)
        for (const auto &[key, value] : config) {
            if (key.rfind("video_", 0) == 0) {
                naomi.nativeVideo.config[key] = value;
            }
            if (key.rfind("files_", 0) == 0) {
                naomi.files.config[key] = value;
            }
        }
        return LoadAtomiswaveSet(get, files, naomi, error);
    }
    // The BIOS (as the CPU reads it: little-endian words)
    bool haveBios = false;
    std::vector<uint32_t> bioses(std::begin(kHotd2Bioses), std::end(kHotd2Bioses));
    bioses.insert(bioses.end(), std::begin(kBioses), std::end(kBioses));
    for (uint32_t crc : bioses) {
        if (files.Find(crc, data) && data.size() == 0x200000) {
            naomi.bios = std::move(data);
            haveBios = true;
            break;
        }
    }
    // (The BIOS set, naomi.zip, is needed only for the BIOS to boot the board, a check: the port boots in C++
    // (machine/boot.cpp) with the I/O board in C++ too. Its files are read when they are there.)
    const bool biosBoots = getenv("NAOMICOMP_BIOS_BOOT") || getenv("NAOMICOMP_MIE_FIRMWARE") || getenv("NAOMICOMP_MIE_SHADOW");
    if (!haveBios && biosBoots) {
        error = "no NAOMI BIOS (naomi.zip or .7z) found";
        return false;
    }
    if ((!files.Find(kMieFirmware, data) || !naomi.mie.Load(data)) && biosBoots) {
        error = "the MIE's firmware (315-6146.bin) is missing";
        return false;
    }
    // The main board's EEPROM: its serial number and the BIOS's settings (the set's default image; the port keeps the
    // player's own copy once it has been written)
    if (files.Find(0xfea29cbb, data) && data.size() == naomi.mainEeprom.data.size()) {
        std::memcpy(naomi.mainEeprom.data.data(), data.data(), data.size());
    } else if (biosBoots) {
        error = "the main board's EEPROM image (main_eeprom.bin) is missing";
        return false;
    }
    naomi.biosStartZeros = get("bios_start") == "zeros";
    // The graphics library's routines the frame is taken from (video/native_video.h)
    for (const auto &[key, value] : config) {
        if (key.rfind("video_", 0) == 0) {
            naomi.nativeVideo.config[key] = value;
        }
        if (key.rfind("files_", 0) == 0) {
            naomi.files.config[key] = value; // (the game's file reads: machine/files.h)
        }
    }
    // The cartridge's serial flash (the game's own, else the BIOS set's default)
    Cartridge &cart = naomi.cart;
    {
        const std::string id = get("board_id");
        const uint32_t crc = id.empty() ? 0x3ea24b6au : static_cast<uint32_t>(strtoul(id.substr(id.find(':') + 1).c_str(), nullptr, 16));
        if ((!files.Find(crc, data) || !cart.id.Load(data)) && biosBoots) {
            error = "the cartridge's serial flash image (x76f100_eeprom.bin) is missing";
            return false;
        }
    }
    // (region = japan, usa, export, korea or australia: the board's, for a disc that a board of another region turns
    // away or shows another version of)
    static const char *const kRegions[] = {"japan", "usa", "export", "korea", "australia"};
    cart.region = -1;
    for (int n = 0; n < 5; n++) {
        if (get("region") == kRegions[n]) {
            cart.region = n;
        }
    }
    // (boot_program = OFFSET:ADDRESS:LENGTH: a cart with no header (The House of the Dead 2), whose own BIOS copies that
    // much of the cart from OFFSET to ADDRESS and jumps there; the C++ boot does the same, machine/boot.cpp)
    cart.bootProgram[0] = cart.bootProgram[1] = cart.bootProgram[2] = 0;
    if (const std::string program = get("boot_program"); !program.empty()) {
        unsigned long from = 0, to = 0, length = 0;
        if (sscanf(program.c_str(), "%lx:%lx:%lx", &from, &to, &length) == 3) {
            cart.bootProgram[0] = static_cast<uint32_t>(from);
            cart.bootProgram[1] = static_cast<uint32_t>(to);
            cart.bootProgram[2] = static_cast<uint32_t>(length);
        }
    }
    // (dimm_firmware = 3.17: the DIMM board answers as one with that firmware, machine/dimm.cpp)
    cart.dimmFirmware = 0;
    if (unsigned major = 0, minor = 0; sscanf(get("dimm_firmware").c_str(), "%u.%u", &major, &minor) == 2) {
        cart.dimmFirmware = static_cast<uint16_t>((major << 8) | ((minor / 10) << 4) | (minor % 10));
    }
    const std::string board = get("board");
    cart.kind = board == "m1" ? Cartridge::Kind::M1 : board == "m2" ? Cartridge::Kind::M2 : board == "m4" ? Cartridge::Kind::M4
              : board == "dimm" ? Cartridge::Kind::Dimm : Cartridge::Kind::Plain;
    if (cart.kind == Cartridge::Kind::Dimm) {
        const std::string pic = get("pic");
        if (!files.Find(static_cast<uint32_t>(strtoul(pic.substr(pic.find(':') + 1).c_str(), nullptr, 16)), data)) {
            error = "the DIMM board's security PIC (" + pic.substr(0, pic.find(':')) + ") is missing" + needed;
            return false;
        }
        if (!LoadDimmGame(folder, get("gdrom"), pic, files, cart, error)) {
            return false;
        }
        if (cartPatch) {
            cartPatch(cart.rom, folder);
        }
        return true;
    }
    cart.rom.assign(strtoul(get("rom_size").c_str(), nullptr, 0), 0xFF);
    for (const Wanted &w : ParseList(get("rom"))) {
        if (!files.Find(w.crc, data)) {
            error = "missing " + w.name;
            return false;
        }
        if (w.offset + data.size() > cart.rom.size()) {
            error = w.name + " does not fit";
            return false;
        }
        std::memcpy(&cart.rom[w.offset], data.data(), data.size());
    }
    for (const Wanted &w : ParseList(get("rom_interleave"))) {
        if (!files.Find(w.crc, data)) {
            error = "missing " + w.name;
            return false;
        }
        for (size_t i = 0; i + 1 < data.size(); i += 2) {
            const size_t at = w.offset + i * 2;
            if (at + 1 < cart.rom.size()) {
                cart.rom[at] = data[i];
                cart.rom[at + 1] = data[i + 1];
            }
        }
    }
    if (cart.kind == Cartridge::Kind::M4) {
        // (the cipher's key is in the dump of the board's PIC; the ID's low bits are the flash ROMs' count)
        const std::string pic = get("pic");
        if (!files.Find(static_cast<uint32_t>(strtoul(pic.substr(pic.find(':') + 1).c_str(), nullptr, 16)), data) || !cart.m4.LoadKey(data)) {
            error = "the cartridge's security PIC (" + pic.substr(0, pic.find(':')) + ") is missing";
            return false;
        }
        cart.m4.id = static_cast<uint16_t>(strtoul(get("m4_id").c_str(), nullptr, 0));
    }
    if (cart.kind == Cartridge::Kind::M2) {
        // (the 315-5881's game key: searched for from the first words of streams the game deciphers, on other threads
        // while the board boots; the stream's first read waits for it)
        std::vector<M2Cart::Sample> samples;
        std::istringstream in(get("m2_samples"));
        std::string item;
        // (each `at:subkey`: the first word of a stream whose cipher text is at `at` in the ROMs, its header; or
        // `at:subkey:plain:count`: also its next `count` words, which decipher to the words at `plain` in the ROMs, as a
        // stream that copies the cartridge's own header does; `at:subkey:plain:count:-` the same without the header's
        // check, for a short stream, whose header is not the longest length's; `at:subkey:rom`, a stream the chip reads
        // straight from the ROMs at `at`, not from the board's RAM: its counter starts at the word's address there)
        auto romWord = [&](unsigned long at) { return static_cast<uint16_t>(cart.rom[at + 1] | (cart.rom[at] << 8)); };
        while (in >> item) {
            unsigned long at = 0, subkey = 0, plain = 0, count = 0;
            const int fields = sscanf(item.c_str(), "%lx:%lx:%lx:%lu", &at, &subkey, &plain, &count);
            if (fields < 2 || at + 2 * count + 1 >= cart.rom.size() || plain + 2 * count >= cart.rom.size()) {
                continue;
            }
            const bool header = item.size() < 2 || item.compare(item.size() - 2, 2, ":-") != 0;
            const bool inRom = item.size() > 4 && item.compare(item.size() - 4, 4, ":rom") == 0;
            M2Cart::Sample s;
            s.subkey = static_cast<uint16_t>(subkey);
            s.word = romWord(at);
            if (inRom) {
                s.counter = static_cast<uint16_t>(at / 2);
            }
            if (fields == 4) {
                s.plain = 0xFFFC; // (the header's top bits: not compressed, the longest length)
                s.mask = 0xFFFC;
            }
            if (header || fields != 4) {
                samples.push_back(s);
            }
            for (unsigned long k = 1; fields == 4 && k <= count; k++) {
                M2Cart::Sample w;
                w.subkey = static_cast<uint16_t>(subkey);
                w.counter = static_cast<uint16_t>(k);
                w.word = romWord(at + 2 * k);
                w.plain = romWord(plain + 2 * (k - 1));
                w.mask = 0xFFFC;
                samples.push_back(w);
            }
        }
        if (!samples.empty()) {
            // (a board made again for the same set, as each online match and Reset make one, takes the key found for the
            // last, or shares its search if that is still going: kept in memory only, never written anywhere)
            static std::mutex lock;
            static std::vector<uint16_t> lastSamples;
            static std::shared_future<std::vector<uint32_t>> lastSolving;
            static std::weak_ptr<M2Cart::Search> lastSearch;
            std::vector<uint16_t> words;
            for (const M2Cart::Sample &s : samples) {
                words.insert(words.end(), {s.subkey, s.counter, s.word, s.plain, s.mask});
            }
            const std::lock_guard<std::mutex> held(lock);
            const bool same = words == lastSamples && lastSolving.valid();
            const bool done = same && lastSolving.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
            if (done && lastSolving.get().size() == 1) {
                cart.m2.key = lastSolving.get()[0];
            } else if (same && !done && !lastSearch.expired()) {
                cart.m2.search = lastSearch.lock();
                cart.m2.solving = lastSolving;
            } else {
                const unsigned threads = std::max(1u, std::thread::hardware_concurrency());
                cart.m2.search = std::make_shared<M2Cart::Search>();
                cart.m2.solving = std::async(std::launch::async, [samples, threads, pace = cart.m2.search->pace] {
                                      // (every thread but one from the start, below the game's priority (Quiet): a quarter of them
                                      // had not finished at the first read, ~12 s in, and the game stood still ~20 s for the rest)
                                      const auto from = std::chrono::steady_clock::now();
                                      std::vector<uint32_t> keys = M2Cart::SolveKey(samples, threads, std::max(1u, threads - 1), pace.get(), Quiet, Loud);
                                      fprintf(stderr, "315-5881: the key's search took %.1f s%s\n",
                                              std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(),
                                              *pace == M2Cart::Search::Hurried ? ", the game waiting at its end" : "");
                                      return keys;
                                  }).share();
                lastSamples = std::move(words);
                lastSolving = cart.m2.solving;
                lastSearch = cart.m2.search;
            }
        }
    }
    if (cart.kind == Cartridge::Kind::M1) {
        std::vector<std::pair<uint32_t, uint32_t>> streams;
        std::istringstream in(get("m1_streams"));
        std::string item;
        while (in >> item) {
            unsigned long at = 0, size = 0;
            if (sscanf(item.c_str(), "%lx:%lx", &at, &size) == 2) {
                streams.emplace_back(static_cast<uint32_t>(at), static_cast<uint32_t>(size));
            }
        }
        if (!streams.empty() && !SolveM1Mask(cart.rom, streams, cart.m1Key)) {
            error = "the M1 board's data could not be read (is the set complete and unchanged?)";
            return false;
        }
    }
    std::istringstream copies(get("rom_copy"));
    std::string copy;
    while (copies >> copy) {
        unsigned long from = 0, to = 0, size = 0;
        if (sscanf(copy.c_str(), "%lx:%lx:%lx", &from, &to, &size) == 3 && from + size <= cart.rom.size() && to + size <= cart.rom.size()) {
            std::memmove(&cart.rom[to], &cart.rom[from], size);
        }
    }
    if (cartPatch) {
        cartPatch(cart.rom, folder);
    }
    return true;
}

} // namespace naomicomp
