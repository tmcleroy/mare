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
// Which words: the player's choice in the launcher (words.h), passed on as words.ini in the game's folder.
//
// The player's own words: a list chosen there, else totd-words.txt beside the set, a word or phrase a line (up to 40
// characters: letters, digits, space and ! " # $ % & ' ( ) * , - . / : ? @). Every list but the quizzes is filled from it, each entry with the word
// nearest it in what it takes to type (the number the entry carries), so a stage's words stay as short or long as
// they were: over the English lists if they are there, else over the Japanese.
#include "../../../runtime/romset.h"
#include "words.h"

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

using totd::Word;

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

    // The word nearest `want` in what it takes to type: within a quarter, the least used of those; none so near, the
    // nearest. Of those with at most `text` characters and `codes` keys; nullptr if there is none
    Word *Nearest(std::vector<Word> &words, uint32_t want, size_t text = SIZE_MAX, size_t codes = SIZE_MAX) {
        const auto off = [&](const Word &w) { return w.cost > want ? w.cost - want : want - w.cost; };
        const uint32_t slack = std::max<uint32_t>(3, want / 4);
        Word *best = nullptr, *nearest = nullptr;
        for (Word &w : words) {
            if (w.text.size() > text || w.codes.size() > codes) {
                continue;
            }
            if (!nearest || off(w) < off(*nearest)) {
                nearest = &w;
            }
            if (off(w) <= slack && (!best || w.uses < best->uses || (w.uses == best->uses && off(w) < off(*best)))) {
                best = &w;
            }
        }
        return best ? best : nearest;
    }

    // Each entry's words the player's, so the stages keep their short words first and long ones last. A quiz (an entry
    // flagged above its cost: the answers) is left as it is
    bool UseOwn(std::vector<Entry> &entries, std::vector<Word> &words) {
        for (const Entry &e : entries) {
            if (e.n > 0xFFFF) {
                return false;
            }
        }
        for (Entry &e : entries) {
            Word *w = Nearest(words, e.n);
            w->uses++;
            e = {w->cost, w->text, w->codes};
        }
        return true;
    }

    // The first stage's opening words, in no file: two tables in the program itself (copied as it is from the cart's
    // start to 0x0C020000), entries as a list's but with addresses for offsets. The first has one kana an entry (its
    // 27th to 66th; letters before and after, then the makers' names), the second two to four (60). Each is changed
    // where it is, so a word has to fit the room its string had: three letters mostly.
    constexpr uint32_t kProgram = 0x0C020000;
    struct Opening {
        uint32_t table;
        int first, last;
    };
    constexpr Opening kOpening[] = {{0x0C142630, 27, 66}, {0x0C142BC4, 0, 59}};
    constexpr uint32_t kStringsFrom = 0x0C142EC4, kStringsTo = 0x0C144000;

    int PutOpening(std::vector<uint8_t> &rom, std::vector<Word> &words) {
        int put = 0;
        for (const Opening &o : kOpening) {
            for (int i = o.first; i <= o.last; i++) {
                uint8_t *e = &rom[o.table - kProgram + static_cast<size_t>(i) * 12];
                const uint32_t text = Le32(e + 4), codes = Le32(e + 8);
                if (text < kStringsFrom || codes <= text || codes + 4 > kStringsTo || codes - text > 16) {
                    continue; // (not the program known)
                }
                // (the text's room ends where its keys begin; theirs is their own length, to a multiple of four)
                char *const textAt = reinterpret_cast<char *>(&rom[text - kProgram]), *const codesAt = reinterpret_cast<char *>(&rom[codes - kProgram]);
                const size_t textRoom = codes - text, codesRoom = (strnlen(codesAt, 15) / 4 + 1) * 4;
                Word *w = Nearest(words, Le32(e), textRoom - 1, codesRoom - 1);
                if (!w) {
                    continue;
                }
                w->uses++;
                std::memset(textAt, 0, textRoom);
                std::memset(codesAt, 0, codesRoom);
                std::memcpy(textAt, w->text.data(), w->text.size());
                std::memcpy(codesAt, w->codes.data(), w->codes.size());
                for (int b = 0; b < 4; b++) {
                    e[b] = static_cast<uint8_t>(w->cost >> (8 * b));
                }
                put++;
            }
        }
        return put;
    }

} // namespace

