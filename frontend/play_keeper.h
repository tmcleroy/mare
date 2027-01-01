// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Save all replays (the Replays page's switch, "match_replays"): every play kept by itself as a replay file, the same
// file Record replay writes (frontend/replay_file.h, format 4) and Play replay plays. A fighting game's play is a match,
// from its first round to a little after its last; any other game's is a game, from the first frame the player plays to a
// little after the game over. A state loaded, a reset, the switch or an option that changes the game ends one where it
// is; rewind and the practice point take it back with the game.
//
// The game's thread only copies the board once, as a play begins (after a frame is on show, as rewind's moments are
// kept), and adds twelve bytes a frame; packing and writing the file, and letting the oldest go, is a thread's own.
#pragma once

#include "../runtime/read_file.h"
#include "../runtime/state.h"
#include "replay_file.h"
#include "log_later.h"
#include "kept_name.h"

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <future>
#include <string>
#include <utility>
#include <vector>

namespace port {

constexpr uint32_t kReplayParts = 300, kReplayBlock = 60; // (a replay's check: parts of RAM, frames a block)

// A frame's controls as the game was given them: players 1 and 2, then the switches
struct ReplayFrame {
    uint32_t held[3];
    bool operator==(const ReplayFrame &) const = default;
};

// What a replay file holds, after its header
struct ReplayBody {
    std::string features;            // (name=value lines: the ones that change the game)
    std::vector<uint8_t> state;      // (the board as it began)
    std::vector<ReplayFrame> frames;
    uint64_t endHash = 0;            // (the board's hash after the last frame: 0, not known)
    std::vector<uint64_t> parts;     // (a part of RAM's hash after each frame: 0, not known)
    std::vector<uint8_t> table;      // (the score table the game was given)
    std::vector<uint32_t> rounds;    // (a kept match's: the frames its rounds begin at; none in a file from before)
    bool fought = false;             // (its rounds are a fight's: how many is written after the rest, for the lists)
};

inline bool WriteReplay(const std::string &path, std::string header, ReplayBody &body, int64_t when, int level) {
    std::vector<uint8_t> raw;
    raw.reserve(body.state.size() + body.frames.size() * sizeof(ReplayFrame) + body.table.size() + 65536);
    mare::Archive bodyAr(raw, true);
    std::vector<char> text(body.features.begin(), body.features.end());
    bodyAr.Vec(text);
    bodyAr.Vec(body.state);
    bodyAr.Vec(body.frames);
    bodyAr.Pod(body.endHash);
    std::vector<uint64_t> blocks; // (each kReplayBlock frames' part hashes made one)
    for (size_t b = 0; (b + 1) * kReplayBlock <= body.parts.size(); b++) {
        uint64_t h = 0xCBF29CE484222325ull;
        bool known = true;
        for (size_t i = b * kReplayBlock; i < (b + 1) * kReplayBlock; i++) {
            known = known && body.parts[i];
            h = (h ^ body.parts[i]) * 0x100000001B3ull;
        }
        blocks.push_back(known ? h : 0); // (0: a frame not hashed, not compared)
    }
    bodyAr.Vec(blocks);
    bodyAr.Vec(body.table);
    bodyAr.Vec(body.rounds);
    uLongf packedSize = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> packed(packedSize);
    if (compress2(packed.data(), &packedSize, raw.data(), static_cast<uLong>(raw.size()), level) != Z_OK) {
        return false;
    }
    packed.resize(packedSize);
    std::vector<uint8_t> data;
    mare::Archive ar(data, true);
    uint64_t length = header.size(), frames = body.frames.size(), bodySize = raw.size();
    ar.Pod(length);
    ar.Bytes(header.data(), header.size());
    ar.Pod(when);
    ar.Pod(frames);
    ar.Pod(bodySize);
    ar.Vec(packed);
    if (body.fought && !body.rounds.empty()) { // (read by ReadReplayFileHead; nothing that plays the file reads this far)
        uint32_t rounds = static_cast<uint32_t>(body.rounds.size());
        ar.Pod(rounds);
        ar.Bytes(const_cast<char *>(kReplayRounds), 4);
    }
    const std::string temp = path + ".new";
    std::error_code error; // (the saves folder, or a check's, made if there is none yet)
    if (const std::filesystem::path folder = mare::PathOfUtf8(temp).parent_path(); !folder.empty()) {
        std::filesystem::create_directories(folder, error);
    }
    FILE *f = mare::OpenFile(temp, "wb");
    if (!f) {
        return false;
    }
    const bool wrote = fwrite(data.data(), 1, data.size(), f) == data.size();
    if (fclose(f) != 0 || !wrote) {
        std::filesystem::remove(mare::PathOfUtf8(temp), error); // (a full disk: nothing left half written)
        return false;
    }
    return mare::ReplaceFileWith(temp, path);
}

class PlayKeeper {
public:
    static constexpr size_t kMost = 30;        // files kept a game (the oldest go)
    static constexpr size_t kQuiet = 1200;     // frames out of play after which a play is over (a continue's countdown is shorter)
    static constexpr size_t kTail = 300;       // ... and how many of them are kept
    static constexpr size_t kLeast = 600;      // a play of fewer frames in play is not kept
    static constexpr size_t kLeastChanges = 20; // ... nor one the controls hardly changed in (the attract show's)
    static constexpr size_t kLongest = 60 * 60 * 120;

