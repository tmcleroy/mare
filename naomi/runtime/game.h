// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// What a game adds to the toolkit (games/<id>/src): its features (in the launcher, the menu and settings.ini, by
// recomp-common's rules) and what it does with them each frame.
#pragma once

#include "soundtrack.h" // (Song)
#include "../recomp-common/settings.h"
#include "rewrite.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace naomicomp {

class Naomi;
namespace session {
struct Description;
}
namespace model {
struct Description;
}
namespace colours {
struct Description;
}

// A piece of the game's music, for a custom soundtrack

struct Game {
    std::vector<recomp::FeatureInfo> features;
    // Before each frame, with each feature's value (in the order of `features`)
    void (*beforeFrame)(Naomi &naomi, const std::vector<int> &values) = nullptr;
    // After each frame, before its picture is shown (what is drawn over the picture from the state it shows)
    void (*afterFrame)(Naomi &naomi, const std::vector<int> &values) = nullptr;
    // A fighting game's facts for its training sessions (runtime/session.h; none: no Training mode page)
    const session::Description *session = nullptr;
    // The model viewer's (runtime/model.h): what it needs of the game, reached through its training session; none: no viewer
    const model::Description *model = nullptr;
    // The color editor's (runtime/colours.h): custom colors in fights and the editor panel on top of the model viewer
    const colours::Description *colours = nullptr;
    // The game's routines written again as C++ (runtime/rewrite.h, docs/READABLE.md), in the game's code's place
    std::vector<rewrite::Rewrite> rewrites;
    // With a board just made (at start-up, and each time a reset puts a new one in): what the game hangs on the board
    // itself, whatever the features (native calls in its start-up code)
    void (*onBoard)(Naomi &naomi) = nullptr;
    // A custom soundtrack (runtime/soundtrack.h, port/soundtrack.h): the game's music, each song by its number as the
    // game asks its driver for it (the player's file for it named `name` or the number in hexadecimal), and the sound
    // chip's voices its music plays on (left unheard while a file plays). None: no custom soundtrack
    std::vector<Song> songs;
    uint64_t musicVoices = 0;
    int (*songVariant)(uint16_t song) = nullptr; // (soundtrack.ini's file2, file3...: which of a song's files now)
    // Attract mode (the program's command): called each frame of the show before the frame, to empty what a board
    // keeps through a power off that would hold the game on its title (credits kept in battery memory)
    void (*attractFrame)(Naomi &naomi) = nullptr;
    // Run on unseen (a training aid such as Straight to the boss): while it says so, the program runs the board on
    // with nothing pressed, as many frames as it has time for between the pictures it shows, and when it stops saying
    // so sets the practice point there (port/main.cpp). Offline only
    bool (*runOn)(Naomi &naomi) = nullptr;
    // Whether the game is being played (not the attract loop or a menu), for the input lag readout's look at it in a
    // game with no training session (a session's fighting() is used where there is one), and the press it tries
    bool (*playing)(Naomi &naomi) = nullptr;
    uint16_t lagPress = 0x0200;
    // The game draws a picture in one frame and turns the display to it at the next vertical blank, every time: One frame
    // less (Input latency) is offered, which shows it as soon as it is drawn (tools/check_one_frame_less.sh proves it)
    bool pictureWaits = false;
    // The game starts drawing a picture just after the vertical blank, from lists it finished in the frame before: Draw at
    // once (Input latency) is offered, which draws it as that frame ends (tools/check_one_frame_less.sh, FEATURE=draw_at_once)
    bool listsWait = false;
    // The game reads the controls each frame from the answer to the frame before's poll: Newest controls (Input latency) is
    // offered (tools/check_newest_controls.sh proves it), and the game's beforeFrame calls FreshControls
    // How many frames sooner the game then has a press: 2, or 1 where it reads a poll's answer as soon as it is there
    int controlsWait = 0;
    // The frames from a press to the picture that shows it, as the board has it (the Input lag readout's count, none of the
    // options that lessen it on; docs/LATENCY.md): how far run-ahead can go online, where it isn't searched for. 0: not known
    int lagFrames = 0;
    // The Widescreen switch's description for this game (empty: the fighting games' wording, runtime/features.cpp)
    const char *wideDescription = nullptr;
    // The Resolution option at 2x in the Enhanced preset (1x stays Pure's): for a game whose 3D the board's rules cannot
    // draw at full speed on the CPU (NAOMI 2's Initial D: issue #114), so that its 1x is the graphics card's too
    bool resolutionEnhanced = false;
    // A NAOMI 2 game, which the graphics card always draws: there is no "Accuracy at 1x" to choose
    bool pictureByGpu = false;
    // The Counters gadget's lines (the Gadgets page, ../frontend/gadget_panels.h): what the game's scoring readout shows,
    // a "NAME value" line each by '\n'; empty: none now (not in play)
    std::string (*counters)(Naomi &naomi) = nullptr;
    // A round is being fought (match replays, port/match_replay.h: a match is kept from its first round). None: the
    // training session's `fighting`, where the game has one; neither: no match replays
    bool (*fighting)(Naomi &naomi) = nullptr;
    // Online sets (port/first_to.h: first to 3, 5 or 10 games), read as each frame ends: the match's result, -1 no fight
    // between the two sides now (the attract loop, a menu, the select), 0 a match being fought, 1 or 2 the side (player
    // 1's, player 2's) that has won the match, 3 a draw; and whether both sides are played by people (not the
    // computer). None: online play has Casual only, with no score
    int (*matchResult)(Naomi &naomi) = nullptr;
    bool (*versus)(Naomi &naomi) = nullptr;
    // A side of a fight against the computer made a person's, so that it answers to its controls (a replay's side taken over:
    // port/match_replay.h), asked before each frame while it is; false: not now. None: the game can't, and a player is told so
    bool (*person)(Naomi &naomi, int side) = nullptr;
};

