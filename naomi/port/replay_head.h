// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's port/replay_head.h.
//
// A match replay's file (.ncr, match_replay.h) as far as its state: what it is of, when, how long, whom against. The
// game lists its own from it, and the launcher's Tools tab every game's. Header only, C++17 (the launcher's).
#pragma once

#include "../runtime/state.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace port {

constexpr char kReplayMagic[4] = {'N', 'C', 'R', 'P'};
constexpr uint32_t kReplayFormat = 3; // (1: matches alone, with no more than the JVS bits; 2: without PlaysAs)
// How a game runs, as far as a recording of it is concerned: its controls on this build give the same game while this is
// the number it was made with. Raised by 1, for the games it touches, only when a change makes them go another way from the
// same state and controls (timing, the order of interrupts, an option's values given other meanings); not for a release, the
// picture, the menu or a new option, which a recording from before it plays without (MatchReplays::Play). An older one is
// played all the same, and the viewer says so if it goes another way (its hashes tell).
inline uint32_t PlaysAs(const std::string &game) {
    // 2: the C++ sound driver plays what it used to hand to the ARM (exclusive tones, port settings, a bank after an empty slot), at
    // another time. Found by playing recordings made with the old driver, in every game that has it
    static const std::set<std::string> kSecond = {"cspike", "mvsc2", "pstone2", "totd"};
    return kSecond.count(game) ? 2 : 1;
}
constexpr uint32_t kOldestReplayState = 4; // (rollback.h's states before it had the controls elsewhere)
constexpr const char *kReplayExtension = ".ncr";
constexpr size_t kReplayHeadMost = 65536; // (a head is never longer)

struct ReplayHead {
    std::string game, version, label;
    uint32_t format = kReplayFormat, stateVersion = 0, playsAs = 1;
    int64_t when = 0;
    uint32_t frames = 0, fought = 0;
    bool online = false;
    std::vector<std::pair<std::string, int>> features;
    std::set<uint32_t> rounds; // the frames rounds began at
};

struct ReplayIn {
    const std::vector<uint8_t> &bytes;
    size_t at = 0;
    bool ok = true;
    explicit ReplayIn(const std::vector<uint8_t> &from) : bytes(from) {
    }
    bool Raw(void *p, size_t size) {
        if (!ok || size > bytes.size() - at) {
            ok = false;
            return false;
        }
        if (size) {
            memcpy(p, bytes.data() + at, size);
        }
        at += size;
        return true;
    }
    uint32_t U32() {
        uint8_t b[4] = {};
        Raw(b, 4);
        return b[0] | (b[1] << 8) | (b[2] << 16) | (static_cast<uint32_t>(b[3]) << 24);
    }
    uint16_t U16() {
        uint8_t b[2] = {};
        Raw(b, 2);
        return static_cast<uint16_t>(b[0] | (b[1] << 8));
    }
    std::string Text() {
        const uint32_t size = U32();
        if (!ok || size > bytes.size() - at) {
            ok = false;
            return {};
        }
        std::string text(reinterpret_cast<const char *>(bytes.data() + at), size);
        at += size;
        return text;
    }
};

// (false, and why: not a replay, or cut short)
inline bool ReadReplayHead(ReplayIn &in, ReplayHead &head, std::string &error) {
    char magic[4] = {};
    in.Raw(magic, 4);
    const uint32_t format = in.U32();
    if (!in.ok || memcmp(magic, kReplayMagic, 4) != 0 || format < 1 || format > kReplayFormat) {
        error = "Not a recording this version reads.";
        return false;
    }
    head = {};
    head.format = format;
    head.game = in.Text();
    head.version = in.Text();
    head.stateVersion = in.U32();
    head.playsAs = format >= 3 ? in.U32() : 1;
    const uint64_t low = in.U32(), high = in.U32();
    head.when = static_cast<int64_t>(low | (high << 32));
    head.frames = in.U32();
    head.fought = in.U32();
    head.online = in.U32() != 0;
    head.label = in.Text();
    const uint32_t rounds = in.U32();
    for (uint32_t n = 0; n < rounds && in.ok && n < 1000; n++) {
        head.rounds.insert(in.U32());
    }
    const uint32_t features = in.U32();
    for (uint32_t n = 0; n < features && in.ok; n++) {
        std::string name = in.Text();
        head.features.push_back({std::move(name), static_cast<int>(in.U32())});
    }
    if (!in.ok) {
        error = "The recording's file is cut short.";
    }
    return in.ok;
}

// Why this build doesn't play a recording of the game it is of, in a line for the player; empty: it does
inline const char *WhyNotPlayed(const ReplayHead &head) {
    if (head.stateVersion > naomicomp::kStateVersion || head.playsAs > PlaysAs(head.game)) {
        return "Made by a newer version. Update to play it.";
    }
    return head.stateVersion < kOldestReplayState ? "Made by a version too old to play here." : "";
}
// ... and what to know of one it does play; empty: nothing
inline const char *PlayedNote(const ReplayHead &head) {
    return head.playsAs < PlaysAs(head.game) ? "Made by an older version. It may play differently." : "";
}

inline std::string ReplayLength(uint32_t frames) { // "1:35"
    const uint32_t seconds = frames / 60;
    char text[24];
    snprintf(text, sizeof(text), "%u:%02u", seconds / 60, seconds % 60);
    return text;
}

// "Dec 03 21:40  1:35  Online vs Ann  3 rounds"
inline std::string ReplayTitle(const ReplayHead &head) {
    char stamp[32] = "";
    const std::time_t when = static_cast<std::time_t>(head.when);
    if (const std::tm *local = std::localtime(&when)) {
        std::strftime(stamp, sizeof(stamp), "%b %d %H:%M", local);
    }
    const size_t rounds = head.rounds.size();
    return std::string(stamp) + "  " + ReplayLength(head.frames) + (head.label.empty() ? "" : "  " + head.label) +
           (rounds ? "  " + std::to_string(rounds) + (rounds == 1 ? " round" : " rounds") : "");
}

} // namespace port
