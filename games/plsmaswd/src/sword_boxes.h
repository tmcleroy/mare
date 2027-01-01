// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The hit boxes of Star Gladiator and Plasma Sword, whose hits are judged by the same routines (Plasma Sword's places in brackets here). A fighter
// is a box on each of ten joints (more with the weapon or the arms of some moves), each turned as its joint is (0x27593C). An attack is a line on
// one joint (0x27483C): the blade, a fist. It is tried where it is and at three places on the way there from the last step's, for which the game
// steps its fighter's place and the angles down to that joint back by quarters and poses them again (0x274D38): done here the same way, from what
// the last step had.
#pragma once

#include "../../../runtime/fight/training.h"
#include "../../../runtime/hit_boxes.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>

namespace mare::sword {

struct Places {
    uint32_t player1, playerSize;  // the players' records
    uint32_t swings, swingSize;    // their attacks'
    uint32_t bodyJoints;           // which joints the boxes are on, a byte each
    uint32_t camera;               // a matrix
    // In a player's record
    uint32_t strike;               // the attack's joint, and after it which of its lines
    uint32_t mirrored;             // not 0: its model is turned over, left for right
    uint32_t attacks;              // not 0: attacking
    uint32_t touched;              // what another's attack has done to it this step:
    bool (*Touched)(uint8_t);      // (whether that is a hit by a swing)
    uint32_t freeze;               // the frames a hit stops it for (0: the game has none)
    uint64_t stepFrames;           // the frames a step lasts
    bool armsShown;                // a move's own boxes, past the ten, count only while the arms they are on are there
};

namespace detail {
inline uint8_t Ram8(const Board &b, uint32_t at) {
    return b.Ram()[at];
}
inline int16_t Ram16(const Board &b, uint32_t at) {
    return static_cast<int16_t>(b.Ram()[at] | b.Ram()[at + 1] << 8);
}
inline uint32_t Ram32(const Board &b, uint32_t at) {
    uint32_t v;
    std::memcpy(&v, &b.Ram()[at], 4);
    return v;
}
constexpr uint32_t kRam = 0x3FFFFF;
struct V3 {
    float v[3] = {};
};
struct Turn { // (a matrix, by rows, and where its middle is)
    float m[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    V3 at;
    V3 operator()(const V3 &p) const {
        V3 out = at;
        for (int row = 0; row < 3; row++) {
            for (int i = 0; i < 3; i++) {
                out.v[row] += m[3 * row + i] * p.v[i];
            }
        }
        return out;
    }
    void By(const float (&o)[9]) {
        float now[9] = {};
        for (int i = 0; i < 27; i++) {
            now[i / 9 * 3 + i % 3] += m[i / 9 * 3 + i / 3 % 3] * o[i / 3 % 3 * 3 + i % 3];
        }
        std::copy(std::begin(now), std::end(now), m);
    }
    void Scale(const V3 &s) {
        for (int i = 0; i < 9; i++) {
            m[i] *= s.v[i % 3];
        }
    }
    void Angles(const V3 &a) { // (4096 to the circle: X, then Y, then Z)
        constexpr float kPart = 3.14159265f / 2048;
        const float sx = std::sin(a.v[0] * kPart), cx = std::cos(a.v[0] * kPart), sy = std::sin(a.v[1] * kPart), cy = std::cos(a.v[1] * kPart),
                    sz = std::sin(a.v[2] * kPart), cz = std::cos(a.v[2] * kPart);
        By({1, 0, 0, 0, cx, -sx, 0, sx, cx});
        By({cy, 0, sy, 0, 1, 0, -sy, 0, cy});
        By({cz, -sz, 0, sz, cz, 0, 0, 0, 1});
    }
};
inline uint32_t Link(const Board &b, uint32_t at) { // (a pointer kept there: 0, none)
    const uint32_t to = Ram32(b, at & kRam);
    return to >> 24 == 0x80 ? to & kRam : 0;
}
inline V3 Halves(const Board &b, uint32_t at) {
    return {{static_cast<float>(Ram16(b, at)), static_cast<float>(Ram16(b, at + 2)), static_cast<float>(Ram16(b, at + 4))}};
}
inline V3 Words(const Board &b, uint32_t at, float one) {
    V3 v;
    for (uint32_t i = 0; i < 3; i++) {
        v.v[i] = static_cast<float>(static_cast<int32_t>(Ram32(b, at + 4 * i))) / one;
    }
    return v;
}
inline Turn Placed(const Board &b, uint32_t at) { // (a matrix of the game's: nine 16 bits, and a place)
    Turn t;
    for (uint32_t i = 0; i < 9; i++) {
        t.m[i] = static_cast<float>(Ram16(b, at + 2 * i)) / 4096;
    }
    t.at = Words(b, at + 20, 1);
    return t;
}
constexpr uint32_t kJoints = 0xD4, kMatrix = 0xA0; // (a player's; a joint's matrix)
inline uint32_t At(const Places &p, int player) {
    return p.player1 + static_cast<uint32_t>(player) * p.playerSize;
}
inline uint32_t Swing(const Places &p, int player) {
    return p.swings + static_cast<uint32_t>(player) * p.swingSize;
}
inline uint32_t Joint(const Board &b, const Places &p, int n, uint32_t which) {
    return Link(b, At(p, n) + kJoints + 4 * which);
}
struct Pose { // (what an attack's line hangs from)
    uint8_t joint = 0xFF;
    int links = 0;
    V3 place, turned, angles[6], offsets[6];
};
struct Swept { // (a player's attack: its line at each place the last test tried it)
    struct Then {
        uint64_t frame = ~0ull;
        Pose pose;
        uint8_t swing = 0;
    } then[4]; // (by the board's frame)
    int lines = 0;
    V3 ends[4][2];
};

inline Pose PoseOf(const Board &b, const Places &p, int n) {
    const uint32_t at = At(p, n), swing = Swing(p, n);
    Pose pose;
    pose.joint = Ram8(b, at + p.strike) & 0x7F;
    pose.place = Words(b, at + 92, 65536);
    pose.turned = Halves(b, at + 72);
    const uint32_t chain = (Link(b, swing + 8) + 8u * pose.joint) & kRam;
    pose.links = std::min<int>(Ram8(b, chain), 6);
    for (int i = 0; i < pose.links; i++) {
        const uint32_t joint = Joint(b, p, n, Ram8(b, chain + 1 + static_cast<uint32_t>(i)));
        pose.angles[i] = Halves(b, joint + 224);
        pose.offsets[i] = Words(b, joint + 244, 65536);
    }
    return pose;
}
// The attack's joint `quarters` back from where it is now towards where it was
inline Turn Back(const Board &b, const Places &p, int n, const Pose &now, const Pose &was, int quarters) {
    const float part = static_cast<float>(quarters) / 4;
    const auto angles = [&](const V3 &to, const V3 &from) {
        V3 a = to;
        for (int i = 0; i < 3; i++) {
            const int apart = (static_cast<int>(from.v[i]) - static_cast<int>(to.v[i])) & 0xFFF;
            a.v[i] += static_cast<float>(apart >= 0x800 ? apart - 0x1000 : apart) * part;
        }
        return a;
    };
    const uint32_t at = At(p, n), chain = (Link(b, Swing(p, n) + 8) + 8u * now.joint) & kRam;
    const uint8_t end = now.links ? Ram8(b, chain + static_cast<uint32_t>(now.links)) : 0;
    const bool reaches = Ram32(b, at + 0x170) == 3 && (end == 20 || end == 21); // (an arm that stretches: its last link does)
    Turn t;
    for (int i = 0; i < 3; i++) {
        t.at.v[i] = now.place.v[i] + (was.place.v[i] - now.place.v[i]) * part;
    }
    t.Angles(angles(now.turned, was.turned));
    t.By({0, 0, -1, 0, 1, 0, 1, 0, 0});
    t.Scale(Words(b, at + 80, 4096));
    t.at = t(Words(b, at + 192, 65536));
    for (int i = 0; i < now.links; i++) {
        V3 offset = now.offsets[i];
        if (reaches && i == now.links - 1) {
            offset.v[1] += (was.offsets[i].v[1] - offset.v[1]) * part;
        }
        t.at = t(offset);
        t.Angles(angles(now.angles[i], was.angles[i]));
        if (!reaches) {
            t.Scale(Words(b, Joint(b, p, n, Ram8(b, chain + 1 + static_cast<uint32_t>(i))) + 232, 4096));
        }
    }
    return t;
}

// What some points of the world enclose, seen by the camera
inline void Show(const Turn &camera, std::vector<HitBox> &out, const V3 *points, int count, HitBox::Kind kind) {
    constexpr float kFar = 544, kMiddleX = 256, kMiddleY = 120;
    float seen[8][2];
    for (int i = 0; i < count; i++) {
        const V3 p = camera(points[i]);
        if (p.v[2] < 16) {
            return;
        }
        seen[i][0] = kMiddleX + p.v[0] * kFar / p.v[2];
        seen[i][1] = kMiddleY + p.v[1] * kFar / p.v[2];
    }
    out.push_back(hitboxes::Outline(seen, count, kind));
}

} // namespace detail

// The two fighters and their attacks
inline void HitBoxes(const Board &b, const Places &p, std::vector<HitBox> &out) {
    using namespace detail;
    const Turn camera = Placed(b, p.camera);
    // (what the last frames had: only for what is drawn; with none, a frame not run on from, an attack is its line alone)
    static Swept kept[2];
    for (int n = 0; n < 2; n++) {
        const uint32_t at = At(p, n), swing = Swing(p, n);
        const V3 mirror = {{Ram8(b, at + p.mirrored) ? -1.0f : 1.0f, 1, 1}};
        if (!Joint(b, p, n, 0) || !Link(b, swing + 4) || !Link(b, swing + 8) || !Link(b, swing + 0x5C)) {
            kept[n] = {};
            continue;
        }
        // Its body; in one state the shins are left out
        uint32_t parts = 10;
        if (const uint8_t more = Ram8(b, swing + 0x58); Ram8(b, at + p.attacks) && more <= 12) {
            const auto there = [&](uint32_t joint) {
                const uint32_t a = Joint(b, p, n, joint);
                return a && (Ram32(b, a + 232) | Ram32(b, a + 236) | Ram32(b, a + 240)) != 0;
            };
            parts = !p.armsShown || more < 11 ? more : there(20) && (more == 11 || there(21)) ? more : 10;
        }
        for (uint32_t i = 0; i < parts; i++) {
            const uint32_t joint = Joint(b, p, n, Ram8(b, p.bodyJoints + i)), box = (Link(b, swing + 0x5C) + 64 * i) & kRam;
            if (!joint || (Ram32(b, at + 0x21C) == 2 && (i == 7 || i == 9))) {
                continue;
            }
            Turn t = Placed(b, joint + kMatrix);
            t.Scale(mirror);
            const V3 one = Halves(b, box), other = Halves(b, box + 8);
            V3 corners[8];
            for (int c = 0; c < 8; c++) {
                corners[c] = t({{(c & 1 ? other : one).v[0], (c & 2 ? other : one).v[1], (c & 4 ? other : one).v[2]}});
            }
            Show(camera, out, corners, 8, HitBox::Hurt);
        }
        // Its attack. One that hits is over at once: it stays while that hit holds the two still
        Swept &s = kept[n];
        Swept::Then &now = s.then[b.frame % 4];
        if (now.frame != b.frame) {
            const Swept::Then &before = s.then[(b.frame - p.stepFrames) % 4];
            const bool follows = before.frame + p.stepFrames == b.frame;
            const Swept::Then was = follows ? before : Swept::Then{};
            now = {b.frame, PoseOf(b, p, n), Ram8(b, swing)};
            const bool lands = p.Touched(Ram8(b, At(p, 1 - n) + p.touched)), frozen = p.freeze && Ram8(b, at + p.freeze) != 0;
            if ((now.swing == 2 && !frozen) || (lands && was.swing)) {
                // (the first time it can hit, only where it is)
                s.lines = was.swing == 2 && was.pose.joint == now.pose.joint && was.pose.links == now.pose.links ? 4 : 1;
                const uint32_t line = (Link(b, swing + 4) + 16u * Ram8(b, at + p.strike + 1)) & kRam;
                const uint32_t joint = Joint(b, p, n, now.pose.joint);
                for (int i = 0; i < s.lines; i++) {
                    Turn t = i || !joint ? Back(b, p, n, now.pose, was.pose, i) : Placed(b, joint + kMatrix);
                    t.Scale(mirror);
                    s.ends[i][0] = t(Halves(b, line));
                    s.ends[i][1] = t(Halves(b, line + 8));
                }
            } else if (!frozen || !follows) {
                s.lines = 0;
            }
        }
        if (s.lines == 1) {
            Show(camera, out, s.ends[0], 2, HitBox::Strike);
        }
        for (int i = 0; i + 1 < s.lines; i++) {
            const V3 between[4] = {s.ends[i][0], s.ends[i][1], s.ends[i + 1][0], s.ends[i + 1][1]};
            Show(camera, out, between, 4, HitBox::Strike);
        }
    }
}

} // namespace mare::sword
