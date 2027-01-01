// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Which recordings this build plays (port/replay_head.h): by the state's version and by how the games run, never by the program's
// version; files of every format so far read.
#include "../port/replay_head.h"

using namespace port;

static int failed = 0;
static void Check(bool good, const char *what) {
    printf("  %s   %s\n", good ? "ok" : "FAILED", what);
    failed += !good;
}

struct Bytes : std::vector<uint8_t> {
    void U32(uint32_t v) {
        for (int n = 0; n < 4; n++) {
            push_back(static_cast<uint8_t>(v >> (8 * n)));
        }
    }
    void Text(const std::string &text) {
        U32(static_cast<uint32_t>(text.size()));
        insert(end(), text.begin(), text.end());
    }
};

static bool Head(uint32_t format, const char *version, uint32_t state, uint32_t playsAs, ReplayHead &head, const char *game = "ikaruga") {
    Bytes file;
    file.insert(file.end(), kReplayMagic, kReplayMagic + 4);
    file.U32(format);
    file.Text(game);
    file.Text(version);
    file.U32(state);
    if (format >= 3) {
        file.U32(playsAs);
    }
    for (const uint32_t v : {1000u, 0u, 7200u, 6000u, 1u}) { // (when, in two; frames; fought; online)
        file.U32(v);
    }
    file.Text("vs Ann");
    file.U32(2);
    file.U32(0);
    file.U32(3000);
    file.U32(1);
    file.Text("free_play");
    file.U32(1);
    ReplayIn in(file);
    std::string error;
    return ReadReplayHead(in, head, error) && in.at == file.size() && head.frames == 7200 && head.online && head.label == "vs Ann" && head.rounds.size() == 2 &&
           head.features.size() == 1 && head.features[0].first == "free_play";
}

int main() {
    ReplayHead head;
    const uint32_t state = naomicomp::kStateVersion;
    const uint32_t first = PlaysAs("ikaruga"), second = PlaysAs("cspike");
    const auto plays = [&] { return !*WhyNotPlayed(head); };
    Check(Head(3, "0.1.0", state, first, head) && plays() && !*PlayedNote(head), "this format, another program's version: played");
    Check(Head(2, "0.0.1-dev", state, 0, head) && head.playsAs == 1 && plays(), "the format before: played");
    Check(Head(1, "0.0.1-dev", kOldestReplayState, 0, head) && plays(), "the first format, the oldest state: played");
    Check(Head(2, "0.0.1-dev", kOldestReplayState - 1, 0, head) && !plays(), "a state too old: not, and why");
    Check(Head(3, "9.0.0", state + 1, first, head) && !plays(), "a newer state: not, and why");
    Check(Head(3, "9.0.0", state, first + 1, head) && !plays(), "a newer way of running: not, and why");
    Check(Head(3, "0.1.0", state, first - 1, head) && plays() && *PlayedNote(head), "an older way of running: played, with a note");
    // (a game whose way of running changed, beside one whose didn't)
    Check(first == 1 && second == 2, "the number is a game's own");
    Check(Head(3, "0.1.0", state, 1, head, "cspike") && plays() && *PlayedNote(head), "a changed game, from before the change: played, with a note");
    Check(Head(2, "0.0.1-dev", state, 0, head, "cspike") && plays() && *PlayedNote(head), "a changed game, the format before: played, with a note");
    Check(Head(3, "0.1.0", state, 2, head, "cspike") && plays() && !*PlayedNote(head), "a changed game, from after it: played, no note");
    Check(Head(3, "9.0.0", state, 3, head, "cspike") && !plays(), "a changed game, a newer way of running: not, and why");
    Check(Head(3, "0.1.0", state, 1, head) && plays() && !*PlayedNote(head), "a game that didn't change: played, no note");
    Check(!Head(kReplayFormat + 1, "9.0.0", state, first, head), "a format not known: not read");
    failed ? printf("recordings' heads: %d FAILED\n", failed) : printf("recordings' heads: ok\n");
    return failed ? 1 : 0;
}
