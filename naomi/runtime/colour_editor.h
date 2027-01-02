// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from neogecomp's runtime/colour_editor.h.
//
// The color editor (Alternative modes, Color editor): the model viewer (model.h) with a panel of its own, in the same look
// and worked with the same controls, to change a character's colors while it is watched. Its panel has three pages, which
// the fourth button goes through: the character and how it is shown (the viewer's own rows), its colors, and what is done
// to a whole set.
#pragma once

#include "colours.h"
#include "model_panel.h"

namespace naomicomp::colour_editor {

constexpr const char *kPage = "Color editor";
enum Page { kFighter, kColours, kSet, kHidden, kPages };
// The first page's rows: the viewer's own, but for the button
enum FighterRow { kCharacter, kButton, kBackground, kSize, kAnimation, kFrame, kSpeed, kFighterRows };

// Begun, or gone on with (another character): and over, with what was changed kept
void Begin(Naomi &naomi, int character);
void End(Naomi &naomi);
bool On();

// ---- What the player does ----
Page ShownPage();
void NextPage();
int Row();
void Down(int by);
// Left or right on the Colors page or the Set page (`again`: the direction is still held)
void Across(Naomi &naomi, int by, bool again);
// First button on them: false, the row has nothing for it to do (the viewer then begins to pick a color from the character)
bool Act(Naomi &naomi);
void StepButton(Naomi &naomi, int by);
void Undo(Naomi &naomi);
void Compare(bool on); // (held: the game's own colors shown)
// An entry of the character's palettes (its row * 16 + color) chosen, as pointed at; false: it is not one to be changed
bool Point(Naomi &naomi, int entry);
// What is chosen now, to put back
int Chosen();
void Choose(Naomi &naomi, int entry);

// The animation that shows the part chosen, once each time one is chosen (as Description::Part's); -3: none asked for
int WantedAnimation();
// What there is to say, once ("": nothing)
std::string Said();
// Whether "Save picture" was chosen, once
bool WantsPicture();

// Each frame: what is shown, and the file written a moment after a change
void Frame(Naomi &naomi);
// The panel's rows for its page (`viewer`: the first page's, the viewer's; the button's is filled in here)
void Fill(Naomi &naomi, model::Panel &p, std::vector<model::Panel::Row> viewer);

} // namespace naomicomp::colour_editor
