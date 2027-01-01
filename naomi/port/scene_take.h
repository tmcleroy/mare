// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The scene export's picture taken apart (port/scene.h), as the NAOMI draws it. The board has no scroll planes or
// sprite layers: each frame the PowerVR2 draws polygons from display lists, the opaque list first, then the
// punch-through one (a texture's pixels there or not), then the translucent one, blended over what is there, on top of
// the background plane. So a scene's parts are the lists, each drawn by itself, by the board's rules (video/board_raster.h)
// at the board's resolution, whatever the Resolution option:
//
//   background                      the background plane (only when it is not one colour: else scene.json's backdrop)
//   opaque-3d, opaque-2d            the opaque list
//   punch-through-3d, -2d           the punch-through list
//   translucent-3d, translucent-2d  the translucent list
//
// "2d" is a polygon flat on the screen (every corner at the same depth: a sprite, a letter, the HUD's panels, a
// background square to the view); "3d" the rest (the models: stages, Ikaruga's ships). The modifier volumes (the
// chip's shadows) are not parts of their own: they change the polygons inside them, in whichever part those are.
//
// A part is drawn alone twice, over a black background plane and over a white one; where the two agree the part
// covers the picture, where they differ by all of it the part has nothing, and in between it is see-through by that
// much (its colour then worked out from the two). A polygon another list covers is in its own part as it would be
// with nothing in front: the parts are what each list draws, not what is left of it on the screen. An additive
// blend (light added to what is under it) comes out as white, see-through by how dark it is.
//
// The render is kept as the board had it when it began (RenderSnapshot: its video memory, registers and lists), and
// taken apart later, on another thread: when it is the picture the display shows, and so the one the player saw.
#pragma once

#include "scene.h"

#include "../machine/pvr.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace naomicomp {

// A render as the board had it when it began (what the PowerVR2 read to draw it). Its video memory is kept a page at a
// time, and the pages that did not change are the render's before it (RenderKeeper): a clip's renders are then a megabyte
// or so each, not video memory's 16, and can wait for their turn to be taken apart without the game waiting for them
struct RenderSnapshot {
    static constexpr size_t kPage = 4096;
    using Page = std::array<uint8_t, kPage>;
    std::vector<std::shared_ptr<const Page>> pages;
    std::array<uint32_t, 0x2000 / 4> regs{};
    std::vector<uint32_t> renderData;
    uint64_t renders = 0;
    Pvr::WideView wide;
    uint32_t buffer = 0; // (the frame buffer it was drawn into: FB_W_SOF1)
    uint64_t at = 0;     // (when: Capture's count of renders)
    size_t bytes = 0;    // (the memory it takes that the one before did not)
    // The PowerVR2 as it was, to draw it with
    std::unique_ptr<Pvr> Board() const;
};
class RenderKeeper {
public:
    std::shared_ptr<RenderSnapshot> Keep(const Pvr &pvr);
    void Clear();

private:
    const Pvr *m_of = nullptr;
    std::vector<uint32_t> m_gen; // (the pages' counts as they were kept: Pvr::pageGen)
    std::vector<std::shared_ptr<const RenderSnapshot::Page>> m_pages;
};

// The board's picture of the render and its parts (above), not yet turned upright; false if it has nothing to draw.
// `pause`: called every so often on the way, where it can wait (port::FrameTime)
bool TakeScene(Pvr &pvr, port::Scene &scene, const std::function<void()> &pause = {});
// The columns added each side of the render's picture for widescreen (the board's own picture between them)
int WideSide(const Pvr &pvr);

} // namespace naomicomp
