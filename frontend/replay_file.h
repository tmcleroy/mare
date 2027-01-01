// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
//
// A replay file's start (frontend/main.cpp, Capture > Replays: replayWrite), as the launcher's Tools tab and the game's
// Replay slot list read it. Format 4: the header, when it was written, its frames and its body's size, then the body
// compressed. Format 2 (0.9.0-beta.1): the header, then the kept features, the board's state when recording began
// and one entry a frame of the controls, uncompressed; read without the state (75 MB on a CV1000), which is passed over.
#pragma once

#include "../runtime/read_file.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace port {

inline constexpr const char *kReplayMagic = "spelunkomp replay 4 ";   // (then the game's board state header)
inline constexpr const char *kReplayMagicV2 = "spelunkomp replay 2 "; // (0.9.0-beta.1's, still played)

// A state's or a replay's header, whichever name the program had when it wrote it (the project's first one, until 2026-12-27)
inline constexpr const char *kReplayRounds = "rnds"; // (the last four bytes of a fight's, after how many rounds)

inline std::string TodaysHeader(std::string header) {
    const size_t at = header.find("ma" "mr ");
    return at == std::string::npos ? header : header.replace(at, 5, "mare ");
}

struct ReplayFileHead {
    int version = 0;         // (4, or 2: 0.9.0-beta.1's)
    std::string stateHeader; // (the board state's: "spelunkomp state 6 mushisam" and the like)
    int64_t when = 0;        // (time_t it was written; 0 in format 2, where only the file's own time says)
    uint64_t frames = 0;     // (the board's frames it plays)
    double seconds = 0;      // (as long, at its board's rate)
    uint32_t rounds = 0;     // (a fight's; 0: no fight's, or a file from before they were counted)
};

// false: not a replay of this program's kind (or cut short)
inline bool ReadReplayFileHead(const std::string &path, ReplayFileHead &head) {
    head = {};
    FILE *f = mare::OpenFile(path, "rb");
    if (!f) {
        return false;
    }
    auto count = [&](uint64_t &n) { return fread(&n, sizeof n, 1, f) == 1; };
    auto skip = [&](uint64_t n) { return n < (1ull << 40) && fseek(f, static_cast<long>(n), SEEK_CUR) == 0; };
    bool ok = false;
    uint64_t length = 0, text = 0, state = 0;
    std::string header, magic;
    if (count(length) && length < 256) {
        header.resize(static_cast<size_t>(length));
        if (fread(header.data(), 1, header.size(), f) == header.size()) {
            if (header.rfind(kReplayMagic, 0) == 0) {
                magic = kReplayMagic;
                head.version = 4;
                ok = fread(&head.when, sizeof head.when, 1, f) == 1 && count(head.frames);
            } else if (header.rfind(kReplayMagicV2, 0) == 0) {
                magic = kReplayMagicV2;
                head.version = 2;
                ok = count(text) && skip(text) && count(state) && skip(state) && count(head.frames);
            }
        }
    }
    if (ok && head.version == 4) {
        uint32_t rounds = 0;
        char mark[4] = {};
        if (fseek(f, -8, SEEK_END) == 0 && fread(&rounds, sizeof rounds, 1, f) == 1 && fread(mark, 1, 4, f) == 4 && std::string(mark, 4) == kReplayRounds && rounds < 1000) {
            head.rounds = rounds;
        }
    }
    fclose(f);
    if (!ok) {
        return false;
    }
    head.stateHeader = TodaysHeader(header.substr(magic.size()));
    // (each board's frame: frontend/hw_cv1000.h, hw_cave68k.h, hw_pgm.h kFrameTime)
    const double frame = head.stateHeader.rfind("spelunkomp 68k state", 0) == 0   ? 0.017408
                         : head.stateHeader.rfind("spelunkomp pgm state", 0) == 0 ? 0.016896
                                                                                  : 0.016661563;
    head.seconds = static_cast<double>(head.frames) * frame;
    return true;
}

} // namespace port
