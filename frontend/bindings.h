// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp; its shape is cps2recomp's.
//
// Which key and which gamepad button does what, for each player: the launcher's Controllers page writes the player's
// choices to settings.ini and the game reads them (the format and its reading are the recomp ports' own:
// recomp-common/launcher/src/bindings.h). Here are the board's controls as actions, and the usual layout.
//
// Usual layout. Keyboard, player 1: arrows; Z X C V the four buttons; Enter Start; 5 a coin. Player 2, for two on
// one keyboard: I K J L the stick; Q W E A the four buttons; 2 Start; 6 a coin (MAME's 2 and 6; none of them a key
// the game has otherwise: Q, E and A are the in-game menu's only while it is open). A gamepad: buttons 1-4 on South, East, West and North; Start; Back a coin. The left stick
// works as the stick, but for a way of it given to something else. Rapid shot (hold): S (and D for the second, in games with two such as Deathsmiles), and no gamepad button until one is chosen. The training tools: R (the left trigger) held rewinds, Backspace (the left shoulder)
// goes back to the practice point, \ (the right shoulder) sets it.
// (Kept to C++17: the launcher builds with it.)
#pragma once

#include <memory>

#include <map>

#include <SDL3/SDL.h>

#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

#include "held_at_start.h"
#include "../recomp-common/launcher/src/bindings.h"
#include "../runtime/inputs.h"

