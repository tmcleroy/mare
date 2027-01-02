// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// The toolkit's own features, after the game's and before the game program's (game.h)
#include "game.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

#include "../frontend/gadget_rows.h"
#include "../recomp-common/menu_turn.h"
#include "board_settings.h"
#include "romset.h"

namespace mare {

namespace {
    const std::vector<recomp::FeatureInfo> &ToolkitFeatures() {
        static const std::vector<recomp::FeatureInfo> features = {
            {"screen", "Display", "Rotate screen",
             "Turns the game and its menu, for a screen on its side. With CRT output on, the game is always on its side.",
             0, {"Upright", "Turned right", "Turned left"}},
            // (the menu, the tools' notes and the readouts turned with the picture for a monitor on its side:
            // recomp-common/menu_turn.h; frontend/main.cpp's menuTurnNow, frontend/hud.h)
            {"menu_orientation", "Display", recomp::turn::kTitle, recomp::turn::kDescription, 0, recomp::turn::Choices()},
            {"scaling", "Display", "Scaling",
             "Integer: sharp, with a border. Fill the window: larger, less even.",
             0, {"Integer (largest that fits)", "Fill the window", "1x", "2x", "3x", "4x", "5x", "6x", "7x", "8x"}},
            // (shader: frontend/shading.h; its presets kShaderPresets in frontend/main.cpp, in shaders/ beside the program: the
            // same list and words as cps2recomp's Display page, with CRT Newpixie among the CRTs; tools/librashader.sh.
            // Your own's presets: recomp-common/own_shaders.h, and its own row under this one in the menu and the
            // launcher. Kept by name, kShaderIds (shader_id, and beside it shader = its number in the order of the
            // releases before the names, kShaderNumbered: CRT Newpixie was 13, after Your own), so the list's order
            // is free)
            {"shader", "Display", "Shader",
             "Adds a CRT look, scanlines or smoother edges.",
             recomp::kFeatureMenuChoices,
             {"Off", "CRT Geom", "CRT Lottes", "CRT Royale", "CRT Guest", "CRT Light", "CRT Newpixie",
              "Cathode", "CRT DOS: clean", "CRT DOS: dirty", "CRT DOS: scanlines", "Scanlines: light",
              "Scanlines: strong", "Scanlines: OSSC", "Scanlines: dark", "xBRZ", "ScaleFX", "Your own"},
             {kShaderIds, kShaderIds + kShaderCount},
             {kShaderNumbered, kShaderNumbered + sizeof kShaderNumbered / sizeof kShaderNumbered[0]}},
            // (kept by name. Auto is the default (the user, 2026-12-29); before, Vertical was, and a change of any setting
            // wrote "vertical" in the file unasked: that id isn't known now, so such a file is Auto. Vertical chosen since is
            // "cabinet". Only the games with game.cfg's rotate have the row, below; naomi/runtime/features.cpp has the same
            // one, so the launcher sets both together)
            {"scanline_direction", "Display", "Scanline direction",
             "For games made for an upright monitor. Auto: fits your screen.",
             0, {"Auto", "Vertical", "Horizontal"}, {"auto-by-shape", "cabinet", "horizontal"}, {"auto-by-shape", "horizontal"}},
            // (kept by name: before Auto the numbers were Off and the frames, 0 to 4, and they still are; Auto is written
            // with no number, which an older build reads as its default, Off. frontend/auto_ahead.h)
            {"run_ahead", kInputLatencyPage, "Run-ahead",
             "Less input lag, same gameplay. Uses more CPU. Auto: as much as this computer can do.",
             0, {"Off", "Auto", "1 frame", "2 frames", "3 frames", "4 frames"}, {"off", "auto", "1", "2", "3", "4"},
             {"off", "1", "2", "3", "4"}},
            // (early_frame: frontend/early_frame.h, frontend/main.cpp)
            {"early_frame", kInputLatencyPage, "Early frame (experimental)",
             "Up to a frame less input lag. Needs VSync off, so the picture can tear.",
             0, {}},
            // (one_frame_less: frontend/hw_zn.h's TakePicture, boards/zn/cabinet.cpp's PictureAhead)
            {"one_frame_less", kInputLatencyPage, "One frame less",
             "The picture shows a frame (17 ms) sooner than on the arcade.",
             0, {}},
            // (only in the games that say so: Game::drawsNext)
            {"draw_at_once", kInputLatencyPage, "Draw at once",
             "The picture shows two frames (33 ms) sooner. Includes One frame less. Needs a faster computer.",
             0, {}},
            // (only in the games that say so: Game::controlsWait)
            {"newest_controls", kInputLatencyPage, "Newest controls",
             "A frame (17 ms) less input lag. Online, the host's setting counts for both.",
             0, {}},
            // (frontend/keep_awake.h. The first choice, 0, is the default, Full, as Slowdown's On; each machine's own
            // online, frontend/netplay.cpp. Kept by name: before Full was the default, 0 was Light, the default, 1 Off and
            // 2 Full. An old 0, which a file has whenever another setting was changed, is read as Full, the default
            // now; Light is written with no number, which an older build reads as its default, Light. Off's id is
            // "rest": an id "off" is read as the first choice, recomp-common/settings.cpp)
            {"keep_awake", "Game", "CPU use while waiting",
             "Full: steadiest. Light or Off: saves power.",
             0, {"Full", "Light", "Off"}, {"full", "light", "rest"}, {"", "rest", "full"}},
            // (frontend/main.cpp's resumeAt: the choice's number is the seconds)
            {"resume_countdown", "Game", "Countdown after the menu",
             "A countdown before the game goes on, after the menu closes.",
             0, {"Off", "1 second", "2 seconds", "3 seconds", "4 seconds", "5 seconds"}},
            {"input_lag", "Display", "Input lag readout",
             "The game's input lag in frames. Your screen adds its own.",
             0, {}},
            {"fps_counter", "Display", "FPS counter",
             "Frames a second, top right. The game's own slowdown doesn't count.",
             0, {}},
            // (as cps2recomp's display_vsync: frontend/main.cpp's setVsync; off, a frame is shown the moment it is done)
            {"display_vsync", "Display", "VSync",
             "Stops the picture tearing. Off: a little less lag.",
             0, {}},
            // (as cps2recomp's: frontend/hud.h's kOverlayOpacity, the boxes behind the words and the words' own)
            {"overlay_opacity", "Display", "Overlay opacity",
             "How solid the text and boxes over the picture are.",
             0, {"Soft", "Faint", "High contrast"}},
            // (frontend/hud.h's TextSize, as NAOMI's: kept by name, Normal before the sizes, and Small, by their numbers)
            {"overlay_text", "Display", "Overlay text",
             "The size of the text over the picture.",
             0, {"Medium", "Large", "Extra large", "Small"}, {"medium", "large", "xlarge", "small"}, {"medium", "small"}},
            // (frontend/overlay_font.h, as cps2recomp's; each player's own online, the Display page is)
            {"overlay_font", "Display", "Overlay font",
             "The font of the text over the picture. An arcade monitor keeps the game's own.",
             0, {"Retro", "Modern"}},
#ifdef __ANDROID__
            // (frontend/touch.h)
            {"touch_controls", "Controls", "Touch controls",
             "The game's buttons and Menu on the screen. They hide when a gamepad or key is used, and come back at "
             "a touch.",
             0, {"On (until a gamepad is used)", "Off"}},
            {"touch_movement", "Controls", "Touch movement",
             "Follow the finger: drag anywhere and the ship moves as far as your finger does. Stick: a stick drawn "
             "on the screen.",
             0, {"Follow the finger", "Stick"}},
#endif
            {"practice_point", kTrainingPage, "Practice point",
             "A place to jump back to. Set it: \\ or right shoulder. Go back: Backspace or left shoulder. Replay the last try: ].",
             0, {}},
            {"rewind", kTrainingPage, "Rewind",
             "Hold R or the left trigger to go back, up to about a minute.",
             0, {}},
            // (frontend/main.cpp's rewindCountdownSeconds: the choice's number is an index into 0, 1, 3 and 5 seconds)
            {"rewind_countdown", kTrainingPage, "Countdown after rewind",
             "A countdown before the game goes on, after you let go of rewind.",
             0, {"Off", "1 second", "3 seconds", "5 seconds"}},
            {"fast_forward", kTrainingPage, "Fast forward",
             "Hold Tab or the right trigger to speed the game up, without sound.",
             0, {}},
            {"input_display", kTrainingPage, "Input display",
             "The stick and buttons as the game reads them, in the corner.", 0, {}},
            // (1 was On when this was on or off: a file's 1 is On still)
            {"speed_readout", kTrainingPage, "Speed readout",
             "100% is full speed. With the host's time: also how long this computer takes on a frame.",
             0, {"Off", "On", "On, with the host's time"}},
            // (Board::slowdownOff; docs/SLOWDOWN.md. Not called "slowdown": a settings file from the shooters' program can have
            // that with a number that meant another thing. naomi/runtime/features.cpp has the same row, so the launcher sets both)
            {"slowdown_off", "Game", "Slowdown",
             "Off: no slowdown in busy scenes, unlike the arcade.",
             0, {"Arcade", "Off"}},
            // (the host's, before hosting: frontend/first_to.h)
            {"online_first_to", "Online", "Set format",
             "Casual, or first to 3, 5 or 10 wins. The host chooses.",
             0, {"Casual", "FT3", "FT5", "FT10"}},
            // (each player's own, said in the hello; the host gives the sides from both: Netplay::Waiting, frontend/side_preference.h)
            {"online_side", "Online", "Preferred side",
             "If both players pick the same side, it's random.",
             0, {"No preference", "Player 1", "Player 2"}},
            {"online_ping", "Online", "Show ping",
             "The time to the other player and back.",
             recomp::kFeatureEnhanced, {}},
            {"online_delay", "Online", "Show input delay",
             "Both players' input delay.",
             0, {}},
            {"online_stats", "Online", "Show network stats",
             "Jitter and rollbacks. If both rise, try more input delay.",
             0, {}},
            {"online_unlisted", "Online", "Unlisted match",
             "Keeps your matches out of Online matches. Your code still works.",
             0, {}},
            {"online_hide_names", "Online", "Hide names",
             "Hides both players' names on the screen.", 0, {}},
            // (by name, after the ToolkitFeature list's: frontend/main.cpp)
            {"online_hide_spectators", "Online", "Hide spectator count",
             "They can still watch.",
             0, {}},
            {"aspect", "Display", "Aspect",
             "As the cabinet: the arcade's shape. Square pixels: slightly different.",
             0, {"As the cabinet (4:3)", "Square pixels"}},
            {"internal_resolution", "Display", "Internal resolution",
             "Sharper 3D. Not used with a shader or the Software renderer.",
             // (there was an Automatic, "auto" and the number 1, until 2026-12-29: such a file is 2x)
             recomp::kFeatureEnhanced, {"As the board", "2x", "3x", "4x"}, {"off", "2x", "3x", "4x"}},
            {"black_frame_insertion", "Display", "Black frame insertion",
             "Less motion blur on screens of 120 Hz or more. Sharpest is darker than Brighter. Not online.",
             0, {"Off", "Sharpest (1 lit frame)", "Brighter (half lit)"}},
            // (renderer: read once as the game starts, frontend/main.cpp; --software is Software whatever this says)
            {"renderer", "Display", "Renderer",
             "Try Software if the picture is wrong or slow. Restart the game to apply.",
             0, {"GPU", "Software"}},
            {"boot", "Game", "Game start",
             "Skip the arcade's startup checks, or watch them.",
             0, {"Straight to the title", "Full startup"}},
            // (frontend/socd.h; each player's own online: frontend/netplay.cpp)
            {"socd", "Game", "SOCD cleaner",
             "What happens when you hold left and right, or up and down.",
             0, {"Off", "Neutral (U+D=N, L+R=N)", "Hit box (U+D=U, L+R=N)", "4-way, no diagonals"}},
            // (sound_filter: frontend/sound_filter.h, in the frontend; only what is heard, so it is each player's own online)
            {"sound_filter", "Sound", "Sound filter",
             "Softens harsh treble, for headphones and good speakers. Softer is warmer still.",
             0, {"Off", "Soft", "Softer"}},
            // (frontend/main.cpp, port's mono_sound.h as naomi/ has it; only what is heard, each player's own online)
            {"mono_sound", "Sound", "Mono sound",
             "The same sound in both ears, so one earbud hears everything.",
             0, {}},
            // (the Scene export page's Record clip: frontend/scene.h, frontend/main.cpp's sceneClip; only what is saved here)
            {"scene_clip_length", "Scene export", "Clip length", "", 0,
             {"3 seconds", "5 seconds", "10 seconds"}},
            // (the Replays page's: frontend/main.cpp's ReplayRun; which file Record replay and Play replay use, their own
            // slots, not the save states')
            // (frontend/play_keeper.h; the NAOMI games' switch has the same name, naomi/runtime/features.cpp)
            {"match_replays", "Recordings", "Save all recordings",
             "Keeps your latest 30 plays, up to 300 MB. Not in training.",
             recomp::kFeatureEnhanced, {}},
            {"replay_slot", "Recordings", "Recording slot", "Which slot Record records into and Play recording plays.", 0,
             [] {
                 std::vector<std::string> slots; // (1 to 99, as the save states' Slot)
                 for (int i = 1; i <= 99; i++) {
                     slots.push_back(std::to_string(i));
                 }
                 return slots;
             }()},
            // (frontend/main.cpp's replayCorner: only where a recording's clock is drawn, nothing of the game or the replay)
            {"record_clock", "Recordings", "Recording time",
             "Where the recording's time is shown: top middle, top left, or not at all.",
             0, {"Top", "Corner", "Off"}},
        };
        return features;
    }
} // namespace

namespace {
    std::vector<recomp::FeatureInfo> &ProgramFeatures() {
        static std::vector<recomp::FeatureInfo> features;
        return features;
    }
} // namespace

const std::vector<GadgetFeature> &GadgetFeatures() {
    static const std::vector<GadgetFeature> list = [] {
        std::vector<GadgetFeature> out;
        const std::string about = port::kGadgetAbout;
        for (const Gadget &g : ThisGame().gadgets) {
            // (its name from its title: "BULLET SPEED" gadget_bullet_speed, its row's title "Bullet speed")
            std::string name = "gadget_", title;
            for (const char *c = g.title; *c; c++) {
                const unsigned char u = static_cast<unsigned char>(*c);
                name += std::isalnum(u) ? static_cast<char>(std::tolower(u)) : '_';
                title += title.empty() ? static_cast<char>(*c) : static_cast<char>(std::tolower(u));
            }
            out.push_back({name, title, "A counter the game keeps and does not show." + about});
        }
        if (ThisGame().gadgets.empty() && !ThisGame().readouts.empty()) {
            out.push_back({port::kCountersGadget, "Counters", port::kCountersDescription + about});
        }
        if (ThisGame().score && ThisGame().stage) {
            out.push_back({"gadget_score_by_stage", "Score by stage", "The score each stage made in this game, and the total." + about});
        }
        // (every game's: frontend/gadget_rows.h, NAOMI's too)
        for (const port::CommonGadget &g : port::kCommonGadgets) {
            out.push_back({g.name, g.title, g.description + about});
        }
        // (and the Frame time graph, which needs no wide window: over the picture where there is no room beside it)
        out.push_back({port::kFrameTimeGadget.name, port::kFrameTimeGadget.title, port::kFrameTimeGadget.description});
        return out;
    }();
    return list;
}

bool AnyGadget(const std::vector<int> &values) {
    for (const GadgetFeature &g : GadgetFeatures()) {
        // (not the Frame time graph: over the picture, it needs no wider window)
        if (g.name == port::kFrameTimeGadget.name) {
            continue;
        }
        if (const size_t at = FeatureIndex(g.name); at < values.size() && values[at]) {
            return true;
        }
    }
    return false;
}

void AddProgramFeatures(std::vector<recomp::FeatureInfo> features) {
    ProgramFeatures().insert(ProgramFeatures().end(), features.begin(), features.end());
}

const std::vector<recomp::FeatureInfo> &AllFeatures() {
    static const std::vector<recomp::FeatureInfo> all = [] {
        std::vector<recomp::FeatureInfo> list = ThisGame().features;
        // (the replay viewer's: frontend/replay_viewer.h; the NAOMI games' page has the same, naomi/runtime/features.cpp)
        list.push_back({"replay_bar", kReplayViewerPage, "Controls bar",
                        "The bar that shows where a recording is and its buttons.",
                        0, {"Shown while used", "Always", "Hidden"}});
        if (!ThisGame().songs.empty()) {
            // (a custom soundtrack, as the NAOMI games have it, naomi/runtime/features.cpp: the same rows and words; the
            // folder is chosen on the launcher)
            list.push_back({"custom_soundtrack", "Sound", "Custom soundtrack",
                            "Plays your own music. A file named as in songs.txt replaces that song; others play as a playlist.",
                            recomp::kFeatureEnhanced, {"Off", "On", "On, shuffled"}});
            list.push_back({"custom_soundtrack_volume", "Sound", "Custom music volume",
                            "How loud your music plays beside the game's sound.",
                            recomp::kFeatureSlider, {"100%", "90%", "80%", "70%", "60%", "50%", "40%", "30%", "20%", "10%", "Off"}});
        }
        if (ThisGame().hitBoxes) {
            list.push_back({"replay_boxes", kReplayViewerPage, "Hit boxes", "Hit boxes shown over recordings.", recomp::kFeatureEnhanced, {}});
        }
        list.push_back({"replay_inputs", kReplayViewerPage, "Inputs", "What each player pressed, shown over recordings.", recomp::kFeatureEnhanced, {}});
        if (ThisGame().watch) {
            list.push_back({"replay_data", kReplayViewerPage, "Frame data", "Frame data, the frame meter and combo damage, shown over recordings.", 0, {}});
        }
        if (!ThisGame().readouts.empty()) {
            // (a choice of side, Off and Left the old off and on: a settings file from before means the same)
            list.push_back({"readouts", kTrainingPage, "Scoring readouts",
                            std::string("The counters the game keeps and does not show, read from its memory as it plays. Shown down "
                                        "the left or the right of the picture, clear of the game's own counters on the other: ") +
                                (ThisGame().readoutsWhat ? ThisGame().readoutsWhat : "") + ".",
                            0, {"Off", "Left", "Right"}});
        }
        // (the gadgets, each on or off by itself on the Gadgets page: the game's own, then every game's, in the order
        // frontend/gadgets.h draws them; GadgetFeatures)
        for (const GadgetFeature &g : GadgetFeatures()) {
            list.push_back({g.name, kGadgetsPage, g.title, g.description, 0, {}});
        }
#ifndef __ANDROID__
        // (frontend/side_art.h: the game's own pictures, made from the player's ROM set by the game program)
        list.push_back({"side_art", kSideArtPage, "Side art",
                        "Fills the sides of a wide window. Split: one picture across both. Put your own in side-art/.",
                        0, {"Off", "On", "Split", "Blurred game"}});
        // (how wide Blurred game's blur is: frontend/backdrop.h's BackdropDivisor; changed live, as Side art is)
        list.push_back({"side_art_blur", kSideArtPage, "Side art blur",
                        "How blurred the sides are, with Blurred game.",
                        0, {"Medium", "Light", "Heavy"}});
        list.push_back({"side_art_size", kSideArtPage, "Side art size",
                        "Fit: the whole picture, over a blurred copy. Fill: fills the side, cropped.",
                        0, {"Fit", "Fill"}});
        {
            // (the game's pictures by name: game.cfg's side_art_N)
            recomp::FeatureInfo pick{"side_art_picture", kSideArtPage, "Side art picture",
                                     "Which picture fills the sides.",
                                     0, {"As the game has them"}, {"game"}};
            std::vector<std::string> names;
            int stages = 0;
            std::set<int> stageNumbers;
            for (int i = 1; i <= 32; i++) {
                const std::string moment = GameConfigValue(("side_art_" + std::to_string(i)).c_str());
                if (!moment.empty()) {
                    std::string name = moment.substr(0, moment.find('|'));
                    while (!name.empty() && name.back() == ' ') {
                        name.pop_back();
                    }
                    // ("Stage 2 b" and "Stage 2 c" are more pictures of stage 2, not more stages)
                    int number = 0;
                    if (name.rfind("Stage ", 0) == 0 && sscanf(name.c_str() + 6, "%d", &number) == 1 && stageNumbers.insert(number).second) {
                        stages++;
                    }
                    names.push_back(name);
                }
            }
            // (Follow the stage: where the game's facts say the stage played and it has pictures of two stages or more.
            // There it is the first choice, the default, and the choices are kept by name (side_art_picture_id): the
            // numbers of before are read as they were, but for 0, which was the default and is read as the default now)
            if (stages >= 2 && ThisGame().stage && ThisGame().stageFollowed) {
                pick.choices.insert(pick.choices.begin(), "Follow the stage");
                pick.description = "Which picture fills the sides.";
                pick.ids = {"follow", "game"};
                pick.numbered = {"follow", "follow"};
            }
            // (kept by name in every game: where there is no Follow the stage the numbers of before are the ids' own order)
            for (const std::string &name : names) {
                std::string id = "picture-";
                for (const char c : name) {
                    id += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '-';
                }
                pick.ids.push_back(id);
                if (!pick.numbered.empty()) {
                    pick.numbered.push_back(id);
                }
            }
            pick.choices.insert(pick.choices.end(), names.begin(), names.end());
            // (the game's covers, recomp-common/game_covers.h: frontend/main.cpp reads the last two choices as these)
            pick.choices.insert(pick.choices.end(), {"Cover", "Two covers"});
            pick.ids.insert(pick.ids.end(), {"cover", "covers"});
            list.push_back(pick);
        }
#endif
        // (the Board page's, from game.cfg, after the game's own; the Controls page's autofire after the toolkit's:
        // runtime/board_settings.h)
        const std::vector<recomp::FeatureInfo> board = BoardSettingFeatures(), autofire = AutofireFeatures();
        list.insert(list.end(), board.begin(), board.end());
        // (a game whose attract show has today's ranking, made anew at power on: runtime/todays_ranking.h)
        if (!GameConfigValue("todays_ranking").empty()) {
            list.push_back({"todays_ranking", "Board", "Today's ranking from kept",
                            "Today's ranking starts with your saved scores, not the arcade's. Not online, in recordings or after loading a state.",
                            recomp::kFeatureOwn, {}});
        }
#ifdef __ANDROID__
        if (ThisGame().hitBoxes && GameConfigValue("buttons").rfind("Shot|Bomb", 0) == 0) {
            list.push_back({"touch_profile", "Controls", "Touch profile",
                            "Arcade: Touch movement and the game's buttons. Auto shot: the ship follows your finger and fires "
                            "while in play; FOCUS holds the shot.",
                            0, {"Arcade", "Auto shot"}});
            list.push_back({"touch_buttons", "Controls", "Auto shot buttons",
                            "Which side Auto shot puts FOCUS and BOMB: the left, steering with your right hand, or the right.",
                            0, {"Left", "Right"}});
        }
        // (frontend/touch.h's Direct: a game that can put its ship where the finger says)
        if (ThisGame().hitBoxes && ThisGame().moveShip) {
            list.push_back({"touch_direct", "Controls", "Touch movement 1:1",
                            "The ship moves exactly with your finger, as in Cave's phone ports. Easier than the board; not while "
                            "recording or online.",
                            0, {}});
        }
#endif
        if (Board::kCountsCredits || !GameConfigValue("credits").empty()) { // (runtime/free_play.h)
            list.push_back({"free_play", "Game", "Free play",
                            "No coins needed: just press Start.",
                            recomp::kFeatureEnhanced, {}});
        }
        list.insert(list.end(), ToolkitFeatures().begin(), ToolkitFeatures().end());
        list.insert(list.end(), autofire.begin(), autofire.end());
        list.insert(list.end(), ProgramFeatures().begin(), ProgramFeatures().end());
        list.erase(std::remove_if(list.begin(), list.end(), [](const recomp::FeatureInfo &f) {
            const std::string name = f.name;
            // (a board whose finished picture doesn't wait has none of the first: Board::kHasOneFrameLess)
            return (name == "slowdown_off" && (!Board::kHasSlowdownOff || GameConfigValue("slowdown_off") == "no")) ||
                   (name == "one_frame_less" && !Board::kHasOneFrameLess) || (name == "newest_controls" && !ThisGame().controlsWait) ||
                   (name == "draw_at_once" && !ThisGame().drawsNext) ||
                   (name == "scanline_direction" && atoi(GameConfigValue("rotate").c_str()) == 0) ||
                   (name == "online_first_to" && !ThisGame().versus) || (name == "internal_resolution" && (GameConfigValue("board") == "stv" || GameConfigValue("board") == "kaneko")) ||
                   (name == "boot" && GameConfigValue("title_frame").empty()); // (nowhere to go straight to)
        }), list.end());
        if (GameConfigValue("slowdown_off") == "less") { // (a game Off takes most of its slowdown away from, not all: docs/SLOWDOWN.md)
            const auto row = std::find_if(list.begin(), list.end(), [](const recomp::FeatureInfo &f) { return std::string(f.name) == "slowdown_off"; });
            if (row != list.end()) {
                row->description = "Off: much less slowdown in busy scenes, unlike the arcade.";
            }
        }
        if (ThisGame().controlsWait == 2) {
            std::find_if(list.begin(), list.end(), [](const recomp::FeatureInfo &f) { return std::string(f.name) == "newest_controls"; })->description =
                "Two frames (33 ms) less input lag. Online, the host's setting counts for both.";
        }
        if (ThisGame().slowOneFrameLess) {
            std::find_if(list.begin(), list.end(), [](const recomp::FeatureInfo &f) { return std::string(f.name) == "one_frame_less"; })->description =
                "The picture shows a frame (17 ms) sooner than on the arcade. Needs a fast computer.";
        }
        if (GameConfigValue("board") == "model2a") { // (boards/model2/machine.h's atOnce)
            for (recomp::FeatureInfo &f : list) {
                if (std::string(f.name) == "draw_at_once") {
                    f.description = "Shows the 3D two frames (35 ms) sooner than the arcade did. Online too, each player's own.";
                }
            }
        }
        if (GameConfigValue("players") == "1") { // (nobody to play with: no online play)
            list.erase(std::remove_if(list.begin(), list.end(), [](const recomp::FeatureInfo &f) { return std::string(f.category) == "Online"; }), list.end());
        }
        return list;
    }();
    return all;
}

size_t FeatureIndex(ToolkitFeature feature) {
    // (by name: the list has features only some builds have, touch_controls on Android, so a place in it is not the enum's)
    static const char *const kNames[] = {"screen", "scaling", "shader", "scanline_direction", "run_ahead", "early_frame",
                                         "one_frame_less", "draw_at_once", "input_lag", "practice_point", "rewind", "fast_forward",
                                         "input_display", "speed_readout"};
    static_assert(sizeof kNames / sizeof kNames[0] == static_cast<size_t>(ToolkitFeature::SpeedReadout) + 1);
    static const std::vector<size_t> at = [] {
        std::vector<size_t> list;
        for (const char *name : kNames) {
            list.push_back(FeatureIndex(std::string(name)));
        }
        return list;
    }();
    return at[static_cast<size_t>(feature)];
}

size_t FeatureIndex(const std::string &name) {
    for (size_t i = 0; i < AllFeatures().size(); i++) {
        if (AllFeatures()[i].name == name) {
            return i;
        }
    }
    return AllFeatures().size();
}

} // namespace mare
