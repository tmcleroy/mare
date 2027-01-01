// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from sf3comp's runtime/soundtrack.cpp.
#include "soundtrack.h"

#include <cstdio>
#include <cstdlib>

namespace naomicomp {

void Soundtrack::Asked(int32_t song, uint64_t frame) {
    static const bool log = getenv("NAOMICOMP_SOUNDTRACK_LOG") != nullptr;
    if (log) {
        fprintf(stderr, "soundtrack: frame %llu %s %d%s\n", static_cast<unsigned long long>(frame), song < 0 ? "music stops" : "music",
                song < 0 ? state.board : song, song >= 0 && Replaced(static_cast<uint16_t>(song)) ? " (file)" : "");
    }
    state.board = song;
    if (song >= 0 && Replaced(static_cast<uint16_t>(song))) {
        state.song = song;
        state.serial++;
        state.frames = 0;
        state.startFrame = frame;
        state.level = state.target = kFull;
        state.step = 0;
    } else {
        state.song = -1;
    }
}

Soundtrack &TheSoundtrack() {
    static Soundtrack soundtrack;
    return soundtrack;
}

} // namespace naomicomp
