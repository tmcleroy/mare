// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The replay viewer's controls (replay_viewer.h) from the gamepads and the keyboard: the same places in every game, whatever its
// buttons are bound to, and called by what the player used last.
//
//   gamepad                        keyboard
//   A          stop, play          Space, P
//   left/right rewind, fast        Left, Right (O: a frame on)
//   LB, RB     round               Q, E
//   ... held   with left or right:  Shift
//              seeks faster
//   Y          slow                S
//   X          loop                L
//   LT, RT, B  hit boxes, inputs,  H, I, F
//              frame data
//   Start      play as P1          1
//   Select     play as P2          2
//              try again           Backspace
//
// The stick and the d-pad work alike, up is slow and down is stop. What the player has bound to the directions, Start and Coin
// works too, so an arcade stick that types, or one with few buttons, has the most used of them.
#pragma once

#include "pad_in_use.h"
#include "replay_viewer.h"

#include <cstdlib>
#include <string>

namespace port {

class ReplayControls {
public:
    // The player's bound controls (each player's), of any device
    struct Bound {
        bool up = false, down = false, left = false, right = false, start = false, coin = false;
    };

    // An event while a replay is open: notes the device used last, and presses that come and go between two ticks. True: it
    // was a key of the viewer's (nothing else is to have it)
    bool Event(const SDL_Event &e, const ReplayViewer &viewer) {
        using V = ReplayViewer;
        m_used.Event(e);
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN: {
            if (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) {
                return false;
            }
            uint32_t act = KeyAct(e.key.scancode);
            if (viewer.AnyTaken()) {
                act &= V::kRetry; // (the rest are the game's: Start and Coin as they are bound)
            }
            if (!e.key.repeat) {
                m_tapped |= act & ~V::kFaster;
            }
            return act != 0;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            if (!viewer.AnyTaken()) {
                const uint32_t act = PadAct(static_cast<SDL_GamepadButton>(e.gbutton.button));
                m_tapped |= act & ~(V::kTake1 | V::kTake2 | kRounds);
                m_tappedRounds |= act & kRounds;
            }
            return false;
        default: return false;
        }
    }

    // What is held this tick. `pads`: each player's (nullptr: none)
    uint32_t Held(const ReplayViewer &viewer, SDL_Gamepad *const pads[2], const Bound bound[2]) {
        using V = ReplayViewer;
        uint32_t held = m_tapped;
        m_tapped = 0;
        const bool *keys = SDL_GetKeyboardState(nullptr);
        const bool taken = viewer.AnyTaken();
        uint32_t shoulders = m_tappedRounds;
        m_tappedRounds = 0;
        for (int code = 0; code < SDL_SCANCODE_COUNT; code++) {
            held |= keys[code] ? KeyAct(static_cast<SDL_Scancode>(code)) & (taken ? static_cast<uint32_t>(V::kRetry) : ~0u) : 0u;
        }
        for (int p = 0; p < 2; p++) {
            SDL_Gamepad *pad = pads[p];
            if (!pad || (p == 1 && pad == pads[0])) {
                continue;
            }
            uint32_t acts = 0;
            shoulders |= (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) ? V::kPrevious : 0u) |
                         (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) ? V::kNext : 0u);
            for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; button++) {
                if (SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(button))) {
                    acts |= PadAct(static_cast<SDL_GamepadButton>(button)) & ~kRounds;
                }
            }
            if (p == 1) { // (the second player's Start is player 2's)
                acts = (acts & ~(V::kTake1 | V::kTake2)) | (acts & V::kTake1 ? V::kTake2By2 : 0u) | (acts & V::kTake2 ? V::kTake1By2 : 0u);
            }
            const auto axis = [pad](SDL_GamepadAxis which) { return static_cast<int>(SDL_GetGamepadAxis(pad, which)); };
            acts |= axis(SDL_GAMEPAD_AXIS_LEFTX) < -16000 ? V::kBack : axis(SDL_GAMEPAD_AXIS_LEFTX) > 16000 ? V::kOn : 0u;
            acts |= axis(SDL_GAMEPAD_AXIS_LEFTY) < -16000 ? V::kSlow : axis(SDL_GAMEPAD_AXIS_LEFTY) > 16000 ? V::kPlay : 0u;
            acts |= (axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000 ? V::kBoxes : 0u) | (axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000 ? V::kInputs : 0u);
            held |= taken ? acts & kTakes : acts;
        }
        // (as bound: only with nothing of the viewer's own held, so a key that is both is the viewer's)
        uint32_t more = 0;
        for (int p = 0; p < 2; p++) {
            const Bound &b = bound[p];
            more |= (b.left ? V::kBack : 0u) | (b.right ? V::kOn : 0u) | (b.up ? V::kSlow : 0u) | (b.down ? V::kPlay : 0u);
            more |= b.start ? (p ? V::kTake2By2 : V::kTake1) : 0u;
            more |= b.coin ? (p ? V::kTake1By2 : V::kTake2) : 0u;
        }
        if (held == 0 || taken) {
            held |= taken ? more & kTakes : more;
        }
        // (what closed the menu is not a press)
        m_blocked &= held;
        held &= ~m_blocked;
        // (LB and RB: held with left or right, faster; let go again without, soon, the round before and after)
        const uint32_t rounds = shoulders & ~m_blockedRounds;
        m_blockedRounds &= shoulders;
        if (rounds && !taken) {
            held |= V::kFaster;
            m_rounds |= rounds;
            m_roundTicks++;
            m_roundUsed = m_roundUsed || (held & (V::kBack | V::kOn));
        } else {
            if (m_rounds && !m_roundUsed && m_roundTicks <= kTapTicks && !taken) {
                held |= (m_rounds & (m_rounds - 1)) == 0 ? m_rounds : 0u;
            }
            m_rounds = 0;
            m_roundTicks = 0;
            m_roundUsed = false;
        }
        // (Start and Select as they are let go, and not both together: that is the menu's)
        const uint32_t takes = held & kTakes;
        held &= ~kTakes;
        if (takes) {
            m_takes |= takes;
        } else if (m_takes) {
            held |= (m_takes & (m_takes - 1)) == 0 ? m_takes : 0u;
            m_takes = 0;
        }
        return held;
    }
    // The in-game menu was open, or the replay has just begun: what is held now is not the viewer's until let go
    void Begin() {
        m_blocked = m_blockedRounds = ~0u;
        m_tapped = m_takes = m_tappedRounds = m_rounds = 0;
        m_roundTicks = 0;
        m_roundUsed = false;
    }
    // A mouse's event, for the viewer: what it is and where, in the window's points. False: not one
    static bool MouseOf(const SDL_Event &e, ReplayViewer::Mouse &what, float &x, float &y, int &wheel) {
        using Mouse = ReplayViewer::Mouse;
        if (e.type == SDL_EVENT_MOUSE_MOTION) {
            what = Mouse::Move, x = e.motion.x, y = e.motion.y;
        } else if ((e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) && e.button.button == SDL_BUTTON_LEFT) {
            what = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? Mouse::Down : Mouse::Up, x = e.button.x, y = e.button.y;
        } else if (e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.y != 0) {
            what = Mouse::Wheel, x = e.wheel.mouse_x, y = e.wheel.mouse_y, wheel = e.wheel.y > 0 ? 1 : -1;
        } else {
            return false;
        }
        return true;
    }

    // The controls' names on what was used last (`keyboard`: before anything was used, a gamepad's if there is one)
    ReplayViewer::Names Names(SDL_Gamepad *first) const {
        const PadInUse::Device now = m_used.Now(first);
        if (!now.pad) {
            return {"Space", "Left", "Right", "Q", "E", "S", "L", "H", "I", "F", "1", "2", "Backspace", "Esc", "Shift + Left/Right"};
        }
        const auto of = [&](PadKey key) { return PadKeyName(key, now.type, now.valve); };
        const std::string start = of(PadKey::Start), select = of(PadKey::Back);
        return {of(PadKey::A), "Left", "Right", of(PadKey::LB), of(PadKey::RB), of(PadKey::Y), of(PadKey::X), of(PadKey::LT), of(PadKey::RT), of(PadKey::B),
                start, select, select, start + " and " + select, of(PadKey::RB) + " + Left/Right"};
    }

