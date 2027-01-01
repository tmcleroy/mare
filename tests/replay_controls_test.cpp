// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The replay viewer's shoulder buttons (frontend/replay_controls.h), with SDL's virtual gamepad: pressed and let go, the round before
// or after; held with left or right, seeking faster, and then no round.
#include "../frontend/replay_controls.h"

#include <cstdio>

using namespace port;
using V = ReplayViewer;

static int failed = 0;
static void Check(bool good, const char *what) {
    printf("  %s   %s\n", good ? "ok" : "FAILED", what);
    failed += !good;
}

int main() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        printf("no gamepads here: %s\n", SDL_GetError());
        return 1;
    }
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.vendor_id = desc.product_id = 1;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    SDL_Gamepad *pad = SDL_OpenGamepad(SDL_AttachVirtualJoystick(&desc));
    SDL_Gamepad *pads[2] = {pad, nullptr};
    const ReplayControls::Bound none[2] = {};
    V viewer;
    ReplayControls controls;
    const auto set = [&](SDL_GamepadButton button, bool down) { SDL_SetJoystickVirtualButton(SDL_GetGamepadJoystick(pad), button, down); };
    // So many ticks: all that was held in any of them, and in how many a round was asked for
    int rounds = 0;
    const auto ticks = [&](int n) {
        uint32_t all = 0;
        for (; n > 0; n--) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                controls.Event(e, viewer);
            }
            const uint32_t held = controls.Held(viewer, pads, none);
            rounds += (held & (V::kPrevious | V::kNext)) != 0;
            all |= held;
        }
        return all;
    };
    const auto RB = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, LB = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, right = SDL_GAMEPAD_BUTTON_DPAD_RIGHT, left = SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    ticks(3);
    set(RB, true);
    Check(!(ticks(5) & V::kNext), "RB down: nothing yet");
    set(RB, false);
    Check((ticks(5) & (V::kNext | V::kPrevious)) == V::kNext && rounds == 1, "let go: the next round, once");
    rounds = 0;
    set(LB, true);
    ticks(5);
    set(LB, false);
    Check((ticks(5) & (V::kNext | V::kPrevious)) == V::kPrevious && rounds == 1, "LB: the round before, once");
    rounds = 0;
    set(RB, true);
    ticks(3);
    set(right, true);
    Check((ticks(3) & (V::kFaster | V::kOn)) == (V::kFaster | V::kOn), "RB and right: faster, on");
    set(right, false);
    ticks(2);
    set(RB, false);
    ticks(5);
    Check(rounds == 0, "... and no round when let go");
    set(left, true);
    ticks(2);
    set(LB, true);
    Check((ticks(3) & (V::kFaster | V::kBack)) == (V::kFaster | V::kBack), "left, then LB: faster, back");
    set(LB, false);
    Check(!(ticks(1) & V::kFaster) && rounds == 0, "LB let go first: as fast as before, no round");
    set(left, false);
    ticks(5);
    set(RB, true);
    ticks(60);
    set(RB, false);
    ticks(5);
    Check(rounds == 0, "RB held for a second and let go: nothing");
    // (pressed and let go between two ticks)
    set(RB, true);
    SDL_UpdateJoysticks();
    set(RB, false);
    SDL_UpdateJoysticks();
    ticks(3);
    Check(rounds == 1, "a very short press is a round too");
    rounds = 0;
    set(RB, true);
    ticks(2);
    controls.Begin();
    ticks(2);
    set(RB, false);
    ticks(3);
    Check(rounds == 0, "held since the menu was closed: nothing");
    failed ? printf("replay controls: %d FAILED\n", failed) : printf("replay controls: ok\n");
    SDL_Quit();
    return failed ? 1 : 0;
}
