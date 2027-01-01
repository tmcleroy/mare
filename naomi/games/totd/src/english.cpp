// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Typing of the Dead in English: the words from the player's own copy of the English PC release, put in the
// arcade cartridge's place as it loads (games/totd/PROGRESS.md, "English").
//
// The arcade keeps its words in an ISO 9660 file system in the cartridge (from 0x0A400000, 2 KB sectors): a file a
// list of words, S000L010.BIN .. S000L200.BIN, SB01L*.BIN (the bosses) and SE##L###.BIN (each group of enemies). A
// file is a table of (a number, the offset of the text shown, the offset of the keys to type: each a code of the
// game's own, kana and the Latin letters both) ended by 0xFFFFFFFF, then the strings. The PC release (Sega, 2000)
// keeps the same lists, from the same tools, as Z000L010.bin .. in its `word` folder, each byte XORed with 0x41, its
// codes the same codes (0xC6 is a, 0xBF is T): undone, a PC file is an arcade file. Each arcade list with a PC list
// of its name (S for Z) is replaced: the PC file is put after the file system's end (the cartridge is blank there) and
// the directory's record for the list is pointed at it. The bosses' lists stay the arcade's: the PC's of those names
// are its developers' stand-ins (ZEAL, QUAR, 1st BOSS), its bosses' words being elsewhere.
//
// Where: a folder "totd-english" beside the set, holding the PC release's `word` folder or the files in it
// (Z000L010.bin and the rest); none there, the game is as the set has it.
//
// Or the US Dreamcast disc (Sega, 2001), the American words where the PC's (Empire's, made in the UK) has British
// ones: its image, a .chd or a .gdi with its tracks, in a folder "totd-dc" (or "totd-english") beside the set. The
// disc keeps the same lists, not XORed, in one AFS archive, WORD.AFS: 434 files with no names, one after another in
// the order of their names. Where each arcade list is in it was found by matching the lists' words with the PC's
// (164 the same bytes, the rest the same words but a few, American for British) and the order between them; the
// Dreamcast has three lists the arcade does not, and its four boss lists are the PC's stand-ins (DcIndex).
//
// The player's own words: totd-words.txt beside the set, a word or phrase a line (up to 40 characters: letters, digits,
// space and ! " # $ % & ' ( ) * , - . / : ? @). Every list but the quizzes is filled from it, each entry with the word
// nearest it in what it takes to type (the number the entry carries), so a stage's words stay as short or long as
// they were: over the English lists if they are there, else over the Japanese.
#include "../../../machine/gdrom.h"
#include "../../../runtime/romset.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace naomicomp {

namespace {
    constexpr size_t kIso = 0x0A400000;   // (the file system's first byte in the cartridge)
    constexpr size_t kSector = 2048;
    constexpr size_t kFreeEnd = 0x0A800000; // (the blank part after it ends with that ROM)

    uint32_t Le32(const uint8_t *p) {
        return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
    }
    // (ISO 9660's both-byte-order number: little-endian, then big-endian)
    void Both32(uint8_t *p, uint32_t v) {
        for (int i = 0; i < 4; i++) {
            p[i] = static_cast<uint8_t>(v >> (8 * i));
            p[7 - i] = static_cast<uint8_t>(v >> (8 * i));
        }
    }

    // A list's bytes if they read as a list (entries of three words to a 0xFFFFFFFF, each string inside), else empty
    std::vector<uint8_t> Checked(std::vector<uint8_t> d) {
        for (size_t i = 0;; i += 12) {
            if (i + 4 > d.size()) {
                return {};
            }
            if (Le32(&d[i]) == 0xFFFFFFFFu) {
                return i == 0 ? std::vector<uint8_t>() : d;
            }
            if (i + 12 > d.size() || Le32(&d[i + 4]) >= d.size() || Le32(&d[i + 8]) >= d.size()) {
                return {};
            }
        }
    }

    // The PC's list for an arcade file name (SE04L101.BIN;1 -> ZE04L101.bin), XOR undone; empty if there is none or
    // it does not read as a list
    std::vector<uint8_t> PcList(const std::filesystem::path &words, const std::string &arcadeName) {
        if (arcadeName.size() < 12 || arcadeName[0] != 'S') {
            return {};
        }
        std::string name = "Z" + arcadeName.substr(1, 7) + ".bin";
        std::ifstream in(words / name, std::ios::binary);
        if (!in) {
            return {};
        }
        std::vector<uint8_t> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        for (uint8_t &b : d) {
            b ^= 0x41;
        }
        return Checked(std::move(d));
    }

