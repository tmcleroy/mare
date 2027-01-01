// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Typing of the Dead's words: which the player chose, where the English ones are, and how a list of their own is
// read. The game's own (english.cpp) and the launcher's Words card's (launcher/src/words_card.inc), so both say the same.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace naomicomp::totd {

// A line of the player's list: its text, the game's code for each character, and what it takes to type
struct Word {
    std::string text, codes;
    uint32_t cost = 0;
    int uses = 0;
};
struct WordList {
    std::vector<Word> words;  // (cheapest first)
    std::vector<int> skipped; // the numbers of the lines left out: too long, or with a character the game has no key for
};
// A word or phrase a line, '#' a comment; an editor's curly quotes and long dashes count as the plain ones
WordList ReadWords(const std::filesystem::path &file);

// The player's choice, words.ini in the game's folder (key = value). No file: the player's list beside the set if there
// is one, else English if it is there, else the set's Japanese
struct Choice {
    std::string words;             // "japanese", "english", "own", or "": as with no file
    std::filesystem::path list;    // own: the list
    std::filesystem::path english; // the disc's image or the PC release's words; empty: looked for beside the set
};
Choice ReadChoice(const std::filesystem::path &file);
bool WriteChoice(const std::filesystem::path &file, const Choice &choice);

// The list beside the set, totd-words.txt; empty if there is none
std::filesystem::path ListBeside(const std::filesystem::path &folder);

// English words: the US Dreamcast disc's 434 lists (WORD.AFS), or the folder of the PC release's (Z000L010.bin ..)
struct English {
    std::vector<std::vector<uint8_t>> disc;
    std::filesystem::path folder;
    std::filesystem::path from; // the image or the folder used
    std::string error;          // why what was there can't be used
    bool found() const { return !from.empty(); }
};
// From what the player chose (`chosen`), or with none chosen from totd-dc or totd-english in the set's folder
English FindEnglish(const std::filesystem::path &folder, const std::filesystem::path &chosen);

} // namespace naomicomp::totd
