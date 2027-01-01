// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Unit tests for port/maple_keys.h (event-driven US->JP Maple keyboard state for The Typing of the Dead).
#include "../port/maple_keys.h"

#include <cstdio>
#include <cstdlib>

namespace {

int fails = 0;

void Check(bool ok, const char *what) {
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        fails++;
    }
}

bool HasKey(const uint8_t keys[6], uint8_t code) {
    for (int i = 0; i < 6; i++) {
        if (keys[i] == code) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    // 1. Letters: lower, Shift upper, Caps Lock upper, Caps Lock + Shift lower
    {
        for (int i = 0; i < 26; i++) {
            const SDL_Scancode sc = static_cast<SDL_Scancode>(SDL_SCANCODE_A + i);
            const auto lo = port::MapleKeys::MapKey(sc, SDL_KMOD_NONE);
            const auto sh = port::MapleKeys::MapKey(sc, SDL_KMOD_LSHIFT);
            const auto ca = port::MapleKeys::MapKey(sc, SDL_KMOD_CAPS);
            const auto cs = port::MapleKeys::MapKey(sc, static_cast<SDL_Keymod>(SDL_KMOD_CAPS | SDL_KMOD_RSHIFT));
            Check(lo.code == sc && !lo.shifted, "letter lowercase");
            Check(sh.code == sc && sh.shifted, "letter Shift uppercase");
            Check(ca.code == sc && ca.shifted, "letter CapsLock uppercase");
            Check(cs.code == sc && !cs.shifted, "letter CapsLock+Shift lowercase");
        }
    }

    // 2. Digits: unaffected by Caps Lock
    {
        for (int sc = SDL_SCANCODE_1; sc <= SDL_SCANCODE_0; sc++) {
            const auto d = port::MapleKeys::MapKey(static_cast<SDL_Scancode>(sc), SDL_KMOD_CAPS);
            Check(d.code == sc && !d.shifted, "digit unaffected by CapsLock");
        }
    }

    // 3. Punctuation marks TOTD asks for: US -> JP Dreamcast keyboard
    {
        struct Case { SDL_Scancode sc; SDL_Keymod mod; uint8_t jpCode; bool jpShift; const char *name; };
        const Case cases[] = {
            {SDL_SCANCODE_SPACE, SDL_KMOD_NONE, 44, false, "Space"},
            {SDL_SCANCODE_RETURN, SDL_KMOD_NONE, 40, false, "Return"},
            {SDL_SCANCODE_BACKSPACE, SDL_KMOD_NONE, 42, false, "Backspace"},
            {SDL_SCANCODE_1, SDL_KMOD_LSHIFT, 30, true, "!"},
            {SDL_SCANCODE_APOSTROPHE, SDL_KMOD_LSHIFT, 31, true, "\""},
            {SDL_SCANCODE_3, SDL_KMOD_LSHIFT, 32, true, "#"},
            {SDL_SCANCODE_4, SDL_KMOD_LSHIFT, 33, true, "$"},
            {SDL_SCANCODE_5, SDL_KMOD_LSHIFT, 34, true, "%"},
            {SDL_SCANCODE_7, SDL_KMOD_LSHIFT, 35, true, "&"},
            {SDL_SCANCODE_APOSTROPHE, SDL_KMOD_NONE, 36, true, "'"},
            {SDL_SCANCODE_9, SDL_KMOD_LSHIFT, 37, true, "("},
            {SDL_SCANCODE_0, SDL_KMOD_LSHIFT, 38, true, ")"},
            {SDL_SCANCODE_8, SDL_KMOD_LSHIFT, 52, true, "*"},
            {SDL_SCANCODE_COMMA, SDL_KMOD_NONE, 54, false, ","},
            {SDL_SCANCODE_MINUS, SDL_KMOD_NONE, 45, false, "-"},
            {SDL_SCANCODE_PERIOD, SDL_KMOD_NONE, 55, false, "."},
            {SDL_SCANCODE_SLASH, SDL_KMOD_NONE, 56, false, "/"},
            {SDL_SCANCODE_SEMICOLON, SDL_KMOD_LSHIFT, 52, false, ":"},
            {SDL_SCANCODE_SLASH, SDL_KMOD_LSHIFT, 56, true, "?"},
            {SDL_SCANCODE_2, SDL_KMOD_LSHIFT, 47, false, "@"},
        };
        for (const auto &c : cases) {
            const auto jp = port::MapleKeys::MapKey(c.sc, c.mod);
            Check(jp.code == c.jpCode && jp.shifted == c.jpShift, c.name);
        }
    }

    // 4. Sub-frame tap (down + up before Step) is delivered for 1 frame, then released
    {
        port::MapleKeys mk;
        uint8_t mods = 0, keys[6] = {};
        mk.OnKeyDown(SDL_SCANCODE_B, SDL_KMOD_NONE);
        mk.OnKeyUp(SDL_SCANCODE_B);
        mk.Step(mods, keys, 0);
        Check(keys[0] == SDL_SCANCODE_B && mods == 0, "sub-frame tap delivered on frame 1");
        mk.Step(mods, keys, 0);
        Check(keys[0] == 0, "sub-frame tap released on frame 2");
    }

    // 5. Fast overlapping typing preserves press order ('t' then 'a' even though scancode(a) < scancode(t))
    {
        port::MapleKeys mk;
        uint8_t mods = 0, keys[6] = {};
        mk.OnKeyDown(SDL_SCANCODE_T, SDL_KMOD_NONE);
        mk.OnKeyDown(SDL_SCANCODE_A, SDL_KMOD_NONE);
        mk.Step(mods, keys, 0);
        Check(keys[0] == SDL_SCANCODE_T && keys[1] == 0, "press order: T first");
        mk.Step(mods, keys, 0);
        Check(HasKey(keys, SDL_SCANCODE_T) && HasKey(keys, SDL_SCANCODE_A), "press order: A added second");
    }

    // 6. Overlapping Shift-conflicting keys: "'" (JP Shift+7) followed by "s" (unshifted) while "'" still held
    {
        port::MapleKeys mk;
        uint8_t mods = 0, keys[6] = {};
        mk.OnKeyDown(SDL_SCANCODE_APOSTROPHE, SDL_KMOD_NONE);
        mk.Step(mods, keys, 0);
        Check(keys[0] == 36 && (mods & 0x02) != 0, "apostrophe sends JP Shift+7");
        mk.OnKeyDown(SDL_SCANCODE_S, SDL_KMOD_NONE);
        mk.Step(mods, keys, 0);
        Check(HasKey(keys, SDL_SCANCODE_S) && (mods & 0x02) == 0, "overlapping 's' clears Shift for s");
    }

    // 7. Releasing Shift before '"' key up does NOT emit spurious "'"
    {
        port::MapleKeys mk;
        uint8_t mods = 0, keys[6] = {};
        mk.OnKeyDown(SDL_SCANCODE_APOSTROPHE, SDL_KMOD_LSHIFT);
        mk.Step(mods, keys, 0x02);
        Check(keys[0] == 31 && (mods & 0x02) != 0, "quote sends JP Shift+2");
        // Shift released while apostrophe still held: rawMods=0
        mk.Step(mods, keys, 0x00);
        Check(keys[0] == 31 && (mods & 0x02) != 0, "quote stays JP Shift+2 after early Shift release");
        mk.OnKeyUp(SDL_SCANCODE_APOSTROPHE);
        mk.Step(mods, keys, 0x00);
        Check(keys[0] == 0, "quote released cleanly");
    }

    // 8. Rapid double-tap gets a release frame between presses
    {
        port::MapleKeys mk;
        uint8_t mods = 0, keys[6] = {};
        mk.OnKeyDown(SDL_SCANCODE_E, SDL_KMOD_NONE);
        mk.Step(mods, keys, 0);
        Check(keys[0] == SDL_SCANCODE_E, "double-tap first E");
        mk.OnKeyUp(SDL_SCANCODE_E);
        mk.OnKeyDown(SDL_SCANCODE_E, SDL_KMOD_NONE);
        mk.Step(mods, keys, 0);
        Check(keys[0] == 0, "double-tap release gap");
        mk.Step(mods, keys, 0);
        Check(keys[0] == SDL_SCANCODE_E, "double-tap second E");
    }

    // 9. Ignored keys: Esc, F1..F12, CapsLock raw, Cmd+A, Alt+Return
    {
        Check(!port::MapleKeys::WantsKey(SDL_SCANCODE_ESCAPE, SDL_KMOD_NONE), "ignore Escape");
        Check(!port::MapleKeys::WantsKey(SDL_SCANCODE_F1, SDL_KMOD_NONE), "ignore F1");
        Check(!port::MapleKeys::WantsKey(SDL_SCANCODE_F12, SDL_KMOD_NONE), "ignore F12");
        Check(!port::MapleKeys::WantsKey(SDL_SCANCODE_CAPSLOCK, SDL_KMOD_NONE), "ignore raw CapsLock");
        Check(!port::MapleKeys::WantsKey(SDL_SCANCODE_A, SDL_KMOD_LGUI), "ignore Cmd+A");
        Check(!port::MapleKeys::WantsKey(SDL_SCANCODE_RETURN, SDL_KMOD_LALT), "ignore Alt+Return");
        Check(port::MapleKeys::WantsKey(SDL_SCANCODE_RETURN, SDL_KMOD_NONE), "allow Return");
    }

    // 10. Clear() drops held/pending keys (menu isolation)
    {
        port::MapleKeys mk;
        uint8_t mods = 0, keys[6] = {};
        mk.OnKeyDown(SDL_SCANCODE_A, SDL_KMOD_NONE);
        mk.Clear();
        mk.Step(mods, keys, 0);
        Check(keys[0] == 0, "Clear drops pending keys");
    }

    if (fails) {
        fprintf(stderr, "maple_keys_test: %d failed\n", fails);
        return 1;
    }
    printf("maple_keys_test: all passed\n");
    return 0;
}