private:
    static constexpr uint32_t kRounds = ReplayViewer::kPrevious | ReplayViewer::kNext;
    static constexpr int kTapTicks = 30; // (a shoulder held longer was meant for seeking)
    static constexpr uint32_t kTakes = ReplayViewer::kTake1 | ReplayViewer::kTake2 | ReplayViewer::kTake1By2 | ReplayViewer::kTake2By2;
    static uint32_t KeyAct(SDL_Scancode key) {
        using V = ReplayViewer;
        switch (key) {
        case SDL_SCANCODE_SPACE: case SDL_SCANCODE_P: return V::kPlay;
        case SDL_SCANCODE_LEFT: return V::kBack;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_O: return V::kOn;
        case SDL_SCANCODE_UP: case SDL_SCANCODE_S: return V::kSlow;
        case SDL_SCANCODE_DOWN: return V::kPlay;
        case SDL_SCANCODE_Q: case SDL_SCANCODE_PAGEUP: return V::kPrevious;
        case SDL_SCANCODE_E: case SDL_SCANCODE_PAGEDOWN: return V::kNext;
        case SDL_SCANCODE_L: return V::kLoop;
        case SDL_SCANCODE_H: return V::kBoxes;
        case SDL_SCANCODE_I: return V::kInputs;
        case SDL_SCANCODE_F: return V::kData;
        case SDL_SCANCODE_1: return V::kTake1;
        case SDL_SCANCODE_2: return V::kTake2;
        case SDL_SCANCODE_BACKSPACE: return V::kRetry;
        case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return V::kFaster;
        default: return 0;
        }
    }
    static uint32_t PadAct(SDL_GamepadButton button) {
        using V = ReplayViewer;
        switch (button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return V::kPlay;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return V::kBack;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return V::kOn;
        case SDL_GAMEPAD_BUTTON_DPAD_UP: case SDL_GAMEPAD_BUTTON_NORTH: return V::kSlow;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return V::kPrevious;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return V::kNext;
        case SDL_GAMEPAD_BUTTON_WEST: return V::kLoop;
        case SDL_GAMEPAD_BUTTON_EAST: return V::kData;
        case SDL_GAMEPAD_BUTTON_START: return V::kTake1;
        case SDL_GAMEPAD_BUTTON_BACK: return V::kTake2;
        default: return 0;
        }
    }
    PadInUse m_used;
    uint32_t m_tapped = 0, m_takes = 0, m_blocked = 0;
    uint32_t m_rounds = 0, m_blockedRounds = 0, m_tappedRounds = 0;
    int m_roundTicks = 0;
    bool m_roundUsed = false;
};

} // namespace port
