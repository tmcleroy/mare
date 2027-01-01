// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// --pad-script STEPS, for checks: a virtual gamepad (SDL's own, an Xbox one), the only one the game takes, whose
// buttons the steps press, so that the menu and the game are tried as a player with a gamepad tries them: the events
// go the whole way, SDL's, the menu's chord and its held buttons, a Controls row listening (tools/check_menu_pad.sh).
// The steps, one after the other, comma between them, each counted in turns of the main loop (a frame shown):
//   NAME          a button pressed: down 4 turns, then up for 8 (SDL's names: a b x y back start leftshoulder
//                 rightshoulder dpup dpdown dpleft dpright, and the triggers lefttrigger righttrigger)
//   NAME+NAME     two together (start+back: the menu's chord)
//   NAME*N        held N turns, then let go
//   wait:N        N turns of nothing
//   frame:N       nothing until the game's own frame N (past its loading: the first step of a script, often)
//   shot:PATH     the window as it is shown, into PATH (as --window-shot)
//   say:WORDS     WORDS on stderr, as "pad-script: WORDS" (where a check's log is to be cut)
//   seek:TEXT     down pressed until the row chosen begins with TEXT (as the look line has it), 80 times at most
//   tab:NAME      RB pressed until the tab shown is NAME, 20 times at most
//   look          what is shown, on stderr: "pad-script: look: " and the menu's line (Menu::Line), or "menu closed"
//   quit          the game ends, as if closed
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace port {

class PadScript {
public:
    std::function<std::string()> look; // (the look step's line: the program's)
    bool On() const {
        return !m_steps.empty() || m_joystick;
    }
    void Parse(const std::string &steps) {
        for (size_t from = 0; from <= steps.size();) {
            const size_t comma = steps.find(',', from);
            const std::string one = steps.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
            if (!one.empty()) {
                m_steps.push_back(one);
            }
            if (comma == std::string::npos) {
                break;
            }
            from = comma + 1;
        }
    }
    // The virtual gamepad plugged in (once SDL's gamepads are up): its id, the only one to seat
    SDL_JoystickID Attach() {
        if (m_id || m_steps.empty()) {
            return m_id;
        }
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        // (no maker's ids: with an Xbox pad's, SDL's own map of that pad numbers its buttons another way. The buttons
        // are then SDL_GamepadButton's in order, A at the bottom)
        desc.name = "MARE pad script";
        m_id = SDL_AttachVirtualJoystick(&desc);
        m_joystick = m_id ? SDL_OpenJoystick(m_id) : nullptr;
        for (const SDL_GamepadAxis trigger : {SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER}) {
            if (m_joystick) {
                SDL_SetJoystickVirtualAxis(m_joystick, trigger, -32768); // (let go: a virtual one starts at 0, half pressed)
            }
        }
        fprintf(stderr, "pad-script: virtual gamepad %s\n", m_joystick ? "plugged in" : SDL_GetError());
        return m_id;
    }
    // Whether a gamepad is the script's (none other is taken while it runs)
    bool Ours(SDL_JoystickID id) const {
        return id == m_id;
    }
    // A turn of the main loop: the step now, the next when it is done. `shot`: the program's window shot waiting to be
    // written ("" none): a shot step sets it, and the steps wait until it has been; `quit` set at the step quit
    // `frame`: the game's own frame now
    void Turn(std::string &shot, bool &quit, uint64_t frame) {
        if (!m_joystick || !shot.empty() || frame < m_untilFrame) {
            return;
        }
        if (m_wait > 0) {
            if (--m_wait == m_release) {
                Set(m_held, false);
                m_held.clear();
            }
            return;
        }
        if (!m_seek.empty()) {
            // (seek, tab: the menu as it is now, then a press more if it isn't there yet)
            const std::string line = look ? look() : std::string();
            if (line.find(m_seek) != std::string::npos) {
                m_seek.clear();
            } else if (--m_seekLeft < 0) {
                fprintf(stderr, "pad-script: not found: %s\n", m_seek.c_str());
                m_seek.clear();
            } else {
                Press(m_seekButton, 4);
                return;
            }
        }
        if (m_at >= m_steps.size()) {
            return;
        }
        const std::string step = m_steps[m_at++];
        if (step.compare(0, 5, "seek:") == 0 || step.compare(0, 4, "tab:") == 0) {
            const bool tab = step[0] == 't';
            m_seek = tab ? "tab=" + step.substr(4) + " |" : "row=" + step.substr(5);
            m_seekButton = tab ? "rightshoulder" : "dpdown";
            m_seekLeft = tab ? 20 : 80;
        } else if (step.compare(0, 6, "frame:") == 0) {
            m_untilFrame = std::strtoull(step.c_str() + 6, nullptr, 10);
        } else if (step.compare(0, 5, "wait:") == 0) {
            m_wait = std::atoi(step.c_str() + 5);
            m_release = -1;
        } else if (step.compare(0, 5, "shot:") == 0) {
            shot = step.substr(5);
        } else if (step.compare(0, 4, "say:") == 0) {
            fprintf(stderr, "pad-script: %s\n", step.c_str() + 4);
        } else if (step == "look") {
            fprintf(stderr, "pad-script: look: %s\n", look ? look().c_str() : "");
        } else if (step == "quit") {
            quit = true;
        } else {
            const size_t star = step.find('*');
            Press(step.substr(0, star), star == std::string::npos ? 4 : std::max(1, std::atoi(step.c_str() + star + 1)));
        }
    }

private:
    // `names` held `hold` turns, then let go for 8
    void Press(const std::string &names, int hold) {
        m_held = names;
        Set(m_held, true);
        m_wait = hold + 8;
        m_release = 8;
    }
    // Each of `names` (+ between them) down or up
    void Set(const std::string &names, bool down) {
        for (size_t from = 0; from <= names.size();) {
            const size_t plus = names.find('+', from);
            const std::string name = names.substr(from, plus == std::string::npos ? std::string::npos : plus - from);
            const SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(name.c_str());
            if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                SDL_SetJoystickVirtualAxis(m_joystick, axis, down ? 32767 : -32768); // (a virtual trigger reads 0 as half pressed)
            } else if (const SDL_GamepadButton button = SDL_GetGamepadButtonFromString(name.c_str()); button != SDL_GAMEPAD_BUTTON_INVALID) {
                if (!SDL_SetJoystickVirtualButton(m_joystick, button, down)) {
                    fprintf(stderr, "pad-script: %s not set: %s\n", name.c_str(), SDL_GetError());
                }
            } else {
                fprintf(stderr, "pad-script: no button \"%s\"\n", name.c_str());
            }
            if (plus == std::string::npos) {
                break;
            }
            from = plus + 1;
        }
    }
    std::vector<std::string> m_steps;
    size_t m_at = 0;
    int m_wait = 0, m_release = -1;
    uint64_t m_untilFrame = 0;
    std::string m_seek, m_seekButton; // (seek, tab: what the look line is to have, and the button that moves to it)
    int m_seekLeft = 0;
    std::string m_held;
    SDL_JoystickID m_id = 0;
    SDL_Joystick *m_joystick = nullptr;
};

} // namespace port
