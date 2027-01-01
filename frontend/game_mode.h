// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Steam's Game Mode, for every board's program.
#pragma once

#include <cstdlib>
#include <cstring>

namespace port {

// gamescope, the Steam Deck's and Steam Machine's Game Mode: it scales any window to the screen with bars of its own, so a
// window shaped like the picture has no room beside it for the gadgets and side art; full screen there is the screen's own shape
inline bool InGameMode() {
#ifdef __linux__
    const char *desktop = std::getenv("XDG_CURRENT_DESKTOP");
    return (desktop && std::strcmp(desktop, "gamescope") == 0) || std::getenv("GAMESCOPE_WAYLAND_DISPLAY");
#else
    return false;
#endif
}

// Whether the window has been made full screen in Game Mode. gamescope makes it as large as the screen when asked but never says so in
// the window's own state (_NET_WM_STATE), which is what SDL waits for: SDL_WINDOW_FULLSCREEN stays off there for good. Read as a window,
// it was made again as one after a shader was tried, and cut to the picture's shape by Aspect and Widescreen: no room beside the picture
struct GameModeScreen {
    bool full = false; // (asked for at the start: there it stays, there is no window to go back to)
};

} // namespace port
