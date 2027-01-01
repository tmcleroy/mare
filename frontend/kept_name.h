// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Which of the replays folder's files Save all replays made, and may delete: those still named as it names them, by when the play
// began ("20261228-005543", "...-online", "...-2"). One renamed is the player's own and stays. Both programs' (play_keeper.h, naomi's
// match_replay.cpp).
#pragma once

#include <cstdint>
#include <string>

namespace port {

constexpr uint64_t kMostBytes = 300'000'000; // a game's saved replays together, the oldest going first

inline bool KeptName(const std::string &stem) { // (without its extension)
    if (stem.size() < 15 || stem[8] != '-') {
        return false;
    }
    const auto digits = [&stem](size_t from, size_t count) {
        return count > 0 && stem.find_first_not_of("0123456789", from) >= from + count && from + count <= stem.size();
    };
    if (!digits(0, 8) || !digits(9, 6)) {
        return false;
    }
    std::string rest = stem.substr(15);
    if (rest.rfind("-online", 0) == 0) {
        rest = rest.substr(7);
    }
    return rest.empty() || (rest[0] == '-' && rest.size() > 1 && rest.find_first_not_of("0123456789", 1) == std::string::npos);
}

// The name of a file the player keeps (the launcher's Keep): the one it had, and this. It is then no longer Save all replays' to
// delete, nor one of its 30, and the backups of the player's files take it (player_backup.h).
constexpr const char *kKeptMark = "-kept";

// Keep, and the way back: the other of the two names; "" for a file named neither way
inline std::string KeptOther(const std::string &stem) {
    if (KeptName(stem)) {
        return stem + kKeptMark;
    }
    const std::string mark = kKeptMark;
    if (stem.size() > mark.size() && stem.compare(stem.size() - mark.size(), mark.size(), mark) == 0) {
        const std::string before = stem.substr(0, stem.size() - mark.size());
        return KeptName(before) ? before : std::string();
    }
    return {};
}

} // namespace port
