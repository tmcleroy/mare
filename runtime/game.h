// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// What a game adds to the toolkit (games/<id>/src): its features (in the launcher, the menu and settings.ini, by
// recomp-common's rules) and what it does with them each frame.
#pragma once

#include "versus.h"
#include "../runtime/board.h"
#include "../recomp-common/menu.h"
#include "../recomp-common/settings.h"
#include "own_shader.h"
#include "../naomi/runtime/soundtrack.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mare {

// What can hit what, in the board's own pixels (its 320 x 240, before the picture is turned), as the game itself tests
// it: drawn over the picture by the "Hit boxes" training feature (each kind on or off, in a colour: runtime/hit_boxes.h)
struct HitBox {
    enum Kind : uint8_t {
        Ship,   // the player's ship: what a bullet's point or an enemy's body must touch
        Bullet, // a bullet's point (its box, if the game gives bullets one)
        Body,   // an enemy whose body hits the ship (and the player's shots, where the game uses the same box)
        Shot,   // a shot of the player's: what must touch an enemy's box to hurt it
        Ground, // an enemy the shots can hurt whose body never hits the ship (a tank, a turret: on the ground)
        Hidden, // where something the game hides is, before the player finds it (a secret bonus): the game gives the
                // boxes that mark it (thin lines across the picture meeting there, a box about it)
        Hurt,   // (a fighting game) where a fighter can be hit
        Strike, // (a fighting game) what an attack hits with now: a fist, a projectile
        kKinds
    };
    float x0, y0, x1, y1; // (from its top left x0, y0 up to x1, y1: those not in it)
    Kind kind;
    bool round = false; // (a circle, for a game that measures how far apart the middles are)
    int corners = 0;    // (not 0: neither, but what lies within these, in order; two are a line. hitboxes::Outline makes them)
    float corner[16][2] = {};
};

// The menu's page of modes (every game's: the training tools' page is under it, and a game's other modes' pages), and
// the training tools' page (the features' category)
constexpr const char *kModesPage = "Alternative modes", *kTrainingPage = "Training mode";
// The Mods tab: what changes the game itself, by someone other than its makers (Japhei's options), each off unless chosen.
// As the Game page's: the host's online (frontend/netplay.cpp), and off in attract mode (frontend/main.cpp)
constexpr const char *kModsPage = "Mods";
// The gadgets' page, under the Display page (their features' category): for play of every kind, not only training
constexpr const char *kGadgetsPage = "Gadgets";
constexpr const char *kReplayViewerPage = "Recording viewer"; // (what is drawn over a replay: frontend/replay_viewer.h)
// Side art's page, under the Display page: what fills the space beside the picture (frontend/side_art.h, frontend/backdrop.h)
constexpr const char *kSideArtPage = "Side art";

// (Game::unseen's bits besides player 1's controls: player 1's Start and a coin, held that frame)
constexpr int kUnseenStart = 1 << 16, kUnseenCoin = 1 << 17, kUnseenStart2 = 1 << 18; // (the last: player 2's Start)

// A scoring counter the game hides, for the "Scoring readouts" training feature (shown down the picture's left side):
// its name and how to read its value now ("": nothing to show, as between games)
struct Readout {
    const char *name;
    std::string (*value)(const Board &board);
};

// A gadget (the feature "Gadgets", frontend/gadgets.h): a framed panel beside the picture, in the window's space
// the picture leaves at its sides. Read from the game's memory each
// frame shown, never written to it. A Words gadget shows `words` (lines broken at '\n'; "": the gadget not shown, as
// between games); a Meter its `level` as a bar, with `words` beside it; a Graph its `level` kept over the last
// half a minute as a line (the rank graph), the value now with `words` under it. `level` gives the value now and the
// most it can be; false: none now (the gadget not shown, and a Graph's line begun again)
struct Gadget {
    enum class Kind { Words, Meter, Graph };
    const char *title;
    Kind kind = Kind::Words;
    std::string (*words)(const Board &board) = nullptr;
    bool (*level)(const Board &board, int &value, int &most) = nullptr;
    uint32_t colour = 0xFFFFC040u; // (the bar's or the line's: red in the low byte)
    bool right = false;            // (the picture's right side; the left otherwise)
};

