// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The readout over the picture: the lines the game's features set (runtime/game.h, SetHud) as small panels of text.
// From cps2recomp's port/hud.
#pragma once

#include "../recomp-common/frame_time.h"
#include "../recomp-common/overlay_text.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace naomicomp {

// A panel is one of three: a plain colour (a hit box's edge, a frame meter's cell: no pixels are made for it), pixels kept
// from one frame to the next while what they say stays the same (a line of words), or pixels of this frame's own
struct HudPanel {
    int x = 0, y = 0, width = 0, height = 0; // where on the picture, in its pixels
    uint32_t colour = 0;                     // (with neither of the others)
    std::shared_ptr<const std::vector<uint32_t>> kept = {};
    std::vector<uint32_t> pixels = {};
    bool bar = false; // (the replay viewer's: the lines down the sides keep clear of it, hud_cover.h)
    // Its pixels, row after row; nullptr: all of them `colour`
    const uint32_t *Pixels() const {
        return kept ? kept->data() : pixels.empty() ? nullptr : pixels.data();
    }
    bool operator==(const HudPanel &) const = default;
};

// The panels for a picture of this size (as it is shown: laid out on the game's picture stood up, then turned, the hit
// boxes by SetBoxTurn and the words by SetHudTurn)
// (`parts`: which of them, HudParts)
enum HudParts : unsigned { kHudBoxes = 1, kHudWords = 2, kHudAll = 3 }; // (the hit boxes; the lines and the frame meter)
// (`side`: the columns of the scene drawn at each side of this picture, widescreen's (0 where they are black): the hit boxes go
// on there, their panels left of 0 or past `width`; the words and the frame meter stay on the board's part)
std::vector<HudPanel> HudPanels(int width, int height, unsigned parts = kHudAll, int side = 0);
// How the picture is shown against the game standing: quarter turns clockwise (0 for a game shown as it stands; a game
// made for a monitor on its side shown as the board sends it, for a monitor turned on its side: Screen, port/main.cpp).
// The hit boxes are always turned with the picture, or they are not on what they show
void SetBoxTurn(int quarters);
int BoxTurn();
// The words' turn (and the frame meter's): the same, so they read as the game does, or the one Menu orientation chooses
void SetHudTurn(int quarters);
// The Overlay opacity (the feature "overlay_opacity", as cps2recomp's: Soft, Faint, High contrast): how solid the boxes
// behind the words are, and the words and marks themselves; the panels' alpha from then on
void SetHudOpacity(int choice);
// The Overlay text (the feature "overlay_text"): the size of the program's own lines (HudLine::small: the FPS counter, online
// play's) in recomp-common's overlay_text.h; on Small a game's readouts are in it too
void SetHudSize(recomp::overlay::Size size);
// The Overlay font (the feature "overlay_font", frontend/overlay_font.h): the lines' letters Retro's or Modern's
void SetHudFont(bool retro);
// Those two as the replay viewer's bar has them: how tall the program's own lines' capitals are on a picture so high, and Retro's
float HudCapital(int height);
bool HudRetro();
// ... for the feature's choice, in the order of its choices
inline recomp::overlay::Size OverlaySize(int choice) {
    using recomp::overlay::Size;
    constexpr Size kSizes[] = {Size::Medium, Size::Large, Size::ExtraLarge, Size::Small};
    return kSizes[std::clamp(choice, 0, 3)];
}
// Straight onto a picture (32-bit pixels, red in the low byte), of `width` columns inside rows of `stride` (the board's
// part of a wide picture; 0: the same as width) and `side` as HudPanels has it
void DrawHud(uint32_t *pixels, int width, int height, int stride = 0, int side = 0);
// The same onto a see-through picture (its alpha as how much shows), for a presenter that lays it over the game's
void DrawHudOverlay(uint32_t *pixels, int width, int height, int stride, unsigned parts = kHudAll);
// The two with panels made before (any thread: they look at nothing but the panels)
void BlendPanels(const std::vector<HudPanel> &panels, uint32_t *pixels, int width, int height, int stride, int side = 0);
void CopyPanels(const std::vector<HudPanel> &panels, uint32_t *pixels, int width, int height, int stride, int side = 0);
// Panels of the port's own drawn after the readouts' (the match replay viewer's bar: port/match_replay.h; with the
// words, kHudWords), while `shown` says so; and whether there is anything to draw at all
void SetHudExtra(std::function<bool()> shown, std::function<void(std::vector<HudPanel> &, int, int)> panels);
bool AnyHud();
// The Frame time graph (the feature "frame_time_graph"; recomp-common/frame_time.h) as a panel in the top right corner,
// under the FPS counter where that is on, for a picture of this size, in dots as large as the words' and as solid as they
HudPanel FrameTimePanel(const recomp::FrameTimeGraph &graph, int width, int height, bool underFps);

} // namespace naomicomp