    std::string folder; // (the saves folder's replays/; "": nothing is kept)
    std::string header; // (replay_file.h's magic and the board's state's)
    bool fights = false; // (what is in play is a fight's round, not the player's game)

    ~PlayKeeper() {
        Flush();
    }

    bool Recording() const {
        return m_recording;
    }
    bool Online() const {
        return m_online;
    }
    // A play has begun, or goes on with none kept: the board as it is after a frame is wanted (Begin)
    bool Wants() const {
        return m_wants;
    }
    // The board's frame the state was taken at, and how many are kept since: the next frame's number is both and one
    uint64_t Next() const {
        return m_start + m_body.frames.size() + 1;
    }
    const std::vector<int> &Values() const {
        return m_values;
    }
    uint64_t Start() const {
        return m_start;
    }

    // `values`: every feature's then; `text`: those that change the game, as the file has them
    void Begin(uint64_t frame, const std::vector<uint8_t> &state, std::string text, std::vector<int> values, std::vector<uint8_t> table, bool online) {
        const size_t room = m_body.frames.capacity();
        m_body.frames.clear();
        m_body.parts.clear();
        m_body.rounds.assign(1, 0);
        m_body.fought = fights;
        m_body.frames.reserve(std::max<size_t>(room, 60 * 60 * 20)); // (no copying as it grows)
        m_body.parts.reserve(m_body.frames.capacity());
        m_body.state.assign(state.begin(), state.end());
        m_body.features = std::move(text);
        m_body.table = std::move(table);
        m_values = std::move(values);
        m_start = frame;
        m_when = static_cast<int64_t>(std::time(nullptr));
        m_played = m_last = m_changes = 0;
        m_was = true;
        m_wants = false;
        m_online = online;
        m_recording = true;
    }