// What a game writes over the picture itself (Game::hud): words, their box's top at y and its left, middle or right at x as
// `align` is -1, 0 or 1; and boxes. All in fractions of the picture's width and height; colours with red in the low byte
struct HudDrawing {
    struct Line {
        float x, y;
        int align;
        std::string words;
        uint32_t colour = 0xFFFFFFFFu;
    };
    struct Box {
        float x0, y0, x1, y1;
        uint32_t colour;
    };
    std::vector<Line> lines;
    std::vector<Box> boxes;
};

// A number kept in BCD (a score as many games keep it: a digit a nibble) as a number, for Game::score
inline long long FromBcd(uint64_t bcd) {
    long long n = 0, scale = 1;
    for (; bcd; bcd >>= 4, scale *= 10) {
        n += static_cast<long long>(bcd & 15) * scale;
    }
    return n;
}

struct Game {
    std::vector<recomp::FeatureInfo> features;
    // The game draws on the picture it shows (480 lines, no second picture): none waits finished, and One frame less runs the whole of the
    // next frame, unseen, to have it
    bool onePicture = false;
    // ... and that is too much for the Steam Machine, or nearly (docs/ZN.md, "Input lag"): the option says it needs a fast computer
    bool slowOneFrameLess = false;
    // The game sends the whole of its next picture soon after putting one on show (drawLines): Draw at once is offered
    // (tools/check_one_frame_less.sh with FEATURE=draw_at_once proves it). On a Model 2: always, its lists wait two frames
    bool drawsNext = false;
    // How many lines after that it has sent it; or -1: the program changes what it sent while the board draws it, so it is drawn at the
    // board's pace, a frame's work more for this machine
    int drawLines = 90;
    // The game works each frame on a reading of the controls so many frames old: Newest controls is offered, which gives it the newest
    // (boards/zn/checks/newest.sh proves it)
    int controlsWait = 0;
    // Before each frame, with each feature's value (in the order of `features`)
    void (*beforeFrame)(Board &board, const std::vector<int> &values) = nullptr;
    // When the board is made (and made anew at a reset): the game's hooks put on its CPU
    void (*start)(Board &board) = nullptr;
    // Asked before each frame: -1, or (the game is being run to where a mode begins, unseen and as fast as the
    // machine goes) player 1's controls for the frame, with kUnseenStart / kUnseenCoin for the cabinet's
    int (*unseen)(Board &board, const std::vector<int> &values) = nullptr;
    // Begin a new game now (the in-game menu's "Begin at the stage"): asked just before the board is made anew, it
    // has `unseen` run the new board through its start-up, a coin and Start, to the beginning of the stage chosen
    void (*beginNow)() = nullptr;
    // After each frame, before its picture is shown
    void (*afterFrame)(Board &board, const std::vector<int> &values) = nullptr;
    // The in-game menu is about to open: a feature the game changed by itself (a key of its own) put in `values`, so the menu shows
    // what is so, and a press that went with opening it forgotten
    void (*menuOpens)(std::vector<int> &values) = nullptr;
    // The hit boxes as the board is now (the feature "hit_boxes": the game's own test, read from its memory)
    void (*hitBoxes)(const Board &board, std::vector<HitBox> &out) = nullptr;
    int pictureLag = 0; // how many frames after the boxes were so the picture they belong to is on show
    // Player 1's ship put at (x, y), in the board's pixels, where hitBoxes would then give the middle of its box: the
    // touch screen's Touch movement 1:1 (frontend/touch.h), asked as the game reads its controls. (x, y) is first brought
    // within where the game's own steering takes the ship, and given back so; with `put` false only that, the ship
    // left where it is. False: not now (no ship the player's: one lost and falling, the title)
    bool (*moveShip)(Board &board, float &x, float &y, bool put) = nullptr;
    // Player 1's ship's place as moveShip takes it: the middle of its box as hitBoxes gives it, but not rounded to the
    // whole pixels a game may test boxes in, so that following the finger 1:1 knows exactly where the ship went (none:
    // hitBoxes'). False: no ship of player 1's in the boxes
    bool (*shipAt)(const Board &board, float &x, float &y) = nullptr;
    // The touch controls' buttons (frontend/touch.h: shown by what they do, as the game's `buttons` name them) as this game
    // wants them now: a game whose player chooses where its buttons are (Dai-Fukkatsu's control select, whose Type B
    // swaps Full auto and Hyper) has them moved there. The keys' and a gamepad's are the player's own, as bound
    uint32_t (*touchButtons)(const Board &board, uint32_t bits) = nullptr;
    // A touch button's name as what it does now, where the game changes that (Dai-Fukkatsu's Power style, whose bomb
    // button switches its shot to Boost and back): `button` its place in `buttons` (0 the first); nullptr its own name
    const char *(*touchLabel)(const Board &board, int button) = nullptr;
    // The game two people are playing, after a frame (none: the game has no winner to say; online it is then no set)
    Versus (*versus)(const Board &board) = nullptr;
    // A round of a fighting game is being fought, by two people or by one against the computer (none: not a fighting game):
    // what Save all replays keeps a match from (frontend/play_keeper.h)
    bool (*fighting)(const Board &board) = nullptr;
    // A side of a fight against the computer made a person's, so that it answers to its controls (a replay's side taken over in the
    // viewer: frontend/main.cpp), asked before each frame of a round while it is. None: the game can't, and a player is told so
    // (boards/zn/checks/person.cpp proves it, and finds where a game keeps it)
    void (*person)(Board &board, int side) = nullptr;
    // The computer's again, asked once when the round it was given in is over (none: the game sees to it by itself)
    void (*computer)(Board &board, int side) = nullptr;
    // The game's own rows in the in-game menu that begin a new game its own way (an alternative mode, from its page):
    // `command` is told which was chosen just before the board is made anew, and has `unseen` run the new board to
    // where the mode begins; -1: the board is being made anew for something else (Reset, Begin at the stage: no mode)
    std::vector<recomp::MenuCommand> commands;
    void (*command)(int which) = nullptr;
    // A custom soundtrack (naomi/port/soundtrack.h, the NAOMI games' player): the game's songs, each with the name its
    // file goes by, and which of a song's files plays now (soundtrack.ini's file2, file3...; none: the first). The
    // board says which song the game asked its sound driver for (Board::Music). None: no Custom soundtrack row
    std::vector<naomicomp::Song> songs;
    int (*songVariant)(uint16_t song) = nullptr;
    // The song of what the board says was asked for (its number in `songs`, -1: none of them), for a board whose
    // songs are named by their data (ST-V: boards/stv/sound_driver.h); none: the board's own number
    int (*musicSong)(const naomicomp::MusicAsk &ask) = nullptr;
    // Told of a command first: true if it is done where the game stands, with no board made anew
    bool (*commandInPlace)(Board &board, int which) = nullptr;
    // The controls as the front end has just read them, before the game has them: a dummy's put in player 2's place. Asked
    // each time they are read, also for frames run ahead. Not online, not for a replay's
    void (*controls)(Board &board, uint32_t inputs[2], uint32_t &system) = nullptr;
    // Asked after afterFrame: a kept state of the board to go to now (none: nullptr); then `jumped`, once it is there
    const std::vector<uint8_t> *(*jump)() = nullptr;
    void (*jumped)(Board &board) = nullptr;
    // True while the game's features keep more from frame to frame than the board (a training session): no frame is then run
    // as the game's own on a guess of its controls
    bool (*keepsMore)() = nullptr;
    // A replay is watched (`shown`: kWatch and which readouts), or no longer (0): no session of the player's own meanwhile, nothing
    // of the game changed, only what the readouts say of it. `watched`: what they have counted so far, kept with a moment of
    // the replay and put back with it (empty: afresh)
    enum : int { kWatch = 1, kWatchInputs = 2, kWatchData = 4 };
    void (*watch)(int shown) = nullptr;
    void (*watched)(Board &board, std::vector<uint8_t> &counted, bool putBack) = nullptr;
    // Words and boxes over the picture this frame
    void (*hud)(const Board &board, HudDrawing &out) = nullptr;
    // Words for the top of the picture this frame (an alternative mode's readout: Dodge training's pattern and hits);
    // none: nothing shown
    std::string (*readout)(const Board &board) = nullptr;
    // A picture of the game's own over the board's (a mode's counter, its title): `picture` is the board's pixels before
    // they are turned (its width x height, red in the low byte, alpha in the high), given see-through and shown under the
    // tools' words, turned and scaled as the board's picture is. False: nothing this frame
    bool (*drawOver)(const Board &board, std::vector<uint32_t> &picture) = nullptr;
    // True while a game is being played (the ship is the player's), where the game's facts say so: the input lag
    // readout measures only then
    bool (*playing)(Board &board) = nullptr;
    // The scoring counters the game hides (gems, gauges, the hidden counter), read from its memory: with any, the
    // toolkit offers the feature "readouts" on the Training mode page
    std::vector<Readout> readouts;
    // (what the readouts feature's description says they are, after "Shown down the left of the picture: ")
    const char *readoutsWhat = nullptr;
    // The game's own gadgets (Gadget above); every game also has the toolkit's: the controls held, and with `score`
    // and `stage` the score each stage made
    std::vector<Gadget> gadgets;
    // Player 1's score now, and the stage played (0 the first; a second loop's stages after the first loop's), while
    // a player's game is played; -1 otherwise (the attract show's, the title): the "Score by stage" gadget
    long long (*score)(const Board &board) = nullptr;
    int (*stage)(const Board &board) = nullptr;
    // True while a stage's results are up and what the score gains is that stage's, though `stage` is the next one
    // already (it may turn true a few frames before `stage` moves on or after): for that gadget; none: the game moves its
    // stage on after the bonus
    bool (*stagePaying)(const Board &board) = nullptr;
    // The features that make the game easier (their names), besides every game's own: a game with one on does not count
    // towards that gadget's bests (shmup::MakeGame's: the gauges kept full)
    std::vector<std::string> easier;
    // The mode played (Original, Maniac...), for that gadget's bests, whose scores do not compare; none: one mode
    int (*mode)(const Board &board) = nullptr;
    // (the stages' names for that gadget, in order; none: their numbers)
    std::vector<std::string> stageNames;
    // (the picture Side art's Follow the stage shows, "Stage N" N-1, where it is not `stage`'s: a game whose stages are
    // played in an order the player chooses has its pictures by place; none: `stage`)
    int (*stagePicture)(const Board &board) = nullptr;
    // (false: `stage` is the place in the game and no stagePicture says which stage is there, as where the game
    // shuffles its stages: no Follow the stage)
    bool stageFollowed = true;
};
// The game's own (games/<id>/src)
const Game &ThisGame();

