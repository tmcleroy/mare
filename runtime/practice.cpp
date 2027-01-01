// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "practice.h"

#include "hit_boxes.h"

#include <cstdio>
#include <cstdlib>

namespace mare::practice {

namespace {
    Description g_description;
    size_t g_first = 0; // (the tools' first place among the game's features)
    // "Begin at the stage": the board made anew is being run, unseen, through a coin and Start to the first moment of play
    bool g_begin = false;
    uint32_t g_beginFrames = 0;
    constexpr uint32_t kGivesUp = 12000, kStartUp = 300;

    void BeforeFrame(Board &board, const std::vector<int> &values) {
        if (board.frame < kStartUp) {
            return; // (the start-up has the RAM, and tests it)
        }
        const bool playing = g_description.playing(board);
        for (size_t i = 0; i < g_description.tools.size(); i++) {
            const Tool &tool = g_description.tools[i];
            const int value = values[g_first + i];
            if (tool.always || (value && playing)) {
                tool.apply(board, value);
            }
        }
    }

    int Unseen(Board &board, const std::vector<int> &) {
        if (!g_begin) {
            return -1;
        }
        const bool there = board.frame >= kStartUp && g_description.playing(board);
        if (there || ++g_beginFrames > kGivesUp) {
            if (getenv("MARE_TRACE_MODES")) {
                fprintf(stderr, "begin now: %s at frame %llu\n", there ? "in play" : "given up", static_cast<unsigned long long>(board.frame));
            }
            g_begin = false;
            return -1;
        }
        if (board.frame < kStartUp) {
            return 0;
        }
        // (a coin every ten seconds until one is taken; Start and the first button, through whatever is to be chosen)
        const uint64_t phase = board.frame % 60, coin = board.frame % 600;
        return coin < 6 ? kUnseenCoin : phase >= 20 && phase < 26 ? kUnseenStart : phase >= 40 && phase < 46 ? static_cast<int>(kInButton1) : 0;
    }
} // namespace

void Change(Board &b, const Patch *patches, int count, bool on) {
    for (int i = 0; i < count; i++) {
        const uint32_t now = Get(b, patches[i].at, 4);
        if (now != patches[i].was && ((now ^ patches[i].is) & patches[i].same)) {
            return;
        }
    }
    for (int i = 0; i < count; i++) {
        const uint32_t to = on ? patches[i].is : patches[i].was;
        if (Get(b, patches[i].at, 4) != to) {
            Put(b, patches[i].at, to, 4);
        }
    }
}

void AddPractice(Game &game, const Description &description) {
    g_description = description;
    g_first = game.features.size();
    for (const Tool &tool : g_description.tools) {
        game.features.push_back({tool.name, kTrainingPage, tool.title, tool.words, 0, tool.choices});
    }
    if (g_description.hitBoxes) {
        const std::vector<recomp::FeatureInfo> boxes = hitboxes::Features(g_description.hitKinds);
        game.features.insert(game.features.end(), boxes.begin(), boxes.end());
        game.pictureLag = g_description.pictureLag;
        game.hitBoxes = [](const Board &board, std::vector<HitBox> &out) {
            if (board.frame >= kStartUp && g_description.playing(board)) {
                g_description.hitBoxes(board, out);
            }
        };
    }
    game.beforeFrame = BeforeFrame;
    if (!g_description.tools.empty() && g_description.tools.front().name == "start_stage") {
        game.unseen = Unseen;
        game.beginNow = [] {
            g_begin = true;
            g_beginFrames = 0;
        };
    }
    game.playing = [](Board &board) { return g_description.playing(board); };
}

} // namespace mare::practice