// Whether a round is being fought now (Game::fighting, or the session's), and whether the game can say so at all
bool RoundFought(Naomi &naomi);
bool SaysRoundFought();
// The training readouts that only show things (nothing of the game changes with them), which match replays' Replay
// viewer page has a switch of its own for ("replay_" and the readout's name)
inline constexpr const char *kReplayReadouts[] = {"boxes", "hit_boxes", "input_display", "frame_data", "frame_meter", "damage", "stun_guard", "stun_readout", "custom_combo_readout", "chain_readout"};

// The game's own (games/<id>/src)
const Game &ThisGame();
// Newest controls (the feature newest_controls), before each frame: whether the board's last answer is given the controls
// as they are now (Naomi::freshControls)
void FreshControls(Naomi &naomi, const std::vector<int> &values);
// What is set before each frame: the board's own features (Slowdown: Off), then the game's beforeFrame
void SetFrame(Naomi &naomi, const std::vector<int> &values);

// A feature's choice the game has not (the dummy's way it has no such thing for, DummyOptions::wayNames): kept by its
// number, so a saved or online setting means what it did, but not offered in the menu
inline std::vector<std::pair<std::string, int>> &HiddenChoices() {
    static std::vector<std::pair<std::string, int>> hidden;
    return hidden;
}
inline bool ChoiceHidden(const std::string &feature, int choice) {
    for (const auto &[name, c] : HiddenChoices()) {
        if (c == choice && name == feature) {
            return true;
        }
    }
    return false;
}

