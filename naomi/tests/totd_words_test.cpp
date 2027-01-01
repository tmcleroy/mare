// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Typing of the Dead's word lists and the choice of them (games/totd/src/words.h), with lists made here: no game needed.
#include "../games/totd/src/words.h"

#include <cstdio>
#include <fstream>
#include <string>

using namespace naomicomp::totd;

static int failed = 0;
static void Check(bool good, const char *what) {
    if (!good) {
        printf("FAILED: %s\n", what);
        failed++;
    }
}

int main() {
    const std::filesystem::path at = std::filesystem::temp_directory_path() / "totd_words_test";
    std::filesystem::remove_all(at);
    std::filesystem::create_directories(at / "set");
    const auto write = [&](const std::filesystem::path &file, const char *text) { std::ofstream(file, std::ios::binary) << text; };

    const std::string longest(40, 'z');
    write(at / "list.txt", (std::string("\xEF\xBB\xBF# a comment\r\nbanana\r\n\n  Ape  \ncaf\xC3\xA9\n\xE2\x80\x9C""Don\xE2\x80\x99t\xE2\x80\x9D\n")
                            + longest + "\n" + longest + "z\na;b\n").c_str());
    const WordList list = ReadWords(at / "list.txt");
    Check(list.words.size() == 4, "four lines are words");
    Check(list.skipped == std::vector<int>({5, 8, 9}), "an accent, 41 characters and a semicolon are left out, by line");
    Check(!list.words.empty() && list.words[0].text == "Ape" && list.words[0].cost == 13, "the cheapest first, trimmed: Ape, 13");
    Check(list.words.size() > 1 && list.words[1].text == "banana" && list.words[1].codes == "\xC7\xC6\xD3\xC6\xD3\xC6", "banana in the game's codes");
    bool quoted = false;
    for (const Word &w : list.words) {
        quoted = quoted || w.text == "\"Don't\"";
    }
    Check(quoted, "curly quotes made plain");
    Check(ReadWords(at / "none.txt").words.empty(), "no file, no words");

    Check(ReadChoice(at / "words.ini").words.empty(), "no choice yet");
    Choice choice;
    choice.words = "own";
    choice.list = at / "My = list.txt";
    Check(WriteChoice(at / "new" / "words.ini", choice), "the choice is kept, its folder made");
    const Choice back = ReadChoice(at / "new" / "words.ini");
    Check(back.words == "own" && back.list == choice.list && back.english.empty(), "and read back the same");

    Check(ListBeside(at / "set").empty(), "no list beside the set");
    write(at / "set" / "totd-words.txt", "ape\n");
    Check(ListBeside(at / "set") == at / "set" / "totd-words.txt", "a list beside the set");

    Check(!FindEnglish(at / "set", {}).found() && FindEnglish(at / "set", {}).error.empty(), "no English, and nothing wrong");
    Check(!FindEnglish(at / "set", at / "gone.chd").error.empty(), "a disc chosen and gone is said");
    write(at / "bad.chd", "not a disc");
    const English bad = FindEnglish(at / "set", at / "bad.chd");
    Check(!bad.found() && !bad.error.empty(), "a file that is no disc is said");
    std::filesystem::create_directories(at / "set" / "totd-english" / "word");
    write(at / "set" / "totd-english" / "word" / "Z000L010.bin", "x");
    Check(FindEnglish(at / "set", {}).folder == at / "set" / "totd-english" / "word", "the PC release's words beside the set");

    std::filesystem::remove_all(at);
    printf(failed ? "totd_words_test: %d failed\n" : "totd_words_test: all good\n", failed);
    return failed ? 1 : 0;
}
