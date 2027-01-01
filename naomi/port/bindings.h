// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; its shape is cps2recomp's.
//
// Which key and which gamepad button does what, for each player: the launcher's Controllers page writes the player's
// choices to settings.ini and the game reads them (the format and its reading are the recomp ports' own:
// recomp-common/launcher/src/bindings.h). Here are the JVS I/O board's controls as actions, and the usual layout.
//
// Usual layout. Keyboard, player 1: arrows; A S D the first three buttons, Z X C the other three; Enter Start; 5 a
// coin. Quit to launcher has no key or button until one is chosen. Player 2 has no keys until some are chosen. A gamepad: buttons 1-3 on the top row (West, North, right
// shoulder), 4-6 below (South, East, right trigger); Start; Back a coin. The left stick works as the stick,
// but for a way of it given to something else.
// Rewind (the Game page's) has R and the left trigger, or the pad input game.cfg's `pad_rewind` says where the game uses the
// trigger itself. The launcher's Controllers page and the in-game menu's Controls tab (port/controls.h) change them all.
// (Kept to C++17: the launcher builds with it.)
#pragma once

#include <memory>

#include <map>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../frontend/held_at_start.h"
#include "../recomp-common/launcher/src/bindings.h"

namespace port {

// Each action's bits: the JVS player bits in the low 16, the coin above them
inline constexpr uint32_t kCoinBit = 1u << 16;
// Online, a player's controls carry two more than the game's: 0x0001 a coin, and 0x0002, JVS's ninth button, which no
// action here has and no game reads (six buttons at most): Reset game, for the one frame it is asked at. Both are taken out
// before the board reads the controls
inline constexpr uint16_t kResetBit = 0x0002;
struct BoundAction {
    const char *name;
    const char *title;
    uint32_t bits;
};
inline constexpr BoundAction kBoundActions[] = {
    {"up", "Up", 0x2000},       {"down", "Down", 0x1000},   {"left", "Left", 0x0800},  {"right", "Right", 0x0400},
    {"b1", "Button 1", 0x0200}, {"b2", "Button 2", 0x0100}, {"b3", "Button 3", 0x0080}, {"b4", "Button 4", 0x0040},
    {"b5", "Button 5", 0x0020}, {"b6", "Button 6", 0x0010}, {"start", "Start", 0x8000}, {"coin", "Coin", kCoinBit},
    // (no bits: save states without the menu, recomp::StatePresses; then quitting, recomp::QuitHeld)
    {recomp::kStateActions[0].name, recomp::kStateActions[0].title, 0},
    {recomp::kStateActions[1].name, recomp::kStateActions[1].title, 0},
    {recomp::kStateActions[2].name, recomp::kStateActions[2].title, 0},
    {recomp::kStateActions[3].name, recomp::kStateActions[3].title, 0},
    {"rewind", "Rewind", 0}, // (held: the Game page's Rewind, where it is on)
    {recomp::kMenuAction.name, recomp::kMenuAction.title, 0},
    {recomp::kQuitAction.name, recomp::kQuitAction.title, 0},
};
inline constexpr int kBoundActionCount = static_cast<int>(sizeof(kBoundActions) / sizeof(kBoundActions[0]));
inline constexpr int kFirstButton = 4, kButtons = 6;
inline constexpr const char *kRewindAction = "rewind";

struct BoundTable {
    recomp::BindAction actions[kBoundActionCount];
    uint32_t bits[kBoundActionCount];
    std::vector<std::string> titles;
    int buttons = kButtons; // (the game's own: its first kFirstButton + these are the directions and them)
    recomp::BindTable table;
};

// `buttons`: the game's own names for its buttons ("Light punch|Heavy punch|...", up to six; only those it names are
// there to be set), as game.cfg's `buttons` says;
// `padButtons`: the gamepad inputs they are on until the player changes them, where the game wants others than the
// fighting games' ("righttrigger|lefttrigger|...", SDL's names, as game.cfg's `pad_buttons` says; empty: the usual);
// `padRewind`: Rewind's (game.cfg's `pad_rewind`; empty: the left trigger)
inline const BoundTable &MakeBoundTable(int players, const std::string &buttons, const std::string &padButtons = "", const std::string &padRewind = "") {
    // (one table per set of names, kept: the collection's launcher has a game of each)
    static std::map<std::string, std::unique_ptr<BoundTable>> made;
    std::unique_ptr<BoundTable> &slot = made[std::to_string(players) + ":" + buttons + ":" + padButtons + ":" + padRewind];
    if (slot) {
        return *slot;
    }
    slot = std::make_unique<BoundTable>();
    BoundTable &t = *slot;
    static constexpr SDL_Scancode kKeys[kBoundActionCount] = {
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_A, SDL_SCANCODE_S,
        SDL_SCANCODE_D,  SDL_SCANCODE_Z,    SDL_SCANCODE_X,    SDL_SCANCODE_C,     SDL_SCANCODE_RETURN, SDL_SCANCODE_5,
        // (the save states' keys are F5, F9, F6 and F7 whatever is chosen here: none more until the player chooses)
        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
        SDL_SCANCODE_R, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
    };
    static const recomp::PadInput kPad[kBoundActionCount] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, -1},       {SDL_GAMEPAD_BUTTON_DPAD_DOWN, -1}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, -1},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, -1},    {SDL_GAMEPAD_BUTTON_WEST, -1},      {SDL_GAMEPAD_BUTTON_NORTH, -1},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, -1}, {SDL_GAMEPAD_BUTTON_SOUTH, -1},    {SDL_GAMEPAD_BUTTON_EAST, -1},
        {-1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER},    {SDL_GAMEPAD_BUTTON_START, -1},    {SDL_GAMEPAD_BUTTON_BACK, -1},
        {}, {}, {}, {},
        {-1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER}, {}, {},
    };
    // (an input by SDL's name)
    auto inputOf = [](const std::string &name, recomp::PadInput &to) {
        const SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(name.c_str());
        const SDL_GamepadButton pressed = SDL_GetGamepadButtonFromString(name.c_str());
        if (axis != SDL_GAMEPAD_AXIS_INVALID) {
            to = {-1, axis};
        } else if (pressed != SDL_GAMEPAD_BUTTON_INVALID) {
            to = {pressed, -1};
        }
    };
    auto split = [](const std::string &list) {
        std::vector<std::string> out;
        for (size_t from = 0; !list.empty();) {
            const size_t bar = list.find('|', from);
            out.push_back(list.substr(from, bar == std::string::npos ? std::string::npos : bar - from));
            if (bar == std::string::npos) {
                break;
            }
            from = bar + 1;
        }
        return out;
    };
    const std::vector<std::string> names = split(buttons), pads = split(padButtons);
    t.buttons = names.empty() ? kButtons : std::min(kButtons, static_cast<int>(names.size()));
    t.titles.reserve(kBoundActionCount);
    int count = 0;
    for (int from = 0; from < kBoundActionCount; from++) {
        const int button = from - kFirstButton < kButtons ? from - kFirstButton : -1; // (below 0: not one of the six)
        if (button >= t.buttons) {
            continue; // (the game has no such button)
        }
        t.titles.push_back(button >= 0 && button < static_cast<int>(names.size()) ? names[static_cast<size_t>(button)] : kBoundActions[from].title);
        recomp::BindAction &a = t.actions[count];
        a.name = kBoundActions[from].name;
        a.title = t.titles.back().c_str();
        for (int p = 0; p < recomp::kBindMaxPlayers; p++) {
            a.key[p] = p == 0 ? kKeys[from] : SDL_SCANCODE_UNKNOWN;
            a.pad[p] = kPad[from];
            if (button >= 0 && button < static_cast<int>(pads.size())) {
                inputOf(pads[static_cast<size_t>(button)], a.pad[p]);
            }
            if (!std::strcmp(a.name, kRewindAction) && !padRewind.empty()) {
                inputOf(padRewind, a.pad[p]);
            }
        }
        t.bits[count++] = kBoundActions[from].bits;
    }
    t.table = {t.actions, count, players};
    return t;
}

