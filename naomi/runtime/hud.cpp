// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The lines over the picture (game.h)
#include "game.h"
#include "../recomp-common/i18n.h"

#include <chrono>
#include <string>

namespace naomicomp {

namespace {
    std::vector<HudLine> g_hud, g_program;
    std::vector<HudBox> g_boxes, g_meter;
    std::string g_notice, g_status, g_banner;
    std::chrono::steady_clock::time_point g_noticeUntil;
    bool g_captureHidden = false;
}

void SetStatus(const std::string &text) {
    g_status = recomp::i18n::Tr(text);
}

void SetCaptureHidden(bool hidden) {
    g_captureHidden = hidden;
}

void SetMeterBoxes(std::vector<HudBox> boxes) {
    g_meter = std::move(boxes);
}

const std::vector<HudBox> &MeterBoxes() {
    return g_meter;
}

void SetBoxes(std::vector<HudBox> boxes) {
    g_boxes = std::move(boxes);
}

const std::vector<HudBox> &Boxes() {
    return g_boxes;
}

void SetHud(std::vector<HudLine> lines) {
    g_hud = std::move(lines);
}

void SetProgramHud(std::vector<HudLine> lines) {
    g_program = std::move(lines);
}

void SetNotice(const std::string &text, int seconds) {
    g_notice = recomp::i18n::Tr(text); // (in the player's language, where its table has it)
    g_noticeUntil = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
}

void SetBanner(const std::string &text) {
    g_banner = text;
}

const std::vector<HudLine> &Hud() {
    const bool notice = !g_captureHidden && !g_notice.empty() && std::chrono::steady_clock::now() <= g_noticeUntil;
    const bool status = !g_captureHidden && !g_status.empty();
    if (!g_banner.empty()) {
        // (alone: the picture under it stands still)
        static std::vector<HudLine> banner;
        banner = {{0.5f, 0.44f, 0, g_banner}};
        banner[0].size = 3;
        return banner;
    }
    if (!notice && !status && g_program.empty()) {
        return g_hud;
    }
    static std::vector<HudLine> both;
    both = g_hud;
    both.insert(both.end(), g_program.begin(), g_program.end());
    if (notice) {
        both.push_back({0.5f, 0.89f, 0, g_notice});
    }
    if (status) {
        both.push_back({0.005f, 0.005f, -1, g_status, 255, 96, 96, true});
    }
    return both;
}

} // namespace naomicomp
