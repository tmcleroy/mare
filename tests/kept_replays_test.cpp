// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Save all replays' files, made up: the 31st lets the oldest go, one the player keeps is neither counted nor deleted, and
// it is still read whole (frontend/kept_name.h, play_keeper.h, replay_file.h).
#include "../frontend/play_keeper.h"

#include <cstdio>

namespace fs = std::filesystem;
static int failed = 0;
static void Check(bool good, const char *what) {
    printf("  %s   %s\n", good ? "ok" : "FAILED", what);
    failed += !good;
}
static std::string Name(int minute) {
    char text[32];
    snprintf(text, sizeof text, "20261228-05%02d00", minute);
    return text;
}
static void Make(const std::string &folder, const std::string &name, size_t frames = 700, bool fought = true) {
    port::ReplayBody body;
    body.state.assign(5000, 7);
    body.frames.assign(frames, {{1, 2, 3}});
    body.parts.assign(frames, 9);
    body.rounds = {0, 300};
    body.fought = fought;
    if (!port::WriteReplay(folder + name + ".bin", std::string(port::kReplayMagic) + "mare zn state 1 made-up", body, 1798456564, 1)) {
        Check(false, "a file written");
    }
}

int main(int argc, char **argv) {
    const std::string folder = std::string(argc > 1 ? argv[1] : "kept_replays_work") + "/replays/";
    fs::remove_all(folder);
    const auto there = [&](const std::string &name) { return fs::exists(folder + name + ".bin"); };

    Check(port::KeptOther("20261228-053515") == "20261228-053515-kept" && port::KeptOther("20261228-053515-kept") == "20261228-053515", "kept, and back");
    Check(port::KeptOther("20261228-053515-online-2") == "20261228-053515-online-2-kept", "an online one, a second in its second");
    Check(port::KeptOther("my best").empty() && port::KeptOther("my best-kept").empty() && port::KeptOther("-kept").empty(), "a file the player named: no other name");
    Check(!port::KeptName("20261228-053515-kept"), "a kept one is not Save all replays' own");

    for (int n = 0; n < 30; n++) {
        Make(folder, Name(n));
    }
    port::PlayKeeper::LetOldestGo(folder);
    Check(there(Name(0)) && port::PlayKeeper::List(folder).size() == 30, "30: all there");
    fs::rename(folder + Name(0) + ".bin", folder + port::KeptOther(Name(0)) + ".bin");
    fs::rename(folder + Name(5) + ".bin", folder + port::KeptOther(Name(5)) + ".bin");
    Make(folder, "my best");
    Make(folder, Name(30));
    Make(folder, Name(31));
    port::PlayKeeper::LetOldestGo(folder);
    Check(there(Name(1)), "two kept and two more: 30 of its own, none gone");
    Make(folder, Name(32));
    port::PlayKeeper::LetOldestGo(folder);
    Check(!there(Name(1)) && there(Name(2)), "the 31st of its own: the oldest not kept is gone, and no other");
    Check(there(Name(0) + "-kept") && there(Name(5) + "-kept") && there("my best"), "the kept ones and the player's stay");
    for (int n = 33; n < 60; n++) {
        Make(folder, Name(n));
        port::PlayKeeper::LetOldestGo(folder);
    }
    Check(there(Name(0) + "-kept") && there(Name(5) + "-kept") && !there(Name(29)) && there(Name(30)), "... after 27 more too");

    port::ReplayFileHead head;
    Check(port::ReadReplayFileHead(folder + Name(0) + "-kept.bin", head) && head.frames == 700 && head.when == 1798456564 && head.rounds == 2, "a kept one is read: its length, time and rounds");
    Make(folder, "20261228-060000", 700, false);
    Check(port::ReadReplayFileHead(folder + "20261228-060000.bin", head) && head.rounds == 0 && head.frames == 700, "a game without rounds has none");
    // (one from before rounds were counted: the same file without its last eight bytes)
    fs::copy_file(folder + Name(40) + ".bin", folder + "old.bin");
    fs::resize_file(folder + "old.bin", fs::file_size(folder + "old.bin") - 8);
    head = {};
    Check(port::ReadReplayFileHead(folder + "old.bin", head) && head.rounds == 0 && head.frames == 700, "one from before is read, with none");
    printf(failed ? "kept replays: %d FAILED\n" : "kept replays: ok\n", failed);
    return failed != 0;
}