void TotdEnglish(std::vector<uint8_t> &rom, const std::string &folder) {
    if (rom.size() < kFreeEnd) {
        return;
    }
    const totd::Choice choice = totd::ReadChoice(std::filesystem::path(playerFiles) / "words.ini");
    if (choice.words == "japanese") {
        return;
    }
    const std::filesystem::path set = std::filesystem::path(folder);
    const totd::English source = totd::FindEnglish(set, choice.english);
    if (!source.error.empty()) {
        fprintf(stderr, "totd: no English words: %s\n", source.error.c_str());
    }
    totd::WordList list;
    if (choice.words != "english") {
        const std::filesystem::path file = choice.words == "own" ? choice.list : totd::ListBeside(set);
        list = totd::ReadWords(file);
        if (!list.skipped.empty()) {
            fprintf(stderr, "totd: %s: %zu lines left out (over 40 characters, or a character the game has no key for)\n",
                    file.filename().string().c_str(), list.skipped.size());
        }
    }
    std::vector<Word> &custom = list.words;
    if (!source.found() && custom.empty()) {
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
        std::vector<uint8_t> bytes;
        if (name[0] == 'S' && name.rfind("SB", 0) != 0 && !source.disc.empty()) {
            const int index = DcIndex(name);
            if (index >= 0) {
                bytes = Checked(source.disc[index]);
            }
            english += !bytes.empty();
        } else if (name[0] == 'S' && name.rfind("SB", 0) != 0 && !source.folder.empty()) {
            bytes = PcList(source.folder, name);
            english += !bytes.empty();
        }
        if (name[0] == 'S' && !custom.empty() && at + size <= rom.size()) {
            std::vector<Entry> entries = bytes.empty() ? ReadList(&rom[at], size) : ReadList(bytes.data(), bytes.size());
            if (!entries.empty() && UseOwn(entries, custom)) {
                bytes = WriteList(entries);
                own++;
            }
        }
        if (!bytes.empty() && free + bytes.size() <= kFreeEnd) {
            std::memcpy(&rom[free], bytes.data(), bytes.size());
            Both32(&rom[p + 2], static_cast<uint32_t>((free - kIso) / kSector));
            Both32(&rom[p + 10], static_cast<uint32_t>(bytes.size()));
            free = kIso + ((free - kIso + bytes.size() + kSector - 1) / kSector) * kSector;
        } else if (!bytes.empty()) {
            fprintf(stderr, "totd: no room for %s\n", name.c_str());
        }
        p += length;
    }
    Both32(pvd + 80, static_cast<uint32_t>((free - kIso) / kSector));
    // (the opening: the player's words, else the shortest of the English ones)
    if (custom.empty()) {
        std::vector<uint8_t> shortest = !source.disc.empty() ? Checked(source.disc[0]) : PcList(source.folder, "S000L010.BIN");
        std::vector<Word> words;
        for (const Entry &e : ReadList(shortest.data(), shortest.size())) {
            words.push_back({e.text, e.codes, e.n});
        }
        PutOpening(rom, words);
    } else {
        PutOpening(rom, custom);
    }
    if (english) {
        fprintf(stderr, "totd: %d word lists in English from %s\n", english, source.from.string().c_str());
    }
    if (own) {
        const auto used = std::count_if(custom.begin(), custom.end(), [](const Word &w) { return w.uses > 0; });
        fprintf(stderr, "totd: %d word lists from the player's own (%d of its %zu words used)\n", own, static_cast<int>(used), custom.size());
    }
}

} // namespace naomicomp
