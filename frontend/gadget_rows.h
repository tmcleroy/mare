// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The Gadgets page's rows both programs have (the front end's runtime/features.cpp, NAOMI's naomi/runtime/features.cpp),
// so that each is named, titled and described alike: frontend/gadget_panels.h draws them
#pragma once

namespace port {

// (the page's name, under Display)
inline constexpr const char *kGadgetsPageName = "Gadgets";
inline constexpr const char *kGadgetsPageDescription = "Panels beside the picture, in the room a wide window leaves.";
// The Gadgets page's rows that every game has, in the order they are drawn (after a game's own), and the words every
// gadget's description ends with
struct CommonGadget {
    const char *name, *title, *description;
};
inline constexpr const char *kGadgetAbout = " Needs a wide window.";
inline constexpr CommonGadget kCommonGadgets[] = {
    {"gadget_speed", "Speed graph", "The game's speed over the last half minute."},
    {"gadget_fps", "FPS graph", "Frames a second over the last half minute. Red: a frame came late."},
    {"gadget_controls", "Controls", "What player 1 is pressing."},
};
// The Frame time graph (recomp-common/frame_time.h), a gadget whose name is still the Display row's it was, so a player's
// on or off is kept; where the window has no room beside the picture it is drawn over it, top right, as it was. Not
// "Needs a wide window" so
inline constexpr CommonGadget kFrameTimeGadget = {"frame_time_graph", "Frame time graph",
                                                  "How long each frame takes. Green: time to spare. Red: too slow."};
inline constexpr const char *kCountersGadget = "gadget_counters";
inline constexpr const char *kCountersDescription = "The game's hidden scoring counters, in one panel.";

} // namespace port
