// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// What the launcher's front end draws with: its fonts, its colours, icons (SVG paths, as a page would have them), the
// made-up poster of a game with no flyer, a board's drawing.
#pragma once

#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"

namespace mare {

enum class Face { Regular, Medium, Bold, Logo };
void add_fonts();
ImFont *face(Face which);

struct Colours {
    ImU32 ground, pane, rail, card, ink, soft, dim, tile, btn, line, hot, onhot, star, good, warn;
    bool dark;
};
const Colours &colours();
void set_colours(bool dark);

ImU32 rgb(unsigned hex, float alpha = 1.0f);

// (sizes here are a design's: the em. Dear ImGui's are a line's height, 1.185 of it. In that em, a capital's height and how far
// under the line's top the letters stand, in either font)
inline constexpr float kEm = 1.185f, kCapital = .70f, kFoot = .935f;
// Text at a place, `size` in the design's pixels; its width returned
float text(ImDrawList *list, Face font, float size, ImVec2 at, ImU32 colour, const std::string &words, float wrap = 0);
ImVec2 measure(Face font, float size, const std::string &words, float wrap = 0);
// ... cut with "…" to fit `width` (screen pixels)
std::string fitted(Face font, float size, const std::string &words, float width);

// An icon (assets/icons/icons.py: Lucide's): the paths of a 24 x 24 drawing, as lines (or filled), in a box of `side` screen pixels round `centre`
struct Icon {
    const char *path;
    bool filled = false;
};
extern const Icon kHome, kPad, kGrid, kStar, kReplay, kNet, kTv, kNote, kCog, kCross, kSearch, kPlay, kSliders, kRecord, kFilter, kPane, kCards,
    kList, kFlow, kPlus, kMinus, kDice, kDown, kUp, kLeft, kRight, kChevron, kTick, kFolder, kStop, kDots, kPicture, kSort, kStarOn, kStack;
void icon(ImDrawList *list, const Icon &what, ImVec2 centre, float side, ImU32 colour, float thickness = 2);

// The logo (assets/icon/icon.py), `side` screen pixels square
void logo(ImDrawList *list, ImVec2 at, float side);
// ... as a picture (RGBA, `side` square), to draw thinly: its parts lie over each other
std::vector<unsigned> logo_picture(int side);

// MARE's two colours, those of an Astro City's buttons: the first player's green, the second's pink. The logo
// (assets/icon/icon.py) has them too, with white laid over them (the maintainer's own
// values, never changed: docs/BRAND.md)
inline constexpr unsigned kAstroGreen = 0x00ff00, kAstroPink = 0xff33cc;
ImU32 accent();     // (the pink, for what is new or on: the marks, the counts, Clear)
ImU32 accent_ink(); // (what is written on it)
// The circles behind everything, an arcade button's size, and how they move (the Background setting). `time` in seconds; below 0
// they are still, whichever it is
enum class Motion {
    Rise,   // straight up from the bottom, swaying a little
    Fall,   // down from the top, faster as they go
    Bounce, // from edge to edge, as a DVD player's screen saver: the other colour at each
};
// (with a picture, the logo's, that in place of each circle)
void shapes(ImDrawList *list, ImVec2 at, ImVec2 size, double time, Motion motion, const ImTextureRef *picture = nullptr);
// A made-up poster: the game's name large, on its system's colour
void poster(ImDrawList *list, ImVec2 at, ImVec2 size, const std::string &id, const std::string &title, const char *board, ImU32 colour,
            float alpha, float rounding, ImDrawFlags corners);
// The board's drawing, `height` high, and its width
float board(ImDrawList *list, const std::string &key, ImVec2 at, float height, ImU32 colour);
ImU32 system_colour(const std::string &family);

} // namespace mare