namespace port {

// Each action's bits: the board's player bits (runtime/inputs.h's kIn) in the low 10, Start and the coin above them
inline constexpr uint32_t kStartBit = 1u << 10, kCoinBit = 1u << 11; // (in the low 16 bits: online play sends those)
// The training tools' (they do something only with their features on: runtime/features.cpp)
inline constexpr uint32_t kRewindBit = 1u << 17, kPointBackBit = 1u << 18, kPointSetBit = 1u << 19, kFastBit = 1u << 20, kReplayBit = 1u << 16;
inline constexpr uint32_t kToolBits = kRewindBit | kPointBackBit | kPointSetBit | kFastBit | kReplayBit;
// Rapid shot (hold): the first button (and, for a game with two such as Deathsmiles, the second) pressed and let go by
// turns (runtime/board_settings.h's kInRapidShot / kInRapidShot2, the same bits). No gamepad button until the player
// chooses one; S (and D) on the keyboard
inline constexpr uint32_t kRematchBit = 1u << 12; // (online: this player asks for a rematch, the set won: frontend/first_to.h)
inline constexpr uint32_t kRapid2Bit = 1u << 14, kRapidBit = 1u << 15;
struct BoundAction {
    const char *name;
    const char *title;
    uint32_t bits;
};
inline constexpr BoundAction kBoundActions[] = {
    {"up", "Up", 0x01},        {"down", "Down", 0x02},     {"left", "Left", 0x04},     {"right", "Right", 0x08},
    {"b1", "Button 1", 0x10},  {"b2", "Button 2", 0x20},   {"b3", "Button 3", 0x40},   {"b4", "Button 4", 0x80},
    {"b5", "Button 5", 0x100}, {"b6", "Button 6", 0x200},
    {"start", "Start", kStartBit}, {"coin", "Coin", kCoinBit},
    {"rewind", "Rewind (hold)", kRewindBit},
    {"point_back", "Back to the practice point", kPointBackBit},
    {"point_set", "Set the practice point", kPointSetBit},
    {"fast_forward", "Fast forward (hold)", kFastBit},
    {"point_replay", "Replay the last attempt", kReplayBit},
    {"rapid", "Rapid shot (hold)", kRapidBit},
    {"rapid2", "Rapid shot 2 (hold)", kRapid2Bit},
    // (no bits: save states without the menu, recomp::StatePresses; then quitting, recomp::QuitHeld)
    {recomp::kStateActions[0].name, recomp::kStateActions[0].title, 0},
    {recomp::kStateActions[1].name, recomp::kStateActions[1].title, 0},
    {recomp::kStateActions[2].name, recomp::kStateActions[2].title, 0},
    {recomp::kStateActions[3].name, recomp::kStateActions[3].title, 0},
    {recomp::kMenuAction.name, recomp::kMenuAction.title, 0}, // (Open the menu: recomp::MenuActionHeld)
    {recomp::kQuitAction.name, recomp::kQuitAction.title, 0},
};
inline constexpr int kBoundActionCount = static_cast<int>(sizeof(kBoundActions) / sizeof(kBoundActions[0]));
inline constexpr int kFirstButton = 4, kButtons = 6;
inline constexpr int kRapidAction = 17, kRapid2Action = 18; // (then the save states' four, Open the menu, and Quit to launcher, last in every table)
static_assert(kBoundActions[kRapidAction].bits == kRapidBit && kBoundActions[kRapid2Action].bits == kRapid2Bit);
struct BoundTable {
    recomp::BindAction actions[kBoundActionCount];
    uint32_t bits[kBoundActionCount];
    bool own[kBoundActionCount]; // (an action of the game's own it uses: the stick, its buttons, Start, the coin)
    std::vector<std::string> titles;
    recomp::BindTable table;
};

// `buttons`: the game's own names for its buttons ("Shot|Bomb|..."), as game.cfg's `buttons` says
// `rapidButtons`: how many Rapid shot (hold) controls the game has (1 by default: button 1; 2 for Deathsmiles:
// buttons 1 and 2, Shot left and Shot right)
inline const BoundTable &MakeBoundTable(int players, const std::string &buttons, int rapidButtons = 1) {
    const bool twoRapid = rapidButtons >= 2;
    // (one table per set of names, kept: the collection's launcher has a game of each)
    static std::map<std::string, std::unique_ptr<BoundTable>> made;
    std::unique_ptr<BoundTable> &slot = made[std::to_string(players) + ":" + (twoRapid ? "2:" : "1:") + buttons];
    if (slot) {
        return *slot;
    }
    slot = std::make_unique<BoundTable>();
    BoundTable &t = *slot;
    static constexpr SDL_Scancode kKeys[kBoundActionCount] = {
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_Z,
        SDL_SCANCODE_X,  SDL_SCANCODE_C,    SDL_SCANCODE_V,    SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_RETURN, SDL_SCANCODE_5,
        SDL_SCANCODE_R,  SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_BACKSLASH, SDL_SCANCODE_TAB, SDL_SCANCODE_RIGHTBRACKET,
        SDL_SCANCODE_S,  SDL_SCANCODE_D,
        // (the save states' keys are F5, F9, F6 and F7 whatever is chosen here: none more until the player chooses)
        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
    };
    // (player 2's: the stick, the four buttons, Start and the coin; the training tools and the rest are player 1's)
    static constexpr SDL_Scancode kKeys2[kBoundActionCount] = {
        SDL_SCANCODE_I, SDL_SCANCODE_K, SDL_SCANCODE_J, SDL_SCANCODE_L, SDL_SCANCODE_Q,
        SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_A, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_2, SDL_SCANCODE_6,
        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
        SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,
    };
    static const recomp::PadInput kPad[kBoundActionCount] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, -1},    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, -1}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, -1},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, -1}, {SDL_GAMEPAD_BUTTON_SOUTH, -1},     {SDL_GAMEPAD_BUTTON_EAST, -1},
        {SDL_GAMEPAD_BUTTON_WEST, -1},       {SDL_GAMEPAD_BUTTON_NORTH, -1},     {-1, -1}, {-1, -1},     {SDL_GAMEPAD_BUTTON_START, -1},
        {SDL_GAMEPAD_BUTTON_BACK, -1},
        {-1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, -1}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, -1},
        {-1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, -1},
        {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
    };
    // A game of six buttons (three punches over three kicks): A S D over Z X C, player 2's Q W E over U O P; on a gamepad the
    // punches on West, North and the right shoulder, the kicks on South, East and the right trigger. The tools that
    // had those keys and buttons have none until the player chooses
    static constexpr SDL_Scancode kSixKeys[2][kButtons] = {
        {SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D, SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C},
        {SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_U, SDL_SCANCODE_O, SDL_SCANCODE_P},
    };
    static const recomp::PadInput kSixPad[kButtons] = {
        {SDL_GAMEPAD_BUTTON_WEST, -1},  {SDL_GAMEPAD_BUTTON_NORTH, -1}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, -1},
        {SDL_GAMEPAD_BUTTON_SOUTH, -1}, {SDL_GAMEPAD_BUTTON_EAST, -1},  {-1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER},
    };
    std::vector<std::string> names;
    for (size_t from = 0; !buttons.empty();) {
        const size_t bar = buttons.find('|', from);
        names.push_back(buttons.substr(from, bar == std::string::npos ? std::string::npos : bar - from));
        if (bar == std::string::npos) {
            break;
        }
        from = bar + 1;
    }
    auto rapidTitle = [](std::string name) {
        if (!name.empty()) {
            name[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[0])));
        }
        return "Rapid " + name + " (hold)";
    };
    // (the table's actions, each its place in kBoundActions: Rapid shot 2 only for a game with two; Quit to launcher always)
    std::vector<int> source;
    for (int i = 0; i < kBoundActionCount; i++) {
        const bool more = i >= kFirstButton + 4 && i < kFirstButton + kButtons; // (buttons 5 and 6: a game's that has them)
        if ((twoRapid || i != kRapid2Action) && (!more || i - kFirstButton < static_cast<int>(names.size()))) {
            source.push_back(i);
        }
    }
    const int count = static_cast<int>(source.size());
    const bool six = names.size() > 4;
    t.titles.reserve(static_cast<size_t>(count));
    for (int at = 0; at < count; at++) {
        const int i = source[at];
        const int button = i - kFirstButton;
        if (button >= 0 && button < kButtons && button < static_cast<int>(names.size())) {
            t.titles.push_back(names[button]);
        } else if (twoRapid && i == kRapidAction && !names.empty()) {
            t.titles.push_back(rapidTitle(names[0]));
        } else if (twoRapid && i == kRapid2Action && names.size() > 1) {
            t.titles.push_back(rapidTitle(names[1]));
        } else {
            t.titles.push_back(kBoundActions[i].title);
        }
    }
    for (int at = 0; at < count; at++) {
        const int i = source[at];
        recomp::BindAction &a = t.actions[at];
        a.name = kBoundActions[i].name;
        a.title = t.titles[at].c_str();
        // (buttons 1 to 4 are in every game's table; a game of fewer has no use for the rest: game.cfg's names say)
        const int button = i - kFirstButton;
        t.own[at] = (kBoundActions[i].bits & ~(kToolBits | kRapidBit | kRapid2Bit)) != 0 &&
                    (button < 0 || button >= kButtons || names.empty() || button < static_cast<int>(names.size()));
        for (int p = 0; p < recomp::kBindMaxPlayers; p++) {
            a.key[p] = p == 0 ? kKeys[i] : p == 1 ? kKeys2[i] : SDL_SCANCODE_UNKNOWN;
            a.pad[p] = kPad[i];
            if (six && i >= kFirstButton && i < kFirstButton + kButtons) {
                a.key[p] = p < 2 ? kSixKeys[p][i - kFirstButton] : SDL_SCANCODE_UNKNOWN;
                a.pad[p] = kSixPad[i - kFirstButton];
            } else if (six) {
                for (int b = 0; b < kButtons; b++) {
                    if (a.key[p] == kSixKeys[0][b] || a.key[p] == kSixKeys[1][b]) {
                        a.key[p] = SDL_SCANCODE_UNKNOWN;
                    }
                    if (a.pad[p].button == kSixPad[b].button && a.pad[p].axis == kSixPad[b].axis) {
                        a.pad[p] = {-1, -1};
                    }
                }
            }
        }
        t.bits[at] = kBoundActions[i].bits;
    }
    t.table = {t.actions, count, players};
    return t;
}

