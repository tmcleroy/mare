// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// --key-script STEPS, for checks: pushes real SDL_EVENT_KEY_DOWN and SDL_EVENT_KEY_UP events into this window's own
// SDL event queue (never system-wide) and mirrors the held scancodes and modifier state for SDL_GetKeyboardState /
// SDL_GetModState readers. Steps are separated by ';':
//   frame:N       wait until the game's frame N
//   wait:N        wait N turns of the main loop
//   down:KEY      push SDL_EVENT_KEY_DOWN and mark KEY held
//   up:KEY        push SDL_EVENT_KEY_UP and release KEY
//   repeat:KEY    push SDL_EVENT_KEY_DOWN with repeat=true
//   tap:KEY       down:KEY for 2 turns, then up:KEY and wait 2 turns
//   fast:KEY      push down:KEY and up:KEY in the same turn (sub-frame tap)
//   caps:on|off   set SDL_KMOD_CAPS without a key event
//   type:TEXT     type ASCII TEXT with real key down/up events (and lshift where needed)
//   overlap:TEXT  fast overlapping typing (press next key while previous is still down)
//   autotype:on|fast|off  type words read from `word()` using real SDL key events
//   shot:PATH     write window screenshot to PATH
//   say:WORDS     print "key-script: WORDS" on stderr
//   look          print "key-script: look: ..." on stderr
//   quit          end the program cleanly
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace port {

class KeyScript {
public:
    std::function<std::string()> look;
    std::function<std::string()> word;

    bool On() const {
        return !m_steps.empty();
    }

    void Parse(const std::string &steps) {
        for (size_t from = 0; from <= steps.size();) {
            const size_t sep = steps.find(';', from);
            const std::string one = steps.substr(from, sep == std::string::npos ? std::string::npos : sep - from);
            if (!one.empty()) {
                m_steps.push_back(one);
            }
            if (sep == std::string::npos) {
                break;
            }
            from = sep + 1;
        }
    }

    const bool *Keys(const bool *real) {
        for (int i = 0; i < SDL_SCANCODE_COUNT; i++) {
            m_merged[static_cast<size_t>(i)] = (real && real[i]) || m_held[static_cast<size_t>(i)];
        }
        return m_merged.data();
    }

    SDL_Keymod Mods(SDL_Keymod real) const {
        return static_cast<SDL_Keymod>((real & ~kManagedMods) | m_mods);
    }

    void Turn(SDL_Window *window, std::string &shot, bool &quit, uint64_t frame) {
        if (!On() || !shot.empty()) {
            return;
        }
        m_window = window;

        // Run any queued micro-actions first (from tap:, type:, overlap:, autotype:)
        if (!m_queue.empty()) {
            const Micro m = m_queue.front();
            m_queue.pop_front();
            ExecMicro(m);
            // If the next micro-action is marked sameTurn, execute it immediately (e.g. fast:KEY, shift+key)
            while (!m_queue.empty() && m_queue.front().sameTurn) {
                const Micro next = m_queue.front();
                m_queue.pop_front();
                ExecMicro(next);
            }
            return;
        }

        // Auto-type words from RAM when enabled and queue is idle
        if (m_autotype != AutoMode::Off && word) {
            if (m_autoCooldown > 0) {
                m_autoCooldown--;
            } else {
                const std::string w = word();
                if (!w.empty()) {
                    fprintf(stderr, "key-script: autotype frame=%llu word=\"%s\"\n",
                            static_cast<unsigned long long>(frame), w.c_str());
                    if (m_autotype == AutoMode::Fast) {
                        QueueOverlap(w);
                    } else {
                        QueueType(w);
                    }
                    m_autoCooldown = 8;
                    return;
                }
            }
        }

        if (frame < m_untilFrame) {
            return;
        }
        if (m_wait > 0) {
            m_wait--;
            return;
        }
        if (m_at >= m_steps.size()) {
            return;
        }

        const std::string step = m_steps[m_at++];
        if (step.compare(0, 6, "frame:") == 0) {
            m_untilFrame = std::strtoull(step.c_str() + 6, nullptr, 10);
        } else if (step.compare(0, 5, "wait:") == 0) {
            m_wait = std::atoi(step.c_str() + 5);
        } else if (step.compare(0, 5, "down:") == 0) {
            PushKey(ParseKey(step.substr(5)), true, false);
        } else if (step.compare(0, 3, "up:") == 0) {
            PushKey(ParseKey(step.substr(3)), false, false);
        } else if (step.compare(0, 7, "repeat:") == 0) {
            PushKey(ParseKey(step.substr(7)), true, true);
        } else if (step.compare(0, 4, "tap:") == 0) {
            const SDL_Scancode sc = ParseKey(step.substr(4));
            m_queue.push_back({Micro::Down, sc, false});
            m_queue.push_back({Micro::Wait, SDL_SCANCODE_UNKNOWN, false});
            m_queue.push_back({Micro::Up, sc, false});
            m_queue.push_back({Micro::Wait, SDL_SCANCODE_UNKNOWN, false});
        } else if (step.compare(0, 5, "fast:") == 0) {
            const SDL_Scancode sc = ParseKey(step.substr(5));
            PushKey(sc, true, false);
            PushKey(sc, false, false);
        } else if (step.compare(0, 5, "caps:") == 0) {
            const std::string v = step.substr(5);
            if (v == "on") {
                m_mods = static_cast<SDL_Keymod>(m_mods | SDL_KMOD_CAPS);
            } else {
                m_mods = static_cast<SDL_Keymod>(m_mods & ~SDL_KMOD_CAPS);
            }
        } else if (step.compare(0, 5, "type:") == 0) {
            QueueType(step.substr(5));
        } else if (step.compare(0, 8, "overlap:") == 0) {
            QueueOverlap(step.substr(8));
        } else if (step.compare(0, 9, "autotype:") == 0) {
            const std::string v = step.substr(9);
            m_autotype = v == "fast" ? AutoMode::Fast : v == "on" ? AutoMode::Normal : AutoMode::Off;
            m_autoCooldown = 0;
        } else if (step.compare(0, 5, "shot:") == 0) {
            shot = step.substr(5);
        } else if (step.compare(0, 4, "say:") == 0) {
            fprintf(stderr, "key-script: %s\n", step.c_str() + 4);
        } else if (step == "look") {
            fprintf(stderr, "key-script: look: %s\n", look ? look().c_str() : "");
        } else if (step == "quit") {
            quit = true;
        } else {
            fprintf(stderr, "key-script: unknown step: %s\n", step.c_str());
        }
    }

private:
    enum class AutoMode { Off, Normal, Fast };
    struct Micro {
        enum Kind { Down, Up, Wait } kind;
        SDL_Scancode sc;
        bool sameTurn;
    };
    static constexpr SDL_Keymod kManagedMods = static_cast<SDL_Keymod>(
        SDL_KMOD_LSHIFT | SDL_KMOD_RSHIFT | SDL_KMOD_LCTRL | SDL_KMOD_RCTRL |
        SDL_KMOD_LALT | SDL_KMOD_RALT | SDL_KMOD_LGUI | SDL_KMOD_RGUI | SDL_KMOD_CAPS);

    SDL_Window *m_window = nullptr;
    std::vector<std::string> m_steps;
    size_t m_at = 0;
    uint64_t m_untilFrame = 0;
    int m_wait = 0;
    AutoMode m_autotype = AutoMode::Off;
    int m_autoCooldown = 0;
    std::deque<Micro> m_queue;
    std::array<bool, SDL_SCANCODE_COUNT> m_held{};
    std::array<bool, SDL_SCANCODE_COUNT> m_merged{};
    SDL_Keymod m_mods = SDL_KMOD_NONE;

    void ExecMicro(const Micro &m) {
        if (m.kind == Micro::Down) {
            PushKey(m.sc, true, false);
        } else if (m.kind == Micro::Up) {
            PushKey(m.sc, false, false);
        }
    }

    static SDL_Keymod ModBit(SDL_Scancode sc) {
        switch (sc) {
        case SDL_SCANCODE_LSHIFT: return SDL_KMOD_LSHIFT;
        case SDL_SCANCODE_RSHIFT: return SDL_KMOD_RSHIFT;
        case SDL_SCANCODE_LCTRL: return SDL_KMOD_LCTRL;
        case SDL_SCANCODE_RCTRL: return SDL_KMOD_RCTRL;
        case SDL_SCANCODE_LALT: return SDL_KMOD_LALT;
        case SDL_SCANCODE_RALT: return SDL_KMOD_RALT;
        case SDL_SCANCODE_LGUI: return SDL_KMOD_LGUI;
        case SDL_SCANCODE_RGUI: return SDL_KMOD_RGUI;
        default: return SDL_KMOD_NONE;
        }
    }

    void PushKey(SDL_Scancode sc, bool down, bool repeat) {
        if (sc == SDL_SCANCODE_UNKNOWN || sc >= SDL_SCANCODE_COUNT) {
            return;
        }
        if (!repeat) {
            m_held[static_cast<size_t>(sc)] = down;
            const SDL_Keymod bit = ModBit(sc);
            if (bit != SDL_KMOD_NONE) {
                m_mods = down ? static_cast<SDL_Keymod>(m_mods | bit) : static_cast<SDL_Keymod>(m_mods & ~bit);
            } else if (sc == SDL_SCANCODE_CAPSLOCK && down) {
                m_mods = static_cast<SDL_Keymod>(m_mods ^ SDL_KMOD_CAPS);
            }
        }
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.common.timestamp = SDL_GetTicksNS();
        e.key.windowID = m_window ? SDL_GetWindowID(m_window) : 0;
        e.key.scancode = sc;
        e.key.key = SDL_GetKeyFromScancode(sc, m_mods, false);
        e.key.mod = m_mods;
        e.key.down = down;
        e.key.repeat = repeat;
        SDL_PushEvent(&e);
    }

    static bool CharToKey(char c, SDL_Scancode &sc, bool &shift) {
        shift = false;
        if (c >= 'a' && c <= 'z') {
            sc = static_cast<SDL_Scancode>(SDL_SCANCODE_A + (c - 'a'));
            return true;
        }
        if (c >= 'A' && c <= 'Z') {
            sc = static_cast<SDL_Scancode>(SDL_SCANCODE_A + (c - 'A'));
            shift = true;
            return true;
        }
        if (c >= '1' && c <= '9') {
            sc = static_cast<SDL_Scancode>(SDL_SCANCODE_1 + (c - '1'));
            return true;
        }
        if (c == '0') {
            sc = SDL_SCANCODE_0;
            return true;
        }
        struct Map { char c; SDL_Scancode sc; bool shift; };
        static const Map kMap[] = {
            {' ', SDL_SCANCODE_SPACE, false},      {'\n', SDL_SCANCODE_RETURN, false},
            {'!', SDL_SCANCODE_1, true},           {'@', SDL_SCANCODE_2, true},
            {'#', SDL_SCANCODE_3, true},           {'$', SDL_SCANCODE_4, true},
            {'%', SDL_SCANCODE_5, true},           {'^', SDL_SCANCODE_6, true},
            {'&', SDL_SCANCODE_7, true},           {'*', SDL_SCANCODE_8, true},
            {'(', SDL_SCANCODE_9, true},           {')', SDL_SCANCODE_0, true},
            {'-', SDL_SCANCODE_MINUS, false},      {'_', SDL_SCANCODE_MINUS, true},
            {'=', SDL_SCANCODE_EQUALS, false},     {'+', SDL_SCANCODE_EQUALS, true},
            {'[', SDL_SCANCODE_LEFTBRACKET, false},{'{', SDL_SCANCODE_LEFTBRACKET, true},
            {']', SDL_SCANCODE_RIGHTBRACKET, false},{'}', SDL_SCANCODE_RIGHTBRACKET, true},
            {'\\', SDL_SCANCODE_BACKSLASH, false}, {'|', SDL_SCANCODE_BACKSLASH, true},
            {';', SDL_SCANCODE_SEMICOLON, false},  {':', SDL_SCANCODE_SEMICOLON, true},
            {'\'', SDL_SCANCODE_APOSTROPHE, false},{'"', SDL_SCANCODE_APOSTROPHE, true},
            {'`', SDL_SCANCODE_GRAVE, false},      {'~', SDL_SCANCODE_GRAVE, true},
            {',', SDL_SCANCODE_COMMA, false},      {'<', SDL_SCANCODE_COMMA, true},
            {'.', SDL_SCANCODE_PERIOD, false},     {'>', SDL_SCANCODE_PERIOD, true},
            {'/', SDL_SCANCODE_SLASH, false},      {'?', SDL_SCANCODE_SLASH, true},
        };
        for (const auto &m : kMap) {
            if (m.c == c) {
                sc = m.sc;
                shift = m.shift;
                return true;
            }
        }
        return false;
    }

    void QueueType(const std::string &text) {
        for (char c : text) {
            SDL_Scancode sc = SDL_SCANCODE_UNKNOWN;
            bool shift = false;
            if (!CharToKey(c, sc, shift)) {
                continue;
            }
            if (shift) {
                m_queue.push_back({Micro::Down, SDL_SCANCODE_LSHIFT, false});
                m_queue.push_back({Micro::Down, sc, true});
            } else {
                m_queue.push_back({Micro::Down, sc, false});
            }
            m_queue.push_back({Micro::Wait, SDL_SCANCODE_UNKNOWN, false});
            m_queue.push_back({Micro::Up, sc, false});
            if (shift) {
                m_queue.push_back({Micro::Up, SDL_SCANCODE_LSHIFT, true});
            }
            m_queue.push_back({Micro::Wait, SDL_SCANCODE_UNKNOWN, false});
        }
    }

    // Fast overlapping typing: presses each key while the previous key is still down (2-key rollover),
    // and handles same-key repeats with a 1-frame release.
    void QueueOverlap(const std::string &text) {
        SDL_Scancode prev = SDL_SCANCODE_UNKNOWN;
        bool prevShift = false;
        for (char c : text) {
            SDL_Scancode sc = SDL_SCANCODE_UNKNOWN;
            bool shift = false;
            if (!CharToKey(c, sc, shift)) {
                continue;
            }
            if (prev == sc) {
                m_queue.push_back({Micro::Up, prev, false});
                if (prevShift && !shift) {
                    m_queue.push_back({Micro::Up, SDL_SCANCODE_LSHIFT, true});
                    prevShift = false;
                }
                prev = SDL_SCANCODE_UNKNOWN;
            }
            if (shift && !prevShift) {
                m_queue.push_back({Micro::Down, SDL_SCANCODE_LSHIFT, false});
                m_queue.push_back({Micro::Down, sc, true});
                prevShift = true;
            } else if (!shift && prevShift) {
                m_queue.push_back({Micro::Up, SDL_SCANCODE_LSHIFT, false});
                m_queue.push_back({Micro::Down, sc, true});
                prevShift = false;
            } else {
                m_queue.push_back({Micro::Down, sc, false});
            }
            if (prev != SDL_SCANCODE_UNKNOWN) {
                m_queue.push_back({Micro::Up, prev, false});
            }
            prev = sc;
        }
        if (prev != SDL_SCANCODE_UNKNOWN) {
            m_queue.push_back({Micro::Up, prev, false});
        }
        if (prevShift) {
            m_queue.push_back({Micro::Up, SDL_SCANCODE_LSHIFT, true});
        }
    }

    static SDL_Scancode ParseKey(const std::string &name) {
        std::string s = name;
        for (char &c : s) {
            c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        }
        if (s.size() == 1 && s[0] >= 'a' && s[0] <= 'z') {
            return static_cast<SDL_Scancode>(SDL_SCANCODE_A + (s[0] - 'a'));
        }
        if (s.size() == 1 && s[0] >= '1' && s[0] <= '9') {
            return static_cast<SDL_Scancode>(SDL_SCANCODE_1 + (s[0] - '1'));
        }
        if (s == "0") return SDL_SCANCODE_0;
        if (s == "return" || s == "enter") return SDL_SCANCODE_RETURN;
        if (s == "kp_enter") return SDL_SCANCODE_KP_ENTER;
        if (s == "escape" || s == "esc") return SDL_SCANCODE_ESCAPE;
        if (s == "backspace") return SDL_SCANCODE_BACKSPACE;
        if (s == "tab") return SDL_SCANCODE_TAB;
        if (s == "space") return SDL_SCANCODE_SPACE;
        if (s == "minus") return SDL_SCANCODE_MINUS;
        if (s == "equals") return SDL_SCANCODE_EQUALS;
        if (s == "lbracket") return SDL_SCANCODE_LEFTBRACKET;
        if (s == "rbracket") return SDL_SCANCODE_RIGHTBRACKET;
        if (s == "backslash") return SDL_SCANCODE_BACKSLASH;
        if (s == "semicolon") return SDL_SCANCODE_SEMICOLON;
        if (s == "apostrophe" || s == "quote") return SDL_SCANCODE_APOSTROPHE;
        if (s == "grave") return SDL_SCANCODE_GRAVE;
        if (s == "comma") return SDL_SCANCODE_COMMA;
        if (s == "period") return SDL_SCANCODE_PERIOD;
        if (s == "slash") return SDL_SCANCODE_SLASH;
        if (s == "caps" || s == "capslock") return SDL_SCANCODE_CAPSLOCK;
        if (s == "up") return SDL_SCANCODE_UP;
        if (s == "down") return SDL_SCANCODE_DOWN;
        if (s == "left") return SDL_SCANCODE_LEFT;
        if (s == "right") return SDL_SCANCODE_RIGHT;
        if (s == "delete") return SDL_SCANCODE_DELETE;
        if (s == "lshift") return SDL_SCANCODE_LSHIFT;
        if (s == "rshift") return SDL_SCANCODE_RSHIFT;
        if (s == "lctrl") return SDL_SCANCODE_LCTRL;
        if (s == "rctrl") return SDL_SCANCODE_RCTRL;
        if (s == "lalt") return SDL_SCANCODE_LALT;
        if (s == "ralt") return SDL_SCANCODE_RALT;
        if (s == "lgui") return SDL_SCANCODE_LGUI;
        if (s == "rgui") return SDL_SCANCODE_RGUI;
        if (s.size() >= 2 && s[0] == 'f') {
            const int n = std::atoi(s.c_str() + 1);
            if (n >= 1 && n <= 12) {
                return static_cast<SDL_Scancode>(SDL_SCANCODE_F1 + (n - 1));
            }
        }
        return SDL_GetScancodeFromName(name.c_str());
    }
};

} // namespace port