    // Where an arcade list (SE04L111.BIN) is in the US Dreamcast disc's WORD.AFS; -1 if it is not there (the bosses').
    // In the order of their names, with three lists of the Dreamcast's own between: after SE01L129, SE04L110 and
    // SE06L107
    int DcIndex(const std::string &arcadeName) {
        if (arcadeName.size() < 8 || arcadeName[0] != 'S') {
            return -1;
        }
        const std::string group = arcadeName.substr(1, 3);
        const int n = atoi(arcadeName.substr(5, 3).c_str());
        if (group == "000") {
            return n % 10 == 0 && n >= 10 && n <= 200 ? n / 10 - 1 : -1; // (S000L010 .. S000L200: 0 .. 19)
        }
        struct Run {
            const char *group;
            int first, last, index;
        };
        static const Run kRuns[] = {{"E00", 101, 110, 24},  {"E01", 101, 129, 34}, {"E01", 130, 199, 64},
                                    {"E02", 101, 101, 133}, {"E03", 101, 101, 134}, {"E04", 101, 110, 135},
                                    {"E04", 111, 248, 146}, {"E05", 101, 176, 284}, {"E06", 101, 107, 360},
                                    {"E06", 108, 169, 368}};
        for (const Run &r : kRuns) {
            if (group == r.group && n >= r.first && n <= r.last) {
                return r.index + (n - r.first);
            }
        }
        return -1;
    }

    // The US Dreamcast disc's word lists (WORD.AFS's 434 files), from the image in totd-dc or totd-english; empty if
    // there is none or it is not that disc
    std::vector<std::vector<uint8_t>> DcLists(const std::string &folder, std::string &image) {
        std::vector<std::filesystem::path> found;
        for (const char *sub : {"totd-dc", "totd-english"}) {
            std::error_code ec;
            for (const auto &e : std::filesystem::directory_iterator(std::filesystem::path(folder) / sub, ec)) {
                std::string ext = e.path().extension().string();
                for (char &c : ext) {
                    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                }
                if (ext == ".chd" || ext == ".gdi") {
                    found.push_back(e.path());
                }
            }
        }
        std::sort(found.begin(), found.end());
        for (const std::filesystem::path &path : found) {
            GdRom disc;
            std::string error;
            uint32_t lba = 0, size = 0;
            std::vector<uint8_t> afs;
            if (!disc.Open(path.string(), error) || !disc.FindRootFile("WORD.AFS", lba, size) || !disc.ReadFile(lba, size, afs)) {
                if (!error.empty()) {
                    fprintf(stderr, "totd: %s: %s\n", path.filename().string().c_str(), error.c_str());
                }
                continue;
            }
            // (an AFS archive: "AFS\0", the number of files, then each one's offset and size)
            if (afs.size() < 8 || std::memcmp(afs.data(), "AFS", 4) != 0 || Le32(&afs[4]) != 434 || afs.size() < 8 + 434 * 8) {
                fprintf(stderr, "totd: %s is not the US Dreamcast disc (its WORD.AFS is not the one known)\n", path.filename().string().c_str());
                continue;
            }
            std::vector<std::vector<uint8_t>> lists(434);
            for (uint32_t i = 0; i < 434; i++) {
                const uint32_t at = Le32(&afs[8 + i * 8]), bytes = Le32(&afs[12 + i * 8]);
                if (static_cast<size_t>(at) + bytes <= afs.size()) {
                    lists[i].assign(afs.begin() + at, afs.begin() + at + bytes);
                }
            }
            image = path.string();
            return lists;
        }
        return {};
    }

    std::filesystem::path WordsFolder(const std::string &folder) {
        const std::filesystem::path base = std::filesystem::path(folder) / "totd-english";
        for (const std::filesystem::path &p : {base / "word", base / "ttotd" / "word", base}) {
            std::error_code ec;
            if (std::filesystem::exists(p / "Z000L010.bin", ec)) {
                return p;
            }
        }
        return {};
    }