// The player's choices from settings.ini. Rewind's own usual input is let go where one of the player's game buttons has
// it: the button they chose is the game's
inline recomp::Bindings LoadBoundTable(const std::string &settingsPath, const BoundTable &t) {
    recomp::Bindings b = recomp::LoadBindings(settingsPath, t.table);
    const int rewind = recomp::ActionNamed(t.table, kRewindAction);
    for (int p = 0; rewind >= 0 && p < t.table.players; p++) {
        for (int a = 0; a < t.table.count; a++) {
            if (a == rewind) {
                continue;
            }
            if (b.pad[p][a] == b.pad[p][rewind]) {
                b.pad[p][rewind] = {};
            }
            if (b.key[p][a] == b.key[p][rewind]) {
                b.key[p][rewind] = SDL_SCANCODE_UNKNOWN;
            }
        }
    }
    return b;
}

// A player's controls now: the bits of every bound key and gamepad input held, and the left stick as the stick (but
// for a way of it given to something: recomp-common's bindings.h)
// Rewind's key or gamepad input that one of the game's own actions (the stick, its buttons, Start, the coin: those with
// bits) has too: the game's action has it, Rewind none in this game. Set up buttons and the Controllers page leave Rewind's
// input alone, so the other games keep it (MARE, 2026-12-29: one game's buttons had taken it from all of them)
inline bool RewindKeyShadowed(const BoundTable &t, const recomp::Bindings &b, int player, int rewind) {
    const SDL_Scancode key = b.key[player][rewind];
    for (int i = 0; key != SDL_SCANCODE_UNKNOWN && i < t.table.count; i++) {
        if (i != rewind && t.bits[i] && b.key[player][i] == key) {
            return true;
        }
    }
    return false;
}
inline bool RewindPadShadowed(const BoundTable &t, const recomp::Bindings &b, int player, int rewind) {
    const recomp::PadInput &in = b.pad[player][rewind];
    for (int i = 0; (in.button >= 0 || in.axis >= 0) && i < t.table.count; i++) {
        if (i != rewind && t.bits[i] && b.pad[player][i] == in) {
            return true;
        }
    }
    return false;
}
// Some player holds Rewind's key or button, one this game's own actions don't have
inline bool RewindHeld(const BoundTable &t, const recomp::Bindings &b, const bool *keys, SDL_Gamepad *const *pads) {
    const int rewind = recomp::ActionNamed(t.table, kRewindAction);
    for (int player = 0; rewind >= 0 && player < t.table.players && player < recomp::kBindMaxPlayers; player++) {
        const SDL_Scancode key = b.key[player][rewind];
        if (keys && key != SDL_SCANCODE_UNKNOWN && keys[key] && !RewindKeyShadowed(t, b, player, rewind)) {
            return true;
        }
        if (recomp::PadInputHeld(pads ? pads[player] : nullptr, b.pad[player][rewind]) && !RewindPadShadowed(t, b, player, rewind)) {
            return true;
        }
    }
    return false;
}
// Whether player 1 has a key (or a gamepad input) for Rewind of its own in this game
inline bool RewindHasInput(const BoundTable &t, const recomp::Bindings &b, bool gamepad) {
    const int rewind = recomp::ActionNamed(t.table, kRewindAction);
    if (rewind < 0) {
        return false;
    }
    const recomp::PadInput &in = b.pad[0][rewind];
    return gamepad ? (in.button >= 0 || in.axis >= 0) && !RewindPadShadowed(t, b, 0, rewind)
                   : b.key[0][rewind] != SDL_SCANCODE_UNKNOWN && !RewindKeyShadowed(t, b, 0, rewind);
}

inline uint32_t BoundBits(const BoundTable &t, const recomp::Bindings &b, int player, const bool *keys, SDL_Gamepad *pad) {
    uint32_t bits = 0;
    static HeldAtStart heldAtStart;
    for (int i = 0; i < t.table.count; i++) {
        const SDL_Scancode key = b.key[player][i];
        if (keys && key != SDL_SCANCODE_UNKNOWN && keys[key]) {
            bits |= t.bits[i];
        }
        // (one down since before the game read the pad waits until it is let go: held_at_start.h)
        const recomp::PadInput &in = b.pad[player][i];
        if (pad && (in.button >= 0 || in.axis >= 0) &&
            heldAtStart.Plays(SDL_GetGamepadID(pad), in.button >= 0 ? in.button : 32 + in.axis, recomp::PadInputHeld(pad, in), SDL_GetTicks())) {
            bits |= t.bits[i];
        }
    }
    if (pad) {
        const recomp::StickHeld stick = recomp::LeftStickHeld(pad, b, t.table, player);
        bits |= (stick.left ? 0x0800u : 0) | (stick.right ? 0x0400u : 0) | (stick.up ? 0x2000u : 0) | (stick.down ? 0x1000u : 0);
    }
    return bits;
}

} // namespace port