// A training tool's action (Rewind, Fast forward, the practice point's): Set up buttons and the Controllers page leave
// its input alone when they give that input to a game button; it is that game's button there, the tool none in it alone
inline bool ToolAction(const BoundTable &t, int at) {
    return (t.bits[at] & kToolBits) != 0;
}
// A tool's key or gamepad input that one of this game's own actions has too (BoundTable::own: a button it has, not
// Button 4 of a game of three): the game's action has it, not the tool
inline bool ToolKeyShadowed(const BoundTable &t, const recomp::Bindings &b, int player, int at) {
    const SDL_Scancode key = b.key[player][at];
    for (int i = 0; key != SDL_SCANCODE_UNKNOWN && i < t.table.count; i++) {
        if (i != at && t.own[i] && b.key[player][i] == key) {
            return true;
        }
    }
    return false;
}
inline bool ToolPadShadowed(const BoundTable &t, const recomp::Bindings &b, int player, int at) {
    const recomp::PadInput &in = b.pad[player][at];
    for (int i = 0; (in.button >= 0 || in.axis >= 0) && i < t.table.count; i++) {
        if (i != at && t.own[i] && b.pad[player][i] == in) {
            return true;
        }
    }
    return false;
}
// Whether a tool (by its bit: kRewindBit...) has a key or gamepad input of its own for the player in this game
inline bool ToolHasInput(const BoundTable &t, const recomp::Bindings &b, int player, uint32_t bit, bool gamepad) {
    for (int i = 0; i < t.table.count; i++) {
        if (t.bits[i] & bit) {
            const recomp::PadInput &in = b.pad[player][i];
            if (gamepad ? (in.button >= 0 || in.axis >= 0) && !ToolPadShadowed(t, b, player, i)
                        : b.key[player][i] != SDL_SCANCODE_UNKNOWN && !ToolKeyShadowed(t, b, player, i)) {
                return true;
            }
        }
    }
    return false;
}

