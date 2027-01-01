// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// The Hit boxes page (a page of its own under Training mode, in the in-game menu and the launcher): the boxes drawn at all
// ("hit_boxes"), and for each kind of box the game gives (HitBox::Kind) its colour, or hidden ("hit_box_<kind>"). A
// kind's first choice is its own colour, so a settings file that says nothing draws each kind as it always was.
#pragma once

#include "../recomp-common/settings.h"
#include "box_colors.h"
#include "game.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace mare::hitboxes {

constexpr const char *kPage = "Hit boxes";

// What `count` points of the picture (16 at most) enclose, for boxes that lie any way round: a limb's box seen by the camera, the sweep of a
// blade between two of its lines
inline HitBox Outline(const float (*points)[2], int count, HitBox::Kind kind) {
    struct Point {
        float x, y;
    } p[16], hull[33];
    count = std::min(count, 16);
    for (int i = 0; i < count; i++) {
        p[i] = {points[i][0], points[i][1]};
    }
    std::sort(p, p + count, [](const Point &a, const Point &b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    int n = 0;
    const auto side = [&](int first, const Point &q) {
        while (n >= first + 2 && (hull[n - 1].x - hull[n - 2].x) * (q.y - hull[n - 2].y) <= (hull[n - 1].y - hull[n - 2].y) * (q.x - hull[n - 2].x)) {
            n--;
        }
        hull[n++] = q;
    };
    for (int i = 0; i < count; i++) {
        side(0, p[i]);
    }
    if (count > 1) {
        n--; // (each side's last is the other's first)
        const int first = n;
        for (int i = count - 1; i >= 0; i--) {
            side(first, p[i]);
        }
        n--;
    }
    HitBox box{};
    box.kind = kind;
    box.corners = std::min(n, 16);
    box.x0 = box.x1 = hull[0].x;
    box.y0 = box.y1 = hull[0].y;
    for (int i = 0; i < box.corners; i++) {
        box.corner[i][0] = hull[i].x;
        box.corner[i][1] = hull[i].y;
        box.x0 = std::min(box.x0, hull[i].x);
        box.x1 = std::max(box.x1, hull[i].x);
        box.y0 = std::min(box.y0, hull[i].y);
        box.y1 = std::max(box.y1, hull[i].y);
    }
    return box;
}

struct KindInfo {
    const char *name, *title, *description;
    int colour; // (its own: a place in Palette)
};
inline const KindInfo &Kind(HitBox::Kind kind) {
    static const KindInfo kinds[HitBox::kKinds] = {
        {"hit_box_ship", "Player", "The ship's true hit box: what a bullet's point or an enemy's body must touch.", 0},
        {"hit_box_bullet", "Enemy bullets", "What each bullet hits with, as the game has it: a point, a box or a circle.", 1},
        {"hit_box_body", "Enemies", "The bodies of the enemies that hit the ship when they touch it.", 2},
        {"hit_box_shot", "Player shots", "The player's shots, as the game tests them against the enemies' boxes.", 5},
        {"hit_box_ground", "Ground enemies",
         "Enemies on the ground: the shots hurt them, but they never touch the ship.",
         4},
        {"hit_box_hidden", "Hidden items",
         "Where each thing the game hides is (a secret bonus), before it is found: faint lines across the picture "
         "meeting there.",
         3},
        {"hit_box_hurt", "Fighters", "Where each fighter can be hit. None are shown while nothing can hit them.", 4},
        {"hit_box_strike", "Attacks", "What an attack hits with, for as long as it can hit: a fist, a foot, a projectile.", 1},
    };
    return kinds[kind];
}

// A kind's choices: its own colour, the others, and Hidden (the last)
inline std::vector<std::string> Choices(HitBox::Kind kind) {
    return Choices(Kind(kind).colour);
}

// The features of the page for a game whose boxes are of the kinds `kinds` (bits 1 << HitBox::Kind), the master switch
// first
inline std::vector<recomp::FeatureInfo> Features(unsigned kinds) {
    std::vector<recomp::FeatureInfo> features;
    features.push_back({"hit_boxes", kPage, "Show hit boxes",
                        "Shows the game's hit boxes. Each kind has its color below.",
                        0, {}});
    for (int k = 0; k < HitBox::kKinds; k++) {
        if (kinds & (1u << k)) {
            const KindInfo &info = Kind(static_cast<HitBox::Kind>(k));
            features.push_back({info.name, kPage, info.title, info.description, 0, Choices(static_cast<HitBox::Kind>(k))});
        }
    }
    return features;
}

// How a box of `kind` is drawn, given its feature's value (choice): false if hidden. fill and edge as port::Hud::Mark
// takes them (red in the low byte, alpha in the high)
inline bool Style(HitBox::Kind kind, int choice, uint32_t &fill, uint32_t &edge) {
    const int own = Kind(kind).colour;
    if (IsHidden(own, choice)) {
        return false;
    }
    const int chosen = Chosen(own, choice);
    const uint32_t rgb = Palette()[static_cast<size_t>(chosen < 0 ? own : chosen)].rgb;
    switch (kind) {
    case HitBox::Ship: fill = 0xC0000000u | rgb, edge = 0xFF000000u; break;     // (solid, a black edge)
    case HitBox::Bullet: fill = 0xFF000000u | rgb, edge = 0xFFFFFFFFu; break;   // (solid, a white edge)
    case HitBox::Shot: fill = 0x60000000u | rgb, edge = 0xD0000000u | rgb; break;
    case HitBox::Hidden: fill = 0x60000000u | rgb, edge = 0x90000000u | rgb; break; // (faint: lines across the picture)
    case HitBox::Hurt: fill = 0x28000000u | rgb, edge = 0xE0000000u | rgb; break; // (faint: many lie over each other)
    default: fill = 0x50000000u | rgb, edge = 0xE0000000u | rgb; break;           // (the bodies: see-through)
    }
    return true;
}

} // namespace mare::hitboxes