    // Custom words (totd-words.txt beside the set): a word or phrase a line, '#' a comment. Each character's code in
    // the game's own set, and what it costs to type (the number a list's entry carries is the sum of its keys': worked
    // out from the PC's 14,061 English entries, 96% exactly so, the rest a hand-tuned 5 or 10 more; capitals as
    // their small letters)
    struct Key {
        uint8_t code, cost;
    };
    bool KeyOf(char c, Key &k) {
        static const uint8_t kLetters[26] = {3, 4, 5, 4, 4, 4, 4, 3, 4, 4, 4, 4, 5, 5, 4, 6, 6, 4, 3, 3, 4, 5, 4, 5, 4, 5};
        static const uint8_t kDigits[10] = {10, 9, 10, 10, 11, 12, 12, 11, 11, 10};
        static const struct { char c; uint8_t code, cost; } kMarks[] = {
            {' ', 0xEA, 2},  {'!', 0xE4, 12}, {'"', 0xF2, 12}, {'#', 0xED, 14}, {'$', 0xEC, 14}, {'%', 0xE9, 14},
            {'&', 0xF3, 13}, {'\'', 0xEB, 8}, {'(', 0xF5, 12}, {')', 0xF6, 12}, {'*', 0xF8, 14}, {',', 0xF0, 10},
            {'-', 0xF1, 11}, {'.', 0xEF, 10}, {'/', 0xF4, 10}, {':', 0xF7, 12}, {'?', 0xE3, 12}, {'@', 0xEE, 13}};
        if (c >= 'A' && c <= 'Z') {
            k = {static_cast<uint8_t>(0xAC + (c - 'A')), kLetters[c - 'A']};
        } else if (c >= 'a' && c <= 'z') {
            k = {static_cast<uint8_t>(0xC6 + (c - 'a')), kLetters[c - 'a']};
        } else if (c >= '0' && c <= '9') {
            k = {static_cast<uint8_t>(0xA2 + (c - '0')), kDigits[c - '0']};
        } else {
            for (const auto &m : kMarks) {
                if (m.c == c) {
                    k = {m.code, m.cost};
                    return true;
                }
            }
            return false;
        }
        return true;
    }

    struct Custom {
        std::string text, codes;
        uint32_t cost = 0;
        int uses = 0;
    };

    // The player's words, cheapest first; empty if there is no file
    std::vector<Custom> CustomWords(const std::string &folder) {
        std::vector<Custom> out;
        std::ifstream in(std::filesystem::path(folder) / "totd-words.txt");
        std::string line;
        int skipped = 0;
        while (std::getline(in, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
                line.pop_back();
            }
            const size_t first = line.find_first_not_of(" \t");
            if (first == std::string::npos || line[first] == '#') {
                continue;
            }
            line = line.substr(first);
            Custom w;
            bool ok = line.size() <= 40; // (about as long as the game's longest, in its box)
            for (const char c : line) {
                Key k;
                ok = ok && KeyOf(c, k);
                if (ok) {
                    w.codes += static_cast<char>(k.code);
                    w.cost += k.cost;
                }
            }
            if (!ok) {
                skipped++;
                continue;
            }
            w.text = line;
            out.push_back(std::move(w));
        }
        std::stable_sort(out.begin(), out.end(), [](const Custom &a, const Custom &b) { return a.cost < b.cost; });
        if (skipped) {
            fprintf(stderr, "totd-words.txt: %d lines left out (over 40 characters, or a character the game has no key for)\n", skipped);
        }
        return out;
    }

    // A list's entries: (the number, the text shown, the keys); empty if `d` does not read as a list
    struct Entry {
        uint32_t n;
        std::string text, codes;
    };
    std::vector<Entry> ReadList(const uint8_t *d, size_t size) {
        std::vector<Entry> out;
        for (size_t i = 0; i + 4 <= size; i += 12) {
            if (Le32(&d[i]) == 0xFFFFFFFFu) {
                return out;
            }
            if (i + 12 > size) {
                break;
            }
            const uint32_t a = Le32(&d[i + 4]), b = Le32(&d[i + 8]);
            if (a >= size || b >= size) {
                break;
            }
            out.push_back({Le32(&d[i]), std::string(reinterpret_cast<const char *>(&d[a]), strnlen(reinterpret_cast<const char *>(&d[a]), size - a)),
                           std::string(reinterpret_cast<const char *>(&d[b]), strnlen(reinterpret_cast<const char *>(&d[b]), size - b))});
        }
        return {};
    }

    // A list made again: the entries' table, 0xFFFFFFFF and two words of 0, then each string, ended by a 0 and padded
    // with 0xFF to four bytes (as the game's tools wrote them)
    std::vector<uint8_t> WriteList(const std::vector<Entry> &entries) {
        std::vector<uint8_t> d(entries.size() * 12 + 12, 0);
        auto put = [&](size_t at, uint32_t v) {
            for (int i = 0; i < 4; i++) {
                d[at + i] = static_cast<uint8_t>(v >> (8 * i));
            }
        };
        put(entries.size() * 12, 0xFFFFFFFFu);
        auto add = [&](const std::string &s) {
            const uint32_t at = static_cast<uint32_t>(d.size());
            d.insert(d.end(), s.begin(), s.end());
            d.push_back(0);
            while (d.size() % 4) {
                d.push_back(0xFF);
            }
            return at;
        };
        for (size_t i = 0; i < entries.size(); i++) {
            put(i * 12, entries[i].n);
            put(i * 12 + 4, add(entries[i].text));
            put(i * 12 + 8, add(entries[i].codes));
        }
        return d;
    }

