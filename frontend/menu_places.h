// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Which page of the in-game menu a feature's row is on, for both programs (frontend/main.cpp, naomi/port/main.cpp), where
// that is not its category: Display keeps what most players change, a shader's rows are on Shaders and the rest on
// Advanced, both under it; the SOCD cleaner is on Controls. Only the menu's places: a feature's category stays what the
// settings, online play, recordings and the launcher go by.
#pragma once

#include "menu_layout.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace port {

inline constexpr const char *kShadersPageName = "Shaders";
inline constexpr const char *kAdvancedPageName = "Advanced";

inline std::string MenuPlace(const std::string &name, const std::string &category) {
    static constexpr const char *kDisplay[] = {"resolution", "internal_resolution", "widescreen", "aspect", "scaling", "screen", "fps_counter"};
    static constexpr const char *kShaders[] = {"shader", "scanline_direction"};
    const auto in = [&name](const auto &list) { return std::any_of(std::begin(list), std::end(list), [&name](const char *one) { return name == one; }); };
    if (name == "socd") {
        return "Controls";
    }
    if (category != "Display" || in(kDisplay)) {
        return category;
    }
    return in(kShaders) ? kShadersPageName : kAdvancedPageName;
}

// After layout::Tabbed and the Controls tab: the tabs as Game, Display, Controls, Training, then the rest as they were; Input
// latency and Slowdown first on Game, Shaders after Scaling on Display, Mute on Sound
inline void ArrangeMenu(recomp::MenuConfig &config, const char *inputLatencyPage) {
    using namespace recomp::layout;
    const auto page = [&config](const char *name) -> recomp::MenuPage & {
        Place(config, name, "");
        return *std::find_if(config.pages.begin(), config.pages.end(), [name](const recomp::MenuPage &one) { return one.name == name; });
    };
    std::erase(page(kGame).rows, recomp::MenuRow::Mute);
    page(kGame).order = {inputLatencyPage, "Slowdown"};
    page(kSound).rows = {recomp::MenuRow::Mute};
    page(kDisplay).order = {"Resolution", "Internal resolution", "Widescreen", "Aspect", "Scaling", kShadersPageName};
    const std::vector<std::string> first = {kTabGame, kTabDisplay, "Controls", kTabTraining};
    const auto place = [&first](const recomp::MenuTab &tab) { return std::find(first.begin(), first.end(), tab.name) - first.begin(); };
    std::stable_sort(config.tabs.begin(), config.tabs.end(), [&place](const recomp::MenuTab &a, const recomp::MenuTab &b) { return place(a) < place(b); });
}

} // namespace port
