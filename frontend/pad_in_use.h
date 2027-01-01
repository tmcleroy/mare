// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// What the player used last, a gamepad (and which) or the keyboard, and what its buttons are called: for the words that name a
// button (the replay viewer's bar, an online match's lines), in every board's games.
#pragma once

#include "pad_names.h"

#include <cctype>
#include <cstdlib>
#include <string>

namespace port {

class PadInUse {
public:
    void Event(const SDL_Event &e) {
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
            if (!(e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI))) { // (not a shortcut of the system's)
                m_pad = 0;
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: m_pad = e.gbutton.which; break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (std::abs(static_cast<int>(e.gaxis.value)) > 16000) {
                m_pad = e.gaxis.which;
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (m_pad == e.gdevice.which) {
                m_pad = kNone;
            }
            break;
        default: break;
        }
    }

    struct Device {
        bool pad = false; // (or the keyboard)
        SDL_JoystickID id = 0;
        SDL_GamepadType type = SDL_GAMEPAD_TYPE_STANDARD;
        bool valve = false;
        // `key`: what the same is on the keyboard
        std::string Name(PadKey button, const char *key) const {
            return pad ? PadKeyName(button, type, valve) : key;
        }
    };
    // `first`: the gamepad there is, taken for the one in use before anything was used (nullptr: the keyboard then)
    Device Now(SDL_Gamepad *first) const {
        Device now;
        now.pad = m_pad != 0 && m_pad != kNone;
        now.id = now.pad ? m_pad : 0;
        if (m_pad == kNone && first) {
            now.pad = true;
            now.id = SDL_GetGamepadID(first);
        }
        if (now.pad) {
            now.type = SDL_GetGamepadTypeForID(now.id);
            now.valve = SDL_GetGamepadVendorForID(now.id) == 0x28de;
        }
        if (const char *other = getenv("MARE_PAD")) { // (ps5, xboxone, switchpro...: another's names, for pictures)
            now.type = SDL_GetGamepadTypeFromString(other);
            now.pad = now.type != SDL_GAMEPAD_TYPE_UNKNOWN; // ("keyboard": the keys')
        }
        if (now.type == SDL_GAMEPAD_TYPE_UNKNOWN) {
            now.type = SDL_GAMEPAD_TYPE_STANDARD;
        }
        return now;
    }

private:
    static constexpr SDL_JoystickID kNone = ~SDL_JoystickID{0};
    SDL_JoystickID m_pad = kNone; // (0: the keyboard)
};

// A gamepad's button or trigger by its name; "" for one with no name that is sure (Guide, a paddle, a stick's way)
inline std::string PadInputName(const PadInUse::Device &pad, int button, int axis) {
    const auto of = [&](PadKey key) { return PadKeyName(key, pad.type, pad.valve); };
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return of(PadKey::A);
    case SDL_GAMEPAD_BUTTON_EAST: return of(PadKey::B);
    case SDL_GAMEPAD_BUTTON_WEST: return of(PadKey::X);
    case SDL_GAMEPAD_BUTTON_NORTH: return of(PadKey::Y);
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return of(PadKey::LB);
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return of(PadKey::RB);
    case SDL_GAMEPAD_BUTTON_START: return of(PadKey::Start);
    case SDL_GAMEPAD_BUTTON_BACK: return of(PadKey::Back);
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "Left stick click";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "Right stick click";
    default: break;
    }
    return button >= 0                              ? ""
           : axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER  ? of(PadKey::LT)
           : axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ? of(PadKey::RT)
                                                    : "";
}

// What opens the menu on what is in use: the player's own Open the menu, where they chose one, or what always does (Esc;
// Start and Select together). (Templates: each program has its own
// copy of recomp-common's bindings.h. `menu`: Open the menu's place in the table; `pads`: each player's)
template <class Bindings>
std::string MenuPressName(const PadInUse::Device &now, const Bindings &bindings, int menu, int players, SDL_Gamepad *const pads[2]) {
    for (int p = 0; menu >= 0 && p < players && p < 2; p++) {
        if (!now.pad) {
            if (const SDL_Scancode key = bindings.key[p][menu]; key != SDL_SCANCODE_UNKNOWN && *SDL_GetScancodeName(key)) {
                return SDL_GetScancodeName(key);
            }
        } else if (pads[p] && SDL_GetGamepadID(pads[p]) == now.id) {
            if (const std::string name = PadInputName(now, bindings.pad[p][menu].button, bindings.pad[p][menu].axis); !name.empty()) {
                return name;
            }
        }
    }
    return now.pad ? PadKeyName(PadKey::Start, now.type, now.valve) + " and " + PadKeyName(PadKey::Back, now.type, now.valve) : "Esc";
}

// ("cross": "Cross", at the start of a line)
inline std::string Capital(std::string name) {
    if (!name.empty()) {
        name[0] = static_cast<char>(toupper(static_cast<unsigned char>(name[0])));
    }
    return name;
}

// An online match's buttons (frontend/online.h) by their names
struct MatchNames {
    std::string menu = "Esc", leave = "Enter", stay = "Esc", reset = "R", rematch = "M", chat = "T", unsay = "Esc", quit = "Esc";
};
template <class Bindings>
MatchNames MatchNamesOf(const PadInUse::Device &now, const Bindings &bindings, int menu, int players, SDL_Gamepad *const pads[2]) {
    MatchNames names;
    names.menu = MenuPressName(now, bindings, menu, players, pads);
    names.leave = now.Name(PadKey::A, "Enter");
    names.stay = names.quit = now.Name(PadKey::B, "Esc");
    names.reset = now.Name(PadKey::X, "R");
    names.rematch = now.Name(PadKey::Y, "M");
    names.chat = now.pad ? PadInputName(now, SDL_GAMEPAD_BUTTON_RIGHT_STICK, -1) : "T";
    names.unsay = now.pad ? names.chat : "Esc";
    return names;
}

} // namespace port