// The gadgets' features, one each, on the Gadgets page (runtime/features.cpp): the game's own (Game::gadgets, named
// gadget_ and its title's words: gadget_bullet_speed), then the toolkit's: gadget_counters (a game with readouts and
// no gadgets of its own), gadget_score_by_stage (with Game::score and stage), gadget_speed, gadget_fps, gadget_controls.
// A settings file from before them, with one "gadgets" for all, has them all as it was (frontend/main.cpp)
struct GadgetFeature {
    std::string name, title, description;
};
const std::vector<GadgetFeature> &GadgetFeatures();
// Whether any of them is on (`values` in AllFeatures' order)
bool AnyGadget(const std::vector<int> &values);

// (a port's own flag, recomp-common/settings.h's 16 to 1024: as cps2recomp's) Set on the launcher: the in-game menu
// shows it and can only put it back to its first choice (off). For a monitor's resolution, where a mode the monitor
// cannot take, chosen while playing, could harm it
constexpr unsigned kFeatureLauncherOnly = 1024;

// Every feature: the game's, then the toolkit's own (runtime/features.cpp), then the game program's
const std::vector<recomp::FeatureInfo> &AllFeatures();
// The game program's own features, after the toolkit's: the Arcade monitor page (frontend/main.cpp). Given once, before
// AllFeatures is first asked (the headless runners give none)
void AddProgramFeatures(std::vector<recomp::FeatureInfo> features);
// The Game page's subpage of the ways to less input lag than the board (run-ahead, early frame, one frame less)
inline constexpr const char *kInputLatencyPage = "Input latency";

enum class ToolkitFeature { Screen, Scaling, Shader, ScanlineDirection, RunAhead, EarlyFrame, OneFrameLess, DrawAtOnce, InputLag, PracticePoint, Rewind, FastForward, InputDisplay, SpeedReadout };
size_t FeatureIndex(ToolkitFeature feature);
// (the Shader feature's Your own: kYourOwnShader, runtime/own_shader.h)
size_t FeatureIndex(const std::string &name);

} // namespace mare
