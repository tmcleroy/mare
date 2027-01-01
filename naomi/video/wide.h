// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Widescreen (docs/VIDEO.md, "Widescreen"): a 16:9 picture where the board's is 4:3, the same height, the game's
// world shown wider. Both games draw their stages past the board's picture already (NL's model draws are not culled at
// the screen's edges, nor the sprites of a stage's crowd), so nothing in the game changes: the renderers draw `side`
// more columns on each side (Pvr::wide), and what level 2 (video/library_calls.h) says is the HUD can be moved to the
// nearer edge, each element (a run of calls the game makes for it) as a whole.
//
// What is what comes from game.cfg (video_wide_* keys), in the game's terms:
//
//   video_wide_scene = ADDRESS:VALUE[:VALUE...]
//                                         the byte that says a fight is on (any of the values): the picture is wide
//                                         only then (other screens are 4:3 pictures with things waiting beyond their
//                                         edges: shown in the middle of the wide one)
//   video_wide_scene_also = ADDRESS:VALUE[:VALUE...]
//                                         and a second byte that must hold one of these as well
//   video_wide_scene_also_2 = ADDRESS:VALUE[:VALUE...]
//   video_wide_scene_not = ADDRESS:VALUE[:VALUE...]  (a byte that must hold none of these)
//                                         and a third
//   video_wide_walker = FIRST:END         the game's model walker (its code from FIRST to END): it draws a list of models
//                                         a layer at a time and keeps the layer in the first byte of its stack, so a
//                                         model draw called from there says which layer it is
//   video_wide_hud_layers = N N ...       the layers that are the HUD (moved to the edges)
//   video_wide_screen_layers = N N ...    layers drawn across the whole screen (a transition's wipe): stretched to the
//                                         wide picture's width
//   video_wide_hud_text = ADDRESS ...     the places in the game's code whose quad puts are the HUD's text
//   video_wide_cull = ADDRESS             NL's screen rectangle (width, height, left, top floats), which its model draws
//                                         cull against: the wide picture's while a model draw runs (LibraryCalls)
//   video_wide_model_tests = ADDRESS ...  for a 3D game whose library (Sega's NL, as in Crazy Taxi) tests each model's
//                                         sphere against the screen inside its model draws: where each of those tests
//                                         starts (WideModelTest below)
//   video_wide_centre = LEFT TOP RIGHT BOTTOM
//                                         where on the board's picture the announcements are (ROUND 1, FIGHT, KO, the
//                                         wipe between rounds): a HUD element with a part in it stays whole where it is
//
#pragma once

#include "library_calls.h"
#include "../machine/pvr.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace naomicomp {

class SH4;

