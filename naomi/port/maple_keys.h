// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Event-driven Maple keyboard state for keyboard games (The Typing of the Dead):
// - Translates US keyboard key-downs to the Japanese Dreamcast keyboard (port/jp_keys.h) at key-down time, using
//   physical Shift for digits/punctuation and (Shift ^ CapsLock) for letters A-Z.
// - Queues key-downs in press order and emits at most one newly-pressed key per frame (60 keys/sec = 720 WPM),
//   so fast overlapping typing preserves press order and per-key Shift state, and sub-frame taps (down + up within
//   one frame) are never lost.
// - Releasing Shift before a shifted punctuation key no longer emits a spurious unshifted character.
// - Ignores MARE's own keys (Esc, F1-F12), Caps Lock's raw usage code (handled via SDL_KMOD_CAPS), Cmd shortcuts,
//   and Alt+Return (fullscreen).
#pragma once

#include "jp_keys.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

namespace port {

class MapleKeys {
public:
    static bool WantsKey(SDL_Scancode code, SDL_Keymod mod) {
        if (code < SDL_SCANCODE_A || code >= SDL_SCANCODE_LCTRL) {
            return false;
        }
        if (code == SDL_SCANCODE_ESCAPE || code == SDL_SCANCODE_CAPSLOCK ||
            (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12)) {
            return false;
        }
        if (mod & SDL_KMOD_GUI) {
            return false;
        }
        if (code == SDL_SCANCODE_RETURN && (mod & SDL_KMOD_ALT)) {
            return false;
        }
        return true;
    }

    static JpKey MapKey(SDL_Scancode code, SDL_Keymod mod) {
        const bool shift = (mod & (SDL_KMOD_LSHIFT | SDL_KMOD_RSHIFT)) != 0;
        const bool caps = (mod & SDL_KMOD_CAPS) != 0;
        if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) {
            return {static_cast<uint8_t>(code), shift != caps};
        }
        return UsToJp(static_cast<uint8_t>(code), shift);
    }

    void OnKeyDown(SDL_Scancode code, SDL_Keymod mod) {
        if (!WantsKey(code, mod)) {
            return;
        }
        const JpKey jp = MapKey(code, mod);
        m_pending.push_back({code, jp, false, false});
    }

    void OnKeyUp(SDL_Scancode code) {
        for (Entry &e : m_held) {
            if (e.scancode == code) {
                e.released = true;
            }
        }
        for (Entry &e : m_pending) {
            if (e.scancode == code) {
                e.released = true;
            }
        }
    }

    void Clear() {
        m_held.clear();
        m_pending.clear();
        std::memset(m_lastKeys, 0, sizeof m_lastKeys);
    }

    // Produce this frame's 6-key report and modifier byte for the Maple keyboard.
    // `rawMods`: current USB modifier bitmask (LCtrl=0x01, LShift=0x02, ..., RGUI=0x80).
    void Step(uint8_t &modifiers, uint8_t keys[6], uint8_t rawMods) {
        std::memset(keys, 0, 6);
        constexpr uint8_t kShifts = 0x22;

        // Drop keys that were released after having been presented for at least one frame.
        for (auto it = m_held.begin(); it != m_held.end();) {
            if (it->released && it->shown) {
                it = m_held.erase(it);
            } else {
                ++it;
            }
        }

        bool haveShift = false;
        bool wantShift = (rawMods & kShifts) != 0;

        if (!m_pending.empty()) {
            const uint8_t nextCode = m_pending.front().jp.code;
            // If this JP HID code is still held or was present in the previous frame's report (e.g. rapid double-tap
            // or overlapping keys mapping to the same JP key), leave it out this frame so the game sees a clean
            // release edge before the next press.
            bool collision = false;
            for (auto it = m_held.begin(); it != m_held.end();) {
                if (it->jp.code == nextCode) {
                    it = m_held.erase(it);
                    collision = true;
                } else {
                    ++it;
                }
            }
            for (int i = 0; i < 6 && !collision; i++) {
                if (m_lastKeys[i] == nextCode) {
                    collision = true;
                }
            }
            if (!collision) {
                Entry next = m_pending.front();
                m_pending.pop_front();
                if (m_held.size() >= 6) {
                    m_held.erase(m_held.begin());
                }
                wantShift = next.jp.shifted;
                haveShift = true;
                m_held.push_back(next);
            }
        }

        if (!haveShift && !m_held.empty()) {
            wantShift = m_held.back().jp.shifted;
        }

        for (size_t i = 0; i < m_held.size() && i < 6; i++) {
            keys[i] = m_held[i].jp.code;
            m_held[i].shown = true;
        }
        std::memcpy(m_lastKeys, keys, 6);
        modifiers = static_cast<uint8_t>((rawMods & ~kShifts) | (wantShift ? 0x02 : 0));
    }

private:
    struct Entry {
        SDL_Scancode scancode;
        JpKey jp;
        bool released;
        bool shown;
    };
    std::vector<Entry> m_held;
    std::deque<Entry> m_pending;
    uint8_t m_lastKeys[6] = {};
};

} // namespace port
