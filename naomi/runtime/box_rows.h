// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The shooters' Hit boxes page: Show hit boxes ("hit_boxes", its choices the game's), then a row for each kind of box the
// game draws, with its color or hidden ("hit_box_<kind>"). The names, the words and the colors are the other boards'
// (MARE's runtime/hit_boxes.h, box_colors.h); the fighters' page is dummy.h's. A row's first choice is the color the game has
// always drawn that kind in, to the shade, so a settings file that says nothing changes nothing.
#pragma once

#include "../../runtime/box_colors.h"
#include "dummy.h"
#include "game.h"
#include "session.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace naomicomp::boxes {

struct Kind {
    const char *name, *title, *words;
    int color; // (its own: a place in mare::hitboxes::Palette; kAsDrawn: the game gives each box its own, called `ownName`)
    uint8_t r = 0, g = 0, b = 0; // (its own shade of it)
    const char *ownName = "";
};
constexpr int kAsDrawn = -1, kYellow = 0, kRed = 1, kOrange = 3, kGreen = 4, kBlue = 6;

// The page's rows of colors. Added after a game's other features, whose places its Feature enum has: the switch
// (hit_boxes, on the same page) stays where it was among them
template <size_t N> void AddRows(std::vector<recomp::FeatureInfo> &features, const Kind (&kinds)[N]) {
    for (const Kind &kind : kinds) {
        features.push_back({kind.name, session::kBoxPage, kind.title, kind.words, 0, mare::hitboxes::Choices(kind.color, kind.ownName)});
    }
}

// Each kind's color as the rows have it now
template <size_t N> class Colors {
public:
    explicit Colors(const Kind (&kinds)[N])
        : m_kinds(kinds) {
        for (const Kind &kind : kinds) {
            m_rows.push_back(training::Row(kind.name));
        }
    }
    void Read(const std::vector<int> &values) {
        for (size_t n = 0; n < N; n++) {
            m_choice[n] = m_rows[n](values);
        }
    }
    // The box in the color of its kind (a place among the game's kinds): false where that is hidden
    bool Put(size_t kind, HudBox &box) const {
        const Kind &k = m_kinds[kind];
        if (mare::hitboxes::IsHidden(k.color, m_choice[kind])) {
            return false;
        }
        if (const int chosen = mare::hitboxes::Chosen(k.color, m_choice[kind]); chosen >= 0) {
            const uint32_t rgb = mare::hitboxes::Palette()[static_cast<size_t>(chosen)].rgb;
            box.r = static_cast<uint8_t>(rgb), box.g = static_cast<uint8_t>(rgb >> 8), box.b = static_cast<uint8_t>(rgb >> 16);
        } else if (k.color != kAsDrawn) {
            box.r = k.r, box.g = k.g, box.b = k.b;
        }
        return true;
    }

private:
    const Kind (&m_kinds)[N];
    std::vector<training::Row> m_rows;
    int m_choice[N] = {};
};

} // namespace naomicomp::boxes
