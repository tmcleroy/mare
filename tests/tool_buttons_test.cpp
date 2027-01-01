// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The training tools' buttons (Rewind, Fast forward, the practice point's) and the game's own, in the ZN, ST-V and Model 2
// games (frontend/bindings.h) and the NAOMI ones (naomi/port/bindings.h, tests/naomi_rewind_test.cpp):
//  - Set up buttons giving the left trigger to a game button leaves Rewind its left trigger (button_panel.h's keeps),
//    so a collection's shared layout doesn't take Rewind from the games without that button;
//  - in the game that has the button, the button has it and Rewind none (BoundBits), but in a game of fewer buttons
//    (a 4th button it hasn't got) Rewind keeps working.
// (MARE, 2026-12-29: "Rewind doesn't work in Soulcalibur": SF EX Plus's Set up buttons had cleared it in every game)
#include "../frontend/bindings.h"
#include "../recomp-common/button_panel.h"

#include <cstdio>

using namespace port;

static int failed = 0, checked = 0;
static void Is(const char *what, bool ok) {
    checked++;
    if (!ok) {
        failed++;
        printf("FAILED: %s\n", what);
    }
}
static int Action(const BoundTable &t, const char *name) {
    return recomp::ActionNamed(t.table, name);
}

int main() {
    const BoundTable &six = MakeBoundTable(2, "Light punch|Medium punch|Heavy punch|Light kick|Medium kick|Heavy kick");
    const BoundTable &three = MakeBoundTable(2, "Punch|Kick|Guard");
    const int rewind = Action(six, "rewind"), b3 = Action(six, "b3"), b4 = Action(three, "b4");
    const int rewind3 = Action(three, "rewind"); // (another place: that table has no buttons 5 and 6)
    Is("the tables have Rewind, button 3 and button 4", rewind >= 0 && b3 >= 0 && b4 >= 0 && rewind3 >= 0);

    // Set up buttons: the left trigger given to button 3
    recomp::Bindings b = recomp::DefaultBindings(six.table);
    const recomp::PadInput leftTrigger{-1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER};
    Is("Rewind is on the left trigger to begin with", b.pad[0][rewind] == leftTrigger);
    const std::vector<recomp::sdl::ButtonGiven> given = {{b3, {-1, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_SCANCODE_UNKNOWN}}};
    const auto changed = recomp::sdl::ApplyButtonSetup(b, six.table, 0, true, given, [&](int action) { return ToolAction(six, action); });
    Is("button 3 has the left trigger", b.pad[0][b3] == leftTrigger);
    Is("Rewind keeps the left trigger", b.pad[0][rewind] == leftTrigger);
    Is("only button 3 changed", changed.size() == 1 && changed[0].second == b3);
    // (without keeps, as before: Rewind lost it, which the collection's layout carried to every game)
    recomp::Bindings before = recomp::DefaultBindings(six.table);
    recomp::sdl::ApplyButtonSetup(before, six.table, 0, true, given);
    Is("without the tools kept Rewind loses it (the old way)", before.pad[0][rewind] == recomp::PadInput{});

    // In this game the button has it: Rewind has no input of its own
    Is("SF EX Plus: Rewind has no button", !ToolHasInput(six, b, 0, kRewindBit, true));
    Is("SF EX Plus: Back to the practice point still has one (LB)", ToolHasInput(six, b, 0, kPointBackBit, true));
    Is("SF EX Plus: Fast forward has none (its right trigger is Heavy kick's)", !ToolHasInput(six, b, 0, kFastBit, true));

    // The same on the keyboard: R given to button 3
    b.key[0][b3] = SDL_SCANCODE_R;
    bool keys[SDL_SCANCODE_COUNT] = {};
    keys[SDL_SCANCODE_R] = true;
    const uint32_t held = BoundBits(six, b, 0, keys, nullptr);
    Is("R held: button 3", (held & 0x40) != 0);
    Is("R held: not Rewind", (held & kRewindBit) == 0);
    Is("SF EX Plus: Rewind has no key", !ToolHasInput(six, b, 0, kRewindBit, false));

    // A game of three buttons, the same layout (the collection's): button 4, which it hasn't got, on R and the trigger
    recomp::Bindings shared = recomp::DefaultBindings(three.table);
    shared.key[0][b4] = SDL_SCANCODE_R;
    shared.pad[0][b4] = leftTrigger;
    Is("three buttons: R is Rewind's", (BoundBits(three, shared, 0, keys, nullptr) & kRewindBit) != 0);
    Is("three buttons: Rewind has its button", ToolHasInput(three, shared, 0, kRewindBit, true));
    Is("three buttons: Rewind has its key", ToolHasInput(three, shared, 0, kRewindBit, false));

    // Rewind's key cleared: none
    shared.key[0][rewind3] = SDL_SCANCODE_UNKNOWN;
    Is("no key: Rewind has none", !ToolHasInput(three, shared, 0, kRewindBit, false));

    printf("tool buttons: %d checked, %d failed\n", checked, failed);
    return failed ? 1 : 0;
}
