// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// What a settings file from before 2026-12-29 means now: Internal resolution's Automatic and Scanline direction's Vertical, both gone
// from the choices' names (runtime/features.cpp, whose two rows are read here as they are written there)
#include "../recomp-common/settings.h"

#include <cstdio>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace {
int failed = 0;
void Expect(const char *what, bool right) {
    printf("%s  %s\n", right ? "ok   " : "WRONG", what);
    failed += !right;
}
// A row of a features.cpp: its choices, ids and old numbers
recomp::FeatureInfo Row(const char *file, const std::string &name, unsigned flags) {
    std::ifstream in(file);
    std::stringstream all;
    all << in.rdbuf();
    const std::string text = all.str();
    const size_t at = text.find("{\"" + name + "\"");
    recomp::FeatureInfo row{name, "Display", "", "", flags};
    std::vector<std::string> *const lists[] = {&row.choices, &row.ids, &row.numbered};
    size_t from = at + 1, list = 0;
    while (at != std::string::npos && list < 3) {
        const size_t open = text.find_first_of("{}", from);
        if (open == std::string::npos || text[open] == '}') {
            break;
        }
        const size_t close = text.find('}', open);
        const std::string inside = text.substr(open, close - open);
        static const std::regex word("\"([^\"]*)\"");
        for (std::sregex_iterator i(inside.begin(), inside.end(), word), end; i != end; ++i) {
            lists[list]->push_back((*i)[1]);
        }
        list++;
        from = close + 1;
    }
    return row;
}
std::string Choice(const recomp::FeatureInfo &row, const char *preset, const char *id, const char *number) {
    const std::vector<recomp::FeatureInfo> list = {row};
    recomp::Ini ini(std::string{});
    ini.set("features", "preset", preset);
    if (*id) {
        ini.set("features", row.name + "_id", id);
    }
    if (*number) {
        ini.set("features", row.name, number);
    }
    const int before = recomp::FeatureValues(ini, list)[0];
    recomp::MigrateFeatures(ini, list);
    return before == recomp::FeatureValues(ini, list)[0] ? row.choices.at(static_cast<size_t>(before)) : "changed as it was read again";
}
} // namespace

int main() {
    const recomp::FeatureInfo sharp = Row("runtime/features.cpp", "internal_resolution", recomp::kFeatureEnhanced);
    Expect("Internal resolution has no Automatic", sharp.choices == std::vector<std::string>{"As the board", "2x", "3x", "4x"});
    Expect("Automatic, by name and by number: 2x", Choice(sharp, "custom", "auto", "1") == "2x" && Choice(sharp, "custom", "", "1") == "2x");
    Expect("2x by name: 2x", Choice(sharp, "custom", "2x", "") == "2x");
    Expect("3x and 4x as they were", Choice(sharp, "custom", "3x", "2") == "3x" && Choice(sharp, "custom", "4x", "3") == "4x");
    Expect("as the board as it was", Choice(sharp, "custom", "off", "0") == "As the board" && Choice(sharp, "pure", "", "") == "As the board");
    Expect("Enhanced: 2x", Choice(sharp, "enhanced", "", "") == "2x");
    for (const char *file : {"runtime/features.cpp", "naomi/runtime/features.cpp"}) {
        const recomp::FeatureInfo lines = Row(file, "scanline_direction", 0);
        printf("%s\n", file);
        Expect("Scanline direction: nothing said is Auto", Choice(lines, "custom", "", "") == "Auto" && Choice(lines, "pure", "", "") == "Auto");
        Expect("the old default, Vertical: Auto", Choice(lines, "custom", "vertical", "0") == "Auto" && Choice(lines, "custom", "", "0") == "Auto");
        Expect("Auto and Horizontal as they were", Choice(lines, "custom", "auto-by-shape", "") == "Auto" && Choice(lines, "custom", "horizontal", "1") == "Horizontal");
        Expect("Vertical chosen now is kept", Choice(lines, "custom", "cabinet", "") == "Vertical");
    }
    printf(failed ? "%d failed\n" : "old choices: passed\n", failed);
    return failed ? 1 : 0;
}
