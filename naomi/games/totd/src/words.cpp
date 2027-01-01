// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Typing of the Dead's words, read (words.h). Nothing here is the board's: the launcher is built with it too.
#include "words.h"

#include "../../../machine/gdrom.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <utility>

namespace naomicomp::totd {

namespace {
    uint32_t Le32(const uint8_t *p) {
        return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
    }

    // Each character's code in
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

    // A UTF-8 line with the curly quotes and long dashes editors put in made plain
    std::string Plain(std::string line) {
        static const std::pair<const char *, const char *> kMarks[] = {
            {"\xEF\xBB\xBF", ""},   {"\xE2\x80\x98", "'"},  {"\xE2\x80\x99", "'"}, {"\xE2\x80\x9C", "\""},
            {"\xE2\x80\x9D", "\""}, {"\xE2\x80\x93", "-"},  {"\xE2\x80\x94", "-"}, {"\xE2\x80\xA6", "..."},
            {"\xC2\xA0", " "}};
        for (const auto &[from, to] : kMarks) {
            for (size_t at = 0; (at = line.find(from, at)) != std::string::npos; at += std::strlen(to)) {
                line.replace(at, std::strlen(from), to);
            }
        }
        return line;
    }

    std::string Utf8(const std::filesystem::path &path) {
        const auto text = path.u8string(); // (of char8_t since C++20)
        return std::string(text.begin(), text.end());
    }

    std::string Trimmed(const std::string &line) {
        const size_t first = line.find_first_not_of(" \t\r"), last = line.find_last_not_of(" \t\r");
        return first == std::string::npos ? std::string() : line.substr(first, last - first + 1);
    }

    bool ReadDisc(const std::filesystem::path &path, English &english) {
        GdRom disc;
        uint32_t lba = 0, size = 0;
        std::vector<uint8_t> afs;
        std::string error;
        if (!disc.Open(path.string(), error)) {
            english.error = error.empty() ? "The image can't be read" : error;
            return false;
        }
        // (an AFS archive: "AFS\0", the number of files, then each one's offset and size)
        if (!disc.FindRootFile("WORD.AFS", lba, size) || !disc.ReadFile(lba, size, afs) || afs.size() < 8 + 434 * 8 ||
            std::memcmp(afs.data(), "AFS", 4) != 0 || Le32(&afs[4]) != 434) {
            english.error = "Not the US Dreamcast disc";
            return false;
        }
        english.disc.resize(434);
        for (uint32_t i = 0; i < 434; i++) {
            const uint32_t at = Le32(&afs[8 + i * 8]), bytes = Le32(&afs[12 + i * 8]);
            if (static_cast<size_t>(at) + bytes <= afs.size()) {
                english.disc[i].assign(afs.begin() + at, afs.begin() + at + bytes);
            }
        }
        english.from = path;
        english.error.clear();
        return true;
    }

    bool IsImage(const std::filesystem::path &path) {
        std::string ext = path.extension().string();
        for (char &c : ext) {
            c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        }
        return ext == ".chd" || ext == ".gdi";
    }

    bool FindFolder(const std::filesystem::path &base, English &english) {
        for (const std::filesystem::path &p : {base / "word", base / "ttotd" / "word", base}) {
            std::error_code ec;
            if (std::filesystem::exists(p / "Z000L010.bin", ec)) {
                english.folder = english.from = p;
                english.error.clear();
                return true;
            }
        }
        return false;
    }
} // namespace

WordList ReadWords(const std::filesystem::path &file) {
    WordList out;
    std::ifstream in(file);
    std::string line;
    for (int number = 1; std::getline(in, line); number++) {
        line = Trimmed(Plain(line));
        if (line.empty() || line[0] == '#') {
            continue;
        }
        Word w;
        bool ok = line.size() <= 40; // (about as long as the game's longest, in its box)
        for (const char c : line) {
            Key k{};
            ok = ok && KeyOf(c, k);
            if (!ok) {
                break;
            }
            w.codes += static_cast<char>(k.code);
            w.cost += k.cost;
        }
        if (!ok) {
            out.skipped.push_back(number);
            continue;
        }
        w.text = line;
        out.words.push_back(std::move(w));
    }
    std::stable_sort(out.words.begin(), out.words.end(), [](const Word &a, const Word &b) { return a.cost < b.cost; });
    return out;
}

Choice ReadChoice(const std::filesystem::path &file) {
    Choice choice;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        const size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string key = Trimmed(line.substr(0, equals)), value = Trimmed(line.substr(equals + 1));
        if (key == "words") {
            choice.words = value;
        } else if (key == "list") {
            choice.list = std::filesystem::u8path(value);
        } else if (key == "english") {
            choice.english = std::filesystem::u8path(value);
        }
    }
    return choice;
}

bool WriteChoice(const std::filesystem::path &file, const Choice &choice) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    out << "words = " << choice.words << "\nlist = " << Utf8(choice.list) << "\nenglish = " << Utf8(choice.english) << "\n";
    return static_cast<bool>(out.flush());
}

std::filesystem::path ListBeside(const std::filesystem::path &folder) {
    std::error_code ec;
    const std::filesystem::path file = folder / "totd-words.txt";
    return std::filesystem::is_regular_file(file, ec) ? file : std::filesystem::path();
}

English FindEnglish(const std::filesystem::path &folder, const std::filesystem::path &chosen) {
    English english;
    std::error_code ec;
    if (!chosen.empty()) {
        if (!std::filesystem::exists(chosen, ec)) {
            english.error = "It isn't there any more";
        } else if (std::filesystem::is_directory(chosen, ec)) {
            if (!FindFolder(chosen, english)) {
                english.error = "No word files in it";
            }
        } else {
            ReadDisc(chosen, english);
        }
        return english;
    }
    std::vector<std::filesystem::path> images;
    for (const char *sub : {"totd-dc", "totd-english"}) {
        std::error_code none;
        for (const auto &e : std::filesystem::directory_iterator(folder / sub, none)) {
            if (IsImage(e.path())) {
                images.push_back(e.path());
            }
        }
    }
    std::sort(images.begin(), images.end());
    for (const std::filesystem::path &path : images) {
        if (ReadDisc(path, english)) {
            return english;
        }
    }
    FindFolder(folder / "totd-english", english);
    return english;
}

} // namespace naomicomp::totd