namespace video {

// The board's picture is 640 x 480; 16:9 at that height is 853.3 columns: 107 more on each side (854)
constexpr int kWideSide = 107;
constexpr int kWideWidth = 640 + 2 * kWideSide;

// Where the vertices in words [first, end) of a scene's parameters are on the board's picture (polygon headers and
// strip vertices read as the TA reads them; a range that starts inside a strip is read as plain vertices)
struct Box {
    float left = 0, top = 0, right = 0, bottom = 0;
    bool empty = true;
    void Add(float x, float y);
    void Add(const Box &b);
};
Box OutputBox(const std::vector<uint32_t> &words, uint32_t first, uint32_t end);
// ... strip by strip (a sprite or a strip, with the polygon header before it): words [first, end) and their box
struct Piece {
    uint32_t first = 0, end = 0;
    Box box;
};
std::vector<Piece> OutputPieces(const std::vector<uint32_t> &words, uint32_t first, uint32_t end);

// What a call draws, for widescreen
enum class Place : uint8_t {
    World,  // the stage, the fighters, effects: drawn where they are (the picture shows more of the world)
    Hud,    // the HUD: moved to the nearer edge with the rest of its element (or kept where it is)
    Screen, // across the whole screen (a wipe): stretched to the wide picture
};

// The game's say (game.cfg's video_wide_* keys)
struct WideRules {
    bool known = false;
    uint32_t sceneAddress = 0;
    std::vector<uint8_t> sceneValues;
    // (video_wide_scene_also = ADDRESS:VALUE...: a second byte that must hold one of its values too: a game whose
    // results and endings are under the fight's scene byte, Fist of the North Star's step within the scene)
    // (and video_wide_scene_also_2 = ADDRESS:VALUE...: a third, the same way: Fist of the North Star's ending is under
    // the fight's scene and step)
    // (and video_wide_scene_not = ADDRESS:VALUE...: a byte that must hold none of its values: Fist of the North Star's
    // ending, 6 at 0x8C19F2AC, where a fight has other values there too)
    struct Also {
        uint32_t address = 0;
        std::vector<uint8_t> values;
        bool none = false; // (the byte must hold none of them)
    };
    std::vector<Also> also;
    uint32_t walkerFirst = 0, walkerEnd = 0;
    std::vector<uint8_t> hudLayers, screenLayers;
    std::vector<uint32_t> hudText;
    Box centre; // (empty: no announcements known)
    // A game whose quads all come through one library routine, from callers that draw world and HUD alike (Guilty
    // Gear XX), tells them apart by what the quad is:
    //   video_wide_scene_calls = CALLER ...     a frame with a quad put from one of these (its stage's pieces) is a
    //                                           fight's, shown wide (in place of video_wide_scene's byte)
    //   video_wide_hud_depth = LOW HIGH ...     quads whose depth (the first vertex's z) is in one of these ranges are
    //                                           the HUD's
    //   video_wide_screen_depth = LOW HIGH ...  and in these, pictures over the whole screen: across the wide picture
    //   video_wide_hud_small = LOW HIGH X Y S   and quads in this depth range (the fighters') that lie within X columns
    //                                           of a side and above row Y, drawn smaller than S screen rows to one of
    //                                           the texture's v: the fighters' small pictures beside the bars
    std::vector<uint32_t> sceneCallers;
    // A game with no library routine to hook at all (Fist of the North Star: its vertex puts take pointers and a depth
    // kept in a global), whose HUD is told by depth alone:
    //   video_wide_piece_depth = 1              each of the render's pieces (a sprite, or a strip with its polygon
    //                                           header) stands for a call (PieceCalls), and the depth ranges above are
    //                                           the scene's depth, 1/w (the first vertex's), not a quad record's z
    bool pieceDepth = false;
    //   video_wide_scene_solid = N              with pieces: a render with N or more of them in its opaque list is of the
    //                                           game's 3D world, shown wide (with video_wide_scene's bytes, if given, or
    //                                           alone): a 3D game's menus are sprites and a few polygons, its world
    //                                           thousands
    uint32_t sceneSolid = 0;
    //   video_wide_hud_inside = LOW HIGH ...    with pieces: those at a depth in one of these ranges that lie wholly
    //                                           within the board's 640 x 480 picture are the HUD's too (Dolphin Blue's
    //                                           PUSH START BUTTON, at the depth of its sea's polygons, which never do)
    std::vector<float> hudInside;
    //   video_wide_bands = 1                    with pieces: a band across the board's whole width at its top or
    //                                           bottom edge (Dolphin Blue's black bands as a stage begins) is drawn
    //                                           across the wide picture, as a piece over the whole picture is
    //   video_wide_bands = 1 M                  the same, for bands drawn up to M columns past either side
    //                                           (House of the Dead 2's story scenes': -9.6 to 649.6)
    bool bands = false;
    float bandMargin = 0;
    //   video_wide_middle = N                   a HUD element whose middle is within N columns of the picture's middle
    //                                           stays there (the clock); 48 if not given
    float middleBand = 48;
    std::vector<float> hudDepth, screenDepth;
    //   video_wide_hud_parts = LOW HIGH ...     with pieces: HUD pieces whose depths are in different ones of these ranges
    //                                           are not of one element, however near (The King of Fighters XI: its
    //                                           clock touches both sides' bars)
    std::vector<float> hudParts;
    //   video_wide_hud_alone = X0 Y0 X1 Y1      with pieces: the HUD's within this part of the board's picture are an element of their
    //                                           own, for a HUD whose depths go by how much is drawn (Samurai Shodown VI's
    //                                           clock, which the players' words over the bars touch)
    Box alone;
    //   video_wide_view = ADDRESS FIRST LAST [RATE]  where the game's view of its stage is (a signed 16-bit word: its left
    //                                           edge, in the picture's columns) and the least and the most it can be: the
    //                                           stage ends there, so nearer to an end than the wide picture's extra
    //                                           columns, everything but the HUD is drawn moved over by what is missing,
    //                                           and the wide picture ends where the stage does
    uint32_t viewAddress = 0;
    //                                           (and a fourth number, 100 if not given: how much of a column, in hundredths,
    //                                           is missing for each the view is nearer. A stage with depth, whose far
    //                                           parts go by slower than the fighters, needs it from farther off)
    float viewFirst = 0, viewLast = 0, viewRate = 1;
    //   video_wide_view_right = ADDRESS LAST    with video_wide_view, for a game that draws its stage smaller to show more of it
    //                                           (Samurai Shodown VI's, as the players part): the view's right edge (as the
    //                                           left one) and the most it can be. The picture's columns to one of the
    //                                           view's are then as the two edges are apart now, not RATE
    uint32_t viewRightAddress = 0;
    float viewRightLast = 0;
    //   video_wide_view_at = POINTER OFFSET FIRST LAST
    //                                           the same where the view is a float in a record the game makes for each
    //                                           match: the word that points to the record, and where in it (The Rumble
    //                                           Fish, whose view's number is its middle)
    uint32_t viewPointer = 0, viewOffset = 0;
    //   video_wide_reach_depth = LOW HIGH ...   with pieces: the outermost of a stage that ends between the board's right edge
    //                                           and the wide picture's (The Rumble Fish's Tunnel: its back wall, its
    //                                           pipes): a piece at a depth in one of these ranges that comes within 100
    //                                           columns of the board's edge or past it, and short of the wide one's, is
    //                                           drawn out to that one, its left edge where it is
    std::vector<float> reachDepth;
    //   video_wide_reach_left_depth = LOW HIGH ...  the same at the left: a piece whose left edge is short of the wide picture's
    //                                           but past the board's is drawn out to it, its right edge where it is (The
    //                                           Rumble Fish 2's Foundry: its back wall)
    std::vector<float> reachLeftDepth;
    //   video_wide_fill_depth = LOW HIGH ...    with pieces: a stage's far backdrops, too narrow for the wide picture (Samurai
    //                                           Shodown VI's skies, as its stage is drawn smaller): the pieces at the depths of
    //                                           each of these ranges are one picture, drawn wider by as much as it falls short
    //                                           of the wide one's edges, and as it is where it does not (nor where
    //                                           they do not fill the board's own picture)
    std::vector<float> fillDepth;
    // ... that move, in columns (to the right positive), as the view is now; 0 for a game without the key
    float Slide(const SH4 &cpu) const;
    float small[5] = {};
    bool haveSmall = false;
    static WideRules Parse(const std::map<std::string, std::string> &config);
    Place Of(const LibraryCall &call) const;
    // Whether the screen the game shows now is one shown wide (a fight)
    bool WideScene(const SH4 &cpu) const;
    // (`solid`: with pieces, how many the opaque list has, PieceCalls)
    bool WideScene(const SH4 &cpu, const std::vector<LibraryCall> &calls, size_t solid) const;
};

// What the player chose (the widescreen feature)
struct WideOptions {
    bool on = false;         // a 16:9 picture
    bool hudToEdges = false; // the HUD's elements moved out to its edges
};

// NL's model draws leave out each part of a model whose sphere lies wholly outside the screen. The test is the same few
// instructions in each of its draws (they start `fmov.s @r3+,fr1`): fr5 the sphere's middle across the screen times its
// depth, fr4 the depth, and r3 at four floats the draw made for itself on its stack (the sphere's scale across and down,
// the screen's width and height). Run before it, this makes the test the wide picture's: the middle `kWideSide` columns
// to the right, the width that of the wide picture. Nothing else reads them. A draw into a window narrower than the
// screen is left as it is
bool WideModelTest(SH4 &cpu, void *);

// The wide view for a frame: from its calls (found in pvr.renderData) and the rules. Screens that are not shown wide
// are pillarboxed. HUD calls are grouped into elements (text is a call a glyph, a bar a model and its end another call
// of it: a run of calls from the same place in the game's code, of the same model, whose boxes nearly touch, is one
// element); an element in the left part of the picture goes to the wide picture's left edge, one in the right part
// right, one about the middle (the clock) stays, and the announcements (rules.centre) stay whole where they are. The
// picture is always the full wide width: a stage's parts past the board's 4:3 view show as the game left them
// The render's pieces as calls (video_wide_piece_depth): each a QuadPut mapped to its words, its depth (1/w of its first
// vertex, as a float's bits) in f[0], the list it is in (0 the opaque one) in r[0], its caller 0 (so a run of touching HUD
// pieces makes one element). Only what MakeWideView looks at: a run of the world's plain pieces is one call. `solid`: the pieces of the opaque list, all of them
std::vector<LibraryCall> PieceCalls(const std::vector<uint32_t> &renderData, const WideRules &rules, size_t &solid);

// `slide`: WideRules::Slide for this render's scene
void MakeWideView(const std::vector<LibraryCall> &calls, Pvr &pvr, const WideRules &rules, bool wideScene, const WideOptions &options,
                  Pvr::WideView &view, float slide = 0);

// A game's render into a texture that its next one shows over the whole screen (Virtua Tennis 2's replays, with the last
// picture put back into each for its motion blur) is wide too: MakeWideView has its scene drawn narrower into the
// texture, and the render that shows the texture (ShowsTexture: one of its polygons is of the texture at `base`) is a
// wide scene, its quad over the whole picture stretched as any is
bool ShowsTexture(const std::vector<uint32_t> &words, uint32_t base);

} // namespace video
} // namespace naomicomp