// Every feature: the game's, then the toolkit's own, then the program's (so the game's keep their places in the values a
// game is given; runtime/features.cpp)
const std::vector<recomp::FeatureInfo> &AllFeatures();
// The menu's page (under Game) of what takes input lag away: Run-ahead and Early frame, and a game's own (cps2recomp's name)
inline constexpr const char *kInputLatencyPage = "Input latency";
// ... and the one (under Display) of the Side art rows
inline constexpr const char *kSideArtPage = "Side art";
inline constexpr const char *kGadgetsPage = "Gadgets"; // (../frontend/gadget_rows.h's kGadgetsPageName)
// The program's own features (the game program's Arcade monitor page, port/main.cpp, whose words and choices come from
// recomp-common's SDL code; the headless runner has none): given before AllFeatures() is first asked for
void AddProgramFeatures(std::vector<recomp::FeatureInfo> features);
// A feature's flags of the toolkit's own (beside recomp-common's, settings.h; the same as cps2recomp's)
enum : unsigned {
    // Set on the launcher: the in-game menu shows it and can only put it back to its first choice (off). For a
    // monitor's resolution, where a mode the monitor cannot take, chosen while playing, could harm it
    kFeatureLauncherOnly = 1024,
};
// Where a toolkit feature is in AllFeatures()
enum class ToolkitFeature { Resolution, Widescreen }; // (Widescreen: only if HasWidescreen())
size_t FeatureIndex(ToolkitFeature feature);
// Whether the game has widescreen (its game.cfg says which screens are wide: video/wide.h): the Widescreen row is only in
// the lists of the games that do. And the row's value, off in the others
bool HasWidescreen();
int WidescreenNow(const std::vector<int> &features);
// Where a feature is in AllFeatures(), by name (AllFeatures().size(): none)
size_t FeatureIndex(const std::string &name);
// The resolution the GPU draws at, in times the board's, for the Resolution feature's value
unsigned ResolutionScale(int value);

// Where the Frame data log writes (training.h): beside the settings file, which the program knows
inline std::string frameLogPath = "frame_data.csv";

// A line of text the game's features show over the picture (training's readouts): where, as fractions of the picture
// (x is the left edge, the right edge or the middle as align is -1, 1 or 0), and its colour
struct HudLine {
    float x = 0, y = 0;
    int align = -1;
    std::string text;
    uint8_t r = 255, g = 255, b = 255;
    // (the smaller font in a thin box, as cps2recomp's FPS counter and online lines: the program's own readouts)
    bool small = false;
    // (or larger: the usual font's dots this many times over; the banner's, SetBanner)
    int size = 1;
};
// The lines shown from now on (set each frame by the features that show any; runtime/hud.cpp)
void SetHud(std::vector<HudLine> lines);
// A line at the bottom of the picture for a couple of seconds (what a hotkey did): shown with the others by Hud()
void SetNotice(const std::string &text, int seconds = 2);
// A line in large letters in the middle of the picture, for as long as it is set ("": none): what the port is doing
// while the picture stands still (a training session on its way to the character choice)
void SetBanner(const std::string &text);
const std::vector<HudLine> &Hud();

// The program's own lines (the FPS counter, online play's names and readings), shown with the game's by Hud()
void SetProgramHud(std::vector<HudLine> lines);
// A line at the top left of the picture for as long as it is set ("": none): what is being recorded (port/capture.h)
void SetStatus(const std::string &text);
// The notice and the status left out of Hud() while this is on: what is recorded or saved (a video's picture, a
// scene's readouts) has the game's readouts without the lines about the recording itself
void SetCaptureHidden(bool hidden);

// A box over the picture (training's hit and hurt boxes, the frame meter's cells): its edges as fractions of the
// picture, its colour, and whether it is filled (255) or only outlined (0)
struct HudBox {
    float left = 0, top = 0, right = 0, bottom = 0;
    uint8_t r = 255, g = 255, b = 255;
    uint8_t fill = 0;
    // (a circle in the box, as a game whose hits are tested between circles has them: Ikaruga's)
    bool round = false;
    // (a line from (left, top) to (right, bottom), either way round: an edge of a shape that is not a box)
    bool line = false;
    // (how thick the lines are, as a fraction of the picture's height; 0: as the others, 1/320 in whole pixels)
    float thick = 0;
    // (how solid the inside is, under the lines: 0 clear to 255. Not a line's, nor with `fill`)
    uint8_t inside = 0;
};
void SetBoxes(std::vector<HudBox> boxes);
const std::vector<HudBox> &Boxes();
// The frame meter's boxes (set before a frame, as the readout's lines are; the hit boxes are set after it)
void SetMeterBoxes(std::vector<HudBox> boxes);
const std::vector<HudBox> &MeterBoxes();

} // namespace naomicomp
