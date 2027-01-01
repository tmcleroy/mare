// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
#include "read_file.h"
#include "romset.h"

#include <sstream>

namespace mare {

void ParseGameConfig(const std::string &text, GameConfig &config) {
    std::istringstream in(text);
    std::string line;
    auto trim = [](const std::string &s) {
        const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    while (std::getline(in, line)) {
        line = trim(line);
        const size_t equals = line.find('=');
        if (line.empty() || line[0] == '#' || equals == std::string::npos) {
            continue;
        }
        const std::string key = trim(line.substr(0, equals)), value = trim(line.substr(equals + 1));
        const auto [at, fresh] = config.emplace(key, value);
        if (!fresh) {
            at->second += "\n" + value;
        }
    }
}

bool ReadGameConfig(const std::string &path, GameConfig &config, std::string &error) {
    std::vector<uint8_t> data;
    if (!ReadWholeFile(path, data)) {
        error = "cannot read " + path;
        return false;
    }
    ParseGameConfig(std::string(data.begin(), data.end()), config);
    return true;
}

} // namespace mare
