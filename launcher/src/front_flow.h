// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Big Picture's covers: something drawn flat, then put into the room as a card that is turned about its upright middle and
// seen in perspective. Dear ImGui draws in two dimensions only, so it is its triangles that are moved.
#pragma once

#include "imgui.h"
#include "imgui_internal.h"

namespace mare {

// Where a card is: its middle on the screen (before perspective), its flat size, how large it is there, how far it is turned
// (radians; above 0 the right side goes away), the point looked at and how far the eye is from it (screen pixels)
struct Pose {
    ImVec2 centre, size;
    float scale = 1, turn = 0;
    ImVec2 eye;
    float distance = 1000;
    float light = 1, alpha = 1;
};
// A point of the flat card (0 to its size) on the screen
ImVec2 posed(const Pose &pose, ImVec2 flat);
// What `flat` has, on the card and cut at its edges
void put(ImDrawList *list, const ImDrawList &flat, const Pose &pose);
// A picture filling the whole card of `size` at 0, 0, its corners round: in narrow strips, since a triangle's picture isn't
// drawn in perspective. `w` x `h` its own shape, the middle of it shown; `fit`: all of it shown instead, in the middle
void card_picture(ImDrawList &flat, ImTextureRef texture, float w, float h, ImVec2 size, float rounding, ImU32 tint, bool fit);

} // namespace mare
