// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The launcher's live picture of a game (--preview, recomp-common/preview_frames.h): the board run from its power on through
// its attract show with nothing pressed, each other frame sent down the standard output. There is no window, sound device or
// gamepad here, and port/main.cpp calls it before any of them is opened, with no settings file and no saves folder: nothing
// of the player's is read, and nothing is written. It ends when the launcher stops reading.
// --preview-video: the same as fast as the machine goes, for the launcher's Videos for Big Picture.
//
// Started as "--preview --list-features" by the launcher: a program from before this one knows only the second, and ends
// there, where it would have opened its window and played.
#pragma once

#include "../recomp-common/preview_frames.h"
#include "../runtime/game.h"
#include "../runtime/session.h"
#include "turn.h"

#include "first_picture.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace naomicomp {

inline int RunPreview(Naomi &naomi, std::vector<int> features, int turn, std::chrono::nanoseconds frameTime, bool fast,
                      recomp::preview::Writer &out) {
    // (as Attract mode has them: free play and the training aids off; and the picture as the board's, 4:3)
    for (size_t i = 0; i < features.size() && i < AllFeatures().size(); i++) {
        const recomp::FeatureInfo &f = AllFeatures()[i];
        if (f.category == session::kPage || f.category == session::kDummyPage || f.category == session::kBoxPage || f.name == "free_play" ||
            f.name == "widescreen") {
            features[i] = 0;
        }
    }
    // (the board starts in the game's own code, machine/boot.cpp: what it does before its first picture is run as
    // fast as the machine goes, and not sent. A line of text on black, "Now loading", is none yet: 98 % of it is one colour.
    // Shown all the same after so many frames)
    constexpr uint64_t kBlankMost = 1200;
    bool blank = true;
    auto next = std::chrono::steady_clock::now();
    for (uint64_t frame = 0;; frame++) {
        const bool sent = (frame & 1) == 0;
        naomi.readPicture = sent;
        if (ThisGame().attractFrame) {
            ThisGame().attractFrame(naomi);
        }
        SetFrame(naomi, features);
        naomi.RunFrame();
        if (ThisGame().afterFrame) {
            ThisGame().afterFrame(naomi, features);
        }
        naomi.aica.audio.clear();
        const std::vector<uint32_t> &made = naomi.picture;
        if (blank && sent && !made.empty()) {
            blank = !IsPicture(made);
        }
        if (blank && frame < kBlankMost) {
            next = std::chrono::steady_clock::now();
            continue;
        }
        if (sent && !made.empty() && naomi.pictureWidth > 0 && naomi.pictureHeight > 0) {
            int width = naomi.pictureWidth, height = naomi.pictureHeight;
            const std::vector<uint32_t> picture = port::Turned(made.data(), width, height, turn);
            if (!out.Write(picture.data(), static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
                break; // (the launcher has done with it)
            }
        }
        if (fast) {
            continue;
        }
        next += frameTime;
        if (const auto now = std::chrono::steady_clock::now(); next > now) {
            std::this_thread::sleep_until(next);
        } else if (now - next > frameTime * 4) {
            next = now;
        }
    }
    return 0;
}

} // namespace naomicomp
