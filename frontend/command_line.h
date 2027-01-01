// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// What a game's program says to --help, and to an option it does not know (it used to start the game). Both before any
// window. The boards' programs (frontend/main.cpp) and the NAOMI games' (naomi/port/main.cpp) have these options alike;
// the checks' own are in those two files.
#pragma once

#include <cstdio>
#include <string>

namespace port {

inline constexpr const char *kOptionsHelp =
    "  --roms FOLDER          the folder with the game's ROM set\n"
    "  --settings FILE        the settings file\n"
    "  --saves FOLDER         the folder for saves\n"
    "  --fullscreen           start in full screen\n"
    "  --mute                 start with no sound\n"
    "  --features NAME,-NAME  options on (or off, with -), whatever the settings say\n"
    "  --list-features        print the options and end\n"
    "  --host [PORT]          host an online match\n"
    "  --join ADDRESS|CODE    join one\n"
    "  --help                 print this and end\n"
    "The checks' options are in frontend/main.cpp and naomi/port/main.cpp.\n";

// For an argument nothing else took: the program's exit code, or -1 to go on. `last`: nothing follows it, so it may be a
// known option with its value missing.
inline int NotAnOption(const std::string &arg, bool last) {
#ifdef __ANDROID__
    (void)arg, (void)last;
    return -1; // (started by the app, never from a command line)
#else
    if (arg == "--help" || arg == "-h") {
        printf("Options:\n%s", kOptionsHelp);
        return 0;
    }
    if (arg.empty() || arg.rfind("-psn_", 0) == 0) {
        return -1; // (macOS's own, when an app is opened from the Finder)
    }
    fprintf(stderr, "unknown option%s: %s\nOptions:\n%s", last && arg[0] == '-' ? ", or its value is missing" : "", arg.c_str(), kOptionsHelp);
    return 2;
#endif
}

} // namespace port
