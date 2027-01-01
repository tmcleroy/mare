// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A light-gun game's guns from what this computer has (game.cfg's light_guns: The House of the Dead 2): where each
// player's gun points, in the board's picture's pixels (machine/mie.h, JvsInputs::aim), and its buttons.
//   - The mouse (and a touch screen, whose touches SDL also gives as the mouse's) is player 1's gun: it points where the
//     pointer is on the board's picture (outside it, the black bars or past the window's edge: off the screen, as a gun
//     pointed away). The left button is the trigger, the right one reloads (the trigger pulled off the screen).
//   - Each player's pad's left or right stick moves a sight across the picture (faster the further it is pushed), and
//     the direction keys or the d-pad move it at a steady speed; a pad's gyro, where it has one and Aim with the gyro is
//     on, turns it as the pad turns. The bound buttons (Trigger, Reload) are the game's buttons 1 and 2.
// Aim sensitivity (0 to 10) makes all of these slower or quicker, not the mouse, which points where it is.
// The sight stays where the mouse or the stick last put it; moving the mouse takes player 1's back to the pointer.
#pragma once

#include "../machine/mie.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace port {

class LightGuns {
public:
    static constexpr float kWidth = 640, kHeight = 480;
    // The mouse over the board's picture: (x, y) as fractions of it (outside 0..1: off the screen). `band`: how far
    // past the board's picture (a fraction of its width) the window shows more of the world each side (widescreen);
    // pointing there is no shot at all rather than off the screen, as the game cannot be told of it
    void Mouse(float fx, float fy, float band = 0) {
        m_x[0] = fx * kWidth;
        m_y[0] = fy * kHeight;
        m_band = band > 0 && fy >= 0 && fy < 1 && ((fx < 0 && fx >= -band) || (fx >= 1 && fx < 1 + band));
        m_mouse = true;
        m_gyro[0] = false;
    }
    void MouseButton(uint8_t button, bool down) {
        if (button == SDL_BUTTON_LEFT) {
            m_trigger = down;
        } else if (button == SDL_BUTTON_RIGHT) {
            m_reload = down;
        }
    }
    // Let go of the mouse's buttons (the menu opened over the game)
    void Release() {
        m_trigger = m_reload = false;
    }
    // The mouse's buttons as the game's (button 1 the trigger, 2 reload), for player 1
    uint16_t MouseBits() const {
        return static_cast<uint16_t>((m_trigger ? kTrigger : 0) | (m_reload ? kReload : 0));
    }
    // One frame for a player: the sight moved by the pad's sticks (-32768..32767 each), the direction bits and the gyro
    // (radians a second about the pad's own axes, SDL's: pitch x, yaw y), then where it points. `sensitivity`: 0 to 10
    void Frame(int player, uint16_t bits, const int16_t (&sticks)[4], const float *gyro, int sensitivity = kUsual) {
        float dx = 0, dy = 0;
        for (int s = 0; s < 2; s++) {
            const float sx = Curve(sticks[2 * s]), sy = Curve(sticks[2 * s + 1]);
            if (sx != 0 || sy != 0) {
                dx += sx * kStickSpeed;
                dy += sy * kStickSpeed;
            }
        }
        if (dx == 0 && dy == 0) {
            dx = ((bits & kRight) ? kKeySpeed : 0) - ((bits & kLeft) ? kKeySpeed : 0);
            dy = ((bits & kDown) ? kKeySpeed : 0) - ((bits & kUp) ? kKeySpeed : 0);
        }
        if (std::max(std::fabs(dx), std::fabs(dy)) >= kStickMeant) {
            m_gyro[player] = false;
        } else if (gyro && (gyro[0] != 0 || gyro[1] != 0)) {
            m_gyro[player] = true;
        }
        if (gyro) {
            // (about 60 degrees of turn across the whole picture)
            dx -= gyro[1] * kGyroScale;
            dy -= gyro[0] * kGyroScale;
        }
        dx *= Quickness(sensitivity);
        dy *= Quickness(sensitivity);
        if (dx != 0 || dy != 0) {
            float &x = m_x[player], &y = m_y[player];
            // (a sight moved from off the screen comes back at its edge)
            x = std::clamp(x, 0.0f, kWidth - 1) + dx;
            y = std::clamp(y, 0.0f, kHeight - 1) + dy;
            x = std::clamp(x, 0.0f, kWidth - 1);
            y = std::clamp(y, 0.0f, kHeight - 1);
            if (player == 0) {
                m_mouse = false;
                m_band = false;
            }
        }
    }
    // Whether a pad's gyro alone was the last to move a player's sight (the crosshair's hiding: runtime/gun_sight.h)
    bool ByGyro(int player) const {
        return m_gyro[player];
    }
    int16_t X(int player) const {
        if (player == 0 && m_band) {
            return naomicomp::JvsInputs::kAimNoShot;
        }
        return static_cast<int16_t>(std::lround(std::clamp(m_x[player], -1000.0f, 2000.0f)));
    }
    int16_t Y(int player) const {
        return static_cast<int16_t>(std::lround(std::clamp(m_y[player], -1000.0f, 2000.0f)));
    }

    static constexpr uint16_t kTrigger = 0x0200, kReload = 0x0100;

    // How much quicker or slower a sight moves with a sensitivity from 0 to 10: each step a fifth quicker than the one
    // before, 5 exactly the usual speed, 0 two fifths of it and 10 two and a half times
    static constexpr int kUsual = 5;
    static float Quickness(int sensitivity) {
        const int steps = std::clamp(sensitivity, 0, 10) - kUsual;
        return steps == 0 ? 1.0f : std::pow(1.2f, static_cast<float>(steps));
    }

private:
    static constexpr uint16_t kUp = 0x2000, kDown = 0x1000, kLeft = 0x0800, kRight = 0x0400;
    static constexpr int kDeadZone = 7000;
    static constexpr float kStickSpeed = 14.0f; // (pixels a frame, all the way over: the picture across in under a second)
    static constexpr float kKeySpeed = 8.0f;
    static constexpr float kStickMeant = 0.5f; // (pixels a frame: less is a stick at rest a little past its dead zone)
    static constexpr float kGyroScale = kWidth / 1.05f / 60.0f; // (pixels a frame for a radian a second)
    static float Curve(int16_t v) {
        // (past the dead zone, squared: fine aim near the middle, quick far over)
        const float beyond = std::max(0.0f, (std::fabs(static_cast<float>(v)) - kDeadZone) / (32767.0f - kDeadZone));
        return (v < 0 ? -1.0f : 1.0f) * beyond * beyond;
    }
    float m_x[2] = {kWidth / 2, kWidth / 2}, m_y[2] = {kHeight / 2, kHeight / 2};
    bool m_mouse = false, m_band = false, m_trigger = false, m_reload = false;
    bool m_gyro[2] = {};
};

} // namespace port