    // After a frame of the game's own (`frame`: the board's number after it), with the controls it was given and the
    // hash of its part of RAM (0: none); `playing`: a round is fought, or the player's game is on. True: a file was made
    bool Frame(uint64_t frame, const uint32_t held[3], uint64_t part, bool playing) {
        if (!m_recording) {
            m_hold = m_hold && playing;
            m_wants = playing && !m_hold;
            m_was = playing;
            return false;
        }
        if (frame <= m_start) {
            Drop(); // (taken back before its start: from here on again)
            m_wants = playing;
            return false;
        }
        const size_t at = static_cast<size_t>(frame - m_start - 1);
        if (at > m_body.frames.size()) {
            return End(); // (frames not seen: what it had)
        }
        if (at < m_body.frames.size()) {
            m_body.frames.resize(at); // (taken back: what came after is no longer what led here)
            m_body.parts.resize(at);
            m_last = std::min(m_last, at);
            m_played = std::min(m_played, at);
            while (!m_body.rounds.empty() && m_body.rounds.back() >= std::max<size_t>(at, 1)) {
                m_body.rounds.pop_back();
            }
        }
        const ReplayFrame now{{held[0], held[1], held[2]}};
        m_changes += at > 0 && !(m_body.frames.back() == now);
        m_body.frames.push_back(now);
        m_body.parts.push_back(part);
        if (playing) {
            if (!m_was && m_changes < kLeastChanges) {
                // (what came before was the attract show's, nobody playing: kept from here)
                Drop();
                m_wants = m_was = true;
                return false;
            }
            if (!m_was) {
                m_body.rounds.push_back(static_cast<uint32_t>(at));
            }
            m_last = at + 1;
            m_played++;
        }
        m_was = playing;
        if (at + 1 - m_last > kQuiet || at + 1 >= kLongest) {
            return End();
        }
        return false;
    }
    // The last frame run again with other controls (Early frame's)
    void Amend(uint64_t frame, const uint32_t held[3], uint64_t part) {
        if (m_recording && !m_body.frames.empty() && frame + 1 == Next()) {
            m_body.frames.back() = {{held[0], held[1], held[2]}};
            m_body.parts.back() = part;
        }
    }
    void Drop() {
        m_recording = m_wants = false;
    }
    // The play ends here: kept, if it was one. True: a file is being made
    bool End() {
        const bool was = m_recording;
        Drop();
        if (!was || folder.empty() || m_played < kLeast || m_changes < kLeastChanges) {
            return false;
        }
        const size_t frames = std::min(m_body.frames.size(), m_last + kTail);
        m_body.frames.resize(frames);
        m_body.parts.resize(frames);
        std::erase_if(m_body.rounds, [frames](uint32_t at) { return at >= frames; });
        char stamp[32] = "";
        const std::time_t when = static_cast<std::time_t>(m_when);
        if (const std::tm *local = std::localtime(&when)) {
            std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", local);
        }
        std::string name = std::string(stamp) + (m_online ? kOnline : "");
        if (name == m_lastName) {
            name += "-" + std::to_string(++m_same);
        } else {
            m_lastName = name;
            m_same = 1;
        }
        // (its time is when it began, as its name)
        m_writing.erase(std::remove_if(m_writing.begin(), m_writing.end(),
                                       [](std::future<void> &one) { return one.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }),
                        m_writing.end());
        m_writing.push_back(std::async(std::launch::async, [body = std::move(m_body), path = folder + name + ".bin", header = header, when = m_when,
                                                            where = folder]() mutable {
            const bool wrote = WriteReplay(path, header, body, when, 6);
            port::LogLine(stderr, "replay: %zu frames %s %s\n", body.frames.size(), wrote ? "kept in" : "NOT kept in", path.c_str());
            LetOldestGo(where);
        }));
        m_body = {};
        return true;
    }
    // ... by a jump (a state loaded, the practice point): the next is kept from the next play's start, not from the middle of
    // one, or practising would fill the folder
    bool Jumped() {
        m_hold = true;
        return End();
    }
    // Until every file given is written
    void Flush() {
        for (std::future<void> &one : m_writing) {
            one.wait();
        }
        m_writing.clear();
    }

    struct Entry {
        std::string path, name;
        uint64_t bytes = 0;
        bool online = false;
    };
    // The kept plays, the newest first: only files named as End names them, so one the player put there stays
    static std::vector<Entry> List(const std::string &folder) {
        std::vector<Entry> list;
        std::error_code error;
        if (folder.empty()) {
            return list;
        }
        for (std::filesystem::directory_iterator it(mare::PathOfUtf8(folder), error), end; !error && it != end; it.increment(error)) {
            const auto text = it->path().filename().u8string();
            const std::string name(text.begin(), text.end());
            if (name.size() < 19 || name[8] != '-' || name.compare(name.size() - 4, 4, ".bin") != 0 ||
                name.substr(0, 8).find_first_not_of("0123456789") != std::string::npos ||
                name.substr(9, 6).find_first_not_of("0123456789") != std::string::npos) {
                continue;
            }
            std::error_code none;
            const uint64_t bytes = it->file_size(none);
            list.push_back({folder + name, name, none ? 0 : bytes, name.find(kOnline) != std::string::npos});
        }
        std::sort(list.begin(), list.end(), [](const Entry &a, const Entry &b) { return a.name > b.name; });
        return list;
    }
    // Past kMost of them or kMostBytes, the oldest go; the newest always stays. One the player keeps, or named, is neither
    // counted nor deleted
    static void LetOldestGo(const std::string &folder) {
        size_t count = 0;
        uint64_t together = 0;
        for (const Entry &one : List(folder)) {
            if (!KeptName(one.name.substr(0, one.name.size() - 4))) {
                continue;
            }
            together += one.bytes;
            if (count++ && (count > kMost || together > kMostBytes)) {
                std::error_code error;
                std::filesystem::remove(mare::PathOfUtf8(one.path), error);
            }
        }
    }
    static constexpr const char *kOnline = "-online";

private:
    bool m_hold = false, m_recording = false, m_wants = false, m_was = false, m_online = false;
    uint64_t m_start = 0;
    int64_t m_when = 0;
    size_t m_played = 0, m_last = 0, m_changes = 0; // (frames in play, the last of them, the controls' changes)
    ReplayBody m_body;
    std::vector<int> m_values;
    std::string m_lastName;
    int m_same = 1;
    std::vector<std::future<void>> m_writing;
};

} // namespace port