    // Each entry's words the player's: the one of theirs nearest its cost (within a quarter, the least used of those),
    // so the stages keep their short words first and long ones last. A quiz (an entry flagged above its cost: the
    // answers) is left as it is
    bool UseCustom(std::vector<Entry> &entries, std::vector<Custom> &words) {
        for (const Entry &e : entries) {
            if (e.n > 0xFFFF) {
                return false;
            }
        }
        for (Entry &e : entries) {
            const uint32_t want = e.n, slack = std::max<uint32_t>(3, want / 4);
            Custom *best = nullptr;
            for (Custom &w : words) {
                const uint32_t off = w.cost > want ? w.cost - want : want - w.cost;
                if (off > slack) {
                    continue;
                }
                const uint32_t bestOff = best ? (best->cost > want ? best->cost - want : want - best->cost) : 0;
                if (!best || w.uses < best->uses || (w.uses == best->uses && off < bestOff)) {
                    best = &w;
                }
            }
            if (!best) {
                for (Custom &w : words) { // (none near: the nearest)
                    const uint32_t off = w.cost > want ? w.cost - want : want - w.cost;
                    if (!best || off < (best->cost > want ? best->cost - want : want - best->cost)) {
                        best = &w;
                    }
                }
            }
            best->uses++;
            e = {best->cost, best->text, best->codes};
        }
        return true;
    }

} // namespace

void TotdEnglish(std::vector<uint8_t> &rom, const std::string &folder) {
    std::string image;
    const std::vector<std::vector<uint8_t>> dc = rom.size() >= kFreeEnd ? DcLists(folder, image) : std::vector<std::vector<uint8_t>>();
    const std::filesystem::path words = dc.empty() ? WordsFolder(folder) : std::filesystem::path();
    std::vector<Custom> custom = CustomWords(folder);
    if ((dc.empty() && words.empty() && custom.empty()) || rom.size() < kFreeEnd) {
        return;
    }
    uint8_t *pvd = &rom[kIso + 16 * kSector];
    if (std::memcmp(pvd + 1, "CD001", 5) != 0) {
        return;
    }
    const uint32_t sectors = Le32(pvd + 80);
    size_t free = kIso + sectors * kSector;
    const uint8_t *root = pvd + 156;
    const size_t dir = kIso + Le32(root + 2) * kSector, dirEnd = dir + Le32(root + 10);
    int english = 0, own = 0;
    for (size_t p = dir; p < dirEnd;) {
        const uint8_t length = rom[p];
        if (length == 0) {
            p = kIso + ((p - kIso) / kSector + 1) * kSector; // (records do not cross a sector: the rest is blank)
            continue;
        }
        const std::string name(reinterpret_cast<const char *>(&rom[p + 33]), rom[p + 32]);
        const size_t at = kIso + static_cast<size_t>(Le32(&rom[p + 2])) * kSector, size = Le32(&rom[p + 10]);
        std::vector<uint8_t> list;
        if (name[0] == 'S' && name.rfind("SB", 0) != 0 && !dc.empty()) {
            const int index = DcIndex(name);
            if (index >= 0) {
                list = Checked(dc[index]);
            }
            english += !list.empty();
        } else if (name[0] == 'S' && name.rfind("SB", 0) != 0 && !words.empty()) {
            list = PcList(words, name);
            english += !list.empty();
        }
        if (name[0] == 'S' && !custom.empty() && at + size <= rom.size()) {
            std::vector<Entry> entries = list.empty() ? ReadList(&rom[at], size) : ReadList(list.data(), list.size());
            if (!entries.empty() && UseCustom(entries, custom)) {
                list = WriteList(entries);
                own++;
            }
        }
        if (!list.empty() && free + list.size() <= kFreeEnd) {
            std::memcpy(&rom[free], list.data(), list.size());
            Both32(&rom[p + 2], static_cast<uint32_t>((free - kIso) / kSector));
            Both32(&rom[p + 10], static_cast<uint32_t>(list.size()));
            free = kIso + ((free - kIso + list.size() + kSector - 1) / kSector) * kSector;
        } else if (!list.empty()) {
            fprintf(stderr, "totd: no room for %s\n", name.c_str());
        }
        p += length;
    }
    Both32(pvd + 80, static_cast<uint32_t>((free - kIso) / kSector));
    if (english) {
        fprintf(stderr, "totd: %d word lists in English from %s\n", english, dc.empty() ? words.string().c_str() : image.c_str());
    }
    if (own) {
        int used = 0;
        for (const Custom &w : custom) {
            used += w.uses > 0;
        }
        fprintf(stderr, "totd: %d word lists from totd-words.txt (%d of its %zu words used)\n", own, used, custom.size());
    }
}

} // namespace naomicomp
