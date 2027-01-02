// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// What the two-gun cabinets' games share (games/hotd2, games/lupinsho): the guns the I/O board gives the game, made from
// the mouse, a touch or a pad's sight, and the crosshairs drawn where they point.
#pragma once

#include "../machine/naomi.h"
#include "game.h"
#include "gun_aim.h"
#include "gun_sight.h"

#include <utility>
#include <vector>

namespace naomicomp::gun_cabinet {

// The cabinet's guns (as MAME's and Flycast's hotd2 and lupinsho have them): the I/O board's analog channels carry where each
// gun points, player 1's across in channel 0 and down in 1, player 2's in 2 and 3 (0 to 0xFFFF over the picture);
// the trigger is button 1, and button 2 is the gun's sensor seeing no screen: pulled off the screen, the gun reads
// (0, 0) with both, and the game reloads. Here a gun points where JvsInputs::aim says (the port's mouse, touch or
// sight, port/light_gun.h), and the Reload button is the trigger pulled off the screen
constexpr uint16_t kStart = 0x8000, kTrigger = 0x0200, kSensor = 0x0100;

// (`Place(player, down, at)`: what the channel reads for a place in the picture's pixels, across (`down` 0) or down (1).
// PictureWide, hotd2's, is the whole channel over the picture; a game that maps the channels by its gun adjustment
// gives its own)
struct PictureWide {
    uint16_t operator()(int, int down, int at) const {
        return static_cast<uint16_t>(at * 0xFFFF / (down ? 479 : 639));
    }
};
template <typename Place = PictureWide>
void Guns(JvsInputs &in, Place place = {}) {
    for (int p = 0; p < 2; p++) {
        // (online: the sight moved by the move the controls carry, runtime/gun_aim.h)
        if (in.player[p] & gun_aim::kMove) {
            gun_aim::Apply(in.player[p], in.aim[p][0], in.aim[p][1]);
            in.player[p] = static_cast<uint16_t>(in.player[p] & ~gun_aim::kBits);
        }
        // (the cabinet's gun has a trigger and Start only: the pad's other buttons and its directions, which move the
        // sight, never reach the game. An explore run with random sticks and buttons on them ended in the test menu)
        in.player[p] = static_cast<uint16_t>(in.player[p] & (kStart | kTrigger | kSensor));
        const int x = in.aim[p][0], y = in.aim[p][1];
        if (x == JvsInputs::kAimNoShot) { // (at the world past the board's picture, widescreen: no shot, no reload)
            in.player[p] = static_cast<uint16_t>(in.player[p] & ~(kTrigger | kSensor));
            in.analog[2 * p] = in.analog[2 * p + 1] = 0;
            continue;
        }
        const bool reload = (in.player[p] & kSensor) != 0;
        const bool away = reload || x < 0 || x > 639 || y < 0 || y > 479;
        uint16_t bits = static_cast<uint16_t>(in.player[p] & ~kSensor);
        if (reload) {
            bits |= kTrigger;
        }
        if (away && (bits & kTrigger)) {
            bits |= kSensor;
        }
        in.player[p] = bits;
        in.analog[2 * p] = away ? 0 : place(p, 0, x);
        in.analog[2 * p + 1] = away ? 0 : place(p, 1, y);
    }
}

// The crosshairs (Crosshair on the Game page): a cross where each player's gun points, player 1's red and player 2's blue
// as the game's own, drawn over the picture for three seconds after its player last aimed or fired (none while a gun
// points off the screen; player 2's while they play). Every part is a fraction of the picture's height, so it looks the
// same at any resolution: `size` is Crosshair size's choice
inline void Sights(Naomi &naomi, int style, int size, bool secondPlays) {
    static constexpr float kScale[4] = {1.75f, 2.5f, 3.5f, 1.0f}; // (Medium, Large, Extra large, Small)
    static GunSights sights;
    const JvsInputs &in = naomi.mie.inputs;
    const uint16_t fire = kTrigger | kSensor;
    sights.Frame(naomi.frame, in.aim, {(in.player[0] & fire) != 0, (in.player[1] & fire) != 0}, GunsByGyro());
    const float scale = kScale[size >= 0 && size < 4 ? size : 0];
    std::vector<HudBox> boxes;
    if (style) {
        static constexpr uint8_t kColour[2][3] = {{255, 64, 64}, {64, 160, 255}};
        for (int p = 0; p < 2; p++) {
            // (player 2's only while they play)
            if (!sights.Shown(p) || (p == 1 && !secondPlays)) {
                continue;
            }
            const float x = in.aim[p][0] / 640.0f, y = in.aim[p][1] / 480.0f;
            if (x < 0 || x >= 1 || y < 0 || y >= 1) {
                continue;
            }
            const float arm = scale * (style == 2 ? 0.012f : 0.022f), gap = scale * (style == 2 ? 0.0f : 0.006f), a = arm * 0.75f;
            // (a larger one's lines are thicker too, but not by as much; Small's as the other lines over the picture)
            const float thick = scale > 1 ? (0.5f + 0.5f * scale) / 320.0f : 0;
            const uint8_t *c = kColour[p];
            auto line = [&](float x0, float y0, float x1, float y1) {
                HudBox b;
                b.left = x0;
                b.top = y0;
                b.right = x1;
                b.bottom = y1;
                b.r = c[0];
                b.g = c[1];
                b.b = c[2];
                b.line = true;
                b.thick = thick;
                boxes.push_back(b);
            };
            // (the picture is 4:3, so a cross whose arms are as long across as down is a quarter narrower in x)
            line(x - a - gap * 0.75f, y, x - gap * 0.75f, y);
            line(x + gap * 0.75f, y, x + a + gap * 0.75f, y);
            line(x, y - arm - gap, x, y - gap);
            line(x, y + gap, x, y + arm + gap);
            if (style == 1) {
                HudBox ring;
                ring.left = x - a * 0.6f;
                ring.right = x + a * 0.6f;
                ring.top = y - arm * 0.6f;
                ring.bottom = y + arm * 0.6f;
                ring.r = c[0];
                ring.g = c[1];
                ring.b = c[2];
                ring.round = true;
                ring.thick = thick;
                boxes.push_back(ring);
            }
        }
    }
    SetBoxes(std::move(boxes));
}

} // namespace naomicomp::gun_cabinet
