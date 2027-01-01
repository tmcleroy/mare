// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The NAOMI games' Rewind (naomi/port/bindings.h) and their buttons, as tests/tool_buttons_test.cpp has the ZN games':
// Set up buttons giving Rewind's left trigger to a button leaves Rewind it, and the game with that button has it there
// (RewindHeld none), the games without it Rewind.
#include "../naomi/port/bindings.h"
#include "../naomi/recomp-common/button_panel.h"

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

int main() {
    const BoundTable &six = MakeBoundTable(2, "LP|MP|HP|LK|MK|HK");
    const BoundTable &two = MakeBoundTable(2, "Shot|Bomb");
    const int rewind = recomp::ActionNamed(six.table, kRewindAction), b3 = recomp::ActionNamed(six.table, "b3");
    Is("the table has Rewind and button 3", rewind >= 0 && b3 >= 0);
    Is("a game of two buttons has no button 3", recomp::ActionNamed(two.table, "b3") < 0);

    recomp::Bindings b = recomp::DefaultBindings(six.table);
    const recomp::PadInput was = b.pad[0][rewind];
    Is("Rewind has a gamepad input to begin with", was.button >= 0 || was.axis >= 0);
    const std::vector<recomp::sdl::ButtonGiven> given = {{b3, {was.button, was.axis, SDL_SCANCODE_UNKNOWN}}};
    recomp::sdl::ApplyButtonSetup(b, six.table, 0, true, given, [&](int action) { return action == rewind; });
    Is("button 3 has Rewind's input", b.pad[0][b3] == was);
    Is("Rewind keeps it in the file", b.pad[0][rewind] == was);
    Is("in this game Rewind has no button", !RewindHasInput(six, b, true));

    // The keyboard: Rewind's key given to button 3
    const SDL_Scancode key = b.key[0][rewind];
    b.key[0][b3] = key;
    bool keys[SDL_SCANCODE_COUNT] = {};
    if (key != SDL_SCANCODE_UNKNOWN) {
        keys[key] = true;
    }
    Is("Rewind has a key to begin with", key != SDL_SCANCODE_UNKNOWN);
    Is("its key held: not Rewind in this game", !RewindHeld(six, b, keys, nullptr));
    Is("its key held: button 3", (BoundBits(six, b, 0, keys, nullptr) & six.bits[b3]) != 0);

    // A game of two buttons, the same layout but no button 3: Rewind's
    const recomp::Bindings other = recomp::DefaultBindings(two.table);
    Is("two buttons: its key held is Rewind", RewindHeld(two, other, keys, nullptr));
    Is("two buttons: Rewind has its button", RewindHasInput(two, other, true));

    printf("NAOMI Rewind: %d checked, %d failed\n", checked, failed);
    return failed ? 1 : 0;
}
