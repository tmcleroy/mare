// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The toolkit's own features, after the game's, and the program's after them (game.h)
#include "../machine/naomi.h"
#include "colours.h"
#include "game.h"
#include "../../frontend/gadget_rows.h"
#include "own_shader.h"
#include "romset.h"
#include "model.h"
#include "session.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace naomicomp {

namespace {
    const std::vector<recomp::FeatureInfo> &ToolkitFeatures() {
        static const std::vector<recomp::FeatureInfo> features = {
            {"resolution", "Display", "Resolution",
             "Higher is sharper. A shader always uses 1x.",
             recomp::kFeatureLauncher,
             {"1x", "2x", "3x", "4x"},
             {"off", "2x", "3x", "4x"},
             // (it was 2x first, then the board's)
             {"2x", "off", "3x", "4x"}},
            {"widescreen", "Display", "Widescreen",
             "Shows more of the stage in fights. Same gameplay. Other screens stay 4:3.",
             0, {"Off", "HUD at the edges", "HUD as on the board"}},
            // (port/main.cpp's followScale: who draws the 1x picture. Not in the NAOMI 2 games, which the graphics card always
            // draws: AllFeatures below)
            {"picture_by", "Display", "Accuracy at 1x",
             "Exact: like the arcade. Fast: for slower computers.",
             recomp::kFeatureLauncher, {"Automatic", "Exact", "Fast"}, {"auto", "exact", "fast"}},
            // (Naomi::slowdownOff; the same row as the other boards' (runtime/features.cpp), so the launcher sets both)
            {"slowdown_off", "Game", "Slowdown",
             "Off: no slowdown in busy scenes, unlike the arcade.",
             recomp::kFeatureLauncher, {"Arcade", "Off"}},
            // (port/socd.h, where the window reads the controls: online the other side gets them cleaned)
            {"socd", "Game", "SOCD cleaner",
             "What happens when you hold left and right, or up and down.",
             recomp::kFeatureLauncher, {"Off", "Neutral (U+D=N, L+R=N)", "Hit box (U+D=U, L+R=N)", "4-way, no diagonals"}},
            // (the ports' shared ones from here on, found by name; shader: port/shading.h, its presets kShaderPresets in
            // port/main.cpp, the same list and words as cps2recomp's and spelunkomp's. Kept by name, kShaderIds)
            {"shader", "Display", "Shader",
             "Adds a CRT look, scanlines or smoother edges.",
             recomp::kFeatureMenuChoices,
             {"Off", "CRT Geom", "CRT Lottes", "CRT Royale", "CRT Guest", "CRT Light", "CRT Newpixie",
              "Cathode", "CRT DOS: clean", "CRT DOS: dirty", "CRT DOS: scanlines", "Scanlines: light",
              "Scanlines: strong", "Scanlines: OSSC", "Scanlines: dark", "xBRZ", "ScaleFX", "Your own"},
             {kShaderIds, kShaderIds + kShaderCount}},
            {"scaling", "Display", "Scaling",
             "As large as fits: fills the window. Integer: sharp, with a border.",
             0, {"As large as fits", "Integer"}},
            // (port/backdrop.h; drawn in port/gpu_render.cpp and port/shading.cpp. Kept by name, so that choices can be added
            // between these without a saved choice changing its meaning)
            {"side_art", kSideArtPage, "Side art",
             "Fills the sides of a wide window. Split: one picture across both. Put your own in side-art/.",
             0, {"Off", "On", "Split", "Blurred game"}, {"off", "on", "split", "blur"}, {"off", "blur"}},
            {"side_art_blur", kSideArtPage, "Side art blur",
             "How blurred the sides are, with Blurred game.",
             0, {"Medium", "Light", "Heavy"}},
            // (port/side_pictures.h)
            {"side_art_picture", kSideArtPage, "Side art picture",
             "Which picture fills the sides. Make the title screens in MARE: Settings > Make side art.",
             0, {"Cover", "Two covers", "Title screen"}, {"cover", "covers", "title"}},
            {"side_art_size", kSideArtPage, "Side art size",
             "Fit: the whole picture, over a blurred copy. Fill: fills the side, cropped.",
             0, {"Fit", "Fill"}},
            {"overlay_opacity", "Display", "Overlay opacity",
             "How solid the text and boxes over the picture are.",
             0, {"Soft", "Faint", "High contrast"}},
            // (port/deflicker.h, video/shaders/deflicker.frag)
            {"flicker_blend", "Display", "Flicker blend",
             "Less flicker, as on a CRT.",
             recomp::kFeatureEnhanced, {}},
            // (port/hud.cpp: SetHudSize; Normal before the sizes, and Small, by their numbers)
            {"overlay_text", "Display", "Overlay text",
             "The size of the text over the picture.",
             0, {"Medium", "Large", "Extra large", "Small"}, {"medium", "large", "xlarge", "small"}, {"medium", "small"}},
            // (port/hud.cpp: SetHudFont; frontend/overlay_font.h, as cps2recomp's)
            {"overlay_font", "Display", "Overlay font",
             "The font of the text over the picture.",
             0, {"Retro", "Modern"}},
            // (port/main.cpp: LagSearch, lagLine)
            {"input_lag", "Display", "Input lag readout",
             "The game's input lag in frames. Your screen adds its own.",
             0, {}},
            {"fps_counter", "Display", "FPS counter",
             "Frames a second, top right. The game's own slowdown doesn't count.",
             0, {}},
            // (as cps2recomp's display_vsync: port/main.cpp's SetVsync; off, a frame is shown the moment it is done)
            {"display_vsync", "Display", "VSync",
             "Stops the picture tearing. Off: a little less lag. Early frame turns it off.",
             0, {}},
            // (port/auto_ahead.h has Auto's rules; the frames are run in port/main.cpp)
            {"run_ahead", kInputLatencyPage, "Run-ahead",
             "Less input lag, same gameplay. Uses more CPU. Auto: as much as this computer can do. Off while hit boxes are shown.",
             0, {"Off", "Auto", "1 frame", "2 frames", "3 frames"}, {"off", "auto", "1", "2", "3"}},
            // (port/early_frame.h; the wait for the next frame in port/main.cpp)
            {"early_frame", kInputLatencyPage, "Early frame (experimental)",
             "Up to a frame less input lag. Needs VSync off, so the picture can tear.",
             0, {}},
            // (port/gpu_render.cpp's ShownBuffer; only in the games that say so: Game::pictureWaits, AllFeatures below)
            {"one_frame_less", kInputLatencyPage, "One frame less (experimental)",
             "The picture shows a frame (17 ms) sooner than on the arcade. Off while hit boxes are shown.",
             0, {}},
            // (port/main.cpp's drawAhead; Game::listsWait)
            {"draw_at_once", kInputLatencyPage, "Draw at once (experimental)",
             "The picture shows two frames (33 ms) sooner. Includes One frame less. Needs a faster computer. Off while hit boxes are shown.",
             0, {}},
            // (Naomi::RefreshControls; Game::controlsWait)
            {"newest_controls", kInputLatencyPage, "Newest controls (experimental)",
             "Two frames (33 ms) less input lag. Online, the host's setting counts for both.",
             0, {}},
            {"practice_point", "Game", "Practice point",
             "A place to jump back to. Set it: \\ or right stick click. Go back: Backspace or left shoulder. Replay the last try: ]. Not online.",
             0, {}},
            {"rewind", "Game", "Rewind",
             "Hold R or the left trigger to go back, up to about half a minute. Not online. Uses up to 700 MB of memory.",
             0, {}},
            // (the choice is an index; the seconds are {0, 1, 3, 5}: port/main.cpp's kRewindCountdownSeconds)
            {"rewind_countdown", "Game", "Countdown after rewind",
             "A countdown before the game goes on, after you let go of rewind.",
             0, {"Off", "1 second", "3 seconds", "5 seconds"}},
            // (port/mono_sound.h, in the frontend: only what is heard, so it is each player's own online)
            {"mono_sound", "Sound", "Mono sound",
             "The same sound in both ears, so one earbud hears everything.",
             0, {}},
            // (port/sound_filter.h: only what is heard, so it is each player's own online)
            {"sound_filter", "Sound", "Sound filter",
             "Softens harsh treble, for headphones and good speakers. Softer is warmer still.",
             0, {"Off", "Soft", "Softer"}},
            {"online_ping", "Online", "Show ping",
             "The time to the other player and back.",
             recomp::kFeatureEnhanced | recomp::kFeatureLauncher, {}},
            {"online_stats", "Online", "Show network stats",
             "Jitter and rollbacks. If both rise, try more input delay.",
             recomp::kFeatureLauncher, {}},
            {"online_delay", "Online", "Show input delay",
             "Both players' input delay.",
             recomp::kFeatureLauncher, {}},
            // (each player's own, said in the hello; the host gives the sides from both: port/netplay.cpp, PickSides)
            {"online_side", "Online", "Preferred side",
             "If both players pick the same side, it's random.",
             recomp::kFeatureLauncher, {"No preference", "Player 1", "Player 2"}},
            {"online_unlisted", "Online", "Unlisted match",
             "Keeps your matches out of Online matches. Your code still works.",
             recomp::kFeatureLauncher, {}},
            {"online_hide_names", "Online", "Hide names",
             "Hides both players' names on the screen.", recomp::kFeatureLauncher, {}},
        };
        return features;
    }
    std::vector<recomp::FeatureInfo> &ProgramFeatures() {
        static std::vector<recomp::FeatureInfo> features;
        return features;
    }
    bool allMade = false; // (AllFeatures() asked for: the list is as it will stay)
} // namespace

