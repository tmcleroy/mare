// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The names of the buttons on what the player used last (frontend/pad_in_use.h), with SDL's virtual gamepads of each kind.
#include "../frontend/pad_in_use.h"

#include <cstdio>

using namespace port;

static int failed = 0, checked = 0;
static void Is(const char *what, const std::string &got, const std::string &wanted) {
    checked++;
    if (got != wanted) {
        failed++;
        printf("FAILED: %s: \"%s\", not \"%s\"\n", what, got.c_str(), wanted.c_str());
    }
}

struct Input {
    int button = -1, axis = -1;
};
struct TestBindings {
    SDL_Scancode key[2][1] = {};
    Input pad[2][1] = {};
};

static SDL_Gamepad *Plug(Uint16 vendor, Uint16 product, const char *name) {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = 15;
    desc.vendor_id = vendor;
    desc.product_id = product;
    desc.name = name;
    return SDL_OpenGamepad(SDL_AttachVirtualJoystick(&desc));
}
static SDL_Event Button(SDL_Gamepad *pad) {
    SDL_Event e{};
    e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    e.gbutton.which = SDL_GetGamepadID(pad);
    return e;
}
static SDL_Event Key(SDL_Keymod mod = SDL_KMOD_NONE) {
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.scancode = SDL_SCANCODE_A;
    e.key.mod = mod;
    return e;
}

int main() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        printf("no SDL gamepads here: %s\n", SDL_GetError());
        return 1;
    }
    struct Kind {
        const char *name;
        Uint16 vendor, product;
        const char *menu, *leave, *stay, *reset, *rematch;
    };
    const Kind kinds[] = {
        {"Xbox Series", 0x045e, 0x0b12, "Menu and View", "A", "B", "X", "Y"},
        {"PlayStation 5", 0x054c, 0x0ce6, "Options and Create", "cross", "circle", "square", "triangle"},
        {"PlayStation 4", 0x054c, 0x09cc, "Options and Share", "cross", "circle", "square", "triangle"},
        {"Switch Pro", 0x057e, 0x2009, "+ and -", "B", "A", "Y", "X"},
        {"unknown", 0x1234, 0x5678, "Menu and View", "A", "B", "X", "Y"},
    };
    TestBindings none;
    for (const Kind &kind : kinds) {
        SDL_Gamepad *pad = Plug(kind.vendor, kind.product, kind.name);
        if (!pad) {
            printf("FAILED: %s: %s\n", kind.name, SDL_GetError());
            return 1;
        }
        SDL_Gamepad *const pads[2] = {pad, nullptr};
        PadInUse used;
        // (nothing used yet: the gamepad there is)
        MatchNames names = MatchNamesOf(used.Now(pad), none, 0, 2, pads);
        Is(kind.name, names.menu, kind.menu);
        Is(kind.name, names.leave, kind.leave);
        Is(kind.name, names.stay, kind.stay);
        Is(kind.name, names.reset, kind.reset);
        Is(kind.name, names.rematch, kind.rematch);
        Is(kind.name, names.chat, "Right stick click");
        // a key pressed: the keyboard's; a shortcut is not the keyboard taken up; the pad again: the pad's
        used.Event(Key());
        names = MatchNamesOf(used.Now(pad), none, 0, 2, pads);
        Is("after a key", names.menu + names.leave + names.stay + names.reset + names.rematch + names.chat, "EscEnterEscRMT");
        used.Event(Button(pad));
        used.Event(Key(SDL_KMOD_LALT));
        Is("after a button", MatchNamesOf(used.Now(pad), none, 0, 2, pads).leave, kind.leave);
        SDL_CloseGamepad(pad);
    }
    // The player's own Open the menu: named as on the pad in use, and its own player's only
    SDL_Gamepad *xbox = Plug(0x045e, 0x0b12, "one"), *sony = Plug(0x054c, 0x0ce6, "two");
    SDL_Gamepad *const pads[2] = {xbox, sony};
    TestBindings own;
    own.key[0][0] = SDL_SCANCODE_6;
    own.pad[0][0] = {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, -1};
    own.pad[1][0] = {-1, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
    PadInUse used;
    const auto menu = [&](int at) { return MenuPressName(used.Now(xbox), own, at, 2, pads); };
    Is("own, player 1's", menu(0), "LB");
    used.Event(Button(sony));
    Is("own, player 2's", menu(0), "R2");
    own.pad[1][0] = {SDL_GAMEPAD_BUTTON_MISC1, -1};
    Is("own, a button with no sure name", menu(0), "Options and Create");
    own.pad[1][0] = {};
    Is("own, none on this pad", menu(0), "Options and Create");
    Is("a game without the row", menu(-1), "Options and Create");
    used.Event(Key());
    Is("own key", menu(0), "6");
    own.key[0][0] = SDL_SCANCODE_UNKNOWN;
    Is("no key of their own", menu(0), "Esc");
    // The pad in use taken away: the other one's, or the keyboard's
    used.Event(Button(sony));
    SDL_Event gone{};
    gone.type = SDL_EVENT_GAMEPAD_REMOVED;
    gone.gdevice.which = SDL_GetGamepadID(sony);
    used.Event(gone);
    Is("taken away, another there", used.Now(xbox).Name(PadKey::A, "Enter"), "A");
    Is("taken away, none left", used.Now(nullptr).Name(PadKey::A, "Enter"), "Enter");
    printf("pad names: %d checks, %d failed\n", checked, failed);
    SDL_Quit();
    return failed != 0;
}