// A player's controls now: the bits of every bound key and gamepad input held, and the left stick as the stick (but
// for a way of it given to something: recomp-common's bindings.h)
inline uint32_t BoundBits(const BoundTable &t, const recomp::Bindings &b, int player, const bool *keys, SDL_Gamepad *pad) {
    uint32_t bits = 0;
    static HeldAtStart heldAtStart;
    for (int i = 0; i < t.table.count; i++) {
        const bool tool = ToolAction(t, i);
        const SDL_Scancode key = b.key[player][i];
        if (key != SDL_SCANCODE_UNKNOWN && keys[key] && !(tool && ToolKeyShadowed(t, b, player, i))) {
            bits |= t.bits[i];
        }
        // (one down since before the game read the pad waits until it is let go: held_at_start.h)
        const recomp::PadInput &in = b.pad[player][i];
        if (pad && (in.button >= 0 || in.axis >= 0) && !(tool && ToolPadShadowed(t, b, player, i)) &&
            heldAtStart.Plays(SDL_GetGamepadID(pad), in.button >= 0 ? in.button : 32 + in.axis, recomp::PadInputHeld(pad, in), SDL_GetTicks())) {
            bits |= t.bits[i];
        }
    }
    if (pad) {
        const recomp::StickHeld stick = recomp::LeftStickHeld(pad, b, t.table, player);
        bits |= (stick.left ? 0x04u : 0) | (stick.right ? 0x08u : 0) | (stick.up ? 0x01u : 0) | (stick.down ? 0x02u : 0);
    }
    return bits;
}

} // namespace port