void AddProgramFeatures(std::vector<recomp::FeatureInfo> features) {
    if (allMade) {
        fprintf(stderr, "AddProgramFeatures: too late, AllFeatures() is already made\n");
        return;
    }
    ProgramFeatures().insert(ProgramFeatures().end(), features.begin(), features.end());
}

const std::vector<recomp::FeatureInfo> &AllFeatures() {
    static const std::vector<recomp::FeatureInfo> all = [] {
        std::vector<recomp::FeatureInfo> list = ThisGame().features;
        // (the dummy's Record and Replay are for one run: the recording is not kept, so a Replay kept in settings.ini
        // replayed nothing, said so over every fight, and a collection's launcher gave it to the other games too)
        for (recomp::FeatureInfo &f : list) {
            if (f.name == std::string("dummy_record") || f.name == std::string("dummy_replay")) {
                f.flags |= recomp::kFeatureSession;
            }
        }
        list.insert(list.end(), ToolkitFeatures().begin(), ToolkitFeatures().end());
        if (ThisGame().resolutionEnhanced) {
            recomp::FeatureInfo &row = list[FeatureIndex(ToolkitFeature::Resolution)];
            row.flags |= recomp::kFeatureEnhanced;
        }
        if (ThisGame().pictureByGpu) {
            list.erase(std::find_if(list.begin(), list.end(), [](const recomp::FeatureInfo &f) { return f.name == std::string("picture_by"); }));
        }
        if (const char *wide = ThisGame().wideDescription) {
            list[FeatureIndex(ToolkitFeature::Widescreen)].description = wide;
        }
        {
            GameConfig config;
            ParseGameConfig(BuiltInGameConfig(), config);
            const auto row = std::find_if(list.begin(), list.end(), [](const recomp::FeatureInfo &f) { return f.name == std::string("slowdown_off"); });
            const std::string offered = Naomi::kHasSlowdownOff ? config["slowdown_off"] : "";
            if (offered == "less") { // (most of it goes, not all: as in ../../runtime/features.cpp)
                row->description = "Off: much less slowdown in busy scenes, unlike the arcade.";
            } else if (offered != "yes") { // (only where it was measured to help)
                list.erase(row);
            }
        }
        if (!HasWidescreen()) {
            list.erase(list.begin() + static_cast<ptrdiff_t>(FeatureIndex(ToolkitFeature::Widescreen)));
        }
        if (ThisGame().controlsWait == 1) {
            std::find_if(list.begin(), list.end(), [](const recomp::FeatureInfo &f) { return f.name == std::string("newest_controls"); })->description =
                "A frame (17 ms) less input lag. Online, the host's setting counts for both.";
        }
        // (the Input latency page's of a game's own: only where the game says it can)
        for (const auto &[name, has] : {std::pair{"one_frame_less", ThisGame().pictureWaits}, {"draw_at_once", ThisGame().listsWait},
                                        {"newest_controls", ThisGame().controlsWait != 0}}) {
            if (!has) {
                list.erase(std::find_if(list.begin(), list.end(), [name = name](const recomp::FeatureInfo &f) { return f.name == std::string(name); }));
            }
        }
        list.insert(list.end(), ProgramFeatures().begin(), ProgramFeatures().end());
        // (the Gadgets page, as the front end's: the game's counters where it has a scoring readout, then every game's;
        // ../frontend/gadget_rows.h names them for both programs)
        if (ThisGame().counters) {
            list.push_back({port::kCountersGadget, kGadgetsPage, "Counters", std::string(port::kCountersDescription) + port::kGadgetAbout, 0, {}});
        }
        for (const port::CommonGadget &g : port::kCommonGadgets) {
            list.push_back({g.name, kGadgetsPage, g.title, std::string(g.description) + port::kGadgetAbout, 0, {}});
        }
        // (and the Frame time graph, which needs no wide window: over the picture where there is no room beside it)
        list.push_back({port::kFrameTimeGadget.name, kGadgetsPage, port::kFrameTimeGadget.title, port::kFrameTimeGadget.description, 0, {}});
        if (!ThisGame().songs.empty()) {
            // (a custom soundtrack: runtime/soundtrack.h, port/soundtrack.h; the folder is chosen on the launcher)
            list.push_back({"custom_soundtrack", "Sound", "Custom soundtrack",
                            "Plays your own music. A file named as in songs.txt replaces that song; others play as a playlist.",
                            recomp::kFeatureEnhanced, {"Off", "On", "On, shuffled"}});
            list.push_back({"custom_soundtrack_volume", "Sound", "Custom music volume",
                            "How loud your music plays beside the game's sound.",
                            recomp::kFeatureSlider, {"100%", "90%", "80%", "70%", "60%", "50%", "40%", "30%", "20%", "10%", "Off"}});
        }
        {
            // A game made for a monitor on its side (game.cfg's rotate) has the Scanline direction: which way a shader's
            // lines run (port/main.cpp, port/shading.h). The same row as the other boards' (runtime/features.cpp)
            GameConfig config;
            ParseGameConfig(BuiltInGameConfig(), config);
            if (config.count("rotate") && atoi(config["rotate"].c_str()) != 0) {
                list.push_back({"scanline_direction", "Display", "Scanline direction",
                                "For games made for an upright monitor. Auto: fits your screen.",
                                0, {"Auto", "Vertical", "Horizontal"}, {"auto-by-shape", "cabinet", "horizontal"}, {"auto-by-shape", "horizontal"}});
            }
        }
        if (const session::Description *d = ThisGame().session) {
            // (a training session's own, on its page after the game's training features)
            if (d->corners) {
                list.push_back({session::kStartOverAt, session::kPage, "Start over at",
                                "Or hold the stick as you start over: left or right for a corner, down to swap sides, up for the middle.",
                                0, session::kStartOverChoices});
            } else {
                list.push_back({session::kStartOverAt, session::kPage, "Start over at",
                                "Or hold the stick as you start over: down to swap sides, up to put them back.",
                                0, session::kStartOverSidesOnly});
            }
            if (!d->stageNames.empty()) {
                std::vector<std::string> stages = {"The game's choice"};
                stages.insert(stages.end(), d->stageNames.begin(), d->stageNames.end());
                list.push_back({session::kStage, session::kPage, "Stage",
                                "The stage for training. Changes when you next choose characters.",
                                0, stages});
            }
        }
        for (const recomp::FeatureInfo &row : model::Features()) { // (the model viewer's page: runtime/model.h)
            list.push_back(row);
        }
        if (colours::HasColours()) {
            list.push_back({colours::kFeature, "Display", "Custom colors",
                            "Characters in the colors you made in the color editor (Alternative modes). Only the picture changes: online "
                            "you see your colors, and the other player sees theirs.",
                            0, {"On", "Off"}});
        }
        if (ThisGame().matchResult && ThisGame().versus) {
            // Online sets (port/first_to.h): the host's choice, taken by the other player (port/netplay.cpp, NetShared)
            list.push_back({"online_first_to", "Online", "Set format",
                            "Casual, or first to 3, 5 or 10 wins. The host chooses.",
                            recomp::kFeatureLauncher, {"Casual", "FT3", "FT5", "FT10"}});
        }
        {
            // Match replays (port/match_replay.h): the Replays tab's switch, and the Replay viewer page's: the controls bar,
            // and each training readout the game has while a replay is watched (with the readout's own choices)
            // (the name, the switch and its words are the other boards' too: runtime/features.cpp of MARE)
            list.push_back({"match_replays", "Recordings", "Save all recordings",
                            "Keeps your latest 30 plays, up to 300 MB. Not in training.",
                            recomp::kFeatureEnhanced, {}});
            list.push_back({"replay_bar", "Recording viewer", "Controls bar",
                            "The bar that shows where a recording is and its buttons.",
                            0, {"Shown while used", "Always", "Hidden"}});
            const size_t count = list.size();
            for (const char *shown : kReplayReadouts) {
                for (size_t i = 0; i < count; i++) {
                    if (list[i].name != shown) {
                        continue;
                    }
                    recomp::FeatureInfo viewer = list[i];
                    viewer.name = std::string("replay_") + shown;
                    viewer.category = "Recording viewer";
                    viewer.flags = (viewer.flags & ~(recomp::kFeatureSession | recomp::kFeatureExclusive | recomp::kFeatureEnhanced)) |
                                   (viewer.name == "replay_boxes" || viewer.name == "replay_hit_boxes" || viewer.name == "replay_input_display"
                                        ? +recomp::kFeatureEnhanced
                                        : 0u);
                    list.push_back(viewer);
                    break;
                }
            }
        }
        {
            GameConfig config;
            ParseGameConfig(BuiltInGameConfig(), config);
            const bool noOnline = (config.count("players") && config["players"] == "1") ||
                                  (config.count("maple_keyboards") && !config["maple_keyboards"].empty());
            if (noOnline) { // (nobody to play with, or typed keys are not sent: no online play)
                list.erase(std::remove_if(list.begin(), list.end(),
                                          [](const recomp::FeatureInfo &f) { return f.category == "Online"; }),
                           list.end());
            }
        }
        allMade = true;
        return list;
    }();
    return all;
}

