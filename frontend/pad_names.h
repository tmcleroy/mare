// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A gamepad's buttons by the names printed on it: Xbox, PlayStation and Switch pads each have their own. The launcher's Big
// Picture and the games' replay viewer (frontend/replay_viewer.h) name them alike from here. "cross", "circle", "square" and
// "triangle" are the PlayStation's signs: whoever draws the name draws the sign.
#pragma once

#include <SDL3/SDL.h>

#include <string>

namespace port {

// The buttons by their places (A the bottom one)
enum class PadKey { A, B, X, Y, LB, RB, LT, RT, Start, Back };

// `valve`: a Steam Deck's or a Steam Controller's, whose shoulder buttons are L1 to R2
inline std::string PadKeyName(PadKey key, SDL_GamepadType type, bool valve = false) {
    const bool sony = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
    const bool nintendo = type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT ||
                          type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
    const auto of = [&](const char *xbox, const char *ps, const char *n) { return nintendo ? n : sony || valve ? ps : xbox; };
    switch (key) {
    case PadKey::LB: return of("LB", "L1", "L");
    case PadKey::RB: return of("RB", "R1", "R");
    case PadKey::LT: return of("LT", "L2", "ZL");
    case PadKey::RT: return of("RT", "R2", "ZR");
    case PadKey::Start:
        return nintendo ? "+" : type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_XBOX360 ? "Start" : sony ? "Options" : "Menu";
    case PadKey::Back:
        return nintendo                                  ? "-"
               : type == SDL_GAMEPAD_TYPE_PS5            ? "Create"
               : type == SDL_GAMEPAD_TYPE_PS4            ? "Share"
               : type == SDL_GAMEPAD_TYPE_PS3            ? "Select"
               : type == SDL_GAMEPAD_TYPE_XBOX360        ? "Back"
                                                         : "View";
    default: break;
    }
    const SDL_GamepadButton button = key == PadKey::A   ? SDL_GAMEPAD_BUTTON_SOUTH
                                     : key == PadKey::B ? SDL_GAMEPAD_BUTTON_EAST
                                     : key == PadKey::X ? SDL_GAMEPAD_BUTTON_WEST
                                                        : SDL_GAMEPAD_BUTTON_NORTH;
    switch (SDL_GetGamepadButtonLabelForType(type, button)) {
    case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
    case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
    case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
    case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "cross";
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "circle";
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "square";
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "triangle";
    default: return key == PadKey::A ? "A" : key == PadKey::B ? "B" : key == PadKey::X ? "X" : "Y";
    }
}

} // namespace port
