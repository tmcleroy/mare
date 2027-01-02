// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The model viewer (the menu's Alternative modes, Model viewer), as neogecomp's and cps2recomp's: one character alone, on
// one of the game's stages or on a plain colour, at a size from a quarter to twenty-five times its own, moved with player
// 1's controls or going through any one of its animations, a frame at a time if wanted; and its picture, or every frame of
// an animation, saved as files.
//
// Everything is done from a panel on the picture (model_panel.h) with player 1's controls: the stick chooses a row and
// changes it, the first button pauses (or saves), the second held moves the view, the third centres it, the fourth puts the
// panel away (the stick then goes through the animations and the sizes), Start hands the controls to the character and
// takes them back. The menu's page has the same choices.
//
// It is a round of a training session reached unseen (runtime/session.cpp runs the board there), with the second player
// out of the way. A game says how in a Description (Game::model): the match's characters and stage, where each animation's
// frames are, and how one is put in the fighter's record with the game's own stepping kept off. What is the same in every
// game is here: the page and its choices, the animation gone through, and the picture, made in the display lists before
// they are drawn (video/model_view.h): the stage's polygons as they are (or a plain colour), and the character's over them
// at the size wanted, about the place where it stands.
#pragma once

#include "../recomp-common/menu.h"
#include "../recomp-common/settings.h"
#include "../video/model_view.h"

#include <cstdint>
#include <string>
#include <vector>

namespace naomicomp {

class Naomi;
struct JvsInputs;

namespace model {

struct Panel; // (model_panel.h)

constexpr const char *kPage = "Model viewer", *kExportPage = "Export";

struct Description {
    // The characters by name, in the menu's order, and the stages (what their numbers in the game are is the game's to know)
    std::vector<const char *> characters, stages;
    // The first four buttons as the game calls them (the panel's hints)
    const char *buttons[4] = {"A", "B", "C", "D"};

    // --- the match ---
    // Each frame from the first choice screen until the round: what the match is to be, written where the game keeps it
    void (*choose)(Naomi &naomi, int character, int stage) = nullptr;
    // The round is under way and the fighters may move
    bool (*ready)(Naomi &naomi) = nullptr;
    // What is pressed on the way there: these buttons for `press` frames of every `every`, by both players
    uint16_t pressed = 0x0200;
    int press = 4, every = 40;
    // As the round is under way, and at the viewer's Centre: the character and the camera put in the middle of the stage
    void (*begin)(Naomi &naomi) = nullptr;
    // Each frame of the viewer, before the game runs it: the second player kept out of the way (the camera on the first
    // alone, nothing of either's hitting the other)
    void (*keep)(Naomi &naomi) = nullptr;

    // --- the animations ---
    // `lists` lists of up to `perList`, named by a letter and a number (A34)
    int lists = 1, perList = 256;
    // Where animation `index` of list `list` of the character shown begins (0: it has none of that number); how many frames
    // of the game a frame is shown for; and the frame after it (0: the animation ends there; one gone through already: it
    // goes round). What a frame's number means is the game's
    uint32_t (*animationAt)(Naomi &naomi, int list, int index) = nullptr;
    int (*frameTime)(Naomi &naomi, uint32_t frame) = nullptr;
    uint32_t (*nextFrame)(Naomi &naomi, uint32_t frame) = nullptr;
    // A frame put in the fighter's record as the game would, its own stepping kept off (0: back to standing)
    void (*showFrame)(Naomi &naomi, uint32_t frame) = nullptr;

    // --- the picture ---
    // Before a picture's polygons are asked about: what the rule needs to know of the game now
    void (*look)(Naomi &naomi) = nullptr;
    // What a polygon is
    video::ModelPart (*part)(const video::ModelPoly &poly) = nullptr;
    // Where the character stands (its feet) in the board's 640 x 480, by the game's RAM now; and how many frames the
    // picture is behind the RAM
    void (*anchor)(Naomi &naomi, float &x, float &y) = nullptr;
    int behind = 2;
    // How far up from the feet the larger sizes are centred
    int largeLift = 112;
};

// The page's features (runtime/features.cpp has them in its list), and its rows in the menu
std::vector<recomp::FeatureInfo> Features();
void AddMenu(recomp::MenuConfig &menu);
// The features' values, which the viewer reads and changes (the panel's choices): the program's own, for as long as it runs
void Use(std::vector<int> *values);

// The menu's commands: which of them `which` (an index into the menu's commands) is
enum class Command { None, Start, Leave, Reset, SavePicture, SaveAnimation, ShowFolder, EditStart, EditFolder, EditReload };
Command CommandOf(size_t which);
void Do(Command command, Naomi *naomi = nullptr); // (Reset, SavePicture, SaveAnimation, EditReload)
// Where the exports go (made if there is none): beside the player's saves
void SavesFolder(const std::string &folder);
std::string ExportsFolder();
std::string PalettesFolder();

// --- for the session (runtime/session.cpp) ---
// The viewer begins, with the choices made now (`again`: it was on, and goes to another character or stage; `editing`:
// the color editor's panel)
void Begin(bool again, bool editing = false);
// The choices made since need another match than the one it began with, and have been left alone for a moment: it is to
// begin again (asked once a frame)
bool Changed();
// On the way to the round, each frame before the game runs it, `frame` counted from the choice screen; whether it is there
void Choose(Naomi &naomi, JvsInputs &inputs, uint64_t frame);
bool Arrived(Naomi &naomi);
// While viewing: before and after each frame. BeforeFrame says false when the round has gone (the game began again)
bool BeforeFrame(Naomi &naomi, JvsInputs &inputs);
void AfterFrame(Naomi &naomi);
// Nothing of the viewer's left in the board
void Off(Naomi *naomi);

// --- for the port ---
// How many times slower the game is to run (1: at its own speed)
int SlowedBy();
// What is written over the picture now
const Panel &ShownPanel();
// The check's run is over (NAOMICOMP_REPORT_MODEL: every animation gone through and one saved, or the round lost)
bool Reported();

} // namespace model
} // namespace naomicomp