size_t FeatureIndex(ToolkitFeature feature) {
    return ThisGame().features.size() + static_cast<size_t>(feature);
}

bool HasWidescreen() {
    static const bool has = [] {
        GameConfig config;
        ParseGameConfig(BuiltInGameConfig(), config);
        return config.count("video_wide_scene") || config.count("video_wide_scene_calls") || config.count("video_wide_scene_solid");
    }();
    return has;
}

int WidescreenNow(const std::vector<int> &features) {
    const size_t at = FeatureIndex(ToolkitFeature::Widescreen);
    return HasWidescreen() && at < features.size() ? features[at] : 0;
}

size_t FeatureIndex(const std::string &name) {
    for (size_t i = 0; i < AllFeatures().size(); i++) {
        if (AllFeatures()[i].name == name) {
            return i;
        }
    }
    return AllFeatures().size();
}

void FreshControls(Naomi &naomi, const std::vector<int> &values) {
    static const size_t at = FeatureIndex("newest_controls");
    naomi.freshControls = at < values.size() && values[at] != 0;
}

void SetFrame(Naomi &naomi, const std::vector<int> &values) {
    static const size_t at = FeatureIndex("slowdown_off");
    naomi.slowdownOff = at < values.size() && values[at] != 0;
    if (colours::HasColours()) {
        if (!naomi.onPalette) {
            colours::Attach(naomi);
        }
        colours::BeforeFrame(values);
    }
    if (ThisGame().beforeFrame) {
        ThisGame().beforeFrame(naomi, values);
    }
}

bool SaysRoundFought() {
    return ThisGame().fighting || (ThisGame().session && ThisGame().session->fighting);
}

bool RoundFought(Naomi &naomi) {
    if (ThisGame().fighting) {
        return ThisGame().fighting(naomi);
    }
    return ThisGame().session && ThisGame().session->fighting && ThisGame().session->fighting(naomi);
}

unsigned ResolutionScale(int value) {
    return (value >= 0 && value < 4) ? static_cast<unsigned>(value) + 1 : 1;
}

} // namespace naomicomp
