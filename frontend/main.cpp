// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// The game in a window: the board's picture each frame, the keyboard and gamepads as the cabinet's controls.
// What is the board's own way (its picture, its training tools' memory, its EEPROM and sound) is in frontend/hw_cv1000.h
// and frontend/hw_cave68k.h. A CV1000's picture is the native renderer's (frontend/gpu.h: the game's draw lists run on the
// GPU); --software shows the software blitter's through SDL's renderer instead.
//
//   <game> --roms SET.zip|SET.7z|FOLDER [--settings settings.ini] [--saves FOLDER] [--fullscreen]
// (the launcher starts it so; game.cfg is built in)
//
// Keys: arrows and Z X C V (player 1's stick and buttons), Enter start, 5 coin (player 2: I K J L, Q W E A, 2, 6), F2 the board's test switch, F3 or 9
// service, Esc or F1 the in-game menu (save states, speed, features, coin, reset, quit; Tab too if no control has
// it), F5 / F9 save and load a state, F6 / F7 the slot before and after, P pause, O a frame on while paused (as do
// Tab and a gamepad's right trigger, fast forward's, while paused), - and = slower and faster, F11 or Alt+Enter full
// screen, F12 a screenshot (the saves folder's screenshots/). A key a control has been given (the launcher's
// Controllers page) does only that. Gamepads: the Controllers page says which is which player's (or Not used), the rest
// go, in the order they were connected, to the players without one; Guide or Start and Select together
// opens the menu and closes it (the launcher's Menu button can add the left stick's click, or leave only Start and
// Select: recomp-common/menu_buttons.h). The menu's own controls and the mouse: recomp-common/menu_sdl.h.
//
// Input lag (docs/LAG.md): the host's devices are read when the game reads its ports (once a frame, in its vertical
// sync interrupt), not at the top of the host's loop, and each frame is shown as soon as it is done.
#include "../naomi/port/game_speed.h"
#include "../naomi/port/online_taps.h"
#include "menu_places.h"
#include "socd.h"
#include "control_rows.h"
#include "pad_script.h"
#include "../naomi/port/mono_sound.h"
#include "../naomi/port/soundtrack.h"
#include "auto_ahead.h"
#include "auto_early.h"
#include "app_version.h"
#include "../runtime/online_build.h"
#include "log_later.h"
#include "command_line.h"
#include "early_frame.h"
#include "keep_awake.h"
#include "../runtime/read_file.h"
#include "../runtime/board.h"
#include "../recomp-common/arcade_screen.h"
#include "../recomp-common/borderless.h"
#include "../recomp-common/button_panel.h"
#include "../recomp-common/crt_picture.h"
#include "../recomp-common/gamepads.h"
#include "../recomp-common/hotkey.h"
#include "../recomp-common/idle_cursor.h"
#include "../recomp-common/menu.h"
#include "../recomp-common/message_box.h"
#include "../recomp-common/menu_layout.h"
#include "../recomp-common/menu_sdl.h"
#include "../recomp-common/preview_frames.h"
#include "../recomp-common/menu_turn.h"
#include "../recomp-common/own_shaders.h"
#include "../recomp-common/state_slots.h"
#include "../assets/icon/icon_png.h"
#include "../launcher/src/logo_picture.h"
#include "../runtime/board_settings.h"
#include "../runtime/dodge.h"
#include "../runtime/game.h"
#include "../runtime/hit_boxes.h"
#include "../runtime/romset.h"
#include "../runtime/score_table.h"
#include "../runtime/state.h"
#include "bfi.h"
#include "bindings.h"
#include "build_note.h"
#include "crash_log.h"
#include "host_time.h"
#include "look_time.h"
#include "hud.h"
#include "i18n.h"
#include "online.h"
#include "png_write.h"
#include "play_keeper.h"
#include "replay_controls.h"
#include "replay_file.h"
#include "replay_viewer.h"
#include "viewer_moment.h"
#include "shading.h"
#include "sound_filter.h"
#include "state_file.h"
#include "save_writer.h"
#include "state_saver.h"
#include "game_mode.h"
#include "gadgets.h"
#ifdef MARE_BOARD_ZN
#include "card_copy.h"
#endif
#include "loading.h"
#include "menu_letters.h"
#include "../runtime/dodge_custom.h"
#include "backdrop.h"
#include "backup_start.h"
#include "side_art.h"
#include "touch.h"
#include "waits.h"
#include "warm_program.h"
#ifdef __ANDROID__
#include "android.h"
#endif
#include "hw_zn.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h> // (on Android the game is a library: its main is called by its activity, frontend/android.cpp)

#include <algorithm>
#include <deque>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <sstream>
#include <iterator>
#include <map>
#include <optional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <zlib.h>

using namespace mare;

namespace {
// The window's icon: assets/icon's picture (icon_png.h, without its tile). recomp-common's icon.h does this once this
// repository's copy of it is synced past recomp-common #109
void SetWindowIcon(SDL_Window *window) {
    SDL_Surface *loaded = window ? SDL_LoadPNG_IO(SDL_IOFromConstMem(kIconPng, kIconPngSize), true) : nullptr;
    if (!loaded) {
        return;
    }
    if (SDL_Surface *icon = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32)) {
        SDL_SetWindowIcon(window, icon);
        SDL_DestroySurface(icon);
    }
    SDL_DestroySurface(loaded);
}

// A player's controls as the board's input is made from them: its stick and buttons, and Rapid shot (made into
// presses of button 1 / button 2 by Autofire, never given to the board as itself)
constexpr uint32_t kBoardBits = kInPlayerBits | port::kRapidBit | port::kRapid2Bit;
static_assert(port::kRapidBit == kInRapidShot, "Rapid shot's bit, the same in the port and in Autofire");
static_assert(port::kRapid2Bit == kInRapidShot2, "Second rapid shot's bit, the same in the port and in Autofire");

// The Alternative modes' Attract mode page (its Start: the port's own, every game's)
constexpr const char *kAttractPage = "Attract mode";
// (the Game page's Scene export page: frontend/scene.h; its Clip length is a toolkit feature, runtime/features.cpp)
constexpr const char *kScenePage = "Scene export";
constexpr const char *kReplaysPage = "Recordings";
constexpr const char *kSavedReplaysPage = "Saved recordings"; // (what Save all replays has kept: frontend/play_keeper.h)

using port::Hw;

// The features the launcher has and the in-game menu leaves out, so that the menu is what a player changes while
// playing (the user's playtest of cps2recomp, 2026-11-29): the settings that are set once. --list-features marks them
// for the launcher's Settings page (the board's own settings are the card on a game's page, the match's readouts the
// Online page's; the autofire is the Controllers page's too, and kept in the menu)
constexpr const char *kInLauncher[] = {
    "renderer",                                                                          // how the picture is drawn
    "crt_output", "crt_display",                                                         // the arcade monitor's mode
    "online_unlisted",                                                                   // how this side hosts
    "online_ping", "online_delay", "online_stats", "online_hide_names", "online_hide_spectators",        // how a match shows
    "online_first_to",                                                                   // set before hosting (under Host)
    "online_side",                                                                       // set before hosting or joining
    "menu_orientation",                                                                  // how the monitor stands
    "boot", "keep_awake",                                                                // how the game starts and runs
    "scene_clip_length",                                                                 // export sizes
    "display_borderless",                                                                // how full screen is made
};
// These can also be changed while playing.
constexpr const char *kInBoth[] = {"screen", "shader", "scanline_direction", "slowdown_off"};
bool InGameMenu(const recomp::FeatureInfo &feature) {
    const std::string name = feature.name, category = feature.category;
    if (category == recomp::layout::kBoard || category == "Arcade monitor") {
        return false; // (the board's operator settings: the launcher's Board card; the CRT: its Settings)
    }
    return std::none_of(std::begin(kInLauncher), std::end(kInLauncher), [&name](const char *one) { return name == one; });
}
// The order a page's rows come in: those most often changed first (the rest after them, as the game lists them)
int MenuRank(const std::string &name) {
    static const char *const kOrder[] = {
        "free_play", "slowdown_off",                                                                 // Game
        "run_ahead", "early_frame", "one_frame_less", "draw_at_once", "newest_controls",           // Input latency
        "socd", "autofire_1", "autofire_2", "autofire_3", "autofire_4", "autofire_5", "autofire_6",
        "internal_resolution", "screen", "aspect", "scaling", "fps_counter", "shader", "scanline_direction",  // Display, Shaders
        "display_vsync", "black_frame_insertion", "overlay_opacity", "overlay_text", "overlay_font", "input_lag", // Advanced
        "sound_filter", "mono_sound", "custom_soundtrack", "custom_soundtrack_volume",               // Sound
        "start_stage", "start_scene", "next_piece", "drop_20g", "to_boss", "out_of_harm", "full_health", "endless_ships", "endless_bombs",
        "full_gauge", "full_power", "hold_time", "practice_point", "rewind", "rewind_countdown", "fast_forward",
        "input_display", "speed_readout", "readouts", "hit_boxes",                                   // Training
        "gadgets", "side_art", "side_art_picture", "side_art_size", "side_art_blur",                 // Gadgets, Side art
    };
    // (each gadget's own feature, runtime/game.h's GadgetFeatures: in their own order, where "gadgets" is)
    const std::string ranked = name.rfind("gadget_", 0) == 0 ? "gadgets" : name;
    for (size_t i = 0; i < std::size(kOrder); i++) {
        if (ranked == kOrder[i]) {
            return static_cast<int>(i);
        }
    }
    return static_cast<int>(std::size(kOrder));
}

// The board's picture for an arcade monitor (recomp-common/arcade_sdl.h and arcade_screen.h): its columns and lines as
// it sends them, a game made for a monitor on its side too (the monitor is turned as the cabinet's was), and its frame
// rate. CV1000 320 x 240 at 60.02 Hz; Cave's 68000 board 320 x 240 (Mazinger Z 384) at 57.44 Hz; the PGM 448 x 224 at
// 59.19 Hz
const recomp::sdl::ArcadeBoard kArcadeBoard{Hw::kWidth, Hw::kHeight, 1e9 / static_cast<double>(Hw::kFrameTime.count())};

// The Arcade monitor page, the game program's own features (runtime/game.h: AddProgramFeatures), as cps2recomp has
// it: two, set on the launcher (kFeatureLauncherOnly) so that a mode the monitor may not take is never chosen in the menu
// while playing. CRT output (off, a TV or an arcade monitor) and CRT screen (Auto finds the CRT by its desktop); the rest
// follows: full screen on that screen, a super resolution of the game's own lines at its exact rate made by Switchres on
// Windows (nothing to install; else a mode the system lists, else the desktop's own), the frames synced to the screen with
// the frame delay, the menu compact. The board's numbers are each game's own (kArcadeBoard)
std::vector<recomp::FeatureInfo> ArcadeFeatures() {
    using namespace recomp::sdl;
    static const std::string output = CrtOutputDescription(kArcadeBoard);
    std::vector<recomp::FeatureInfo> list;
    list.push_back({"crt_output", "Arcade monitor", "CRT output", output.c_str(), kFeatureLauncherOnly,
                    std::vector<std::string>(std::begin(kCrtOutputNames), std::end(kCrtOutputNames))});
    list.push_back({"crt_display", "Arcade monitor", "CRT screen", kCrtScreenDescription, kFeatureLauncherOnly,
                    std::vector<std::string>(std::begin(kCrtScreenNames), std::end(kCrtScreenNames))});
#ifndef __ANDROID__
    // (the Display page's Full screen as: recomp-common/borderless.h; set on the launcher (kInLauncher), not on a phone)
    static const std::string borderless = BorderlessDescription("F11 and Alt+Enter", true);
    list.push_back({kBorderlessFeature, "Display", kBorderlessName, borderless.c_str(), 0,
                    std::vector<std::string>(std::begin(kBorderlessChoices), std::end(kBorderlessChoices))});
#endif
    return list;
}

// The board's picture turned `degrees` clockwise and drawn `outW` x `outH` (each pixel the nearest board pixel's: the
// Aspect feature's shape can make the two directions' scales unlike)
void TurnTo(const uint32_t *in, int degrees, int outW, int outH, std::vector<uint32_t> &out) {
    const int w = Hw::kWidth, h = Hw::kHeight;
    const int tw = degrees % 180 ? h : w, th = degrees % 180 ? w : h;
    out.resize(static_cast<size_t>(outW) * outH);
    for (int oy = 0; oy < outH; oy++) {
        for (int ox = 0; ox < outW; ox++) {
            const int tx = static_cast<int>(static_cast<int64_t>(ox) * tw / outW), ty = static_cast<int>(static_cast<int64_t>(oy) * th / outH);
            int x = tx, y = ty;
            switch (degrees) {
            case 90: x = ty; y = h - 1 - tx; break;
            case 180: x = w - 1 - tx; y = h - 1 - ty; break;
            case 270: x = w - 1 - ty; y = tx; break;
            default: break;
            }
            out[static_cast<size_t>(oy) * outW + ox] = in[static_cast<size_t>(y) * w + x];
        }
    }
}

// ... at `scale` times its size in both directions
void Turn(const uint32_t *in, int degrees, int scale, std::vector<uint32_t> &out, int &outW, int &outH) {
    outW = (degrees % 180 ? Hw::kHeight : Hw::kWidth) * scale;
    outH = (degrees % 180 ? Hw::kWidth : Hw::kHeight) * scale;
    TurnTo(in, degrees, outW, outH, out);
}

// The boxes of the frame on show: the board shows a frame's picture some frames after the code that made it ran
// (Hw::kPictureLag: a CV1000's draw list is drawn the frame after it is made and shown the frame after that), so the
// boxes are kept by the board's frame and those of the frame the picture is from given (a frame not kept, after a
// rewind or a state loaded: the boxes as they are now)
// (`early`: how many frames sooner than the board's the picture shown is, One frame less and Draw at once)
const std::vector<HitBox> &ShownHitBoxes(const Board &board, int early = 0) {
    struct Kept {
        uint64_t frame = ~0ull;
        std::vector<HitBox> boxes;
    };
    static Kept kept[8];
    Kept &now = kept[board.frame % 8];
    now.frame = board.frame;
    now.boxes.clear();
    ThisGame().hitBoxes(board, now.boxes);
    const uint64_t picLag = static_cast<uint64_t>(std::max(0, static_cast<int>(Hw::kPictureLag) + ThisGame().pictureLag - early));
    const Kept &then = kept[(board.frame - picLag) % 8];
    return then.frame == board.frame - picLag ? then.boxes : now.boxes;
}

// The game's hit boxes (Game::hitBoxes) drawn on the tools' picture: turned as the picture is, at its scale, each kind
// in the colour the Hit boxes page gives it (runtime/hit_boxes.h)
void MarkHitBoxes(port::Hud &hud, const Board &board, int degrees, const std::vector<int> &features, int early) {
    const std::vector<HitBox> &boxes = ShownHitBoxes(board, early);
    const float w = Hw::kWidth, h = Hw::kHeight;
    // (the tools' picture is the picture's shape as shown: its scale across and down may differ, the Aspect feature)
    const float sx = hud.width / (degrees % 180 ? h : w), sy = hud.height / (degrees % 180 ? w : h);
    uint32_t fill[HitBox::kKinds], edge[HitBox::kKinds];
    bool shown[HitBox::kKinds];
    for (int k = 0; k < HitBox::kKinds; k++) {
        const size_t at = FeatureIndex(hitboxes::Kind(static_cast<HitBox::Kind>(k)).name);
        shown[k] = hitboxes::Style(static_cast<HitBox::Kind>(k), at < features.size() ? features[at] : 0, fill[k], edge[k]);
    }
    for (const HitBox &b : boxes) {
        if (b.kind >= HitBox::kKinds || !shown[b.kind]) {
            continue;
        }
        if (b.corners) {
            std::vector<std::pair<float, float>> corners;
            for (int i = 0; i < b.corners; i++) {
                const float x = b.corner[i][0], y = b.corner[i][1];
                const float tx = degrees == 90 ? h - y : degrees == 180 ? w - x : degrees == 270 ? y : x;
                const float ty = degrees == 90 ? x : degrees == 180 ? h - y : degrees == 270 ? w - x : y;
                corners.emplace_back(tx * sx, ty * sy);
            }
            hud.MarkShape(corners, fill[b.kind], edge[b.kind]);
            continue;
        }
        // (the box's corners where Turn puts the board's pixels)
        float x0 = b.x0, y0 = b.y0, x1 = b.x1, y1 = b.y1;
        switch (degrees) {
        case 90: x0 = h - b.y1; x1 = h - b.y0; y0 = b.x0; y1 = b.x1; break;
        case 180: x0 = w - b.x1; x1 = w - b.x0; y0 = h - b.y1; y1 = h - b.y0; break;
        case 270: x0 = b.y0; x1 = b.y1; y0 = w - b.x1; y1 = w - b.x0; break;
        default: break;
        }
        int px0 = static_cast<int>(std::floor(x0 * sx)), py0 = static_cast<int>(std::floor(y0 * sy));
        int px1 = std::max(px0 + 1, static_cast<int>(std::ceil(x1 * sx))), py1 = std::max(py0 + 1, static_cast<int>(std::ceil(y1 * sy)));
        if (px1 - px0 < 3 && py1 - py0 < 3) {
            // (a point: a dot a board pixel across about it, to be seen over the bullet)
            px0 = (px0 + px1) / 2 - 1;
            py0 = (py0 + py1) / 2 - 1;
            px1 = px0 + 3;
            py1 = py0 + 3;
        }
        uint32_t paint = fill[b.kind];
        if (b.kind == HitBox::Bullet && (px1 - px0 > 3 || py1 - py0 > 3)) {
            // (a bullet the game gives a box, not a point: see-through, the bullet to be seen in it)
            paint = (paint & 0x00FFFFFFu) | 0x70000000u;
        }
        hud.Mark(px0, py0, px1, py1, paint, edge[b.kind], b.round && px1 - px0 > 3);
    }
}

// The Display page's Shader's presets, in the order of its choices after Off (the folders and files of RetroArch's
// slang-shaders, copied to shaders/ beside the program by tools/shaders.py; cps2recomp's list, so the ports' menus
// match, with CRT Newpixie among the CRTs), then Your own (kYourOwnShader, runtime/own_shader.h), which has none. A
// choice is kept by name (kShaderIds there), so this order is free.
const char *const kShaderPresets[] = {
    "crt/crt-geom-mini.slangp", "crt/crt-lottes.slangp", "crt/crt-royale.slangp", "crt/crt-guest-advanced-fast.slangp",
    "crt/zfast-crt.slangp", "crt/newpixie-crt.slangp",
    "cathode/cathode.slangp", "retro-crisis/crt-dos-clean.slangp", "retro-crisis/crt-dos-dirty.slangp", "retro-crisis/crt-dos-scanlines.slangp",
    "scanlines/scanline-fract.slangp",
    "pixel-art-scaling/sharp-bilinear-scanlines.slangp", "scanlines/ossc.slangp",
    "scanlines/integer-scaling-scanlines.slangp", "edge-smoothing/xbrz/xbrz-freescale-multipass.slangp",
    "edge-smoothing/scalefx/scalefx.slangp",
};
static_assert(std::size(kShaderPresets) + 2 == kShaderCount, "a preset for every choice but Off and Your own");

// Your own's presets (recomp-common/own_shaders.h): the shaders folder every game shares, in the launcher's folder
// (named so; the launcher says where in RECOMP_SHADERS), and this game's own, beside its settings.ini
constexpr const char *kLauncherName = "MARE";
struct OwnShaderFolders {
    std::filesystem::path game, shared;
};
OwnShaderFolders OwnShaderFoldersOf(const std::string &settingsPath) {
    if (settingsPath.empty()) {
        return {{}, recomp::shaders::SharedFolder({}, kLauncherName)}; // (RECOMP_SHADERS, if any)
    }
    const std::filesystem::path folder = recomp::shaders::PathOf(settingsPath).parent_path();
    return {recomp::shaders::GameFolder(folder), recomp::shaders::SharedFolder(folder, kLauncherName)};
}

// The port's own shaders: beside the program, or in a macOS app its Resources; MARE_SHADERS for another folder
std::filesystem::path BuiltInShaders() {
    namespace fs = std::filesystem;
    if (const char *folder = getenv("MARE_SHADERS")) {
        return fs::path(folder);
    }
    std::error_code error;
    const std::string &base = port::AppBase();
    const fs::path program = !base.empty() ? fs::path(base) : fs::path(".");
    for (const fs::path &at : {program / "shaders", program / ".." / "Resources" / "shaders"}) {
        if (fs::is_directory(at, error)) {
            return at;
        }
    }
    return program / "shaders";
}

// The preset file the Shader feature's choice `value` names; "" for none (Off; or Your own with none, and `why`).
// Your own: the player's preset named `own` ("": the first found), in this game's shaders folder or the shared one
std::string ShaderPreset(int value, const std::string &settingsPath, const std::string &own, std::string &why) {
    why.clear();
    if (value == kYourOwnShader) {
        const OwnShaderFolders folders = OwnShaderFoldersOf(settingsPath);
        const std::vector<recomp::shaders::Preset> found = recomp::shaders::Find(folders.game, folders.shared);
        const recomp::shaders::Preset *preset = recomp::shaders::Pick(found, own, why);
        if (!preset) {
            why += " (" + recomp::shaders::Utf8(folders.shared) + ")";
        }
        return preset ? recomp::shaders::Utf8(preset->file) : "";
    }
    const int entry = value - 1; // (kShaderPresets' entry)
    if (value < 1 || entry >= static_cast<int>(std::size(kShaderPresets))) {
        return "";
    }
    return (BuiltInShaders() / kShaderPresets[entry]).string();
}

// A preset made for RetroArch's folders (a pack whose paths lead to RetroArch's shaders_slang, as Retro Crisis'),
// drawn from where the player put it: its files looked for in the player's shaders folders, then the port's own
// (recomp-common own_shaders.h's Resolve). `why`: the first one found nowhere.
std::string ResolvedPreset(const std::string &file, const std::string &settingsPath, std::string &why) {
    why.clear();
    if (file.empty()) {
        return file;
    }
    const OwnShaderFolders folders = OwnShaderFoldersOf(settingsPath);
    std::string missing;
    const std::filesystem::path made =
        recomp::shaders::Resolve(recomp::shaders::PathOf(file), {folders.shared, folders.game, BuiltInShaders()}, missing);
    if (!missing.empty()) {
        why = recomp::i18n::TrFormat("{} wasn't found. A pack made for RetroArch needs RetroArch's slang-shaders in the shaders folder too",
                                     {missing});
    }
    return recomp::shaders::Utf8(made);
}

// What the frontend reads the host's devices into, when the game asks
struct Controls {
    Board *board = nullptr;
    const port::BoundTable *table = nullptr;
    const recomp::Bindings *bindings = nullptr;
    SDL_Gamepad *pads[recomp::kBindMaxPlayers] = {}; // (each player's, given out by the frontend; nullptr: none)
    port::TouchControls *touch = nullptr; // (a touch screen's: player 1's, beside the keys and player 1's gamepad)
    bool readThisFrame = false;
    bool coinHeld = false, testHeld = false;
    int coinFrames = 0, testFrames = 0;
    // (a press of the test switch, a tap of F2 or the menu's command, is held at least this long: the games look for it
    // held, Guwange half a second, DoDonPachi more than one, most CV1000 games more than two, and a change of screen on
    // the way can start the count again: at 240 frames Deathsmiles MegaBlack Label could still miss it. With 300 every
    // game's test menu opens, and stays open while the switch is still held)
    static constexpr int kTestPressFrames = 300;
    bool nineService = true; // (9 is the service switch too, unless a control has been given it)
    uint32_t scripted[2] = {0, 0}, scriptedSystem = 0; // (checks: --press and --system)
    uint64_t reads = 0;
    bool attract = false; // (attract mode: the game is given no controls; the port's loop ends it at Start or a coin)
    // What was pressed to close the menu (the button that chose Load state, say) is not the game's until let go: each
    // player's bits kept back. Only that press: the stick's ways, and a button already held as the menu was last shown
    // (the shot held ready, the menu then closed with Esc), are the game's at once. Start and the coin are kept back
    // either way (Start and Select together close the menu)
    uint32_t heldOver[2] = {0, 0}, menuHeld[2] = {0, 0};
    uint32_t HostBits(int player) const {
        return port::BoundBits(*table, *bindings, player, SDL_GetKeyboardState(nullptr), pads[player]);
    }
    uint32_t HeldNow(int player) const { return HostBits(player) | (player == 0 && touch ? touch->Held() : 0u); }
    void MenuClosed() {
        for (int player = 0; player < 2; player++) {
            const uint32_t ready = (menuHeld[player] & ~(port::kStartBit | port::kCoinBit)) | kInUp | kInDown | kInLeft | kInRight;
            heldOver[player] = HeldNow(player) & ~ready;
        }
    }
    // (once round the loop, for when the game reads nothing: the countdown after the menu, stopped, the boot unseen)
    void FollowHeldOver() {
        if (heldOver[0] | heldOver[1]) {
            heldOver[0] &= HeldNow(0);
            heldOver[1] &= HeldNow(1);
        }
    }

    // The controls given instead of the host's (a replay, a game run unseen): players 1 and 2, then the switches
    const uint32_t *forced = nullptr;
    // The features (autofire's, the Controls page: runtime/board_settings.h)
    const std::vector<int> *features = nullptr;
    // (forced controls as held: autofire put in as the frame reads them, as for the host's own. Run-ahead's kept frames)
    bool forcedAutofire = false;
    // (the Game page's SOCD cleaner, frontend/socd.h: each player's, kept from one reading to the next for 4-way)
    port::SocdCleaner socd[2];
    size_t socdAt = static_cast<size_t>(-1);
    int SocdMode() const { return features && socdAt < features->size() ? (*features)[socdAt] : 0; }

    // The controls as Read would make them now, with nothing changed (the coin's pulse, the test switch's hold): the
    // players' as held (before autofire) and the switches. True when nothing but the players' sticks and buttons is
    // held or under way (no coin, Start, test or service): only then may run-ahead keep its frames
    bool Sample(uint32_t out[3]) const {
        SDL_PumpEvents();
        const bool *keys = SDL_GetKeyboardState(nullptr);
        if (touch && touch->Shown()) {
            return false; // (the touch screen's controls are read once a frame, a tap lasting some frames: not asked twice)
        }
        port::SocdCleaner cleaners[2] = {socd[0], socd[1]}; // (a copy: Read's own reading is what moves them on)
        const uint32_t p1 = port::CleanSocd(cleaners[0], SocdMode(), port::BoundBits(*table, *bindings, 0, keys, pads[0])) & ~heldOver[0];
        const uint32_t p2 = port::CleanSocd(cleaners[1], SocdMode(), port::BoundBits(*table, *bindings, 1, keys, pads[1])) & ~heldOver[1];
        out[0] = (p1 & kBoardBits) | scripted[0];
        out[1] = (p2 & kBoardBits) | scripted[1];
        out[2] = scriptedSystem;
        const bool switches = ((p1 | p2) & (port::kStartBit | port::kCoinBit)) || coinHeld || coinFrames > 0 || testFrames > 0 ||
                              keys[SDL_SCANCODE_F2] || keys[SDL_SCANCODE_F3] || (nineService && keys[SDL_SCANCODE_9]);
        return !switches && out[2] == 0 && !attract;
    }

    void Read() {
        if (readThisFrame) {
            return;
        }
        readThisFrame = true;
        reads++;
        if (forced) {
            board->inputs[0] = forced[0];
            board->inputs[1] = forced[1];
            board->system = forced[2];
            if (forcedAutofire && features) {
                board->inputs[0] = Autofire(board->inputs[0], board->frame, *features);
                board->inputs[1] = Autofire(board->inputs[1], board->frame, *features);
                GameControls();
            } else {
                // (Rapid shot is never the board's: controls given as they are, the boot's scripted ones, without it)
                board->inputs[0] &= ~kInRapidShots;
                board->inputs[1] &= ~kInRapidShots;
            }
            return;
        }
        SDL_PumpEvents();
        const bool *keys = SDL_GetKeyboardState(nullptr);
        uint32_t p1 = port::BoundBits(*table, *bindings, 0, keys, pads[0]);
        if (touch) {
            touch->Feed(); // (the fingers as they are now, as the keys are: no frame later)
            const uint32_t fingers = touch->Read(false);
            p1 |= ThisGame().touchButtons ? ThisGame().touchButtons(*board, fingers) : fingers;
            if (ThisGame().touchLabel) {
                for (int b = 0; b < port::kButtons; b++) {
                    touch->Relabel(b, ThisGame().touchLabel(*board, b));
                }
            }
        }
        uint32_t p2 = port::BoundBits(*table, *bindings, 1, keys, pads[1]);
        p1 = port::CleanSocd(socd[0], SocdMode(), p1);
        p2 = port::CleanSocd(socd[1], SocdMode(), p2);
        heldOver[0] &= p1;
        heldOver[1] &= p2;
        p1 &= ~heldOver[0];
        p2 &= ~heldOver[1];
        board->inputs[0] = (p1 & kBoardBits) | scripted[0];
        board->inputs[1] = (p2 & kBoardBits) | scripted[1];
        if (!features) {
            board->inputs[0] &= ~kInRapidShots;
            board->inputs[1] &= ~kInRapidShots;
        }
        // (autofire: the buttons it is on for let go on some frames while held, by the board's frame number, so a
        // replay of what was read, rewind and run-ahead's frames have the same)
        if (features) {
            board->inputs[0] = Autofire(board->inputs[0], board->frame, *features);
            board->inputs[1] = Autofire(board->inputs[1], board->frame, *features);
        }
        uint32_t system = scriptedSystem;
        system |= (p1 & port::kStartBit) ? kSysStart1 : 0;
        system |= (p2 & port::kStartBit) ? kSysStart2 : 0;
        // (a coin is a pulse a few frames long, however long the button is held)
        const bool coin = ((p1 | p2) & port::kCoinBit) != 0;
        if (coin && !coinHeld) {
            coinFrames = 4;
        }
        coinHeld = coin;
        if (coinFrames > 0) {
            coinFrames--;
            system |= kSysCoin1;
        }
        const bool test = keys[SDL_SCANCODE_F2];
        if (test && !testHeld) {
            testFrames = kTestPressFrames;
        }
        testHeld = test;
        if (test || testFrames > 0) {
            system |= kSysTest;
            testFrames -= testFrames > 0;
        }
        if (keys[SDL_SCANCODE_F3] || (nineService && keys[SDL_SCANCODE_9])) {
            system |= kSysService;
        }
        if (attract) {
            board->inputs[0] = board->inputs[1] = 0;
            system &= ~static_cast<uint32_t>(kSysStart1 | kSysStart2 | kSysCoin1);
        }
        board->system = system;
        GameControls();
    }
    // (the game's own change to them, a training dummy's: Game::controls)
    void GameControls() {
        if (ThisGame().controls && !online && !attract) {
            ThisGame().controls(*board, board->inputs, board->system);
        }
    }
    bool online = false;
};

} // namespace

// The sound device's buffer, frames: small, so that little waits there (docs/LAG.md's Sound). On Android it is a
// whole number of the device's own blocks (GameActivity.java's RECOMP_AUDIO_BURST, often 192 or 240), at least
// 10 ms of them: 256, the size elsewhere, is no multiple of those, and AAudio given it (with room for only two) ran
// short at a steady beat, a crackle every half second or so (a Retroid Pocket 5, cps2recomp). MARE_AUDIO_FRAMES
// sets it.
static int AudioFrames() {
    if (const char *forced = getenv("MARE_AUDIO_FRAMES"); forced && atoi(forced) > 0) {
        return atoi(forced);
    }
#ifdef __ANDROID__
    const char *burstText = getenv("RECOMP_AUDIO_BURST");
    const char *rateText = getenv("RECOMP_AUDIO_RATE");
    const int burst = burstText ? atoi(burstText) : 0;
    const int rate = rateText && atoi(rateText) > 0 ? atoi(rateText) : 48000;
    if (burst <= 0) {
        return rate / 50; // (not told: 20 ms, SDL's own choice on Android)
    }
    const int least = rate / 100;
    return std::max(1, (least + burst - 1) / burst) * burst;
#else
    return 256;
#endif
}

// The time this thread has been on a processor (0 where that isn't told)
static uint64_t ThreadCpuNs() {
#ifdef CLOCK_THREAD_CPUTIME_ID
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return static_cast<uint64_t>(t.tv_sec) * 1000000000u + static_cast<uint64_t>(t.tv_nsec);
#else
    return 0;
#endif
}

int main(int argc, char **argv) {
#ifdef __ANDROID__
    port::StartOnAndroid();
#else
    port::KeepLogOnCrash(); // (the output written as it goes, so a crash keeps logs/game.log: frontend/crash_log.h)
    AddProgramFeatures(ArcadeFeatures()); // (not on a phone: it has no arcade monitor)
#endif
    std::string configPath, romFolder = "rom", savesFolder, settingsPath, forcedFeatures;
    int windowSizeW = 0, windowSizeH = 0; // (--window-size)
    std::string shaderFile; // (--shader FILE: that preset, whatever the Shader feature says)
    bool fullscreen = false, mute = false, softwareOnly = false, checkVideo = false, rollbackTest = false;
    uint64_t stopAfter = 0, frameCount = 0, netMenuHostAt = 0, beginNowAt = 0, attractAt = 0, commandAt = 0, exportAt = 0;
    int commandAtWhich = 0;
    // (checks: --real-time, a run of --frames paced as play is, with its sound; --speed, the Speed row's place;
    // --step-test FRAME:N, stopped at FRAME and then N frames on one at a time, then on as before)
    bool realTime = false;
    int speedAtStart = -1;
    uint64_t stepTestAt = 0, stepTestLeft = 0;
    uint64_t pauseTestAt = 0, pauseTestLoops = 0; // (--pause-test FRAME:LOOPS: P pressed at the frame, and again that many passes later; checks)
    std::map<uint64_t, bool> sceneShots; // (--save-scene FRAME, --record-clip FRAME: the scene export at a frame)
    std::map<uint64_t, std::string> shots, windowShots, gpuWindowShots; // (--window-shot: the window's own pixels, as scaled)
    std::map<uint64_t, std::string> ramDumps;           // (--dump-ram FRAME:file: main RAM as the board holds it, for finding a game's facts)
    std::string musicLogPath; // (--music-log FILE: the custom soundtrack's samples as made, 32-bit float pairs at its rate: checks)
    std::string soundtrackFolder; // (--soundtrack DIR: the custom soundtrack's folder, as the launcher chose it)
    port::PadScript padScript; // (--pad-script)
    std::string windowShotNow, pictureLog; // (--picture-log FILE: a line per frame, the frame and a hash of the picture shown)
    std::string soundLog; // (--sound-log FILE: the sound as the board made it, each frame's, raw: checks)
    std::string startState; // (--load-state FILE: the board as a headless runner's state, at the start)
    uint64_t saveSlotAt = 0, loadSlotAt = 0; // (--save-slot FRAME, --load-slot FRAME: the menu's slot saved or loaded then, as a player's key does: checks)
    std::string sideArtOut; // (--make-side-art FOLDER: the run through game.cfg's side art moments, unseen: frontend/side_art.h)
    bool hiddenWindow = false, sideArtHere = false;
    // (--preview: the launcher's Big Picture's live picture, recomp-common/preview_frames.h: a new board's attract show,
    // unseen and unheard, no controls, nothing saved, every other frame sent down the standard output)
    bool preview = false, previewFast = false; // (--preview-video: the same, as fast as the machine goes: the launcher's
                                               // Videos for Big Picture, recomp-common launcher/src/clips.h)
    recomp::preview::Writer previewOut;
    int sideArtRun = -1;
    std::string inputLog; // (--input-log FILE: a line per frame, the board's frame and the controls the game was given: checks)
    std::string stateLog; // (--state-log FILE: a line per game frame, the board's frame and its state's hash after it: checks)
    // (--record-replay FRAME:FILE, --play-replay FRAME:FILE: a replay file recorded from FRAME until the program ends,
    // or played from FRAME: checks)
    std::string replayRecordFile, replayPlayFile;
    uint64_t replayRecordAt = 0, replayPlayAt = 0;
    bool replayTest = false; // (--replay-test)
    struct ViewerAct {
        uint64_t from = 0, count = 1;
        uint32_t act = 0;
    };
    std::vector<ViewerAct> viewerActs; // (--replay-viewer)
    bool replayAtLaunch = false; // (--replay FILE: the player has played nothing yet, so nothing of theirs is written first)
    struct Held {
        uint64_t from, count;
        uint32_t bits;
        int player;
    };
    std::vector<Held> held;
    // (checks: --drag FRAME:COUNT:X0,Y0:X1,Y1[:HOLD], a finger on the touch screen put down at FRAME at X0,Y0 (the
    // window's width and height 1), moved evenly to X1,Y1 over COUNT frames, held there HOLD frames and lifted; each
    // frame's steering logged)
    struct Drag {
        uint64_t from, count, hold;
        float x0, y0, x1, y1;
    };
    std::vector<Drag> drags;
    bool touchDirect = false; // (checks: --touch-direct, the drags 1:1 as with Touch movement 1:1, where it is no feature)
    bool touchAutoShot = false; // (checks: --touch-auto-shot, the Auto shot touch profile, where it is no feature)
    struct MenuTest {
        uint64_t frame;
        std::string keys, shot;
    };
    std::vector<MenuTest> menuTests;
    // --setup-test FRAME:EVENTS:PREFIX (checks): the menu's Set up buttons opened at that frame and EVENTS (comma-separated)
    // sent to it as a player's would be: kKEY (a key down and up, SDL's name: kZ, kReturn), dKEY (down only: held), bNAME
    // (a gamepad button down and up, SDL's name: a, dpup, leftshoulder, start), shotNAME (PREFIX-NAME.png of the panel),
    // proofKEY (the game's own reading of the controls with that key held: what the bindings now make of it), feedKEY
    // (and the game is given those controls from the next frame on)
    struct SetupTest {
        uint64_t frame;
        std::string events, prefix;
    };
    std::vector<SetupTest> setupTests;
    port::OnlineOptions online; // (--host, --join, --net-*: frontend/online.h)
    for (int i = 1; i < argc; i++) {
        if (online.Take(argc, argv, i)) {
            continue;
        }
        const std::string a = argv[i];
        if (a == "--list-features") {
            if (!BoardSettingsProblem().empty()) {
                fprintf(stderr, "%s\n", BoardSettingsProblem().c_str()); // (game.cfg's board options: runtime/board_settings.h)
                return 1;
            }
            // (what the launcher shows, all else being the in-game menu's alone: what has to be set before the game starts,
            // recomp-common settings.h's kFeatureLauncher. The board's own settings are a card on the game's page, and
            // the autofire is the Controllers page's: launcher/src/description.cpp)
            fputs(port::LauncherFeatureList().c_str(), stdout); // (the launcher's Settings page, and its note)
            return 0;
        }
        if (a == "--game" && i + 1 < argc) {
            configPath = argv[++i];
        } else if (a == "--roms" && i + 1 < argc) {
            romFolder = argv[++i];
        } else if (a == "--settings" && i + 1 < argc) {
            settingsPath = argv[++i];
        } else if (a == "--saves" && i + 1 < argc) {
            savesFolder = argv[++i];
        } else if (a == "--fullscreen") {
            fullscreen = true;
        } else if (a == "--mute") {
            mute = true;
        } else if (a == "--software") {
            softwareOnly = true; // (the software blitter's picture through SDL's renderer: the reference)
        } else if (a == "--check-video") {
            checkVideo = true; // (the software blitter run beside the GPU, and the two pictures compared each frame)
        } else if (a == "--frames" && i + 1 < argc) {
            stopAfter = strtoull(argv[++i], nullptr, 0); // (checks: quit after this many frames)
        } else if (a == "--shot" && i + 1 < argc) {
            const std::string v = argv[++i]; // FRAME:file.png (the picture as the window shows it)
            shots[strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0)] = v.substr(v.find(':') + 1);
        } else if (a == "--gpu-window-shot" && i + 1 < argc) {
            const std::string v = argv[++i]; // FRAME:file.png (checks: the whole window as the GPU draws it, backdrop and layers too)
            gpuWindowShots[strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0)] = v.substr(v.find(':') + 1);
        } else if (a == "--save-scene" && i + 1 < argc) {
            sceneShots[strtoull(argv[++i], nullptr, 0)] = false; // (checks: Save scene at this frame)
        } else if (a == "--record-clip" && i + 1 < argc) {
            sceneShots[strtoull(argv[++i], nullptr, 0)] = true; // (checks: Record clip from this frame)
        } else if (a == "--dump-ram" && i + 1 < argc) {
            const std::string v = argv[++i];
            ramDumps[strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0)] = v.substr(v.find(':') + 1);
        } else if (a == "--music-log" && i + 1 < argc) {
            musicLogPath = argv[++i];
        } else if (a == "--soundtrack" && i + 1 < argc) {
            soundtrackFolder = argv[++i];
        } else if (a == "--picture-log" && i + 1 < argc) {
            pictureLog = argv[++i];
        } else if (a == "--sound-log" && i + 1 < argc) {
            soundLog = argv[++i];
        } else if (a == "--save-slot" && i + 1 < argc) {
            saveSlotAt = strtoull(argv[++i], nullptr, 0);
        } else if (a == "--load-slot" && i + 1 < argc) {
            loadSlotAt = strtoull(argv[++i], nullptr, 0);
        } else if (a == "--load-state" && i + 1 < argc) {
            startState = argv[++i]; // (checks, profiling: the board from a state the headless runner saved, --save-state)
        } else if (a == "--input-log" && i + 1 < argc) {
            inputLog = argv[++i];
        } else if (a == "--state-log" && i + 1 < argc) {
            stateLog = argv[++i];
        } else if (a == "--replay-test") {
            replayTest = true;
        } else if (a == "--replay-viewer" && i + 1 < argc) {
            unsigned long long from = 0, count = 1;
            unsigned act = 0;
            sscanf(argv[++i], "%llu:%llu:%i", &from, &count, &act);
            viewerActs.push_back({from, count, act});
        } else if (a == "--replay" && i + 1 < argc) {
            replayPlayAt = 1; // (the launcher's Tools tab, Watch: a replay file played from the start, nothing played before it)
            replayPlayFile = argv[++i];
            replayAtLaunch = true;
        } else if ((a == "--record-replay" || a == "--play-replay") && i + 1 < argc) {
            const std::string v = argv[++i];
            (a == "--record-replay" ? replayRecordAt : replayPlayAt) = strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0);
            (a == "--record-replay" ? replayRecordFile : replayPlayFile) = v.substr(v.find(':') + 1);
        } else if (a == "--window-shot" && i + 1 < argc) {
            const std::string v = argv[++i];
            windowShots[strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0)] = v.substr(v.find(':') + 1);
        } else if ((a == "--press" || a == "--system") && i + 1 < argc) {
            unsigned long long from = 0, count = 1;
            unsigned bits = 0;
            int player = 1;
            sscanf(argv[++i], "%llu:%llu:%i:%d", &from, &count, &bits, &player); // (checks: FRAME:COUNT:BITS[:PLAYER])
            held.push_back({from, count, bits, a == "--system" ? -1 : (player == 2 ? 1 : 0)});
        } else if (a == "--drag" && i + 1 < argc) {
            Drag d{};
            unsigned long long from = 0, count = 1, hold = 0;
            sscanf(argv[++i], "%llu:%llu:%f,%f:%f,%f:%llu", &from, &count, &d.x0, &d.y0, &d.x1, &d.y1, &hold);
            d.from = from;
            d.count = std::max(1ull, count);
            d.hold = hold;
            drags.push_back(d);
        } else if (a == "--touch-direct") {
            touchDirect = true;
        } else if (a == "--touch-auto-shot") {
            touchAutoShot = true;
        } else if (a == "--menu" && i + 1 < argc) {
            const std::string v = argv[++i]; // FRAME:KEYS:shot.png (u d l r c b n p: the menu's buttons, n and p the tab after and before; w the window shot; 0-9 a finger's tap at that tenth of the way down), for checks
            const size_t c1 = v.find(':'), c2 = v.find(':', c1 + 1);
            menuTests.push_back({strtoull(v.substr(0, c1).c_str(), nullptr, 0), v.substr(c1 + 1, c2 - c1 - 1), v.substr(c2 + 1)});
        } else if (a == "--setup-test" && i + 1 < argc) {
            const std::string v = argv[++i];
            const size_t c1 = v.find(':'), c2 = v.find(':', c1 + 1);
            setupTests.push_back({strtoull(v.substr(0, c1).c_str(), nullptr, 0), v.substr(c1 + 1, c2 - c1 - 1), v.substr(c2 + 1)});
        } else if (a == "--rollback-test") {
            rollbackTest = true; // (checks: every frame run first with other controls, and put back: online play's rollback)
        } else if (a == "--shader" && i + 1 < argc) {
            shaderFile = argv[++i]; // (a RetroArch shader preset, .slangp)
        } else if (a == "--net-menu-host" && i + 1 < argc) {
            netMenuHostAt = strtoull(argv[++i], nullptr, 0); // (tests: the menu's Host a match chosen at this frame)
        } else if (a == "--pad-script" && i + 1 < argc) {
            padScript.Parse(argv[++i]); // (checks: a virtual gamepad's presses, frontend/pad_script.h)
        } else if (a == "--real-time") {
            realTime = true;
        } else if (a == "--speed" && i + 1 < argc) {
            speedAtStart = atoi(argv[++i]);
        } else if (a == "--step-test" && i + 1 < argc) {
            unsigned long long at = 0, count = 0;
            sscanf(argv[++i], "%llu:%llu", &at, &count);
            stepTestAt = at;
            stepTestLeft = count;
        } else if (a == "--pause-test" && i + 1 < argc) {
            unsigned long long at = 0, loops = 0;
            sscanf(argv[++i], "%llu:%llu", &at, &loops);
            pauseTestAt = at;
            pauseTestLoops = loops;
        } else if (a == "--attract" && i + 1 < argc) {
            attractAt = strtoull(argv[++i], nullptr, 0); // (tests: Attract mode's Start chosen at this frame)
        } else if (a == "--export-pictures" && i + 1 < argc) {
            exportAt = strtoull(argv[++i], nullptr, 0); // (tests: the Capture tab's Export pictures chosen at this frame)
        } else if (a == "--begin-now" && i + 1 < argc) {
            beginNowAt = strtoull(argv[++i], nullptr, 0); // (tests: the menu's Begin at the stage chosen at this frame)
        } else if (a == "--command" && i + 1 < argc) {
            // (tests: the game's menu command N, an alternative mode's row (0: Dodge training's Begin), at FRAME)
            sscanf(argv[++i], "%llu:%d", reinterpret_cast<unsigned long long *>(&commandAt), &commandAtWhich);
        } else if (a == "--window-size" && i + 1 < argc) {
            sscanf(argv[++i], "%dx%d", &windowSizeW, &windowSizeH); // (checks: the window's size in points, WxH)
        } else if (a == "--make-side-art" && i + 1 < argc) {
            sideArtOut = argv[++i];
        } else if (a == "--preview" || a == "--preview-video") {
            preview = previewOut.Open();
            previewFast = preview && a == "--preview-video";
        } else if (a == "--make-side-art-here") {
            sideArtHere = true; // (the launcher's Make side art: into the saves folder's side-art/, unless made already)
        } else if (a == "--side-art-run" && i + 1 < argc) {
            sideArtRun = atoi(argv[++i]); // (--make-side-art's: only the moments of this run of theirs, frontend/side_art.h)
        } else if (a == "--features" && i + 1 < argc) {
            forcedFeatures = argv[++i]; // name=N (or a choice by name),name,-name whatever settings.ini says (checks)
        } else if (const int code = port::NotAnOption(a, i + 1 == argc); code >= 0) {
            return code; // (--help, or one it does not know: said, and no game started)
        }
    }
    // (what a G-Net's board copies off its card the first time: kept beside the saves, and the launcher's preview may do it)
    const std::string cardFlash = savesFolder.empty() ? std::string() : savesFolder + "/flash.bin";
    if (preview) {
        // (a new board's: none of the player's settings, saves or picture read or written)
        settingsPath.clear();
        savesFolder.clear();
        mute = true;
        softwareOnly = true;
        hiddenWindow = true;
        fullscreen = false;
        forcedFeatures = "-run_ahead"; // (no controls: nothing to take lag out of, and half the work)
    }
    if (port::kInterpretedBuild) {
        fprintf(stderr, "%s\n", port::kInterpretedLog); // (the game runs on the interpreters: frontend/build_note.h)
    }
    // (side art's run is unseen from its start: no window for a backup, a G-Net's card or an error, and none full screen)
    const bool makesSideArt = sideArtHere || !sideArtOut.empty();
    if (makesSideArt) {
        hiddenWindow = true;
        fullscreen = false;
    }
    if (!preview && !makesSideArt) {
        port::WarmProgram(); // (its code read from the disk now, not a piece at a time in play: frontend/warm_program.h)
    }
    // (before anything of the player's is read: a copy of it, when another build ran last)
    const bool notBackedUp = !makesSideArt && mare::backup::GameStart(settingsPath, port::AppBase().c_str(), !hiddenWindow);
    GameConfig config;
    std::string error;
    auto board = std::make_unique<Board>();
    Hw hw(board);
    bool ok = true;
    if (configPath.empty()) {
        ParseGameConfig(BuiltInGameConfig(), config);
    } else {
        ok = ReadGameConfig(configPath, config, error);
    }
    if (ok && !BoardSettingsProblem().empty()) {
        error = BoardSettingsProblem(); // (a declaration in game.cfg that could not be read: runtime/board_settings.h)
        ok = false;
    }
    if (ok && makesSideArt && port::ReadSideArtPlan(config).moments.empty()) { // (before its set is read)
        fprintf(stderr, "side art: none for this game (game.cfg has no side_art_1)\n");
        return 2;
    }
#ifdef MARE_BOARD_ZN
    port::CardCopy cardCopy(config["title"], fullscreen, hiddenWindow);
    zn::Cabinet::flashFile = cardFlash;
    zn::Cabinet::filling = [&](zn::Board &copying) { return cardCopy.Show(copying.gpu); };
    ok = ok && LoadSet(romFolder, config, *board, error);
    cardCopy.Close();
    if (cardCopy.Left()) {
        return 0;
    }
#else
    ok = ok && LoadSet(romFolder, config, *board, error);
#endif
    if (!ok) {
        fprintf(stderr, "%s\n", error.c_str());
        if (!makesSideArt) {
            recomp::ShowMessage(SDL_MESSAGEBOX_ERROR, "MARE", "Could not start: " + error + ".\n\nChoose it again in MARE.");
        }
        return 1;
    }
    const int rotate = atoi(config["rotate"].c_str());
    const std::string gameId = config.count("id") ? config["id"] : "cv1000";
    if (!Board::Translated()) { // (built without work/<id>'s translations: CMake warns too)
        fprintf(stderr, "%s: NOT TRANSLATED, this program is an interpreter; don't time it\n", gameId.c_str());
    }
    // Side art's moments (frontend/side_art.h); with --make-side-art the run is theirs: from the power on with the board's
    // settings as a new board has them, free play and the moments' features and controls, no window shown, no sound,
    // and each moment's picture written; then the program ends
    const port::SideArtPlan sideArtPlan = port::ReadSideArtPlan(config);
    std::multimap<uint64_t, const port::SideArtMoment *> sideArtAt; // (several may share a frame)
    size_t sideArtSaved = 0;
    const std::vector<std::string> sideArtRuns = sideArtPlan.Runs();
    if (sideArtHere) {
        sideArtOut = (savesFolder.empty() ? std::string(".") : savesFolder) + "/side-art";
        if (!sideArtPlan.moments.empty() && port::SideArtMade(sideArtOut, sideArtPlan)) {
            printf("side art: made already in %s\n", sideArtOut.c_str());
            return 0;
        }
    }
    if (!sideArtOut.empty()) {
        savesFolder.clear(); // (a new board's run: what the player's has saved would put the moments at other frames)
        if (sideArtPlan.moments.empty()) {
            fprintf(stderr, "side art: none for this game (game.cfg has no side_art_1)\n");
            return 2;
        }
        // (a pixel's shape, which a run of several writes in .pixel-shape for the one making them)
        auto pixelShape = [&]() {
            double aspect = 1;
            if (FILE *f = fopen((sideArtOut + "/.pixel-shape").c_str(), "r")) {
                if (fscanf(f, "%lf", &aspect) != 1) {
                    aspect = 1;
                }
                fclose(f);
            }
            return aspect;
        };
        if (sideArtRuns.size() > 1 && sideArtRun < 0) {
            // (moments that need runs of their own: this program run again for each, one after another, then
            // side-art.txt once every picture is made)
            std::vector<std::string> args = {argv[0], "--make-side-art", sideArtOut, "--side-art-run", "0"};
            if (romFolder != "rom") {
                args.insert(args.end(), {"--roms", romFolder});
            }
            if (!configPath.empty()) {
                args.insert(args.end(), {"--game", configPath});
            }
            for (size_t r = 0; r < sideArtRuns.size(); r++) {
                args[4] = std::to_string(r);
                std::vector<const char *> list;
                for (const std::string &arg : args) {
                    list.push_back(arg.c_str());
                }
                list.push_back(nullptr);
                SDL_Process *run = SDL_CreateProcess(list.data(), false);
                int code = 1;
                if (!run || !SDL_WaitProcess(run, true, &code) || code != 0) {
                    fprintf(stderr, "side art: run %zu of %zu failed\n", r + 1, sideArtRuns.size());
                    if (run) {
                        SDL_DestroyProcess(run);
                    }
                    return 1;
                }
                SDL_DestroyProcess(run);
                port::FinishSideArt(sideArtOut, sideArtPlan, pixelShape(), r + 1 == sideArtRuns.size()); // (the game shows them so far)
            }
            printf("side art: %zu pictures in %zu runs in %s\n", sideArtPlan.moments.size(), sideArtRuns.size(), sideArtOut.c_str());
            return 0;
        }
        const size_t run = sideArtRun < 0 ? 0 : static_cast<size_t>(sideArtRun);
        if (run >= sideArtRuns.size()) {
            fprintf(stderr, "side art: there is no run %zu\n", run);
            return 2;
        }
        const port::SideArtMoment *first = nullptr;
        for (const port::SideArtMoment &m : sideArtPlan.moments) {
            if (m.Run() == sideArtRuns[run] && !first) {
                first = &m;
            }
        }
        settingsPath.clear();
        // (run-ahead off: the run's scripted controls are read as the frames run, none run again)
        forcedFeatures = "free_play,-run_ahead" + (sideArtPlan.features.empty() ? std::string() : "," + sideArtPlan.features) +
                         (first->features.empty() ? std::string() : "," + first->features);
        mute = true;
        softwareOnly = true;
        hiddenWindow = true;
        held.clear();
        std::stringstream presses(first->press);
        for (std::string p; presses >> p;) {
            const bool system = p[0] == 's';
            unsigned long long from = 0, count = 1;
            unsigned bits = 0;
            int player = 1;
            unsigned long long every = 0, until = 0; // (:EVERY:UNTIL: pressed again every EVERY frames up to UNTIL)
            sscanf(p.c_str() + (system ? 1 : 0), "%llu:%llu:%i:%d:%llu:%llu", &from, &count, &bits, &player, &every, &until);
            for (unsigned long long at = from; at == from || (every && at <= until); at += every ? every : 1) {
                held.push_back({at, count, bits, system ? -1 : (player == 2 ? 1 : 0)});
            }
        }
        for (const port::SideArtMoment &m : sideArtPlan.moments) {
            if (m.Run() == sideArtRuns[run]) {
                sideArtAt.emplace(m.frame, &m);
                stopAfter = std::max(stopAfter, m.frame + 1);
            }
        }
    }

    // The features, as settings.ini (from the launcher) has them
    std::vector<int> features(AllFeatures().size(), 0);
    if (!settingsPath.empty()) {
        // (Dodge training's players' own patterns: the dodge folder beside the settings, runtime/dodge_custom.h)
        mare::dodge::custom::SetFolder((std::filesystem::path(settingsPath).parent_path() / "dodge").string());
        recomp::Ini ini(settingsPath);
        ini.load();
        // (a file from before a choice was kept by name, the Shader's: made over once, recomp-common/settings.h)
        if (recomp::MigrateFeatures(ini, AllFeatures())) {
            ini.save();
        }
        // (a file from before each gadget was a feature of its own: the one "gadgets" for every one of them, made
        // over once, and emptied so Reset all options is not undone by it at the next start)
        if (const std::string all = ini.get("features", "gadgets"); !all.empty()) {
            for (const GadgetFeature &g : GadgetFeatures()) {
                if (ini.get("features", g.name).empty() && g.name != port::kFrameTimeGadget.name) { // (that one was Display's)
                    ini.set("features", g.name, recomp::SettingOff(all) ? "0" : "1");
                }
            }
            ini.set("features", "gadgets", "");
            ini.save();
        }
        features = recomp::FeatureValues(ini, AllFeatures());
        // (settings a player changed before there was Save all replays say nothing of it: on, as for a new player)
        if (const size_t at = FeatureIndex("match_replays"); at < features.size() && recomp::Preset(ini) == "custom" && ini.get("features", "match_replays").empty()) {
            features[at] = 1;
            ini.set("features", "match_replays", "1");
            ini.save();
        }
    } else {
        for (size_t i = 0; i < features.size(); i++) {
            features[i] = recomp::FeatureDefault(AllFeatures()[i]);
        }
    }
    // (name=N, or a choice by its name: shader=crt-newpixie)
    for (size_t from = 0; !forcedFeatures.empty() && from <= forcedFeatures.size();) {
        const size_t comma = forcedFeatures.find(',', from);
        std::string name = forcedFeatures.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
        int value = 1;
        if (!name.empty() && name[0] == '-') {
            name.erase(0, 1);
            value = 0;
        }
        std::string text;
        if (const size_t equals = name.find('='); equals != std::string::npos) {
            text = name.substr(equals + 1);
            value = atoi(text.c_str());
            name.resize(equals);
        }
        // ("gadgets", as before each was a feature of its own: every one of them; tools/check_gadgets.sh)
        if (name == "gadgets") {
            for (const GadgetFeature &g : GadgetFeatures()) {
                if (const size_t at = FeatureIndex(g.name); at < features.size() && g.name != port::kFrameTimeGadget.name) {
                    features[at] = value;
                }
            }
        }
        if (const size_t at = FeatureIndex(name); at < features.size()) {
            const std::vector<std::string> &ids = AllFeatures()[at].ids;
            if (const auto id = std::find(ids.begin(), ids.end(), text); !text.empty() && id != ids.end()) {
                value = static_cast<int>(id - ids.begin());
            }
            features[at] = value;
        }
        if (comma == std::string::npos) {
            break;
        }
        from = comma + 1;
    }
    // The Renderer setting (Display page): the software model's picture in place of the GPU's. Read here once: the
    // window and the picture's whole path are made for one or the other, so a change in the menu waits for the next
    // start (said when it is made). --software chooses Software whatever the setting says
    const size_t rendererAt = FeatureIndex("renderer");
    const int rendererAtStart = rendererAt < features.size() ? features[rendererAt] : 0;
    if (rendererAtStart == 1 && !softwareOnly) {
        softwareOnly = true;
        printf("renderer: software (the Renderer setting)\n");
    } else if (softwareOnly) {
        printf("renderer: software (--software)\n");
    }
    fflush(stdout);

    // The Arcade monitor page's two choices and what follows from them (none on a phone: all off)
    auto arcadeChoices = [&]() {
        auto value = [&](const char *name) {
            const size_t at = FeatureIndex(name);
            return at < features.size() ? features[at] : 0;
        };
        recomp::sdl::ArcadeChoices choices;
        const int output = std::clamp(value("crt_output"), 0, 2);
        choices.mode = recomp::sdl::CrtMode(output);
        choices.screen = recomp::sdl::CrtScreen(value("crt_display"), output);
        choices.switchres = recomp::sdl::SwitchresBuilt() && output != 0;
        choices.monitor = recomp::sdl::CrtMonitorPreset(output);
        choices.boardPace = false; // (synced to the screen in an arcade mode: at the board's rate where Switchres made it)
        return choices;
    };
    // The arcade monitor (recomp-common/arcade_screen.h): the window's full screen in the board's mode, the frames
    // synced to the screen's refreshes there with a frame delay, and the desktop's mode put back at the end
    recomp::sdl::ArcadeScreen arcade(kArcadeBoard);
    port::Bfi bfi;
    const size_t bfiAt = FeatureIndex("black_frame_insertion");
    auto bfiMode = [&]() -> port::BfiMode {
        const int v = bfiAt < features.size() ? features[bfiAt] : 0;
        return v == 2 ? port::BfiMode::Brighter : v == 1 ? port::BfiMode::Sharpest : port::BfiMode::Off;
    };
    // Full screen as the Display page's "Full screen as" says: SDL's full screen, or a window with no edges as large as
    // the screen (recomp-common/borderless.h). Never with the arcade monitor's modes, which always take the screen over
    recomp::sdl::BorderlessWindow borderless;
    port::GameModeScreen gameModeScreen; // (Steam's Game Mode never tells SDL that the window is full screen: frontend/game_mode.h)
    auto isFullScreen = [&](SDL_Window *w) { return borderless.IsFullScreen(w) || gameModeScreen.full; };
#ifdef __ANDROID__
    auto goFullScreen = [&](SDL_Window *, bool) {}; // (a phone: its one screen, full)
    auto borderlessChosen = [&]() { return false; };
#else
    auto borderlessChosen = [&]() {
        const size_t at = FeatureIndex(recomp::sdl::kBorderlessFeature);
        return at < features.size() && features[at] == 1 && arcadeChoices().mode == recomp::sdl::ArcadeMode::Off;
    };
    // Full screen (`full`) or a window again, either way as chosen now; the arcade mode given or taken back with it
    auto goFullScreen = [&](SDL_Window *w, bool full) {
        borderless.Go(w, full, borderlessChosen(), recomp::sdl::BorderlessWindow::DisplayOf(w), [&](SDL_Window *at, bool entering) {
            if (entering || recomp::sdl::SwitchresActive()) {
                arcade.SetFullscreen(at, arcadeChoices(), entering); // (a window again: the desktop's own mode back)
            }
        });
    };
#endif

    // (the player's saves written by a thread of their own, so that no frame waits for the disk: frontend/save_writer.h)
    port::SaveWriter saveWriter([](const std::string &path, const std::vector<uint8_t> &data) {
        const std::string temp = path + ".new";
        FILE *f = OpenFile(temp, "wb");
        if (!f) {
            return false;
        }
        const bool wrote = fwrite(data.data(), 1, data.size(), f) == data.size();
        return fclose(f) == 0 && wrote && ReplaceFileWith(temp, path);
    });
    // The EEPROM (the game's settings and scores): from the saves folder when there, written back when it changes
    const std::string eepromPath = savesFolder.empty() ? std::string() : savesFolder + "/eeprom.bin";
    // A board with no EEPROM kept yet: the game writes its settings into it as new on its first boot, a piece at a time
    // (Espgaluda II from about frame 1000 to 1800 of it). Nothing is written to the saves folder until the board is
    // past that, at game.cfg's title_frame (title_frame_new, eeprom_frame): closed or crashed in the middle, a file of the header alone would be kept,
    // which the game then trusts on every boot (its coin mode 0xFF: no coin and no Start ever counted). Not kept, the
    // next boot makes it whole again
    std::vector<uint8_t> eepromNew; // (as a new board has it)
    {
        size_t size = 0;
        const uint8_t *saved = hw.Saved(size);
        eepromNew.assign(saved, saved + size);
    }
    bool eepromKept = false;
    // (title_frame_new: where the title is on a board with its EEPROM as new, for a game whose first boot is longer)
    const uint64_t titleKept = config.count("title_frame") ? strtoull(config["title_frame"].c_str(), nullptr, 0) : 0;
    const uint64_t titleNew = config.count("title_frame_new") ? strtoull(config["title_frame_new"].c_str(), nullptr, 0) : titleKept;
    // (eeprom_frame: for a game that goes on writing it past its title)
    const uint64_t eepromWhole = config.count("eeprom_frame") ? strtoull(config["eeprom_frame"].c_str(), nullptr, 0) : titleNew ? titleNew : 3600;
    if (!eepromPath.empty()) {
        std::vector<uint8_t> data;
        size_t size = 0;
        uint8_t *saved = hw.Saved(size);
        if (ReadWholeFile(eepromPath, data) && data.size() == size) {
            std::memcpy(saved, data.data(), size);
            saveWriter.Read(eepromPath, std::move(data));
            eepromKept = true;
        }
    }
    // ... and the CV1000's NAND flash, the blocks the game has written (nand.bin)
    const std::string flashPath = savesFolder.empty() || !Hw::kFlashFile ? std::string() : savesFolder + "/" + Hw::kFlashFile;
    std::vector<uint8_t> flashOnDisk, flashSeen; // (as read; as the last look found it)
    if (!flashPath.empty() && ReadWholeFile(flashPath, flashOnDisk) && !flashOnDisk.empty() && !hw.PutFlash(flashOnDisk)) {
        // (not whole, or not this board's: put aside, never written over, and the game begins with its flash as new)
        fprintf(stderr, "%s cannot be used: kept as %s.bad\n", flashPath.c_str(), Hw::kFlashFile);
        ReplaceFileWith(flashPath, flashPath + ".bad");
        flashOnDisk.clear();
    }
    saveWriter.Read(flashPath, std::move(flashOnDisk)); // (none: empty)
    // ... and the score table of a game whose board forgets it (scores.bin: runtime/score_table.h)
    ScoreTable scores;
    const std::string scoresPath = savesFolder.empty() ? std::string() : savesFolder + "/scores.bin";
    uint32_t scoreBase = 0;
    if (!scoresPath.empty() && hw.ScoreRam(scoreBase)) {
        if (!scores.Declare(config.count("score_table") ? config["score_table"] : "", config.count("score_high") ? config["score_high"] : "")) {
            fprintf(stderr, "game.cfg: score_table cannot be read\n");
        }
        std::vector<uint8_t> data;
        if (scores.Any() && ReadWholeFile(scoresPath, data) && !scores.Read(data)) {
            fprintf(stderr, "%s cannot be used: kept as scores.bin.bad\n", scoresPath.c_str());
            ReplaceFileWith(scoresPath, scoresPath + ".bad");
        }
    }
    bool scoresOff = false; // (in an online match)
    bool replayShown = false; // (a replay playing: the board is the replay's, and nothing of it is kept)
    // Before every frame the board runs, shown or not: the score table put back, today's ranking, then the game's own
    std::function<int()> sharpWanted; // (how large the picture is drawn: the Internal resolution setting)
    int sharpNow = 1;                 // (what it said last)
    std::function<void()> musicBeforeFrame; // (a custom soundtrack: the board's music left out or not, for this frame: below)
    auto beforeFrame = [&]() {
        if (musicBeforeFrame) {
            musicBeforeFrame();
        }
        const size_t oneLessAt = FeatureIndex(ToolkitFeature::OneFrameLess);
        const size_t atOnceAt = FeatureIndex(ToolkitFeature::DrawAtOnce);
        const bool oneLess = oneLessAt < features.size() && features[oneLessAt] != 0;
        const bool atOnce = atOnceAt < features.size() && features[atOnceAt] != 0;
        // (hit boxes can't be drawn before the board has them: with them on, no picture is shown sooner than that)
        static const size_t boxesAt = FeatureIndex("hit_boxes");
        const bool boxes = ThisGame().hitBoxes && boxesAt < features.size() && features[boxesAt] != 0;
        const int most = boxes ? static_cast<int>(Hw::kPictureLag) + ThisGame().pictureLag : 2;
        hw.SetOneFrameLess(std::min(most, atOnce ? 2 : oneLess ? 1 : 0));
        static const size_t newestAt = FeatureIndex("newest_controls");
        hw.SetControlsWait(newestAt < features.size() && features[newestAt] != 0 ? ThisGame().controlsWait : 0);
        sharpNow = sharpWanted ? sharpWanted() : 1;
        hw.SetSharp(sharpNow);
        static const size_t freePlayAt = FeatureIndex("free_play");
        hw.SetFreePlay(freePlayAt < features.size() && features[freePlayAt] != 0);
        static const size_t slowdownOffAt = FeatureIndex("slowdown_off");
        hw.SetSlowdownOff(slowdownOffAt < features.size() && features[slowdownOffAt] != 0);
        if (scores.Any() && !scoresOff) {
            scores.BeforeFrame(hw.ScoreRam(scoreBase), scoreBase);
        }
        if (ThisGame().beforeFrame) {
            ThisGame().beforeFrame(*board, features);
        }
    };
    bool scoresOwed = false; // (a table made since the file was, not known to be in it yet)
    auto saveScores = [&]() {
        if (!scores.Any() || scoresOff || replayShown) {
            return;
        }
        scoresOwed = scores.Look(hw.ScoreRam(scoreBase), scoreBase) || scoresOwed;
        if (!scoresOwed) {
            return;
        }
        std::vector<uint8_t> data = scores.File();
        if (saveWriter.OnDisk(scoresPath, data)) {
            scoresOwed = false;
        } else {
            saveWriter.Keep(scoresPath, std::move(data));
        }
    };
    // The player's bests for the gadget Score by stage (frontend/stage_bests.h), beside the saves
    port::Gadgets gadgets; // (the gadgets, frontend/gadgets.h: drawn below)
    const std::string bestsPath = savesFolder.empty() ? std::string() : savesFolder + "/stage-bests.txt";
    if (std::vector<uint8_t> data; !bestsPath.empty() && ReadWholeFile(bestsPath, data) &&
                                   !gadgets.Bests().Read(std::string(data.begin(), data.end()))) {
        fprintf(stderr, "%s cannot be used: kept as stage-bests.txt.bad\n", bestsPath.c_str());
        ReplaceFileWith(bestsPath, bestsPath + ".bad");
    }
    bool bestsOwed = false; // (changed since the file was written, as far as is known: looked at again with the saves)
    auto saveBests = [&]() {
        const bool changed = gadgets.BestsChanged();
        if (bestsPath.empty() || (!changed && !(bestsOwed && frameCount % 300 == 0))) {
            return;
        }
        const std::string text = gadgets.Bests().Write();
        std::vector<uint8_t> data(text.begin(), text.end());
        bestsOwed = !saveWriter.OnDisk(bestsPath, data);
        if (bestsOwed) {
            saveWriter.Keep(bestsPath, std::move(data));
        }
    };
    // The Board page's settings (runtime/board_settings.h): put in over the board's own as the board is made, and the
    // board's own kept in the saves folder. A store the game has never written (a CV1000's EEPROM before the game's first
    // power on) has the game's first power on run unseen first, on a board of its own, so that the game's own settings
    // are there to be changed and the game does not write them over
    BoardSettingsInPlay boardSettings;
    boardSettings.Loaded(hw.Store());
    if (BoardSettingsInPlay::AnyChosen(features) && StoreBlank(hw.Store())) {
        auto first = std::make_unique<Board>();
        std::string why;
        if (LoadSet(romFolder, config, *first, why)) {
            Hw firstHw(first);
            Hw::StartCpu(*first);
            // (written once what it holds has stood for two seconds: an EEPROM's every word, a battery RAM's settings,
            // the rest of it being the game's work)
            auto look = [&]() {
                const SettingsStore store = firstHw.Store();
                std::vector<uint32_t> now;
                if (store.words) {
                    now.assign(store.words, store.words + store.wordCount);
                } else {
                    for (const BoardSetting &setting : BoardSettings()) {
                        now.push_back(SettingValue(store, setting));
                    }
                }
                return now;
            };
            std::vector<uint32_t> before;
            uint64_t still = 0, ran = 0;
            auto written = [&]() {
                return !StoreBlank(firstHw.Store()) && std::any_of(before.begin(), before.end(), [](uint32_t v) { return v != 0; });
            };
            for (; ran < 3600 && (!written() || still < 120); ran++) {
                first->RunFrame();
                std::vector<uint32_t> now = look();
                still = now == before ? still + 1 : 0;
                before.swap(now);
            }
            size_t size = 0, firstSize = 0;
            uint8_t *saved = hw.Saved(size);
            const uint8_t *firstSaved = firstHw.Saved(firstSize);
            if (written() && firstSize == size) {
                std::memcpy(saved, firstSaved, size);
                printf("board settings: the game's own written at its first power on (%llu frames, unseen)\n", static_cast<unsigned long long>(ran));
            }
        }
        boardSettings.Loaded(hw.Store());
    }
    {
        SettingsStore store = hw.Store();
        boardSettings.Apply(store, features);
    }
    bool netGuest = false; // (in another's online match: the EEPROM is the host's, never written here)
    // (in play the flash is written out once two looks, five seconds apart, find it the same: a game erases a block and
    // then programs its pages over some frames, and half of that is no use; at the end it is written as it is)
    auto saveFlash = [&](bool atEnd) {
        if (flashPath.empty() || netGuest || replayShown) {
            return;
        }
        std::vector<uint8_t> now = hw.Flash();
        if (now.empty() || saveWriter.OnDisk(flashPath, now)) {
            return;
        }
        if (!atEnd && now != flashSeen) {
            flashSeen = std::move(now);
            return;
        }
        saveWriter.Keep(flashPath, std::move(now));
    };
    auto saveKept = [&]() {
        if (eepromPath.empty() || !hw.SavedChanged() || netGuest || replayShown) {
            return;
        }
        if (!eepromKept && board->frame < eepromWhole) {
            return; // (the game's first boot not yet past its making of the EEPROM)
        }
        size_t size = 0;
        hw.Saved(size);
        // (the board's own settings where the Board page's were put in)
        std::vector<uint8_t> kept = boardSettings.Kept(hw.Store());
        if (kept.size() != size) {
            return;
        }
        // (changed until a look finds these very bytes in the file: one that could not be written is given again)
        if (saveWriter.OnDisk(eepromPath, kept)) {
            hw.SavedChanged() = false;
            eepromKept = true;
        } else {
            saveWriter.Keep(eepromPath, std::move(kept));
        }
    };
    Hw::StartCpu(*board);

#ifdef __ANDROID__
    // (a game made for a monitor on its side may be played with the phone upright too, its controls under the picture:
    // frontend/touch.h; the app's own hint, AndroidManifest.xml, is sideways only)
    SDL_SetHintWithPriority(SDL_HINT_ORIENTATIONS, rotate % 180 ? "Portrait LandscapeLeft LandscapeRight" : "LandscapeLeft LandscapeRight",
                            SDL_HINT_OVERRIDE);
#endif
    // (the sound device asked for small buffers, as cps2recomp asks: little waits there; docs/LAG.md's Sound)
    const int audioFrames = AudioFrames();
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, std::to_string(audioFrames).c_str());
#if defined(__linux__) && !defined(__ANDROID__)
    // (started by Steam, as on a Steam Deck in Game Mode: the Deck's own controller through Steam Input's pad, not SDL's
    // HIDAPI driver for it, which every 200 updates feeds the controller's watchdog with feature reports that wait on
    // the device: a frame of about 8 ms in every 50 or 100, issue #18. Steam Input has the controls, Guide and the
    // paddles as it is set up; the port uses no gyro or rumble. SDL_JOYSTICK_HIDAPI_STEAMDECK set by hand wins)
    if ((getenv("SteamGameId") || getenv("SteamAppId")) && !getenv(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK)) {
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK, "0");
    }
    if (const char *deck = SDL_GetHint(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK)) {
        printf("input: SDL_JOYSTICK_HIDAPI_STEAMDECK=%s%s\n", deck, getenv(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK) ? " (set by hand)" : " (started by Steam)");
    }
#endif
    if (preview) {
        SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1"); // (no Dock icon, and the launcher stays in front)
    }
    if (padScript.On()) {
        // (a check's window is hidden, never in front: SDL would leave out its gamepad's presses)
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    // The menu's language (frontend/i18n.h): RECOMP_LANGUAGE, which the launcher sets to the one chosen there, else the
    // system's
    port::AddTranslations();
    {
        std::vector<std::string> preferred = recomp::i18n::FromEnvironment();
        int count = 0;
        if (SDL_Locale **locales = SDL_GetPreferredLocales(&count)) {
            for (int i = 0; i < count; i++) {
                preferred.push_back(std::string(locales[i]->language ? locales[i]->language : "") +
                                    (locales[i]->country ? std::string("-") + locales[i]->country : std::string()));
            }
            SDL_free(locales);
        }
        recomp::i18n::SetLanguage(recomp::i18n::Resolve("", preferred));
    }
    const std::string title = config.count("title") ? config["title"] : "MARE";
    // The window; an OpenGL window for a shader (frontend/shading.h: nothing else draws to it), where it was and as large
    auto makeWindow = [&](bool opengl, int x, int y, int w, int h, bool full) {
        const SDL_PropertiesID properties = SDL_CreateProperties();
        SDL_SetStringProperty(properties, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title.c_str());
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X_NUMBER, x);
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_Y_NUMBER, y);
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, w);
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, h);
        // (an arcade resolution: made a window, given its mode, then made full screen; with the CRT output on, always full
        // screen on it: a window there would be larger than its few lines)
        // (a borderless window: made a window, then made to cover the screen)
        const recomp::sdl::ArcadeChoices choices = arcadeChoices();
        full = full || choices.mode != recomp::sdl::ArcadeMode::Off;
        const bool covered = full && borderlessChosen();
        const bool fullNow = full && choices.mode == recomp::sdl::ArcadeMode::Off && !covered;
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullNow ? SDL_WINDOW_FULLSCREEN : 0) |
                                  (opengl ? SDL_WINDOW_OPENGL : 0) | (getenv("MARE_HIDDEN_WINDOW") || hiddenWindow ? SDL_WINDOW_HIDDEN : 0));
        SDL_Window *made = SDL_CreateWindowWithProperties(properties);
        SDL_DestroyProperties(properties);
#ifndef __ANDROID__
        SetWindowIcon(made); // (assets/icon: the task bar's, the dock's, a Linux desktop's)
        if (made) {
            arcade.SetFullscreen(made, choices, full && !covered);
            if (covered) {
                // (made again, for or without a shader: as large as the screen again, where it was before kept)
                if (borderless.On()) {
                    recomp::sdl::BorderlessWindow::Cover(made, recomp::sdl::BorderlessWindow::DisplayOf(made));
                } else {
                    goFullScreen(made, true);
                }
            } else if (full && !fullNow) {
                SDL_SetWindowFullscreen(made, true);
                SDL_SyncWindow(made);
            }
        }
#endif
        return made;
    };
    // The Shader feature's preset (or --shader's), "" for none or when librashader is not there to draw it
    const size_t shaderAt = FeatureIndex(ToolkitFeature::Shader), linesAt = FeatureIndex(ToolkitFeature::ScanlineDirection);
    const bool canShade = strcmp(SDL_GetCurrentVideoDriver(), "dummy") != 0;
    // (Your own's preset, by name: settings.ini's [shader] own, which the launcher and the menu choose; and why a
    // preset could not be drawn, to be said over the picture and in the menu, as well as in the log)
    std::string ownShader;
    if (!settingsPath.empty()) {
        recomp::Ini ini(settingsPath);
        ini.load();
        ownShader = recomp::shaders::Chosen(ini);
    }
    std::string shaderProblem;
    auto presetNow = [&]() -> std::string {
        std::string why;
        std::string file = !canShade ? "" : !shaderFile.empty() ? shaderFile : ShaderPreset(features[shaderAt], settingsPath, ownShader, why);
        if (!why.empty()) {
            fprintf(stderr, "shader: Your own: %s; the picture is drawn without it\n", why.c_str());
            shaderProblem = recomp::i18n::TrFormat("Your own shader: {}", {why});
        }
        if (!file.empty() && !port::Shading::Available(why)) {
            fprintf(stderr, "shader: %s; the picture is drawn without it\n", why.c_str());
            shaderProblem = recomp::i18n::TrFormat("No shader: {}", {why});
            file.clear();
        }
        file = ResolvedPreset(file, settingsPath, why);
        if (!why.empty()) {
            fprintf(stderr, "shader: %s: %s\n", file.c_str(), why.c_str());
            shaderProblem = recomp::i18n::TrFormat("Your own shader: {}", {why});
        }
        return file;
    };
    std::string preset = presetNow();
    int shaderValue = features[shaderAt];
    std::string shaderOwn = ownShader; // (the name the preset was found by)
    // The picture as the window is to show it: the Screen feature's turn. With an arcade monitor's resolution chosen,
    // never stood up: the picture as the board sends it, its lines the monitor's, for a monitor on its side as the
    // cabinet's was (or turned the way chosen, for one on its other side)
    auto turnNow = [&]() {
        const int screen = features[FeatureIndex(ToolkitFeature::Screen)];
        const bool vertical = rotate % 180 != 0;
        if (vertical && screen) {
            // (turned right or left of upright, whichever way round the board has it)
            return recomp::turn::Normal(rotate + (screen == 1 ? 90 : 270));
        }
        return arcadeChoices().mode != recomp::sdl::ArcadeMode::Off ? 0 : rotate;
    };
    // The Menu orientation feature's turn of the menu and the tools' writing on the window, in degrees clockwise
    // (recomp-common/menu_turn.h): Auto, as the game's picture stands, so with the picture shown as the board sends it
    // for a monitor on its side they turn with it; Upright, never turned (as before); or a turn chosen
    const size_t menuTurnAt = FeatureIndex("menu_orientation");
    auto menuTurnNow = [&]() { return recomp::turn::MenuTurn(menuTurnAt < features.size() ? features[menuTurnAt] : 0, turnNow(), rotate); };
    // ... and its shape, in board pixels on its long side (the other side as the shape makes it): the Aspect feature's.
    // As the cabinet: the 4:3 of the board's monitor (3:4 turned), whatever the board's own pixel count (a PGM's 448 x
    // 224 was drawn across a 4:3 monitor, its pixels narrower than tall); Square pixels: the board's pixels as they are
    const size_t aspectAt = FeatureIndex("aspect");
    auto shapeNow = [&](float &sw, float &sh) {
        const bool sideways = turnNow() % 180 != 0;
        const float pw = sideways ? Hw::kHeight : Hw::kWidth, ph = sideways ? Hw::kWidth : Hw::kHeight;
        if (aspectAt < features.size() && features[aspectAt] == 1) {
            sw = pw;
            sh = ph;
        } else if (pw >= ph) {
            sw = pw;
            sh = std::round(pw * (sideways ? 4.0f / 3 : 3.0f / 4));
        } else {
            sh = ph;
            sw = std::round(ph * (sideways ? 3.0f / 4 : 4.0f / 3));
        }
    };
    // (the tools' writing and the menu are drawn on a picture of that shape, three times the board's size: their words
    // keep their own shape, whatever the picture's)
    auto canvasSize = [&](int &w, int &h) {
        float sw = 0, sh = 0;
        shapeNow(sw, sh);
        w = static_cast<int>(sw) * port::Hud::kScale;
        h = static_cast<int>(sh) * port::Hud::kScale;
    };
    // The window's size for that shape (in the display's points): `height` tall if given and that fits, else the most
    // of the display it may take, kept to the shape
    auto windowSizeFor = [&](int height, int &w, int &h) {
        float sw = 0, sh = 0;
        shapeNow(sw, sh);
        SDL_Rect usable{0, 0, 1280, 800};
        SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable);
        const float most = std::min(usable.w * 0.9f / sw, usable.h * 0.9f / sh);
        float wanted = height > 0 ? height / sh : 960.0f / std::max(sw, sh);
        if (height <= 0 && std::abs(wanted - std::round(wanted)) < 0.1f) {
            wanted = std::round(wanted); // (Model 2's 496 across: 992, or whole pixels would show it once and not twice)
        }
        const float scale = std::min(wanted, most);
        w = static_cast<int>(std::lround(sw * scale));
        h = static_cast<int>(std::lround(sh * scale));
    };
    int startW = 720, startH = 960;
    windowSizeFor(0, startW, startH);
    // (the panels beside the picture, gadgets or side art, on: the window wide, 16:9, as tall, or the most of the
    // display it may take, for the room beside the picture they are drawn in)
    auto featureOn = [&](const char *name) { return FeatureIndex(name) < features.size() && features[FeatureIndex(name)] != 0; };
    auto roomForPanels = [&](int &w, int &h) {
        if ((AnyGadget(features) || featureOn("side_art")) && w * 9 < h * 16) {
            SDL_Rect usable{0, 0, 1280, 800};
            SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable);
            const float scale = std::min({1.0f, usable.w * 0.9f / (h * 16 / 9.0f), usable.h * 0.9f / h});
            h = static_cast<int>(std::lround(h * scale));
            w = h * 16 / 9;
        }
    };
    roomForPanels(startW, startH);
    // (Steam's Game Mode: full screen, or there is no room beside the picture; not side art's run or a preview, hidden)
    if (port::InGameMode()) {
        fullscreen = fullscreen || (sideArtOut.empty() && !preview);
        gameModeScreen.full = fullscreen;
    }
    if (windowSizeW > 0 && windowSizeH > 0) {
        startW = windowSizeW;
        startH = windowSizeH;
    }
#ifdef __ANDROID__
    fullscreen = true; // (a phone: its one screen, all of it, the system's bars hidden)
#endif
    // (on the CRT screen: the one found by its desktop, or another than the main one chosen)
    int startX = SDL_WINDOWPOS_UNDEFINED, startY = SDL_WINDOWPOS_UNDEFINED;
#ifndef __ANDROID__
    if (const int screen = arcadeChoices().screen; screen != 0) { // (Auto, kAutoScreen, is -1)
        startX = startY = static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(recomp::sdl::ChosenDisplay(screen)));
    }
#endif
    SDL_Window *window = makeWindow(!preset.empty(), startX, startY, startW, startH, fullscreen);
    if (!window) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    // The controls on a touch screen (frontend/touch.h), drawn over the whole window
    const auto configured = [&](const char *key) { return config.count(key) ? config[key] : std::string(); };
    port::TouchControls touch(configured("buttons"), configured("touch_auto_shot_hides"), configured("touch_auto_shot_top"),
                              configured("touch_auto_shot_both"));
    // (Touch movement 1:1 let be: not while a replay is recorded, which keeps only the controls read, not where the
    // ship was put; the main loop says, each frame)
    bool touchDirectLet = true;
    std::vector<uint32_t> touchPicture;
    int touchW = 0, touchH = 0;
    SDL_Texture *touchTexture = nullptr; // (with SDL's renderer: the window layer, the touch controls' or the gadgets')
    // The gadgets (frontend/gadgets.h): in the window layer's place while the touch controls show nothing.
    // gadgetsStale: their picture to be handed on at the next present; layerIsGadgets: what the layer shows now
    // (its score by stage as the practice point and the save states made in this run had it, put back with them)
    port::StageScores pointScores, homeScores, netScores; // (the last two: the player's own game's, while a replay or a match plays)
    std::map<int, port::StageScores> stateScores;
    bool gadgetsStale = false, layerIsGadgets = false;
    // Side art (frontend/side_art.h): in the same place, the gadgets drawn over it where both are on. Its pictures are in the
    // game's folder; made, where there are none for game.cfg's moments yet, by this program run again unseen
    port::SideArt sideArt;
    SDL_Process *sideArtMaking = nullptr;
    bool sideArtTried = false, sideArtNoCover = false; // (looked for; said that the game has no cover)
    std::filesystem::file_time_type sideArtListed{}; // (side-art.txt as last read while they are made)
    const std::string sideArtFolder = (savesFolder.empty() ? std::string(".") : savesFolder) + "/side-art";
    const size_t touchAt = FeatureIndex("touch_controls");
    // The picture: the native renderer, or (--software, or no GPU that will do) the software blitter's through SDL's
    // renderer; or either's through a shader preset (frontend/shading.h), the native renderer then with no window of its
    // own. SDL is shut down after the renderer has let go of its device: `hw` (and its renderer) was made before this
    // and so would be destroyed after it, once SDL_Quit had unloaded the Vulkan driver it calls (a crash at every
    // quit on Linux; Metal is never unloaded)
    struct QuitSdl {
        Hw &hw;
        ~QuitSdl() {
            hw.gpu.Shutdown();
            SDL_Quit();
        }
    } quitSdl{hw};
    const bool useGpu = hw.Init(preset.empty() ? window : nullptr, softwareOnly, checkVideo);
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *texture = nullptr;
    int textureW = 0, textureH = 0, lastBackdropW = 0, lastBackdropH = 0, lastBackdropStrength = 0;
    std::unique_ptr<port::Shading> shading;
    // (the board's own size, or 2 to 4 times it, as chosen; a shader is given the board's own pixels)
    static const size_t sharpAt = FeatureIndex("internal_resolution");
    sharpWanted = [&]() { return shading || sharpAt >= features.size() ? 1 : std::clamp(features[sharpAt] + 1, 1, 4); };
    // Side art's Blurred game in SDL's renderer (the GPU's and the shader's draw it themselves, frontend/backdrop.h): the
    // picture halved by linear filtering into small textures, down to about 20 to 80 across (Side art blur), and the
    // last stretched to cover the window, dimmed; nothing is read back
    bool rendererBackdrop = false;
    int backdropStrength = 0; // (Side art blur's choice: frontend/backdrop.h)
    unsigned sideArtPolls = 0; // (side-art.txt looked at every 30th time while the pictures are made)
    // (after Show side art folder: the player's own pictures looked at every 30th time, shown as soon as one is put there)
    bool sideArtWatch = false;
    unsigned sideArtWatchPolls = 0;
    std::string sideArtOwnStamp;
    std::vector<SDL_Texture *> backdropTextures;
    bool overlayStale = false; // (the shader's overlay to be given the tools' writing again)
    bool rendererVsync = false; // (SDL's renderer waits for the screen's refresh: setVsync)
    // The window made again, for OpenGL or not, where it is and as large
    auto remakeWindow = [&](bool opengl) {
        int x = 0, y = 0, w = 0, h = 0;
        SDL_GetWindowPosition(window, &x, &y);
        SDL_GetWindowSize(window, &w, &h);
        const bool full = isFullScreen(window);
        bfi.ResetWindow();
        SDL_DestroyWindow(window);
        window = makeWindow(opengl, x, y, w, h, full);
        return window != nullptr;
    };
    // The preset's own settings (the menu's Shader settings page, recomp-common/shader_params.h): kept for each preset in
    // the launcher's shader_settings.ini, the same in every game,
    // by its key, the Shader's choice ("crt-lottes"), Your own's preset by its name or --shader's file; set in
    // the chain each time a preset is loaded. shaderValues: each parameter's value now, in Parameters()' order
    std::vector<float> shaderValues;
    bool shaderRowsStale = false; // (the menu's rows to be made again for another preset, after what the menu is doing now)
    auto shaderKey = [&]() -> std::string {
        if (!shaderFile.empty()) {
            return "file:" + recomp::shaders::Utf8(recomp::shaders::PathOf(shaderFile).filename());
        }
        const int value = features[shaderAt];
        if (value == kYourOwnShader) {
            return "own:" + (ownShader.empty() ? recomp::shaders::Utf8(recomp::shaders::PathOf(preset).filename()) : ownShader);
        }
        return value >= 0 && value < static_cast<int>(kShaderCount) ? kShaderIds[value] : "";
    };
    auto applyShaderSettings = [&]() {
        shaderValues.clear();
        shaderRowsStale = true;
        if (!shading) {
            return;
        }
        const std::vector<recomp::shaders::Parameter> &parameters = shading->Parameters();
        shaderValues = recomp::shaders::LoadValues(settingsPath, shaderKey(), parameters);
        for (size_t i = 0; i < parameters.size(); i++) {
            if (shaderValues[i] != parameters[i].initial) {
                shading->SetParameter(parameters[i].name, shaderValues[i]);
            }
        }
    };
    // The picture's way into the window: through `preset` if there is one and it can be made (else as without one, in
    // a window that is not OpenGL's), or the GPU's own, or SDL's renderer
    auto openPresenter = [&]() {
        if (!preset.empty()) {
            auto made = std::make_unique<port::Shading>();
            std::string why;
            if (made->Open(window, why) && made->Load(preset, why)) {
                made->framesPerSecond = 1e9f / static_cast<float>(Hw::kFrameTime.count());
                shading = std::move(made);
                overlayStale = true;
                applyShaderSettings();
                return true;
            }
            fprintf(stderr, "shader %s: %s; the picture is drawn without it\n", preset.c_str(), why.c_str());
            shaderProblem = recomp::i18n::TrFormat("The shader {} didn't load: {}", {recomp::shaders::Utf8(recomp::shaders::PathOf(preset).filename()), why});
            made.reset();
            preset.clear();
            if (!remakeWindow(false)) {
                return false;
            }
        }
        if (useGpu) {
            return hw.SetWindow(window);
        }
        renderer = SDL_CreateRenderer(window, nullptr);
        if (renderer) {
            SDL_SetRenderVSync(renderer, 0); // (a frame is shown when it is done, not held for the display)
            rendererVsync = false;
        }
        return renderer != nullptr;
    };
    auto closePresenter = [&]() {
        shading.reset();
        shaderValues.clear();
        shaderRowsStale = true;
        touch.Stale(); // (the next presenter is given the controls' picture again)
        gadgetsStale = true;
        gadgets.changed.Whole();
        if (touchTexture) {
            SDL_DestroyTexture(touchTexture);
            touchTexture = nullptr;
        }
        if (texture) {
            SDL_DestroyTexture(texture);
            texture = nullptr;
        }
        if (renderer) {
            SDL_DestroyRenderer(renderer);
            renderer = nullptr;
        }
        hw.SetWindow(nullptr);
    };
    if (!openPresenter()) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    // Whether each picture shown waits for the screen's refresh: only paced by the screen, in full screen at an arcade
    // monitor's mode (recomp-common/arcade_screen.h); otherwise shown the moment it is done (docs/LAG.md)
    auto setVsync = [&](bool on) {
        if (shading) {
            shading->SetVsync(on);
        } else if (useGpu) {
            hw.gpu.SetVsync(on);
        } else if (renderer && on != rendererVsync) {
            SDL_SetRenderVSync(renderer, on ? 1 : 0);
            rendererVsync = on;
        }
    };
    hw.Attach();
    hw.SelfTest();
    // The Shader feature changed in the menu: another preset in the same window, or the window made again for OpenGL
    // or without it
    bool running = true;
    auto followShader = [&]() {
        // (or Your own's preset chosen by another name, while it is chosen)
        if ((features[shaderAt] == shaderValue && (shaderValue != kYourOwnShader || ownShader == shaderOwn)) || !shaderFile.empty() ||
            !canShade) {
            return;
        }
        shaderValue = features[shaderAt];
        shaderOwn = ownShader;
        const std::string next = presetNow();
        if (next == preset) {
            return;
        }
        if (!next.empty() && shading) {
            std::string why;
            if (shading->Load(next, why)) {
                preset = next;
                applyShaderSettings();
            } else {
                fprintf(stderr, "shader %s: %s; the one before is kept\n", next.c_str(), why.c_str());
                while (!why.empty() && why.back() == '.') {
                    why.pop_back(); // (librashader's ends with one)
                }
                shaderProblem = recomp::i18n::TrFormat("The shader {} didn't load: {}. The one before is kept.",
                                                       {recomp::shaders::Utf8(recomp::shaders::PathOf(next).filename()), why});
            }
            return;
        }
        closePresenter();
        preset = next;
        if (!remakeWindow(!preset.empty()) || !openPresenter()) {
            fprintf(stderr, "SDL: %s\n", SDL_GetError());
            running = false;
        }
    };
    // Whether the window is full screen in an arcade monitor's mode (not a high-refresh BFI mode)
    auto onArcade = [&]() { return !bfi.OwnsFullscreenMode() && arcade.OnArcade(window); };
    // The tools' writing's own picture: canvasSize's, but on an arcade monitor three times the board's own columns and lines,
    // which is what the monitor shows. (In the 4:3 shape 512 x 240 was 512 x 384, its letters' rows then dropped)
    auto writingSize = [&](int &w, int &h) {
        if (onArcade()) {
            w = Hw::kWidth * port::Hud::kScale;
            h = Hw::kHeight * port::Hud::kScale;
            return;
        }
        canvasSize(w, h);
    };
    // Where in the window the picture goes, in the shape shapeNow gives. The Scaling feature: 0 the largest whole
    // multiple that fits, 1 as large as fits, 2 up a fixed multiple. A multiple is of the shape's long side, which is
    // the board's own pixels (with the PGM's 4:3 the short side is then stretched to the shape, its pixels whole
    // where the multiple is even); a board whose pixels are square is a whole multiple both ways
    auto place = [&]() {
        // (full screen at an arcade monitor's mode: the picture fills it, the monitor giving it its shape; a mode of
        // more lines than the board's, a super resolution of 240 for the PGM's 224, has them one for one in its middle)
        if (onArcade()) {
            int ow = 0, oh = 0;
            SDL_GetWindowSizeInPixels(window, &ow, &oh);
            return recomp::sdl::ArcadeLines(SDL_FRect{0, 0, static_cast<float>(ow), static_cast<float>(oh)}, oh, Hw::kHeight);
        }
        const int scaling = features[FeatureIndex(ToolkitFeature::Scaling)];
        float pw = 0, ph = 0;
        shapeNow(pw, ph);
        int ow = 0, oh = 0; // (the window in real pixels: a whole multiple is of those)
        SDL_GetWindowSizeInPixels(window, &ow, &oh);
        const float fit = std::min(ow / pw, oh / ph);
        const float whole = std::max(1.0f, std::floor(fit));
        const float scale = scaling == 1 ? fit : scaling >= 2 ? std::min(static_cast<float>(scaling - 1), whole) : whole;
        const float w = std::round(pw * scale), h = std::round(ph * scale);
        // (upright with the touch controls, at the top: they go under it. Not at the very top: below what the system
        // says covers the screen there (its safe area: a camera's cut-out, the status bar), and at least a little
        // down, out of a phone's rounded corners; a quarter of the window kept for the controls)
        float top = std::floor((oh - h) / 2);
        if (touch.WantsPictureAtTop(ow, oh)) {
            SDL_Rect safe{};
            const float inset = SDL_GetWindowSafeArea(window, &safe) ? safe.y * SDL_GetWindowPixelDensity(window) : 0.0f;
            top = std::floor(std::min(std::max(inset, oh * 0.06f), std::max(0.0f, oh - h - oh * 0.25f)));
        }
        return SDL_FRect{std::floor((ow - w) / 2), top, w, h};
    };
    // Following the finger (frontend/touch.h): player 1's ship where the game's hit boxes put it, turned upright as the
    // cabinet stood it (the stick's up its up); the nearest to where it was last, player 2's being there too
#ifdef __ANDROID__
    const size_t touchProfileAt = FeatureIndex("touch_profile");
    const size_t touchButtonsAt = FeatureIndex("touch_buttons");
#endif
    const size_t touchMovementAt = FeatureIndex("touch_movement");
    const size_t touchDirectAt = FeatureIndex("touch_direct");
    {
        // (a board pixel's place, or a step's, turned by `degrees` as Turn turns the picture: its middle kept if `step`)
        auto turned = [](int degrees, float x, float y, bool step, float &tx, float &ty) {
            const float w = step ? 0 : Hw::kWidth, h = step ? 0 : Hw::kHeight;
            switch (((degrees % 360) + 360) % 360) {
            case 90: tx = h - y; ty = x; break;
            case 180: tx = w - x; ty = h - y; break;
            case 270: tx = y; ty = w - x; break;
            default: tx = x; ty = y; break;
            }
        };
        port::TouchControls::Ship ship;
        ship.where = [&board, rotate, turned](float &x, float &y) {
            if (!ThisGame().hitBoxes) {
                return false;
            }
            static std::vector<HitBox> boxes;
            static float lastX = -1e9f, lastY = -1e9f;
            if (ThisGame().shipAt) {
                // (player 1's, exactly: Game::shipAt)
                float bx = 0, by = 0;
                const bool found = ThisGame().shipAt(*board, bx, by);
                if (found) {
                    turned(rotate, bx, by, false, x, y);
                }
                lastX = found ? x : -1e9f;
                lastY = found ? y : -1e9f;
                return found;
            }
            boxes.clear();
            ThisGame().hitBoxes(*board, boxes);
            bool found = false;
            float best = 0;
            for (const HitBox &b : boxes) {
                if (b.kind != HitBox::Ship) {
                    continue;
                }
                float bx = 0, by = 0;
                turned(rotate, (b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2, false, bx, by);
                const float d = std::hypot(bx - lastX, by - lastY);
                if (!found || d < best) {
                    x = bx;
                    y = by;
                    best = d;
                }
                found = true;
                if (lastX < -1e8f) {
                    break; // (none before: player 1's, the first)
                }
            }
            lastX = found ? x : -1e9f;
            lastY = found ? y : -1e9f;
            return found;
        };
        // (a step across the window: in the picture's pixels as shown, back to the board's, then turned as the cabinet)
        ship.fromWindow = [&, turned](float dx, float dy, float &x, float &y) {
            const SDL_FRect at = place();
            const int shown = turnNow();
            const bool sideways = shown % 180 != 0;
            const float pw = sideways ? Hw::kHeight : Hw::kWidth, ph = sideways ? Hw::kWidth : Hw::kHeight;
            const float ux = at.w > 0 ? dx * pw / at.w : 0, uy = at.h > 0 ? dy * ph / at.h : 0;
            turned(rotate - shown, ux, uy, true, x, y);
        };
        // (Touch movement 1:1: a place in where's pixels turned back to the board's, brought within the game's edges
        // and player 1's ship put there if `put`; the place given back turned again)
        ship.moveTo = [&board, rotate, turned](float &x, float &y, bool put) {
            if (!ThisGame().moveShip) {
                return false;
            }
            const float w = Hw::kWidth, h = Hw::kHeight;
            float bx = x, by = y;
            switch (((rotate % 360) + 360) % 360) {
            case 90: bx = y; by = h - x; break;
            case 180: bx = w - x; by = h - y; break;
            case 270: bx = w - y; by = x; break;
            default: break;
            }
            if (!ThisGame().moveShip(*board, bx, by, put)) {
                return false;
            }
            turned(rotate, bx, by, false, x, y);
            return true;
        };
        // (Auto shot: whether player 1's shots are out, where the game's boxes give them; a game none of whose boxes
        // were ever its shots: always)
        ship.firing = [&board]() {
            static std::vector<HitBox> boxes;
            static bool given = false;
            if (!ThisGame().hitBoxes) {
                return true;
            }
            boxes.clear();
            ThisGame().hitBoxes(*board, boxes);
            const bool out = std::any_of(boxes.begin(), boxes.end(), [](const HitBox &b) { return b.kind == HitBox::Shot; });
            given = given || out;
            return out || !given;
        };
#ifdef __ANDROID__
        ship.playing = [&board]() {
            const Game &game = ThisGame();
            if (game.stage) {
                return game.stage(*board) >= 0;
            }
            return !game.playing || game.playing(*board);
        };
#endif
        touch.SetShip(std::move(ship));
    }
    // The touch controls laid out for the window and the picture's place in it, and their picture handed to whichever
    // draws the window, when it changed
    auto setWindowLayer = [&](const uint32_t *pixels, int tw, int th, bool sharp, const port::LayerParts *parts = nullptr) {
        if (shading) {
            shading->SetWindowLayer(pixels, tw, th, sharp);
        } else if (useGpu) {
            hw.gpu.SetWindowLayer(pixels, tw, th, sharp, parts);
        } else if (renderer) {
            if (touchTexture) {
                SDL_DestroyTexture(touchTexture);
                touchTexture = nullptr;
            }
            if (pixels && (touchTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, tw, th))) {
                SDL_SetTextureBlendMode(touchTexture, SDL_BLENDMODE_BLEND);
                SDL_SetTextureScaleMode(touchTexture, sharp ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
                SDL_UpdateTexture(touchTexture, nullptr, pixels, tw * 4);
            }
        }
    };
    auto touchDirectOn = [&]() {
        return ThisGame().moveShip && (touchDirect || (touchDirectAt < features.size() && features[touchDirectAt] != 0));
    };
    auto touchLayer = [&]() {
        touch.Allow(touchAt >= features.size() || features[touchAt] != 1);
        bool follow = touchMovementAt >= features.size() || features[touchMovementAt] == 0;
#ifdef __ANDROID__
        const bool automatic = touchProfileAt < features.size() && features[touchProfileAt] == 1;
        touch.AutoShot(automatic);
        touch.ButtonsRight(touchButtonsAt < features.size() && features[touchButtonsAt] == 1);
        follow |= automatic;
#else
        if (touchAutoShot) {
            touch.AutoShot(true);
            follow = true;
        }
#endif
        const bool direct = touchDirectOn();
        touch.Direct(direct && touchDirectLet);
        follow |= direct;
        touch.Follow(follow);
        int ow = 0, oh = 0;
        SDL_GetWindowSizeInPixels(window, &ow, &oh);
        touch.Layout(ow, oh, place());
        int tw = 0, th = 0;
        const bool touchChanged = touch.TakePicture(touchPicture, tw, th);
        if (touchChanged) {
            touchW = tw;
            touchH = th;
        }
        // (the touch controls showing: theirs; the gadgets' otherwise, or none)
        if (!touchPicture.empty()) {
            if (touchChanged || layerIsGadgets) {
                setWindowLayer(touchPicture.data(), touchW, touchH, false);
                layerIsGadgets = false;
                gadgetsStale = true;
                gadgets.changed.Whole(); // (all of it again after the touch controls)
            }
            return;
        }
        if (touchChanged || gadgetsStale) {
            if (touchChanged) {
                gadgets.changed.Whole();
            }
            layerIsGadgets = !gadgets.pixels.empty() || !sideArt.pixels.empty();
            if (!sideArt.pixels.empty()) {
                // (the side art, and the gadgets over it where both are on: one layer, frontend/side_art.h's With)
                const uint32_t *mixed = sideArt.With(gadgets.pixels, gadgets.width, gadgets.height, gadgets.changed);
                setWindowLayer(mixed, sideArt.width, sideArt.height, true, &gadgets.changed);
            } else {
                setWindowLayer(gadgets.pixels.empty() ? nullptr : gadgets.pixels.data(), gadgets.width, gadgets.height, true, &gadgets.changed);
            }
            gadgets.changed.Handed();
            gadgetsStale = false;
        }
    };
    // The Screen or Aspect feature changed in the menu: a window (not full screen, not maximised) made the new shape,
    // as tall as it was (or as large as the display allows)
    int shapeTurn = turnNow(), shapeAspect = aspectAt < features.size() ? features[aspectAt] : 0;
    auto followShape = [&]() {
        const int turn = turnNow(), aspect = aspectAt < features.size() ? features[aspectAt] : 0;
        if (turn == shapeTurn && aspect == shapeAspect) {
            return;
        }
        shapeTurn = turn;
        shapeAspect = aspect;
        if (isFullScreen(window) || (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED)) {
            return; // (full screen: the picture placed in it anew, as large as Scaling allows)
        }
        int w = 0, h = 0, x = 0, y = 0;
        SDL_GetWindowSize(window, &w, &h);
        SDL_GetWindowPosition(window, &x, &y);
        int nw = w, nh = h;
        windowSizeFor(h, nw, nh);
        roomForPanels(nw, nh);
        if (nw != w || nh != h) {
            SDL_SetWindowSize(window, nw, nh);
            SDL_SetWindowPosition(window, x + (w - nw) / 2, y);
        }
    };
    // (--window-shot with a shader: the window as it was shown, read back)
    auto shadedShot = [&]() {
        std::vector<uint32_t> pixels;
        int w = 0, h = 0;
        if (shading->ReadBack(pixels, w, h)) {
            for (uint32_t &p : pixels) {
                p |= 0xFF000000u;
            }
            WritePng(windowShotNow.c_str(), pixels.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h));
        }
        shading->keepLast = false;
        windowShotNow.clear();
    };
    // A picture made here (the software blitter's frame, the menu) shown; with a shader, not through it (the menu)
    auto show = [&](const std::vector<uint32_t> &pixels, int w, int h) {
        touchLayer();
        const SDL_FRect to = place();
        if (shading) {
            shading->Wait();
            shading->keepLast = !windowShotNow.empty();
            shading->Show(pixels.data(), w, h, to, false, 0, false);
            if (!windowShotNow.empty()) {
                shadedShot();
            }
            return;
        }
        if (useGpu) {
            hw.PresentPicture(pixels.data(), w, h, to);
            return;
        }
        if (!texture || w != textureW || h != textureH) {
            if (texture) {
                SDL_DestroyTexture(texture);
            }
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, w, h);
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
            textureW = w;
            textureH = h;
        }
        SDL_UpdateTexture(texture, nullptr, pixels.data(), w * 4);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        if (rendererBackdrop) {
            if (backdropTextures.empty() || textureW != lastBackdropW || textureH != lastBackdropH || backdropStrength != lastBackdropStrength) {
                for (SDL_Texture *t : backdropTextures) {
                    SDL_DestroyTexture(t);
                }
                backdropTextures.clear();
                lastBackdropW = textureW;
                lastBackdropH = textureH;
                lastBackdropStrength = backdropStrength;
                // (each halving twice as blurred: frontend/backdrop.h's BackdropSmallest)
                const int least = port::BackdropSmallest(backdropStrength);
                for (int bw = textureW / 2, bh = textureH / 2; bw >= least && bh >= least * 3 / 4; bw /= 2, bh /= 2) {
                    SDL_Texture *t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, bw, bh);
                    if (!t) {
                        break;
                    }
                    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
                    backdropTextures.push_back(t);
                }
            }
            if (!backdropTextures.empty()) {
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
                SDL_Texture *from = texture;
                for (SDL_Texture *t : backdropTextures) {
                    SDL_SetRenderTarget(renderer, t);
                    SDL_RenderTexture(renderer, from, nullptr, nullptr);
                    from = t;
                }
                SDL_SetRenderTarget(renderer, nullptr);
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
                int ow = 0, oh = 0;
                SDL_GetCurrentRenderOutputSize(renderer, &ow, &oh);
                float map[4];
                port::BackdropCover(to.w, to.h, static_cast<float>(ow), static_cast<float>(oh), map);
                const SDL_FRect crop{map[2] * static_cast<float>(from->w), map[3] * static_cast<float>(from->h), map[0] * static_cast<float>(from->w),
                                     map[1] * static_cast<float>(from->h)};
                const Uint8 level = static_cast<Uint8>(port::kBackdropBright * 255.0f + 0.5f);
                SDL_SetTextureColorMod(from, level, level, level);
                SDL_RenderTexture(renderer, from, &crop, nullptr);
                SDL_SetTextureColorMod(from, 255, 255, 255);
            }
        }
        SDL_RenderTexture(renderer, texture, nullptr, &to);
        if (touchTexture) {
            SDL_RenderTexture(renderer, touchTexture, nullptr, nullptr);
        }
        if (!windowShotNow.empty()) {
            // (a hidden window's read can fail now and then: tried again at the next frames, a few times)
            static int shotTries = 0;
            SDL_Surface *got = SDL_RenderReadPixels(renderer, nullptr);
            if (!got && ++shotTries < 30) {
                fprintf(stderr, "window shot: not read (%s), again\n", SDL_GetError());
            } else if (got) {
                if (SDL_Surface *rgba = SDL_ConvertSurface(got, SDL_PIXELFORMAT_ABGR8888)) {
                    std::vector<uint32_t> out(static_cast<size_t>(rgba->w) * rgba->h);
                    for (int y = 0; y < rgba->h; y++) {
                        std::memcpy(&out[static_cast<size_t>(y) * rgba->w], static_cast<const uint8_t *>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch,
                                    static_cast<size_t>(rgba->w) * 4);
                    }
                    WritePng(windowShotNow.c_str(), out.data(), static_cast<uint32_t>(rgba->w), static_cast<uint32_t>(rgba->h));
                    SDL_DestroySurface(rgba);
                }
                SDL_DestroySurface(got);
            }
            if (got || shotTries >= 30) {
                shotTries = 0;
                windowShotNow.clear();
            }
        }
        if (sideArtOut.empty() && !preview) { // (side art's run is never seen: a hidden window's present waits for a drawable
                                              // the system gives it a few times a second, three quarters of the run on macOS)
            SDL_RenderPresent(renderer);
        }
    };
    auto readScreen = [&](uint32_t *out) { hw.ReadScreen(out); };

    // Sound: the board's channels at its own rate (SDL resamples for the device)
    SDL_AudioStream *audio = nullptr;
    uint32_t audioRate = 0;
    const bool audioLog = getenv("MARE_AUDIO_LOG") != nullptr;
    // (the Sound page's Sound filter, frontend/sound_filter.h: on what is played only, as it is handed to SDL)
    port::SoundFilter soundFilter;
    const size_t soundFilterAt = FeatureIndex("sound_filter");
    const size_t monoAt = FeatureIndex("mono_sound"); // (naomi/port/mono_sound.h)
    // The custom soundtrack (naomi/port/soundtrack.h, the NAOMI games' player): the player's files, a stream of their own
    // at their rate, opened when one first plays; the feature followed as it changes. The board says what the game asked
    // its sound driver for (Board::Music, kept with its state), so states, rewind, run-ahead and online play leave the
    // music where the game is, and the board is the same with the soundtrack on or off
    port::SoundtrackPlayer soundtrack;
    SDL_AudioStream *music = nullptr;
    SDL_AudioSpec musicSpec{SDL_AUDIO_F32, 2, 44100};
    std::vector<float> musicMade, musicHeard;
    int soundtrackValue = -1;
    bool soundtrackOn = false;
    naomicomp::TheSoundtrack().SetSongs(ThisGame().songs, ThisGame().songVariant, kArcadeBoard.rate);
    const size_t soundtrackAt = FeatureIndex("custom_soundtrack"), soundtrackVolumeAt = FeatureIndex("custom_soundtrack_volume");
    // Whether a file plays for what the game asks for now: before every frame run, the frames run ahead too (run-ahead's sound
    // is theirs: left to the shown frame's ask, a song started in the frame before was heard from the board for a frame or two)
    // A tune the game's list doesn't know (a board whose songs are named by their data) is music all the same: a playlist plays on for
    // it, named files leave it to the board, and stderr says its data once, to name it by
    auto fileNowFor = [&]() {
        naomicomp::MusicAsk ask = board->Music();
        if (ask.song >= 0 && ThisGame().musicSong) {
            const int song = ThisGame().musicSong(ask);
            if (song < 0) {
                static uint32_t said = 0;
                if (ask.data != said) {
                    said = ask.data;
                    fprintf(stderr, "music: a tune not in the game's list, data %08x (frame %llu)\n", ask.data, static_cast<unsigned long long>(board->frame));
                }
            }
            ask.song = song >= 0 ? song : soundtrack.IsPlaylist() && !ThisGame().songs.empty() ? ThisGame().songs.front().number : -1;
        }
        return std::pair{ask, naomicomp::TheSoundtrack().For(ask, board->frame)};
    };
    musicBeforeFrame = [&]() {
        if (soundtrackAt < features.size()) {
            board->SilenceMusic(soundtrackOn && fileNowFor().second.song >= 0);
        }
    };
    auto openAudio = [&]() {
        if (mute || (stopAfter && !realTime)) {
            return;
        }
        audioRate = hw.SampleRate();
        const SDL_AudioSpec spec{SDL_AUDIO_S16, Board::kSoundChannels, static_cast<int>(audioRate)};
        if (audio) {
            SDL_SetAudioStreamFormat(audio, &spec, nullptr);
        } else if ((audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr))) {
            SDL_ResumeAudioStreamDevice(audio);
            if (audioLog) {
                SDL_AudioSpec device{};
                int frames = 0;
                SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(audio), &device, &frames);
                fprintf(stderr, "audio: device %d Hz, %d frames a buffer (%.1f ms), %s; the game's sound %u Hz\n", device.freq, frames,
                        device.freq ? frames * 1000.0 / device.freq : 0.0, SDL_GetCurrentAudioDriver(), audioRate);
                SDL_SetAudioStreamGain(audio, 0.0f); // (measured, not heard)
            }
        }
    };
    // What waits to be played when a frame's sound is handed over (in the device's seconds), and the trim to the
    // stream's rate that keeps it at kAudioWaiting: docs/LAG.md's Sound
    struct AudioLog {
        double least = 1, most = 0, sum = 0;
        int frames = 0, dropped = 0, empty = 0;
    } audioSeen;
    int audioSteady = 0; // (frames in a row whose sound was handed over: an empty queue after many is a gap heard)
    // More waiting, after a gap heard: a machine whose frames are sometimes later than the 10 ms covers (run-ahead's
    // frames run again on a change of the controls, in the heaviest games, SaiDaiOuJou's bosses) gets 5 ms more a gap,
    // up to 30 ms more, and gives it back 5 ms at a time after a minute with no gap: docs/LAG.md's Sound
    double audioMore = 0;
    int audioClean = 0;
    // (when what waited after the last frame's sound was handed over runs out: a frame's sound coming later is a gap
    // heard. Told by the time, not by the stream's count, which never reaches 0: SDL keeps a few samples back for its
    // converter)
    uint64_t audioDryAt = 0;
    // MARE_LATE_EVERY=N (a check's): every Nth frame held up 25 ms before its sound is handed over, as a frame run
    // again for run-ahead on a slow machine is
    const int lateEvery = getenv("MARE_LATE_EVERY") ? atoi(getenv("MARE_LATE_EVERY")) : 0;
    openAudio();

    // ---- The training tools: the practice point and rewind (the board's own way of keeping a moment) ----
    hw.MakeTools();
    auto &point = hw.point;
    auto &timeline = hw.timeline;
    constexpr uint32_t kMomentFrames = 6; // (a moment of the timeline every tenth of a second)
    uint32_t toolsBefore = 0, rewindHeld = 0, rewoundMoments = 0;
    uint64_t rewindFrom = 0; // (the board's frame when Rewind was pressed)
    // The controls of each frame since the practice point was last set or gone back to, and of the attempt before
    // (replayed from the point: the controls are the player's again where it ends)
    using FrameControls = port::ReplayFrame;
    std::vector<FrameControls> attempt, replay;
    size_t replayAt = 0;
    bool replaying = false;
    // A replay file (the Capture tab's Replays page): the board as it was when recording began, the features that
    // change the game as they were, and the controls the game was given each frame after, so that it plays again
    // exactly. Each frame's controls are kept by the board's frame (from `start`), so rewind and the practice point
    // take the replay back with the game: recording keeps only what led to where the game is, and playing goes on
    // from wherever the game was taken back to
    using port::kReplayParts, port::kReplayBlock; // (ReplayRun's check: parts of RAM, frames a block)
    struct ReplayRun {
        bool recording = false, playing = false;
        bool lost = false;           // (the board given another state or made anew: the run ends)
        uint64_t start = 0;          // (the board's frame when recording began)
        std::vector<uint8_t> state;  // (the board then)
        std::vector<int> features;   // (the features then)
        std::vector<FrameControls> frames;
        uint64_t endHash = 0;        // (the board's state hash after the last frame: 0, not known)
        std::vector<int> own;        // (played, or taken over: the player's own values of the features the replay set)
        std::vector<uint8_t> home;   // (playing: the player's board, put back when the replay ends; none once taken over)
        std::vector<uint8_t> table;  // (the score table kept when recording began: the one the game is given, as then)
        std::vector<uint8_t> ownTable; // (playing: the player's, kept again when it ends)
        std::string path;
        // (the check as it goes: each frame a part of the board's RAM hashed, kReplayParts frames going over all of it;
        // each kReplayBlock frames' hashes made one, kept in the file and compared as it plays)
        std::vector<uint64_t> parts;  // (by frame from the start, as `frames`)
        std::vector<uint64_t> blocks; // (playing: the recording's)
        bool differs = false;         // (playing: a block not as recorded, said once)
        std::vector<uint32_t> rounds; // (playing: where its rounds begin, as far as the file says)
        std::vector<FrameControls> taken; // (playing, a side taken over: the frames since, for Record replay to go on from)
        uint32_t takenAt = 0;
    } replayRun;
    port::ReplayViewer viewer;         // (while one plays: the bar and its controls)
    port::ReplayControls viewerControls;
    uint32_t viewerHeld[3] = {};       // (the controls the game is given for the frame of it run last)
    bool viewerLate = false;
    int viewerJumping = 0;
    std::vector<uint8_t> playState;  // (a play's start as it is copied: its room used again)
    port::PlayKeeper plays;          // (Save all replays: every play kept by itself)
    int replayWanted = 0;            // (1: recording begun or ended, 2: played, 3: recorded from power-on; at the next frame the game runs)
    std::string replayWantedPath;
    uint32_t unseenFrames = 0;
    port::GameSpeed gameSpeed; // (the Speed readout's and graph's: naomi/port/game_speed.h)
    gameSpeed.SetRate(atoi(GameConfigValue("picture_rate").c_str())); // (game.cfg: measured in play)
    FrameControls unseenControls{};
    port::Hud hud;
    {
        const std::string named = config.count("buttons") ? config["buttons"] : "";
        const int buttons = static_cast<int>(std::count(named.begin(), named.end(), '|')) + 1;
        hud.SetButtons(buttons);
        port::Gadgets::s_buttons = buttons;
    }
    const size_t hitBoxesAt = FeatureIndex("hit_boxes");
    // (the Overlay opacity, as the menu has it now: the hud's and the gadgets')
    auto overlayOpacity = [&]() -> const port::OverlayOpacity & {
        const size_t at = FeatureIndex("overlay_opacity");
        return port::OverlayOpacityOf(at < features.size() ? features[at] : 0);
    };
    // (the Overlay font, frontend/overlay_font.h: Retro, the first choice, or Modern)
    // (the Overlay text: Medium, Large, Extra large, Small, by the choice's number; frontend/hud.h's TextSize)
    auto overlayTextSize = [&]() {
        const size_t at = FeatureIndex("overlay_text");
        return at < features.size() ? features[at] : 0;
    };
    auto overlayRetro = [&]() {
        const size_t at = FeatureIndex("overlay_font");
        return at >= features.size() || features[at] == 0;
    };

    std::string note;
    int noteFrames = 0;
    std::string replayCorner; // (a replay's or recording's time this frame, in the top left corner: Replay time's or Recording time's Corner)
    auto say = [&](const std::string &words) {
        note = recomp::i18n::Tr(words); // (in the player's language, where its table has it)
        noteFrames = 90;
    };
    if (notBackedUp) {
        mare::backup::AddWords();
        say("SETTINGS AND SAVES NOT BACKED UP: SEE THE LAUNCHER");
        noteFrames = 600;
    }
    int rendererNoted = rendererAtStart; // (the Renderer setting as last seen: a change in the menu is said once)
    const bool toolTimes = getenv("MARE_TOOL_TIMES") != nullptr;
    auto timed = [&](const char *what, auto &&fn) {
        const auto t0 = std::chrono::steady_clock::now();
        fn();
        if (toolTimes) {
            fprintf(stderr, "tools: frame %llu: %s: %.2f ms (%zu moments, %.1f MB)\n", static_cast<unsigned long long>(frameCount), what,
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), timeline.Moments(),
                    timeline.Bytes() / 1048576.0);
        }
    };

    // ---- Run-ahead's frames kept (run-ahead 1 or 2, offline): the frames ahead are run as the game's own would be
    // (the sound chips running, the controls as held when they are run, their sound kept aside), each kept before it
    // is run (hw.NetKeep, in places 0 and 1 by turns), and the board left at the last. At the next frame, if the
    // controls are as the first of them was given and nothing else has a claim on the board, that frame is the game's
    // next and is taken as it is, with its sound; then only one frame more is run for the picture ahead: one frame run
    // for each shown, where run-ahead's frames were all run again each time. Otherwise the board is put back to the
    // game's own frame and run on as ever. The frames, the picture and the sound are the same either way
    // (MARE_NO_AHEAD_KEEP=1: never kept). Online play has its own rollback, and run-ahead is off there
    struct AheadKept {
        struct Frame {
            int place;          // (the board as it was before this frame: hw.NetKeep's place)
            uint32_t held[3];   // (the controls it was given, as held)
            bool late;          // (it had no new picture: the speed readout's)
            uint64_t after = 0, part = 0; // (the board's frame after it, and its part of RAM's hash: a play kept)
            uint64_t frame = 0, hash = 0; // (the board's frame and state hash after it: --state-log's)
            std::vector<int16_t> sound;
        };
        std::deque<Frame> frames; // (the frames run ahead of the game's own, oldest first; the board after the last)
        bool taken = false;       // (the first was taken as the game's next frame: the frame part runs none)
        Frame took;               // (... that one)
        uint64_t kept = 0, again = 0;
    } aheadKept;
    // (the frames ahead let go, the board being made anew or given another state: nothing put back)
    auto aheadForget = [&]() {
        for (const AheadKept::Frame &f : aheadKept.frames) {
            hw.NetDrop(f.place);
        }
        aheadKept.frames.clear();
        aheadKept.taken = false;
    };
    // ---- Save states ----
    auto statePath = [&](int slot) { return (savesFolder.empty() ? std::string(".") : savesFolder) + "/state" + std::to_string(slot) + ".bin"; };
    const std::string stateHeader = Hw::kStateHeader + gameId;
    auto replayPath = [&](int slot) { return (savesFolder.empty() ? std::string(".") : savesFolder) + "/replay" + std::to_string(slot) + ".bin"; };
    // (Record replay or its end (1), or Play replay (2), with the Replay slot's file: the menu's rows, F8 and Shift+F8)
    auto replayAsk = [&](int wanted) {
        replayWanted = wanted;
        const size_t slotAt = FeatureIndex("replay_slot"); // (the Replays page's own: 0 is the first)
        replayWantedPath = replayPath(1 + (slotAt < features.size() ? features[slotAt] : 0));
    };
    // A replay file: this header, when it was written, its frames and its body's size, then the body (the kept
    // features, the board's state, the frames, the end's hash, the check's blocks: kReplayBlock) compressed; the first part alone says what is in a slot
    const std::string replayHeader = port::kReplayMagic + stateHeader; // (a board state's layout of another build: not this one's)
    plays.header = replayHeader;
    plays.fights = ThisGame().fighting != nullptr;
    plays.folder = savesFolder.empty() ? std::string() : savesFolder + "/replays/";
    struct ReplayInfo {
        bool ours = false; // (this game's and build's)
        int64_t when = 0;  // (time_t)
        uint64_t frames = 0, bodySize = 0;
    };
    auto replayInfoOf = [&](Archive &ar) {
        ReplayInfo info;
        uint64_t length = 0;
        ar.Pod(length);
        std::string header(length < 256 ? length : 0, ' ');
        ar.Bytes(header.data(), header.size());
        ar.Pod(info.when);
        ar.Pod(info.frames);
        ar.Pod(info.bodySize);
        info.ours = ar.Ok() && port::TodaysHeader(header) == replayHeader;
        return info;
    };
    // (the Replay slot's choices: what each slot holds, read again each time the menu opens)
    auto replaySlotLabel = [&](int slot) {
        std::vector<uint8_t> head(1024);
        FILE *f = OpenFile(replayPath(slot), "rb");
        if (!f) {
            return recomp::i18n::TrFormat("{}  (empty)", {std::to_string(slot)});
        }
        head.resize(fread(head.data(), 1, head.size(), f));
        fclose(f);
        Archive ar(head, false);
        ReplayInfo info = replayInfoOf(ar);
        if (!info.ours) {
            // (0.9.0-beta.1's, format 2, still played: its length read past its state, its time the file's own)
            port::ReplayFileHead old;
            if (!port::ReadReplayFileHead(replayPath(slot), old) || old.version != 2 || old.stateHeader != stateHeader) {
                return recomp::i18n::TrFormat("{}  (another version)", {std::to_string(slot)});
            }
            info.frames = old.frames;
            std::error_code error;
            const auto written = std::filesystem::last_write_time(std::filesystem::path(std::u8string(
                                     reinterpret_cast<const char8_t *>(replayPath(slot).data()), replayPath(slot).size())),
                                                                  error);
            info.when = error ? 0
                              : static_cast<int64_t>(std::time(nullptr)) -
                                    std::chrono::duration_cast<std::chrono::seconds>(std::filesystem::file_time_type::clock::now() - written).count();
        }
        const int seconds = static_cast<int>(info.frames * std::chrono::duration<double>(Hw::kFrameTime).count());
        char words[64];
        const std::time_t when = static_cast<std::time_t>(info.when);
        char stamp[24] = "";
        if (const std::tm *local = std::localtime(&when)) {
            std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", local);
        }
        snprintf(words, sizeof words, "%d  %d:%02d  %s", slot, seconds / 60, seconds % 60, stamp);
        return std::string(words);
    };
    // (the board copied here; compressed and written by the saver's thread, so the game does not stand still for it:
    // frontend/state_saver.h. One that could not be written is said when it is known: stateResults)
    port::StateSaver stateSaver;
    size_t stateSize = 0; // (the last one's: its room made at once)
    auto saveState = [&](int slot) {
        std::vector<uint8_t> data;
        data.reserve(stateSize + stateSize / 16);
        Archive ar(data, true);
        uint64_t length = stateHeader.size();
        ar.Pod(length);
        std::string header = stateHeader;
        ar.Bytes(header.data(), header.size());
        hw.BeforeSave();
        board->Serialize(ar);
        stateSize = data.size();
        stateScores[slot] = gadgets.Scores();
        // (beside it, what the menu says of the slot: the stage and score, and the picture as the player sees it)
        std::string where;
        const Game &game = ThisGame();
        if (const int stage = game.stage ? game.stage(*board) : -1; stage >= 0) {
            where = static_cast<size_t>(stage) < game.stageNames.size() ? "Stage " + game.stageNames[static_cast<size_t>(stage)]
                                                                        : "Stage " + std::to_string(stage + 1);
        }
        if (const long long score = game.score ? game.score(*board) : -1; score >= 0) {
            std::string digits = std::to_string(score);
            for (int at = static_cast<int>(digits.size()) - 3; at > 0; at -= 3) {
                digits.insert(static_cast<size_t>(at), ",");
            }
            where += (where.empty() ? "Score " : ", score ") + digits;
        }
        std::vector<uint32_t> screen(static_cast<size_t>(Hw::kWidth) * Hw::kHeight), turned;
        readScreen(screen.data());
        int w = 0, h = 0;
        canvasSize(w, h);
        TurnTo(screen.data(), turnNow(), w, h, turned);
        port::StateSaver::Job job;
        job.slot = slot;
        job.path = statePath(slot);
        job.state = std::make_shared<const std::vector<uint8_t>>(std::move(data));
        job.where = std::move(where);
        job.screen = std::move(turned);
        job.width = w;
        job.height = h;
        stateSaver.Save(std::move(job));
    };
    auto loadState = [&](int slot) {
        aheadForget(); // (frames run ahead are not the state's)
        plays.Jumped();
        std::vector<uint8_t> data;
        if (const port::StateSaver::Bytes waiting = stateSaver.Waiting(statePath(slot))) {
            data = *waiting; // (saved a moment ago, its file not written yet)
        } else if (!ReadWholeFile(statePath(slot), data)) {
            return false; // (none in the slot: the player is told so)
        } else if (!UnpackState(data)) {
            port::LogLine(stderr, "state: slot %d's file does not unpack\n", slot);
            return false;
        }
        Archive ar(data, false);
        uint64_t length = 0;
        ar.Pod(length);
        std::string header(length < 256 ? length : 0, ' ');
        ar.Bytes(header.data(), header.size());
        if (!ar.Ok() || port::TodaysHeader(header) != stateHeader) {
            port::LogLine(stderr, "state: slot %d is %s\n", slot, ar.Ok() ? "another version's (its header)" : "cut short before its header ends");
            return false;
        }
        // (kept as it is first, so a state that does not read leaves the game as it was)
        saveScores();
        std::vector<uint8_t> before;
        Archive keep(before, true);
        hw.BeforeSave();
        board->Serialize(keep);
        board->Serialize(ar);
        if (!ar.Ok()) {
            Archive back(before, false);
            board->Serialize(back);
            port::LogLine(stderr, "state: slot %d's board does not read (another version's, or cut short): the game left as it was\n", slot);
            return false;
        }
        if (scores.Any()) {
            scores.PutOver(hw.ScoreRam(scoreBase), scoreBase);
        }
        hw.AfterLoad();
        if (music) {
            SDL_ClearAudioStream(music); // (the custom soundtrack takes up where the state is, not after what was queued)
        }
        hw.ToolsLost();
        if (const auto kept = stateScores.find(slot); kept != stateScores.end()) {
            gadgets.PutScores(kept->second, true);
        } else {
            gadgets.ScoresLost();
        }
        replayRun.lost = true;
        return true;
    };

    // ---- Attract mode (the Alternative modes' Attract mode page, as cps2recomp's): the board started again and left to
    // run its own show, over and over, as a cabinet nobody is playing: no coin in (free play off), the game given no
    // controls, and the game's own features that change play (its Game, Mods and Training mode pages': free play, a start at
    // another stage, the cheats) off for it. Start or a coin ends it (the coin goes in), and those features are the
    // player's again. Nothing else is touched: the show is the board's, frame for frame. Not in an online match.
    bool attract = false;
    std::vector<int> attractOwn; // (the player's own values of the features attract mode turns off, given back at its end)
    auto attractOff = [&](size_t i) {
        return i < ThisGame().features.size() && (AllFeatures()[i].category == "Game" || AllFeatures()[i].category == kModsPage || AllFeatures()[i].category == kTrainingPage);
    };
    auto beginAttract = [&]() {
        attractOwn = features;
        for (size_t i = 0; i < features.size(); i++) {
            features[i] = attractOff(i) ? 0 : features[i];
        }
        attract = true;
    };
    auto endAttract = [&]() {
        if (!attract) {
            return;
        }
        for (size_t i = 0; i < features.size() && i < attractOwn.size(); i++) {
            features[i] = attractOff(i) ? attractOwn[i] : features[i];
        }
        attract = false;
    };

    // ---- The in-game menu (recomp-common/menu.h) ----
    recomp::Menu menu;
    menu.SetFont(port::TheMenuLetters());
    int speed = recomp::layout::kFull; // (recomp::layout::kSpeeds' place: 1/8 to 8x)
    bool muted = mute;
    // (the Online page's Host a match, as cps2recomp's: the row that hosts, and while hosting the one that stops; the
    // menu made again with the other when that changes)
    recomp::MenuConfig menuConfig;
    // Hotkeys (recomp-common/hotkey.h; settings.ini's [menu] hotkeys): a key or button the player gave an option in the menu
    // (H or Y on its row), which steps it while playing; each menu feature's id for them (the Shader's Your own row too)
    // (off for now, as in cps2recomp: the code stays, and what a player gave an option before is not acted on)
    constexpr bool kHotkeys = false;
    recomp::Hotkeys hotkeys;
    std::vector<std::string> hotkeyIds;
    bool menuConfigured = false; // (menu has had menuConfig: a hotkey can step an option before the menu was ever opened)
    if (!settingsPath.empty()) {
        recomp::Ini ini(settingsPath);
        ini.load();
        hotkeys.Load(ini.get("menu", "hotkeys"));
    }
    const recomp::MenuCommand hostRow{"Online", "Host a match",
                                      "Lets others join while you play on: give them the code at the bottom of the picture. This row again stops "
                                      "hosting."};
    const recomp::MenuCommand stopRow{"Online", "Stop hosting",
                                      "Others can no longer join: the match's code stops working. Your game goes on as it is."};
    // (and the Training mode page's Begin at the stage, the second command, where the game has it)
    const recomp::MenuCommand beginRow{kTrainingPage, "Begin at the stage",
                                       "A new game now, at the stage chosen below, from wherever the game is."};
    // (Attract mode's Start: after the game's own commands. Frame advance is never a menu row: P and O)
    const recomp::MenuCommand attractRow{kAttractPage, "Start", "Starts attract mode: the game's own show, over and over. Start (or a coin) ends it."};
    // (the Replays page's: ReplayRun)
    const recomp::MenuCommand replayRecordRow{kReplaysPage, "Record",
                                              "Records your play into the Recording slot below until this row again. F8 too."};
    const recomp::MenuCommand replayPlayRow{kReplaysPage, "Play recording",
                                            "Plays the recording in the Recording slot below. Left, right: 10 s back or on. Start: play on from there."};
    const recomp::MenuCommand replayPowerOnRow{kReplaysPage, "Record from power-on",
                                               "Starts the game again and records it from its first frame into the Recording slot "
                                               "below: a small file, for a whole run. Record ends it."};
    const recomp::MenuCommand replayKeepRow{kReplaysPage, "Keep the recording",
                                            "Copies the Recording slot's recording into the recordings folder, named for the game and "
                                            "when it was recorded, so the slot can be used again."};
    const recomp::MenuCommand replayFolderRow{kReplaysPage, "Show recordings folder",
                                              "Opens the folder kept recordings are in. Copy one to replayN.bin in the saves folder to "
                                              "play it from slot N."};
    // (the Scene export page's: frontend/scene.h)
    const recomp::MenuCommand sceneRow{kScenePage, "Save scene",
                                       "Saves the picture and its layers to exports/scenes, to view in 3D with the launcher's Open diorama. "
                                       "Also Shift+F12."};
    const recomp::MenuCommand clipRow{kScenePage, "Record clip",
                                      "Saves the same for every frame, for as long as Clip length says. This row again, or Ctrl+F12, stops "
                                      "sooner."};
    const recomp::MenuCommand folderRow{kScenePage, "Show scenes folder",
                                        "Opens exports/scenes beside your saves, where Save scene and Record clip write, in your file "
                                        "manager."};
    // (the Side art page's: its folder, where the player's own left.png, right.png and split.png go; frontend/side_art.h)
    const recomp::MenuCommand sideArtFolderRow{kSideArtPage, "Show side art folder",
                                               "Opens side-art beside your saves. Your own left.png, right.png or split.png there shows at once."};
    // (the Capture tab's, after the scene's, where the game has side art and the system can run this program again: frontend/side_art.h)
    const recomp::MenuCommand exportRow{kScenePage, "Export pictures",
                                        "Saves the game's pictures as PNG files to exports/pictures beside your saves. The first time takes "
                                        "about a minute."};
    const recomp::MenuCommand picturesFolderRow{kScenePage, "Show pictures folder",
                                                "Opens exports/pictures beside your saves, where Export pictures writes, in your file "
                                                "manager."};
    // (on a page of its own: a page's commands come first, under the cursor. frontend/stage_bests.h)
    static constexpr const char *kBestsPage = "Best scores";
    const recomp::MenuCommand bestsRow{kBestsPage, "Clear my best scores",
                                       "Forgets this game's bests, which Score by stage shows: each stage's and the best total. Choose it "
                                       "twice."};
    // (the Arcade monitor page's: recomp-common's crt_picture.h, where Switchres made the mode; not on a phone)
    const recomp::MenuCommand crtRow{"Arcade monitor", "CRT picture",
                                     "Sets the picture's size and place on the CRT with a test grid: the d-pad or arrows move it, the "
                                     "shoulders or Q and E change its width. Kept for every game; only with CRT output on Windows."};
    // (Set up buttons: recomp-common's button_panel.h, drawn over the menu, which stays open; the panel's buttons in one row,
    // as many as the game has, by the game's own names for them)
    const recomp::MenuCommand buttonSetupRow{"Controls", "Set up buttons",
                                             "Set your buttons by where they are: press the one you want as each lights up, then try them. Start "
                                             "keeps them."};
#ifdef __ANDROID__
    const bool hasPictures = false; // (no running this program again on a phone)
#else
    const bool hasPictures = !sideArtPlan.moments.empty();
#endif
    bool hostWanted = false, attractWanted = false;
    int firstGameCommand = 0, attractCommand = -1, replayCommand = -1, sceneCommand = -1, picturesCommand = -1, crtCommand = -1;
    bool crtPictureAsked = false; // (the Arcade monitor page's CRT picture, opened at the loop's next turn)
    int buttonSetupCommand = -1, bestsCommand = -1;
    uint64_t clearBestsAsked = 0; // (when Clear my best scores was chosen: chosen again soon after, it does)
    bool buttonSetupAsked = false; // (the Controls page's Set up buttons, opened at the loop's next turn)
    // The Controls tab's rows: each player's key and gamepad button for each action, the training tools' too
    // (control_rows.h); made after the bindings, below, and added after Set up buttons each time the commands are made
    std::function<void()> addBindRows;
    size_t bindBase = SIZE_MAX;   // (the first of them among the commands; SIZE_MAX: none)
    bool bindListening = false;   // (a row waits for its key or button)
    bool answerHeld = false;      // (what was pressed for it is not also the menu's: until let go)
    int bindPlayer = 0, bindAction = 0;
    // (a training tool's row, Rewind's say, with the tool on and no button for it: "No button set", MenuConfig::note)
    std::function<std::string(size_t at)> toolNote;
    const bool onePlayer = GameConfigValue("players") == "1"; // (nobody to play with: no online play)
    int hostCommand = -1, beginCommand = -1;
    // (the Saved replays page's: a row for each play kept, as they are now, and while one plays the row that ends it; made
    // anew each time the menu opens, after every other command)
    size_t savedRowsAt = 0;
    std::vector<std::string> savedReplays; // ("": a row that does nothing)
    bool stopReplayWanted = false;
    auto savedReplayRows = [&]() {
        menuConfig.commands.resize(savedRowsAt);
        savedReplays.clear();
        const std::vector<port::PlayKeeper::Entry> all = port::PlayKeeper::List(plays.folder);
        uint64_t bytes = 0;
        for (const port::PlayKeeper::Entry &one : all) {
            bytes += one.bytes;
            port::ReplayFileHead head;
            if (!port::ReadReplayFileHead(one.path, head)) {
                continue;
            }
            const int seconds = static_cast<int>(static_cast<double>(head.frames) * std::chrono::duration<double>(Hw::kFrameTime).count());
            const std::time_t when = static_cast<std::time_t>(head.when);
            char stamp[24] = "", length[16];
            if (const std::tm *local = std::localtime(&when)) {
                std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", local);
            }
            snprintf(length, sizeof length, "%d:%02d", seconds / 60, seconds % 60);
            const bool ours = head.stateHeader == stateHeader;
            menuConfig.commands.push_back({kSavedReplaysPage, std::string(stamp) + "  " + length + (one.online ? std::string("  ") + recomp::i18n::Tr("Online") : std::string()),
                                           ours ? "Watch it. Your own game waits."
                                                : "Saved by another version, which alone can play it."});
            savedReplays.push_back(ours ? one.path : std::string());
        }
        if (all.empty()) {
            menuConfig.commands.push_back({kSavedReplaysPage, "None yet", "With Save all recordings on, each play is here when it is over."});
            savedReplays.push_back("");
        }
        if (replayRun.playing) {
            menuConfig.commands.push_back({kReplaysPage, "Stop playing", "Back to your own game, as it was."});
        }
        for (recomp::MenuPage &page : menuConfig.pages) {
            if (page.name == kSavedReplaysPage) {
                page.description = recomp::i18n::TrFormat("{} saved, {} MB. The latest {} are kept, up to 300 MB.",
                                                          {std::to_string(all.size()), std::to_string((bytes + 500000) / 1000000), std::to_string(port::PlayKeeper::kMost)});
            }
        }
    };
    bool commandsHosting = false; // (what setHostRow was last told)
    auto setHostRow = [&](bool hosting) {
        commandsHosting = hosting;
        menuConfig.commands.clear();
        hostCommand = beginCommand = -1;
        if (!onePlayer) {
            hostCommand = 0;
            menuConfig.commands.push_back(hosting ? stopRow : hostRow);
        }
        if (ThisGame().beginNow) {
            beginCommand = static_cast<int>(menuConfig.commands.size());
            menuConfig.commands.push_back(beginRow);
        }
        // (then the game's own: an alternative mode begun from its page)
        firstGameCommand = static_cast<int>(menuConfig.commands.size());
        menuConfig.commands.insert(menuConfig.commands.end(), ThisGame().commands.begin(), ThisGame().commands.end());
        attractCommand = static_cast<int>(menuConfig.commands.size());
        menuConfig.commands.push_back(attractRow);
        replayCommand = static_cast<int>(menuConfig.commands.size());
        menuConfig.commands.push_back(replayRecordRow);
        menuConfig.commands.push_back(replayPlayRow);
        menuConfig.commands.push_back(replayPowerOnRow);
        menuConfig.commands.push_back(replayKeepRow);
#ifndef __ANDROID__
        menuConfig.commands.push_back(replayFolderRow); // (a phone has no file manager to show it in)
#endif
        sceneCommand = static_cast<int>(menuConfig.commands.size());
        menuConfig.commands.push_back(sceneRow);
        menuConfig.commands.push_back(clipRow);
#ifndef __ANDROID__
        menuConfig.commands.push_back(folderRow); // (a phone has no file manager to show it in)
#endif
        if (hasPictures) {
            picturesCommand = static_cast<int>(menuConfig.commands.size());
            menuConfig.commands.push_back(exportRow);
            menuConfig.commands.push_back(picturesFolderRow);
        }
#ifndef __ANDROID__
        crtCommand = static_cast<int>(menuConfig.commands.size());
        menuConfig.commands.push_back(crtRow);
        menuConfig.commands.push_back(sideArtFolderRow); // (a phone has no file manager to show it in, nor side art)
#endif
        buttonSetupCommand = static_cast<int>(menuConfig.commands.size());
        menuConfig.commands.push_back(buttonSetupRow);
        bindBase = SIZE_MAX;
        if (addBindRows) {
            addBindRows();
        }
        bestsCommand = -1;
        if (ThisGame().score && ThisGame().stage) {
            bestsCommand = static_cast<int>(menuConfig.commands.size());
            menuConfig.commands.push_back(bestsRow);
        }
        savedRowsAt = menuConfig.commands.size();
        savedReplayRows();
        menu.Configure(menuConfig);
    };
    // The Display page's Your own preset, under the Shader (recomp-common/own_shaders.h): the presets in the shaders
    // folder every game shares and this game's own, found again each time the menu opens (ownMenuRow), so one put
    // there while the game runs is in the list; chosen by name ([shader] own), which chooses Your own too. The menu's
    // features are the game's with this one after the Shader: menuFeature turns the menu's place into the game's
    // The menu keeps what a player changes while playing (the user's playtest, 2026-11-29), most often changed first
    // (menuRank); what is set once is the launcher's (--list-features marks those, frontend/main.cpp's kInLauncher; the
    // board's own settings are the card on a game's page, the autofire the Controllers page's, the match's readouts
    // the Online page's). rowFeature turns a menu row into the game's feature (kOwnRow: the Shader's Your own)
    constexpr size_t kOwnRow = SIZE_MAX;
    const std::vector<size_t> rowFeature = [&] {
        std::vector<size_t> kept;
        for (size_t i = 0; i < AllFeatures().size(); i++) {
            // (Rotate screen: a vertical game's alone)
            if (InGameMenu(AllFeatures()[i]) && (rotate % 180 != 0 || AllFeatures()[i].name != std::string("screen"))) {
                kept.push_back(i);
            }
        }
        std::stable_sort(kept.begin(), kept.end(),
                         [](size_t a, size_t b) { return MenuRank(AllFeatures()[a].name) < MenuRank(AllFeatures()[b].name); });
        const auto at = std::find(kept.begin(), kept.end(), shaderAt);
        if (at != kept.end()) {
            kept.insert(at + 1, kOwnRow);
        }
        return kept;
    }();
    const size_t ownAt = static_cast<size_t>(std::find(rowFeature.begin(), rowFeature.end(), kOwnRow) - rowFeature.begin());
    recomp::shaders::Choices ownChoices;
    auto menuFeature = [&rowFeature](size_t at) { return at < rowFeature.size() && rowFeature[at] != kOwnRow ? rowFeature[at] : AllFeatures().size(); };
    auto ownMenuRow = [&]() {
        const OwnShaderFolders folders = OwnShaderFoldersOf(settingsPath);
        ownChoices = recomp::shaders::MakeChoices(recomp::shaders::Find(folders.game, folders.shared), ownShader);
        menuConfig.features[ownAt].choices = ownChoices.labels;
        menuConfig.features[ownAt].description = recomp::shaders::MenuDescription(folders.shared, folders.game);
    };
    // The Shader settings page's rows, after the game's features (at shaderRowAt and on): the preset drawing now's
    // parameters, made again when it changes (before the menu is configured: never while it is calling the host)
    const size_t shaderRowAt = rowFeature.size();
    std::vector<recomp::shaders::Row> shaderRows;
    auto shaderSettingsRows = [&]() {
        menuConfig.features.resize(std::min(menuConfig.features.size(), shaderRowAt));
        shaderRows = recomp::shaders::RowsOf(shading ? shading->Parameters() : std::vector<recomp::shaders::Parameter>());
        shaderRows.resize(std::min(shaderRows.size(), shaderValues.size()));
        if (menuConfig.features.size() == shaderRowAt) {
            for (const recomp::shaders::Row &row : shaderRows) {
                menuConfig.features.push_back({recomp::shaders::kParametersPage, row.title, row.description, row.steps.labels});
            }
        }
        shaderRowsStale = false;
    };
    // (the Replay slot's row: what each slot holds now)
    auto replaySlotRow = [&]() {
        for (size_t at = 0; at < menuConfig.features.size(); at++) {
            if (menuFeature(at) == FeatureIndex("replay_slot")) {
                for (size_t c = 0; c < menuConfig.features[at].choices.size(); c++) {
                    menuConfig.features[at].choices[c] = replaySlotLabel(static_cast<int>(c) + 1);
                }
            }
        }
    };
    // (online: whether a feature is fixed for the match, as both sides have it: the Game page's, the host's, and the ones
    // turned off for it. Set where `net` is: changed in the menu mid-match, the two games would come apart)
    std::function<bool(size_t)> fixedForMatch = [](size_t) { return false; };
    {
        recomp::MenuConfig &mc = menuConfig;
        // (MARE's logo at the command row's left, drawn from its shape, as the NAOMI games have it)
        constexpr int kMenuLogoSide = 144;
        mc.icon.width = mc.icon.height = kMenuLogoSide;
        mc.icon.pixels = mare::LogoPicture(kMenuLogoSide);
        for (const size_t i : rowFeature) {
            if (i == kOwnRow) {
                mc.features.push_back(recomp::MenuFeature{port::kShadersPageName, recomp::shaders::kTitle, "", {}});
            } else {
                const recomp::FeatureInfo &f = AllFeatures()[i];
                mc.features.push_back({port::MenuPlace(f.name, f.category), f.title, f.description, f.choices});
            }
        }
        ownMenuRow();
        // (in attract mode, the features it turns off are shown and set as the player's, for after it)
        auto setFeature = [&](size_t i, int v) {
            if (fixedForMatch(i)) {
                say("NOT IN AN ONLINE MATCH");
                return;
            }
            (attract && attractOff(i) ? attractOwn[i] : features[i]) = v;
            if (!settingsPath.empty()) {
                recomp::Ini ini(settingsPath);
                ini.load();
                recomp::SetFeature(ini, AllFeatures(), i, v);
                ini.save();
            }
        };
        mc.value = [&](size_t at) {
            if (at == ownAt) {
                return ownChoices.IndexOf(ownShader);
            }
            if (at >= shaderRowAt) {
                const size_t k = at - shaderRowAt;
                return k < shaderRows.size() && k < shaderValues.size() ? shaderRows[k].steps.IndexOf(shaderValues[k]) : 0;
            }
            const size_t i = menuFeature(at);
            return attract && attractOff(i) ? attractOwn[i] : features[i];
        };
        mc.setValue = [&, setFeature](size_t at, int v) {
            if (at >= shaderRowAt) {
                // (a Shader settings row: the chain's value at once, and kept for this preset)
                const size_t k = at - shaderRowAt;
                if (!shading || shaderRowsStale || k >= shaderRows.size() || k >= shaderValues.size() || k >= shading->Parameters().size()) {
                    return;
                }
                const recomp::shaders::Parameter &parameter = shading->Parameters()[k];
                shaderValues[k] = shaderRows[k].steps.ValueAt(v);
                shading->SetParameter(parameter.name, shaderValues[k]);
                recomp::shaders::KeepValue(settingsPath, shaderKey(), parameter, shaderValues[k]);
                return;
            }
            if (at == ownAt) {
                ownShader = ownChoices.NameAt(v);
                if (!settingsPath.empty()) {
                    recomp::Ini ini(settingsPath);
                    ini.load();
                    recomp::shaders::Choose(ini, ownShader);
                    ini.save();
                }
                if (features[shaderAt] != kYourOwnShader) {
                    setFeature(shaderAt, kYourOwnShader);
                }
            } else {
                setFeature(menuFeature(at), v);
                if (toolNote) {
                    // (a tool turned on with no button for it: said, and where to set one)
                    if (const std::string note = toolNote(at); !note.empty()) {
                        menu.Note(std::string(recomp::i18n::Tr(note.c_str())) + ". " + recomp::i18n::Tr("Set one on the Controls tab."));
                    }
                }
            }
            // (the Shader, or Your own's preset: drawn with at once, and a preset that won't load said here, in the menu)
            if (at == ownAt || menuFeature(at) == shaderAt) {
                followShader();
                if (!shaderProblem.empty()) {
                    menu.Note(shaderProblem);
                }
            }
        };
        // (of a feature of many choices, those the launcher lets the menu offer: the Shader's; and of one set on the
        // launcher (kFeatureLauncherOnly: an arcade monitor's), none but the one chosen and off, which the menu always
        // offers: the row can only be put back to off)
        {
            recomp::Ini ini(settingsPath);
            if (!settingsPath.empty()) {
                ini.load();
            }
            std::vector<std::vector<bool>> offered;
            for (const recomp::FeatureInfo &f : AllFeatures()) {
                offered.push_back(settingsPath.empty() ? std::vector<bool>() : recomp::MenuChoices(ini, f));
                if (f.flags & kFeatureLauncherOnly) {
                    offered.back().assign(std::max<size_t>(f.choices.size(), 2), false);
                }
            }
            mc.offered = [offered, ownAt, menuFeature](size_t at, int choice) {
                const size_t feature = menuFeature(at);
                return at == ownAt || feature >= offered.size() || choice < 0 || choice >= static_cast<int>(offered[feature].size()) ||
                       offered[feature][static_cast<size_t>(choice)];
            };
        }
        // (Alternative modes: a game's own modes' pages first (Dodge training), then Training mode, the hit boxes' page
        // under that)
        const bool dodges = FeatureIndex("dodge_fires") < AllFeatures().size();
        mc.pages.push_back({kModesPage, "",
                            dodges ? "Tools for practising a stage, a boss or a pattern, and attract mode."
                                   : "Tools for practising a stage, a boss or a pattern, and attract mode.",
                            true});
        if (dodges) {
            mc.pages.push_back({dodge::kPage, kModesPage,
                                "Practice dodging the game's own bullet patterns, one at a time.", false});
        }
        // (the Training mode page has the Speed row too, at its top: slow motion for study; frame advance is P and O)
        mc.pages.push_back({kTrainingPage, kModesPage,
                            "Practice point, rewind, slow motion, stage start and hit boxes.",
                            true, {recomp::MenuRow::Speed}, true}); // (Start its first row)
        mc.pages.push_back({hitboxes::kPage, kTrainingPage, "Hit boxes drawn over the picture: each kind on or off, and its color.", false});
        mc.pages.push_back({kAttractPage, kModesPage,
                            "Loops the game's logos, title, demos and rankings.", false});
        // (no Board page: the board's settings are the launcher's, a card on the game's page)
        // (the Gadgets page under Display: the panels beside the picture, each on or off, frontend/gadgets.h; for any play,
        // not only training)
        // (the Shader settings page under Shaders: the preset drawing now's own settings, recomp-common/shader_params.h;
        // with no shader it has no rows, and is not there)
        mc.pages.push_back({recomp::shaders::kParametersPage, port::kShadersPageName, recomp::shaders::kParametersPageSharedDescription, false});
        if (ThisGame().score && ThisGame().stage) {
            mc.pages.push_back({kBestsPage, kGadgetsPage, "Your bests in this game, which Score by stage shows: clear them here.", false});
        }
        mc.pages.push_back({kGadgetsPage, recomp::layout::kDisplay, port::kGadgetsPageDescription});
#ifndef __ANDROID__
        // (the Side art page under Display, its own: what fills the space beside the picture, frontend/side_art.h)
        // (the pictures are made only by the launcher's Make side art, never by the game as it plays: said here
        // while they are not made yet)
        mc.pages.push_back({kSideArtPage, "Display",
                            std::string("Fills the sides of a wide window with the game's own pictures, or a blur of it.") +
                                (sideArtPlan.moments.empty() || port::SideArtMade(sideArtFolder, sideArtPlan)
                                     ? ""
                                     : " Make the pictures in MARE: Settings > Make side art."),
                            false});
        mc.pages.push_back({"Arcade monitor", port::kAdvancedPageName, "A CRT at the game's own resolution: set on the launcher."});
#endif
        // (Display's two pages of what fewer players change: frontend/menu_places.h)
        mc.pages.push_back({port::kShadersPageName, recomp::layout::kDisplay, "CRT looks, scanlines and smoother edges, and their settings.", false});
        mc.pages.push_back({port::kAdvancedPageName, recomp::layout::kDisplay, "VSync, the text over the picture, and other options.", false});
        // (the Input latency page under Game: Run-ahead, Early frame, and One frame less)
        mc.pages.push_back({kInputLatencyPage, "Game", "Ways to cut input lag. The game plays the same.", false});
        // (the Replays page, the Capture tab's with Scene export)
        mc.pages.push_back({kReplaysPage, "Game", "Record your play and watch it again.", false});
        mc.pages.push_back({kReplayViewerPage, kReplaysPage, "What is shown over a recording.", false});
        mc.pages.push_back({kSavedReplaysPage, kReplaysPage, "", false}); // (savedReplayRows says how many, and their room)
        // (the Scene export page under Game: frontend/scene.h)
        mc.pages.push_back({kScenePage, "Game",
                            "Saves the picture's layers, for one frame or a few seconds, to open in the scene viewer.",
                            false});
        // (autofire is changed while playing, as cps2recomp's Rapid fire: the Controls page, the launcher's Controllers page too)
        mc.pages.push_back({"Controls", "", "Which button does what, autofire, and Rapid shot."});
        // (each player's keys and buttons: control_rows.h, the rows added with the commands, addBindRows)
        for (int player = 0; player < (onePlayer ? 1 : 2); player++) {
            mc.pages.push_back({"Player " + std::to_string(player + 1) + " controls", "Controls",
                                "Choose an action, then press its key or button.", false});
        }
        // (the standard speeds: these boards run faster than real time too, as fast forward does)
        recomp::layout::Speeds(mc, true);
        mc.speedDescription = recomp::layout::kSpeedDescription;
        mc.muted = [&]() { return muted; };
        mc.setMuted = [&](bool m) {
            muted = m;
            if (audio && m) {
                SDL_ClearAudioStream(audio); // (silent at once, not after what is queued)
                if (music) {
                    SDL_ClearAudioStream(music); // (the custom soundtrack's too: it takes up where the game is)
                }
            }
        };
        mc.confirmName = recomp::sdl::kConfirmName;
        mc.closeName = recomp::sdl::kCloseName;
        mc.slots = 99; // (save states: a tester asked for more than 9)
        mc.slotInfo = [&](int slot) { return recomp::slots::Read(statePath(slot)); }; // (the stage, when, a picture)
        // The standard layout (recomp-common/menu_layout.h): Online, Display, Game first; Alternative modes; the states;
        // the board's own rows; Reset all options, Reset game, Quit game, Resume. Speed on the Game page, Mute on Sound
        recomp::layout::Rows rows;
        rows.actions = {recomp::MenuRow(recomp::MenuRow::Action, 1, recomp::layout::kInsertCoin, "A coin into slot 1."),
                        recomp::MenuRow(recomp::MenuRow::Action, 2, recomp::layout::kTestMenu,
                                        "The board's test switch: the game's test menu: its settings, tests and bookkeeping.")};
        rows.resetDescription = "Starts the board again from power on.";
        // (as tabs: layout::Tabbed, which lays out the pages as Standard does as well)
        recomp::layout::Tabbed(mc, rows);
        // (Spelunkomp's own tab, after Modes: Mods, there only in a game that has some. Tabbed knows no such tab and
        // makes the page a row of the Game tab: taken out)
        for (recomp::MenuTab &tab : mc.tabs) {
            std::erase_if(tab.rows, [](const recomp::MenuRow &row) { return row.kind == recomp::MenuRow::Page && row.title == kModsPage; });
        }
        const auto modes = std::find_if(mc.tabs.begin(), mc.tabs.end(), [](const recomp::MenuTab &tab) { return tab.name == recomp::layout::kTabModes; });
        mc.tabs.insert(modes == mc.tabs.end() ? modes : modes + 1, recomp::MenuTab{kModsPage, {kModsPage}, {}});
        // The Controls tab of its own, before System, as the NAOMI games have it (Tabbed made the page a row of the Game
        // tab: taken out)
        for (recomp::MenuTab &tab : mc.tabs) {
            std::erase_if(tab.rows, [](const recomp::MenuRow &row) { return row.kind == recomp::MenuRow::Page && row.title == "Controls"; });
        }
        mc.tabs.insert(std::find_if(mc.tabs.begin(), mc.tabs.end(), [](const recomp::MenuTab &t) { return t.name == recomp::layout::kTabSystem; }),
                       recomp::MenuTab{"Controls", {"Controls"}, {}});
        port::ArrangeMenu(mc, kInputLatencyPage); // (the tabs' order, and which rows come first)
        for (recomp::MenuTab &tab : mc.tabs) {
            if (tab.name == recomp::layout::kTabCapture) {
                tab.pages.insert(tab.pages.begin(), kReplaysPage); // (recomp-common's Capture tab has no Replays page of its own)
            }
        }
        // (an option's default, which X puts back and against which a row shows as changed: as the Enhanced preset has
        // it, as Reset all options puts it; the Shader's Your own row has none but its first)
        {
            recomp::Ini preset("");
            recomp::SetPreset(preset, AllFeatures(), "enhanced");
            std::vector<int> defaults = recomp::FeatureValues(preset, AllFeatures());
            mc.defaultValue = [&, defaults = std::move(defaults), ownAt, menuFeature](size_t at) {
                if (at >= shaderRowAt) {
                    // (a Shader settings row: the preset's own value)
                    return at - shaderRowAt < shaderRows.size() ? shaderRows[at - shaderRowAt].steps.initial : 0;
                }
                return at == ownAt || menuFeature(at) >= defaults.size() ? 0 : defaults[menuFeature(at)];
            };
        }
        mc.tabsName = recomp::sdl::kTabsName;
        mc.backName = recomp::sdl::kBackName;
        for (size_t at = 0; at < mc.features.size(); at++) {
            hotkeyIds.push_back(at == ownAt ? "shader_own" : AllFeatures()[menuFeature(at)].name);
        }
        mc.note = [&toolNote](size_t at) { return toolNote ? toolNote(at) : std::string(); };
        if (kHotkeys) {
            mc.hotkey = [&hotkeys, &hotkeyIds](size_t at) { return at < hotkeyIds.size() ? hotkeys.Of(hotkeyIds[at]).Name() : std::string(); };
            mc.hotkeyName = recomp::sdl::kHotkeyName;
        }
        setHostRow(false);
        if (speedAtStart >= 0) {
            menu.SetSpeed(speedAtStart);
            speed = menu.Speed() < 0 ? recomp::layout::kFull : menu.Speed();
        }
    }

    const int rapidButtons = config.count("rapid_buttons") && config["rapid_buttons"] == "2" ? 2 : 1;
    const port::BoundTable &table = port::MakeBoundTable(2, config.count("buttons") ? config["buttons"] : "", rapidButtons);
    // (not const: the menu's Set up buttons changes them while the game runs)
    recomp::Bindings bindings = recomp::LoadBindings(settingsPath, table.table);
    port::ControlRows controlRows(bindings, table, settingsPath);
    addBindRows = [&]() {
        bindBase = menuConfig.commands.size();
        for (int player = 0; player < (onePlayer ? 1 : controlRows.Players()); player++) {
            const std::string page = "Player " + std::to_string(player + 1) + " controls";
            for (int action = 0; action < controlRows.Actions(); action++) {
                menuConfig.commands.push_back({page, controlRows.Row(player, action), "Choose, then press its key or button."});
            }
            menuConfig.commands.push_back({page, "Usual layout", "This player's keys and buttons as they first were."});
        }
        // (the Training page's tools say player 1's keys and buttons for them, as they are now: none, the note's words)
        for (size_t at = 0; at < menuConfig.features.size(); at++) {
            const size_t f = menuFeature(at);
            const auto hold = [&](uint32_t bit, const char *words) {
                const std::string inputs = controlRows.Inputs(0, bit);
                menuConfig.features[at].description = inputs.empty() ? std::string(recomp::i18n::Tr("No button set")) + ". " + recomp::i18n::Tr("Set one on the Controls tab.")
                                                                     : recomp::i18n::TrFormat(words, {inputs});
            };
            if (f == FeatureIndex(ToolkitFeature::Rewind)) {
                hold(port::kRewindBit, "Hold {} to go back, up to about a minute.");
            } else if (f == FeatureIndex(ToolkitFeature::FastForward)) {
                hold(port::kFastBit, "Hold {} to speed the game up, without sound.");
            } else if (f == FeatureIndex(ToolkitFeature::PracticePoint)) {
                const auto said = [&](uint32_t bit) {
                    const std::string inputs = controlRows.Inputs(0, bit);
                    return inputs.empty() ? std::string(recomp::i18n::Tr("no button")) : inputs;
                };
                menuConfig.features[at].description = recomp::i18n::TrFormat("A place to jump back to. Set it: {}. Go back: {}. Replay the last try: {}.",
                                                                             {said(port::kPointSetBit), said(port::kPointBackBit), said(port::kReplayBit)});
            }
        }
    };
    setHostRow(commandsHosting); // (made before the bindings were: again, with the rows)
    Controls controls;
    controls.table = &table;
    controls.bindings = &bindings;
    controls.features = &features;
    toolNote = [&](size_t at) -> std::string {
        const size_t f = menuFeature(at);
        if (f >= features.size() || features[f] == 0) {
            return {};
        }
        const uint32_t bit = f == FeatureIndex(ToolkitFeature::Rewind)          ? port::kRewindBit
                             : f == FeatureIndex(ToolkitFeature::FastForward)   ? port::kFastBit
                             : f == FeatureIndex(ToolkitFeature::PracticePoint) ? port::kPointSetBit
                                                                                : 0u;
        // (a gamepad's player: its button; else a key)
        return !bit || port::ToolHasInput(table, bindings, 0, bit, controls.pads[0] != nullptr) ? std::string() : std::string("No button set");
    };
    controls.socdAt = FeatureIndex("socd");
    // The gamepads: every one connected, each in a seat (a let-go one's seat stays empty for the next), and each
    // player's from them: those the launcher's Controllers page gave a player, then the rest in their seats' order
    // (recomp-common bindings.h: [controllers]); given out again when one comes or goes, not every frame
    const recomp::PadChoices padChoices = settingsPath.empty() ? recomp::PadChoices{} : recomp::LoadPadChoices(settingsPath);
    SDL_Gamepad *seats[8] = {};
    auto seated = [&]() {
        int count = 0;
        for (int i = 0; i < 8; i++) {
            count = seats[i] ? i + 1 : count;
        }
        recomp::AssignPads(padChoices, seats, count, 2, controls.pads);
    };
    // A gamepad into the first empty seat, once: one given its mapping after it came can be told of twice
    auto seatPad = [&](SDL_JoystickID id) {
        if (padScript.On() && !padScript.Ours(id)) {
            return; // (a check's virtual gamepad is the only one: not the real ones of the machine it runs on)
        }
        SDL_Gamepad **empty = nullptr;
        for (auto &p : seats) {
            if (p && SDL_GetGamepadID(p) == id) {
                return;
            }
            empty = !empty && !p ? &p : empty;
        }
        if (empty && (*empty = SDL_OpenGamepad(id))) {
            // (which pads the game has, in game.log: Steam Input's, or SDL's own driver's)
            const char *name = SDL_GetGamepadName(*empty);
            printf("gamepad: %s\n", name ? name : "(no name)");
        }
        seated();
    };
    // The controllers as the launcher has them: a layout set there (Controllers, Set up buttons), and a generic one for
    // what SDL knows only as a joystick (recomp-common's gamepads.h)
    if (!settingsPath.empty()) {
        recomp::AddGamepadMappings(recomp::GamepadMappingFolders(settingsPath));
        recomp::MapUnknownJoysticks();
    }
    // A key a control has been given (the launcher's Controllers page): it does only that, not a hotkey's work
    auto keyBound = [&](SDL_Scancode key) {
        for (int p = 0; p < 2; p++) {
            for (int a = 0; a < table.table.count; a++) {
                if (bindings.key[p][a] == key) {
                    return true;
                }
            }
        }
        return false;
    };
    // Why a key or button can't be a hotkey: it plays the game, or is one of this program's own ("": it can)
    auto hotkeyTaken = [&](recomp::Hotkey hk) -> std::string {
        static const SDL_Scancode own[] = {SDL_SCANCODE_P, SDL_SCANCODE_O, SDL_SCANCODE_T, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F5,
                                           SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F9, SDL_SCANCODE_F11, SDL_SCANCODE_F12,
                                           SDL_SCANCODE_MINUS, SDL_SCANCODE_EQUALS};
        if (hk.key != SDL_SCANCODE_UNKNOWN && (keyBound(hk.key) || std::find(std::begin(own), std::end(own), hk.key) != std::end(own))) {
            return "That key plays the game.";
        }
        if (hk.button != SDL_GAMEPAD_BUTTON_INVALID) {
            for (int p = 0; p < 2; p++) {
                for (int a = 0; a < table.table.count; a++) {
                    if (bindings.pad[p][a].button == hk.button) {
                        return "That button plays the game.";
                    }
                }
            }
        }
        return "";
    };
    const bool tabFree = !keyBound(SDL_SCANCODE_TAB); // (Tab opens the menu too, unless fast forward or another has it)
    controls.nineService = !keyBound(SDL_SCANCODE_9);
    controls.touch = &touch;
    auto attach = [&]() {
        controls.board = board.get();
        board->onInputRead = [](void *context) { static_cast<Controls *>(context)->Read(); };
        board->onInputReadContext = &controls;
    };
    attach();

    // ---- The input lag readout (the feature input_lag), in three parts. The game's: how many frames after a press
    // the picture first shows it, found in play by running the next frames twice from one moment (the stick as held,
    // and pushed the other way), unseen as run-ahead's frames are, every few seconds: the first frame whose picture is
    // not the same; the value most tries give. Run-ahead's frames off that. The port's: from a key or button going down
    // (the event's own time) to the frame that has it handed to the screen. What the screen adds is not known here.
    // A look is spread over the frames shown (issue #17: all of it in one frame made that frame late on a slower
    // machine, a stutter every few seconds): the moment is set aside twice (hw.LookKeep), and then each frame shown
    // runs one frame of one of the two runs, by turns, before the game's own (hw.LookIn, LookFrame, LookOut), so no
    // frame has more than one frame's work more. The runs' pictures are the same as when they were run in one go, so
    // the readout's numbers are too. Once the last tries all agree it looks less often; again soon when play resumes
    // (a new game, a continue). After kLagMostTries it looks once a minute, or, if no three of the last five agree, no more: the
    // readout then says ABOUT.
    // Each of those frames is run in the spare time after a picture is on show, when there is enough of it before the next
    // frame (lagSpare): in the frame's own time it made that one late (Soulcalibur with Draw at once, 2026-12-28: 121 long frames in
    // 3,400 against 32). Where there is none the look waits, for good if need be: look_time.h.
    constexpr int kLagFrames = 10, kLagTries = 5, kLagMostTries = 8;
    constexpr uint64_t kLagEvery = 240, kLagSteadyEvery = 3600, kLagAway = 120, kLagNoSpare = 60;
    struct Lag {
        int found[kLagTries] = {}, tries = 0, game = 0; // (game: 0 until found)
        uint64_t nextAt = 0;
        bool wasOn = false;
        int wasOneFrameLess = 0;
        uint64_t pressedAt = 0; // (ns; 0: no press waiting to be shown)
        double portMs = 0;
        int presses = 0;
        // (the look under way: its frames run so far, both runs together, by turns; 0: none)
        int look = 0;
        uint64_t lookAt = 0, plain[kLagFrames] = {};
        uint32_t held[3] = {};
        uint64_t away = 0; // (frames out of play since play was last seen)
        bool due = false;   // (a look's next frame, or a look to begin, waits for spare time this pass)
        uint64_t ranAt = 0; // (when one was last run, or fell due)
    } lag;
    uint64_t lagPacedAt = ~0ull; // (the last frame that waited for its turn: a check run flat out has no spare time to wait for)
    port::LookTime lookTime;     // (what a look's frame takes, and when there is time for one: look_time.h)
    uint64_t lagInSpare = 0, lagInFrame = 0; // (the looks' frames run in spare time, and in a frame's own)
    bool lagPast = false;        // (one in spare time went on past its end, into the frame after it)
    const size_t inputLagAt = FeatureIndex(ToolkitFeature::InputLag);
    auto lagOn = [&]() { return inputLagAt < features.size() && features[inputLagAt] != 0; };
    auto lagSteady = [&]() {
        if (lag.tries < kLagTries) {
            return false;
        }
        for (int i = 1; i < kLagTries; i++) {
            if (lag.found[i] != lag.found[0]) {
                return false;
            }
        }
        return true;
    };
    // (how many of the last tries gave the number shown)
    auto lagAgree = [&]() { return static_cast<int>(std::count(lag.found, lag.found + std::min(lag.tries, kLagTries), lag.game)); };
    auto lagUnsure = [&]() { return lag.tries >= kLagTries && lagAgree() < 3; };
    auto lagStopped = [&]() { return lag.tries >= kLagMostTries && lagUnsure(); };
    auto lagFound = [&](int found) {
        lag.found[lag.tries++ % kLagTries] = found;
        // (the value most tries gave; of two as common, the smaller)
        int best = 0, bestCount = 0;
        for (int i = 0; i < std::min(lag.tries, kLagTries); i++) {
            int count = 0;
            for (int j = 0; j < std::min(lag.tries, kLagTries); j++) {
                count += lag.found[j] == lag.found[i];
            }
            if (count > bestCount || (count == bestCount && lag.found[i] < best)) {
                best = lag.found[i];
                bestCount = count;
            }
        }
        lag.game = best;
        if (getenv("MARE_REPORT_LAG")) {
            fprintf(stderr, "input lag: frame %llu: the game shows a press %d frames on (try %d; most often %d)\n",
                    static_cast<unsigned long long>(lag.lookAt), found, lag.tries, lag.game);
        }
    };
    // (a look begun: the moment set aside, and the controls held then, which both runs start from)
    auto lagBegin = [&]() {
        lag.held[0] = board->inputs[0];
        lag.held[1] = board->inputs[1];
        lag.held[2] = board->system;
        lag.lookAt = frameCount;
        hw.LookKeep();
        lag.look = 1; // (the next frame shown runs its first frame)
    };
    std::vector<uint32_t> lagScreen(static_cast<size_t>(Hw::kWidth) * Hw::kHeight);
    // (a look's frame's picture, read a frame after it was run (the GPU not waited for): to the run with the stick
    // as held, or compared with it)
    auto lagPicture = [&](int step) {
        const int way = step % 2, n = step / 2;
        if (!hw.LookScreen(step % 2, lagScreen.data())) {
            lag.look = 0;
            return;
        }
        uint64_t h = 0xCBF29CE484222325ull;
        for (uint32_t p : lagScreen) {
            h = (h ^ p) * 0x100000001B3ull;
        }
        if (!way) {
            lag.plain[n] = h;
        } else if (h != lag.plain[n]) {
            lag.look = 0;
            lagFound(n + 1);
        } else if (n + 1 == kLagFrames) {
            lag.look = 0; // (the stick changed nothing in the picture: no try)
        }
    };
    // (one frame of the look: the run with the stick as held, or the one with it pushed, by turns; after the
    // picture of the one before is looked at)
    auto lagStep = [&]() {
        const int step = lag.look - 1;
        if (step > 0 && !hw.LookReady((step - 1) % 2)) {
            return; // (the GPU not yet done with the frame before: the next frame shown, then, not this one held up)
        }
        if (step > 0) {
            lagPicture(step - 1);
            if (!lag.look) {
                return;
            }
        }
        const int way = step % 2;
        const uint32_t still[3] = {lag.held[0], lag.held[1], 0}, pushed[3] = {lag.held[0] ^ kInRight, lag.held[1], 0};
        const uint32_t *these = way ? pushed : still;
        const uint32_t heldBefore[3] = {board->inputs[0], board->inputs[1], board->system};
        const uint32_t *forcedBefore = controls.forced;
        controls.forced = these;
        // (the look's frame unheard: boards that hold their sound in a trade make none; the others' is taken off)
        const size_t lookSound = hw.Sound().size();
        hw.LookIn(way);
        hw.SetLessByAhead(false); // (its pictures as One frame less has them)
        board->inputs[0] = these[0];
        board->inputs[1] = these[1];
        board->system = these[2];
        controls.readThisFrame = false;
        beforeFrame();
        hw.LookFrame(step % 2);
        hw.LookOut(way);
        if (hw.Sound().size() > lookSound) {
            hw.Sound().resize(lookSound);
        }
        controls.forced = forcedBefore;
        controls.readThisFrame = false;
        board->inputs[0] = heldBefore[0];
        board->inputs[1] = heldBefore[1];
        board->system = heldBefore[2];
        lag.look++;
    };
    // (what is due: a look's next frame, or a look begun. The next look is counted from the end of this one)
    auto lagTurn = [&]() {
        lag.due = false;
        lag.ranAt = frameCount;
        if (!lag.look) {
            lagBegin();
            return;
        }
        lagStep();
        if (!lag.look) {
            lag.nextAt = frameCount + (lagSteady() || lag.tries >= kLagMostTries ? kLagSteadyEvery : kLagEvery);
        }
    };
    auto lagLine = [&](int ahead, bool autoAhead) {
        char text[96];
        const double frameMs = std::chrono::duration<double, std::milli>(Hw::kFrameTime).count();
        if (!lag.game) {
            snprintf(text, sizeof text, "INPUT LAG  GAME ? (IN PLAY)  PORT %.0f MS", lag.portMs);
            return std::string(text);
        }
        // (the frame the press is first read in is the port's time; the game's frames after it, less run-ahead's)
        const char *const about = lagUnsure() ? "ABOUT " : "";
        const int after = std::max(0, lag.game - 1 - ahead);
        const double port = lag.presses ? lag.portMs : frameMs;
        if (autoAhead) {
            // (Auto: the level in use now)
            snprintf(text, sizeof text, "INPUT LAG  GAME %s%dF  RUN-AHEAD AUTO -%d  PORT %.0f MS  = %.0f MS", about, lag.game, ahead, port, after * frameMs + port);
        } else if (ahead) {
            snprintf(text, sizeof text, "INPUT LAG  GAME %s%dF  RUN-AHEAD -%d  PORT %.0f MS  = %.0f MS", about, lag.game, ahead, port, after * frameMs + port);
        } else {
            snprintf(text, sizeof text, "INPUT LAG  GAME %s%dF  PORT %.0f MS  = %.0f MS", about, lag.game, port, after * frameMs + port);
        }
        return std::string(text);
    };


    std::vector<uint32_t> picture(Hw::kWidth * Hw::kHeight), turned, frozen, shown, standing;
    int turnedW = 0, turnedH = 0, frozenW = 0, frozenH = 0;
    // The menu's buttons as they are held now (recomp-common/menu_sdl.h: the arrows, the d-pad and the left stick,
    // Enter, Space and A to choose, Backspace and B to go back; the A key confirms too, as it did). Held arrows go on
    // through the rows and the choices (recomp-common's MenuRepeat). Asked only while the menu is open: closed, the
    // frame has nothing of the menu's but Start and Select's check (as before)
    recomp::MenuRepeat menuRepeat;
    auto menuHeld = [&]() {
        SDL_PumpEvents();
        const bool *keys = SDL_GetKeyboardState(nullptr);
        // (and the touch controls' stick and first two buttons: frontend/touch.h)
        touch.Feed();
        touch.Read(true);
        return recomp::sdl::MenuHeld(keys, controls.pads, 2) | (keys[SDL_SCANCODE_A] ? recomp::kMenuConfirm : 0u) | touch.Menu();
    };
    // (Start and Select of one gamepad held together: they open the menu, and close it)
    recomp::sdl::MenuChord chord;
    // (compact on the CRT itself, by itself: recomp-common/arcade_sdl.h)
    auto compactMenu = [&]() { return onArcade(); };
    // The menu's own picture: the picture under it (frozen) turned back by the menu's turn, so the menu lays itself out
    // for the screen as the player has it (a monitor turned on its side: taller than wide); drawn there, then turned
    // onto the picture as shown (shown, frozenW x frozenH). Not turned: drawn on frozen as it is
    std::vector<uint32_t> menuOwn, menuUnder;
    int menuTurn = 0, menuW = 0, menuH = 0;
    // The size frozen is made: the picture's own in the window, so the menu's letters are not scaled again; on an arcade
    // monitor the board's own pixels and lines, which a super resolution stretches across as it does the game's (the compact
    // menu's letters as the monitor shows the game's). In a window too small for the menu, three times the board's, shrunk
    auto menuFit = [&](int &w, int &h) {
        if (onArcade()) {
            w = Hw::kWidth;
            h = Hw::kHeight;
            return;
        }
        const SDL_FRect at = place();
        w = static_cast<int>(std::lround(at.w));
        h = static_cast<int>(std::lround(at.h));
        if (h < 360 || w < 400) {
            canvasSize(w, h);
        }
    };
    auto standMenu = [&]() {
        menuTurn = menuTurnNow();
        recomp::turn::TurnedSize(menuTurn, frozenW, frozenH, menuW, menuH);
        if (menuTurn) {
            menuUnder.resize(frozen.size());
            recomp::turn::TurnPixels(frozen.data(), frozenW, frozenH, 360 - menuTurn, menuUnder.data());
        }
    };
    int frozenTurn = 0; // (the turn frozen was made with)
    auto freezeMenu = [&]() {
        menuFit(frozenW, frozenH);
        frozenTurn = turnNow();
        TurnTo(picture.data(), frozenTurn, frozenW, frozenH, frozen);
    };
    // (the window made another size, or Scaling or Rotate screen changed in the menu: made again as it is shown now)
    auto refitMenu = [&]() {
        int w = 0, h = 0;
        menuFit(w, h);
        if (w != frozenW || h != frozenH || turnNow() != frozenTurn) {
            freezeMenu();
            standMenu();
        }
    };
    auto drawMenu = [&]() {
        refitMenu();
        if (menuTurnNow() != menuTurn) {
            standMenu(); // (the Menu orientation changed in the menu: turned at once)
        }
        if (!menuTurn) {
            shown = frozen;
            menu.Draw(shown.data(), frozenW, frozenH);
            return;
        }
        menuOwn = menuUnder;
        menu.Draw(menuOwn.data(), menuW, menuH);
        shown.resize(frozen.size());
        recomp::turn::TurnPixels(menuOwn.data(), menuW, menuH, menuTurn, shown.data());
    };
    auto openMenu = [&]() {
        if (ThisGame().menuOpens) {
            ThisGame().menuOpens(features);
        }
        readScreen(picture.data());
        menu.SetCompact(compactMenu());
        freezeMenu();
        standMenu();
        ownMenuRow(); // (the presets there now)
        shaderSettingsRows(); // (the preset drawing now's settings)
        replaySlotRow();
        savedReplayRows();
        menu.Configure(menuConfig);
        menuConfigured = true;
        menu.Open();
        menuRepeat.Step(menuHeld()); // (what opened it is not also a press in it)
    };
    // Where the menu's picture (menuW x menuH, turned by menuTurn onto the picture as shown, frozenW x frozenH) is in
    // the window: place(), in the window's pixels, as show() puts it there on every path (SDL's renderer, the GPU's, a
    // shader's); the mouse and the fingers mapped back through the turn
    auto menuPlace = [&]() {
        const SDL_FRect to = place();
        return recomp::sdl::MenuPlace{to.x, to.y, to.w, to.h, menuW, menuH, menuTurn};
    };
    // F12: the board's picture as it is shown (turned and shaped, three times the board's size; no shader, no tools'
    // writing) into the saves folder's screenshots/, named by the game and the time
    auto screenshot = [&]() {
        namespace fs = std::filesystem;
        const std::string folder = (savesFolder.empty() ? std::string(".") : savesFolder) + "/screenshots/";
        std::error_code error;
        fs::create_directories(fs::path(folder), error);
        char stamp[32] = "";
        const std::time_t now = std::time(nullptr);
        if (const std::tm *local = std::localtime(&now)) {
            std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H.%M.%S", local);
        }
        std::string name = gameId + " " + stamp;
        for (int n = 2; fs::exists(fs::path(folder + name + ".png"), error); n++) {
            name = gameId + " " + stamp + " " + std::to_string(n);
        }
        std::vector<uint32_t> board(static_cast<size_t>(Hw::kWidth) * Hw::kHeight), out;
        readScreen(board.data());
        int w = 0, h = 0;
        canvasSize(w, h);
        TurnTo(board.data(), turnNow(), w, h, out);
        const std::string path = folder + name + ".png";
        if (WritePng(path.c_str(), out.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h))) {
            fprintf(stderr, "screenshot: %s\n", path.c_str());
            say(recomp::i18n::TrFormat("SCREENSHOT SAVED  {}", {"screenshots/" + name + ".png"}));
        } else {
            fprintf(stderr, "screenshot: could not write %s\n", path.c_str());
            say("SCREENSHOT NOT SAVED");
        }
    };
    // The game's last picture, left in its folder beside settings.ini when it is quit from the menu: the launcher's tile for
    // it (picture.png, recomp-common/launcher). Not from a test's run, nor a start that went straight back out
    auto keepPicture = [&]() {
        if (settingsPath.empty() || checkVideo || frameCount < 600) {
            return;
        }
        std::vector<uint32_t> board(static_cast<size_t>(Hw::kWidth) * Hw::kHeight), out;
        readScreen(board.data());
        int w = 0, h = 0;
        canvasSize(w, h);
        TurnTo(board.data(), turnNow(), w, h, out);
        const std::filesystem::path path = std::filesystem::path(settingsPath).parent_path() / "picture.png";
        if (!WritePng(path.string().c_str(), out.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h))) {
            fprintf(stderr, "picture: could not write %s\n", path.string().c_str());
        }
    };
    // The scene export (frontend/scene.h): the picture taken apart, each of the board's layers by itself, turned as the
    // player sees it; the shape of a pixel as shown (the Aspect feature's); the hit boxes shown, listed and drawn as a
    // layer of their own at the board's pixels; and the tools' writing (not the notes, which say what was saved), a
    // layer of its own at the writing's size. Shift+F12 or Save scene a frame's, in the saves folder's exports/scenes/;
    // Ctrl+F12 or Record clip, the same for every frame of a few seconds (the Scene export page's Clip length)
    port::SceneExport sceneExport;
    const size_t clipLengthAt = FeatureIndex("scene_clip_length");
    auto sceneName = [&]() {
        char stamp[32] = "";
        const std::time_t now = std::time(nullptr);
        if (const std::tm *local = std::localtime(&now)) {
            std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H.%M.%S", local);
        }
        return gameId + " " + stamp;
    };
    auto scenesFolder = [&]() { return (savesFolder.empty() ? std::string(".") : savesFolder) + "/exports/scenes/"; };
    auto takeScene = [&](port::Scene &scene, int entries) {
        if (!hw.TakeScene(scene, entries)) {
            return false;
        }
        for (uint32_t &pixel : scene.picture) {
            pixel |= 0xFF000000u;
        }
        // (the hit boxes the picture shows, in the board's pixels: each kind in its colour from the Hit boxes page)
        scene.boxes.clear();
        if (hitBoxesAt < features.size() && features[hitBoxesAt] && ThisGame().hitBoxes) {
            static const char *const kKinds[HitBox::kKinds] = {"ship", "bullet", "body", "shot", "ground", "hidden", "hurt", "strike"};
            for (const HitBox &b : ShownHitBoxes(*board)) {
                uint32_t fill = 0, edge = 0;
                const size_t at = b.kind < HitBox::kKinds ? FeatureIndex(hitboxes::Kind(b.kind).name) : features.size();
                if (b.kind >= HitBox::kKinds || !hitboxes::Style(b.kind, at < features.size() ? features[at] : 0, fill, edge)) {
                    continue;
                }
                port::SceneBox box;
                box.player = b.kind == HitBox::Ship ? 0 : -1;
                box.kind = kKinds[b.kind];
                box.x = static_cast<int>(std::floor(b.x0));
                box.y = static_cast<int>(std::floor(b.y0));
                box.width = std::max(1, static_cast<int>(std::ceil(b.x1)) - box.x);
                box.height = std::max(1, static_cast<int>(std::ceil(b.y1)) - box.y);
                if (box.x >= scene.width || box.y >= scene.height || box.x + box.width <= 0 || box.y + box.height <= 0) {
                    continue;
                }
                box.colour = ((edge >> 24) ? edge : fill) & 0xFFFFFFu;
                box.fill = static_cast<uint8_t>(fill >> 24);
                scene.boxes.push_back(box);
            }
        }
        port::TurnScene(scene, turnNow());
        float sw = 0, sh = 0;
        shapeNow(sw, sh);
        scene.pixelAspect = (sw / static_cast<float>(scene.width)) / (sh / static_cast<float>(scene.height));
        // (what the port draws over the picture: the boxes, and the writing)
        scene.overlays.clear();
        if (!scene.boxes.empty()) {
            port::SceneLayer boxes;
            boxes.name = "overlay-boxes";
            boxes.board = "overlay";
            boxes.Clear(static_cast<size_t>(scene.width) * scene.height);
            for (const port::SceneBox &b : scene.boxes) {
                for (int y = std::max(b.y, 0); y < std::min(b.y + b.height, scene.height); y++) {
                    for (int x = std::max(b.x, 0); x < std::min(b.x + b.width, scene.width); x++) {
                        const bool rim = x == b.x || y == b.y || x == b.x + b.width - 1 || y == b.y + b.height - 1;
                        const uint32_t alpha = rim ? 0xFFu : b.fill;
                        if (alpha) {
                            boxes.pixels[static_cast<size_t>(y) * scene.width + x] = b.colour | (alpha << 24);
                            boxes.empty = false;
                        }
                    }
                }
            }
            scene.overlays.push_back(std::move(boxes));
        }
        if (hud.Any()) {
            port::SceneLayer words;
            words.name = "overlay-hud";
            words.board = "overlay";
            words.width = hud.width;
            words.height = hud.height;
            hud.WordsPicture(words.pixels);
            words.empty = std::none_of(words.pixels.begin(), words.pixels.end(), [](uint32_t p) { return (p >> 24) != 0; });
            if (!words.empty) {
                scene.overlays.push_back(std::move(words));
            }
        }
        return true;
    };
    auto saveScene = [&]() {
        port::Scene scene;
        if (!takeScene(scene, port::kSceneEntryPictures)) {
            say("NO SCENE TO SAVE YET");
            return;
        }
        say(sceneExport.Save(scene, scenesFolder(), sceneName()));
    };
    // (the Scene export page's Show scenes folder: made if there is none yet, and opened in the file manager, as a
    // file:// link SDL hands the system)
    auto showFolder = [&](const std::string &folder) {
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(std::u8string(folder.begin(), folder.end())), error);
        std::string url = "file://";
#ifdef _WIN32
        url += '/';
#endif
        for (const unsigned char c : folder) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_' ||
                c == '.' || c == '~' || c == ':') {
                url += static_cast<char>(c);
            } else if (c == '\\') {
                url += '/';
            } else {
                static const char kHex[] = "0123456789ABCDEF";
                url += '%';
                url += kHex[c >> 4];
                url += kHex[c & 15];
            }
        }
        if (!SDL_OpenURL(url.c_str())) {
            fprintf(stderr, "could not open %s: %s\n", folder.c_str(), SDL_GetError());
            say("THE FOLDER COULD NOT BE OPENED");
        }
    };
    auto showScenesFolder = [&]() { showFolder(scenesFolder()); };
    // (the Replays page's Keep replay: the Replay slot's file copied to the replays folder, named for the game and when
    // it was recorded)
    auto replaysFolder = [&]() { return (savesFolder.empty() ? std::string(".") : savesFolder) + "/exports/replays/"; };
    auto keepReplay = [&]() {
        const size_t slotAt = FeatureIndex("replay_slot");
        // (the one playing, or else the slot's)
        const std::string from = replayRun.playing ? replayRun.path : replayPath(1 + (slotAt < features.size() ? features[slotAt] : 0));
        std::vector<uint8_t> head(1024);
        FILE *f = OpenFile(from, "rb");
        if (!f) {
            say("NO RECORDING IN THAT SLOT");
            return;
        }
        head.resize(fread(head.data(), 1, head.size(), f));
        fclose(f);
        Archive ar(head, false);
        const ReplayInfo info = replayInfoOf(ar);
        char stamp[32] = "";
        const std::time_t when = static_cast<std::time_t>(info.when);
        if (const std::tm *local = std::localtime(&when)) {
            std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H.%M.%S", local);
        }
        const std::string folder = replaysFolder(), name = gameId + " " + stamp + ".bin";
        std::error_code error;
        const auto u8 = [](const std::string &s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); };
        std::filesystem::create_directories(u8(folder), error);
        std::filesystem::copy_file(u8(from), u8(folder + name), std::filesystem::copy_options::overwrite_existing, error);
        port::LogLine(stderr, "replay: %s kept as %s%s%s\n", from.c_str(), folder.c_str(), name.c_str(), error ? " (NOT copied)" : "");
        say(error ? "RECORDING NOT KEPT" : recomp::i18n::TrFormat("RECORDING KEPT  {}", {name}));
    };
    // (Side art's pictures are made only by the launcher's Make side art, never by the game as it plays:
    // frontend/side_art.h. sideArtMaking and exportWanted stay for a run started elsewhere)
    bool exportWanted = false;
    auto picturesFolder = [&]() { return (savesFolder.empty() ? std::string(".") : savesFolder) + "/exports/pictures/"; };
    auto exportPictures = [&]() {
        const int n = port::ExportSideArt(sideArtFolder, sideArtPlan, picturesFolder(), config.count("name") ? config["name"] : gameId);
        say(n > 0 ? recomp::i18n::TrFormat(n == 1 ? "{} PICTURE EXPORTED TO EXPORTS/PICTURES" : "{} PICTURES EXPORTED TO EXPORTS/PICTURES", {std::to_string(n)})
                  : "THE PICTURES COULD NOT BE EXPORTED");
    };
    // (the Capture tab's Export pictures: at once when made, else once they are)
    auto wantExport = [&]() {
        if (!sideArtMaking && port::SideArtMade(sideArtFolder, sideArtPlan)) {
            exportPictures();
        } else {
            say("MAKE THE PICTURES ON THE LAUNCHER FIRST: SETTINGS > MAKE SIDE ART"); // (never made as the game plays)
        }
    };
    // Side art as the features have it now: each frame, and while the menu is open, so that a change there is seen at
    // once
    auto followSideArt = [&]() {
        // (side art, where the gadgets show nothing: frontend/side_art.h; its pictures made by this program run again,
        // for it or for Export pictures, taken when that ends)
        const size_t sideArtFeature = FeatureIndex("side_art");
        // (1 On and 2 Split: the game's pictures; 3 Blurred game: its own picture, live, under the window's picture
        // in each way of showing it, frontend/backdrop.h)
        const int sideArtChoice = sideArtFeature < features.size() ? features[sideArtFeature] : 0;
        const bool sideArtOn = sideArtChoice == 1 || sideArtChoice == 2;
        // (and how blurred: Side art blur, frontend/backdrop.h's BackdropDivisor)
        const size_t blurAt = FeatureIndex("side_art_blur");
        backdropStrength = blurAt < features.size() ? features[blurAt] : 0;
        hw.gpu.SetBackdrop(sideArtChoice == 3, backdropStrength);
        if (shading) {
            shading->SetBackdrop(sideArtChoice == 3, backdropStrength);
        }
        rendererBackdrop = sideArtChoice == 3;
        if (sideArtWatch && ++sideArtWatchPolls % 30 == 0) {
            if (std::string stamp = port::OwnSideArtStamp(sideArtFolder); stamp != sideArtOwnStamp) {
                sideArtOwnStamp = std::move(stamp);
                sideArt.Load(sideArtFolder);
            }
        }
        if (sideArtMaking) {
            int code = 0;
            // (the pictures made so far, shown while the rest are made: side-art.txt written again after each run)
            if (sideArtOn && ++sideArtPolls % 30 == 0) {
                std::error_code e;
                const auto when = std::filesystem::last_write_time(port::SideArtPath(sideArtFolder) / "side-art.txt", e);
                if (!e && when != sideArtListed) {
                    sideArtListed = when;
                    sideArt.Load(sideArtFolder);
                }
            }
            if (SDL_WaitProcess(sideArtMaking, false, &code)) {
                SDL_DestroyProcess(sideArtMaking);
                sideArtMaking = nullptr;
                if (sideArtOn) {
                    say(code == 0 && sideArt.Load(sideArtFolder) ? "SIDE ART MADE" : "SIDE ART COULD NOT BE MADE");
                }
                if (exportWanted) {
                    exportWanted = false;
                    if (code == 0) {
                        exportPictures();
                    } else {
                        say("THE PICTURES COULD NOT BE MADE");
                    }
                }
            }
        }
        if (const size_t at = sideArtFeature; sideArtOn) {
            auto value = [&](const char *name) { return FeatureIndex(name) < features.size() ? features[FeatureIndex(name)] : 0; };
            // (Follow the stage: the first choice where the game has it, then the game's order, then each picture, and last
            // Cover and Two covers; without it the game's order first: runtime/features.cpp. A game with no pictures has only its cover)
            const size_t pickAt = FeatureIndex("side_art_picture");
            const bool hasPick = pickAt < AllFeatures().size() && !AllFeatures()[pickAt].choices.empty();
            const bool hasFollow = hasPick && AllFeatures()[pickAt].choices[0] == "Follow the stage";
            const int pick = value("side_art_picture");
            const int choices = hasPick ? static_cast<int>(AllFeatures()[pickAt].choices.size()) : 0;
            const int cover = std::clamp(pick - choices + 3, 0, 2); // (1 Cover, 2 Two covers, the last two)
            const bool follow = hasFollow && pick == 0;
            if (!sideArt.Any() && !sideArtMaking && !sideArtTried) {
                sideArtTried = true;
                sideArt.Load(sideArtFolder);
            }
            if (!sideArtNoCover && !sideArt.HasCover() && (cover || !sideArt.Any())) {
                sideArtNoCover = true;
                say("NO COVER FOR THIS GAME: SEE THE LAUNCHER, SETTINGS > DOWNLOAD COVERS");
            }
            sideArt.Choose(features[at] == 2, value("side_art_size") == 1, follow || cover ? -1 : pick - (hasFollow ? 2 : 1), follow,
                           !follow || !ThisGame().stage ? -1
                           : ThisGame().stagePicture  ? ThisGame().stagePicture(*board)
                                                      : ThisGame().stage(*board),
                           static_cast<double>(SDL_GetTicks()) / 1000.0, cover);
            int ow = 0, oh = 0;
            SDL_GetWindowSizeInPixels(window, &ow, &oh);
            // (below the gadgets' panels where they are on too, so that neither is over the other)
            const bool panels = !gadgets.pixels.empty();
            if (sideArt.Frame(place(), ow, oh, panels ? gadgets.bottom[0] : 0, panels ? gadgets.bottom[1] : 0)) {
                gadgetsStale = true;
                gadgets.changed.Whole();
            }
        } else if (sideArt.Off()) {
            gadgetsStale = true;
            gadgets.changed.Whole();
            sideArtTried = false; // (on again later: looked for again, the player's own pictures too)
            sideArt.Clear();
        }
    };
    auto sceneClip = [&]() {
        if (sceneExport.Recording()) {
            sceneExport.StopClip();
            say("SAVING SCENE CLIP...");
            return;
        }
        static const int kSeconds[] = {3, 5, 10};
        const int seconds = kSeconds[clipLengthAt < features.size() ? std::clamp(features[clipLengthAt], 0, 2) : 0];
        const double fps = 1e9 / static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(Hw::kFrameTime).count());
        say(sceneExport.StartClip(scenesFolder(), sceneName() + " clip", static_cast<int>(std::lround(seconds * fps)), fps));
    };
    // (Esc, F1, the gamepad's menu buttons, Start and Select: the menu opened, or closed at once from any page)
    auto toggleMenu = [&]() {
        if (menu.IsOpen()) {
            menu.Close();
        } else {
            openMenu();
        }
    };
    // Reset all options: every feature as the launcher's Enhanced preset has it (settings.ini's own values taken out;
    // the menu puts the speed back to full itself). The Screen, Aspect and Shader follow at the next frame
    // (followShape, followShader)
    auto resetOptions = [&]() {
        if (!settingsPath.empty()) {
            recomp::Ini ini(settingsPath);
            ini.load();
            recomp::SetPreset(ini, AllFeatures(), "enhanced");
            ini.save();
            features = recomp::FeatureValues(ini, AllFeatures());
        } else {
            for (size_t i = 0; i < features.size(); i++) {
                features[i] = recomp::FeatureDefault(AllFeatures()[i]);
            }
        }
        if (attract) {
            attract = false;
            beginAttract(); // (the player's own values are the reset ones; attract mode goes on)
        }
    };
    bool resetWanted = false, beginWanted = false, paused = false;
    int gameCommandWanted = -1;
    // Stopped (P; never a menu row): `steps` frames still to go on by one at a time (O; Tab or a
    // gamepad's right trigger, fast forward's controls, held: frame after frame after a moment); the picture shown
    // again with the frame's number once stopped (pauseShown)
    int steps = 0, stepHeld = 0;
    bool pauseShown = true;
    // (the menu closed: the game held the Game page's Countdown after the menu, its seconds, with a countdown over it,
    // so the player is ready)
    const size_t resumeCountdownAt = FeatureIndex("resume_countdown");
    uint64_t resumeAt = 0;
    bool menuWasOpen = false;
    // (and the Training page's Countdown after rewind: the same countdown, started when rewind is let go. Its choice's
    // number is an index into 0, 1, 3 and 5 seconds. It is kept only while the game stands as it was left: any other
    // jump of the board, or a tool pressed, ends it)
    const size_t rewindCountdownAt = FeatureIndex("rewind_countdown");
    bool resumeAfterRewind = false;
    uint64_t resumeFrame = 0;
    auto stop = [&](bool on) {
        paused = on;
        steps = 0;
        pauseShown = !on;
    };
    auto handleChosen = [&](const recomp::Menu::Chosen &chosen) {
        switch (chosen.kind) {
        case recomp::Menu::Chosen::Save:
            saveState(menu.Slot());
            menu.Close();
            break;
        case recomp::Menu::Chosen::Load:
            if (loadState(menu.Slot())) {
                menu.Close();
            } else {
                menu.Note("No state in that slot (or one from another version).");
            }
            break;
        case recomp::Menu::Chosen::Quit:
            keepPicture(); // (before the menu goes: the game's picture, not the menu's)
            running = false;
            break;
        case recomp::Menu::Chosen::Command:
            // (the first commands: Host a match, or Stop hosting, and Begin at the stage; then the game's own,
            // each of which begins a new game its own way: Game::command; then Attract mode's Start)
            if (buttonSetupCommand >= 0 && chosen.id == buttonSetupCommand) {
                buttonSetupAsked = true; // (over the menu, which stays open: back to it after)
                return;
            } else if (bindBase != SIZE_MAX && static_cast<size_t>(chosen.id) >= bindBase &&
                       static_cast<size_t>(chosen.id) < bindBase + static_cast<size_t>((onePlayer ? 1 : controlRows.Players()) * (controlRows.Actions() + 1))) {
                // (a Controls row: an action, waiting for its key or button; or the player's Usual layout)
                const int row = static_cast<int>(static_cast<size_t>(chosen.id) - bindBase);
                bindPlayer = row / (controlRows.Actions() + 1);
                bindAction = row % (controlRows.Actions() + 1);
                controlRows.Listening();
                if (bindAction == controlRows.Actions()) {
                    controlRows.Reset(bindPlayer);
                    setHostRow(commandsHosting);
                    menu.Note(recomp::i18n::TrFormat("Player {}'s controls are back as they first were.", {std::to_string(bindPlayer + 1)}));
                } else {
                    bindListening = answerHeld = true;
                    // (with a gamepad, its own way to leave it unchanged or none: Esc and Backspace are a keyboard's)
                    const bool pad = controls.pads[0] || controls.pads[1];
                    menu.Note(recomp::i18n::TrFormat(pad ? "Press a key or button for {}. Hold B: unchanged. Hold X: none."
                                                         : "Press a key or button for {}. Esc: unchanged. Backspace: none.",
                                                     {recomp::i18n::Tr(controlRows.ActionTitle(bindAction))}));
                }
                return;
            } else if (bestsCommand >= 0 && chosen.id == bestsCommand) {
                const uint64_t now = SDL_GetTicks();
                if (clearBestsAsked && now - clearBestsAsked < 5000) {
                    gadgets.ClearBests();
                    saveBests();
                    clearBestsAsked = 0;
                    menu.Note("This game's best scores are cleared.");
                } else {
                    clearBestsAsked = now;
                    menu.Note("Choose it again to clear this game's best scores.");
                }
                return; // (the menu stays open)
            } else if (static_cast<size_t>(chosen.id) >= savedRowsAt) {
                const size_t row = static_cast<size_t>(chosen.id) - savedRowsAt;
                if (row >= savedReplays.size()) {
                    stopReplayWanted = true;
                } else if (savedReplays[row].empty()) {
                    return; // (nothing to play: the menu stays open)
                } else {
                    replayWanted = 2;
                    replayWantedPath = savedReplays[row];
                }
                stop(false);
            } else if (chosen.id == sceneCommand) {
                saveScene();
            } else if (chosen.id == sceneCommand + 1) {
                sceneClip();
            } else if (picturesCommand >= 0 && chosen.id == picturesCommand) {
                wantExport();
            } else if (picturesCommand >= 0 && chosen.id == picturesCommand + 1) {
                showFolder(picturesFolder());
            } else if (crtCommand >= 0 && chosen.id == crtCommand + 1) {
                showFolder(sideArtFolder);
                sideArtWatch = true;
                sideArtOwnStamp = port::OwnSideArtStamp(sideArtFolder);
            } else if (crtCommand >= 0 && chosen.id == crtCommand) {
                if (recomp::sdl::SwitchresActive()) {
                    crtPictureAsked = true;
                } else {
                    menu.Note("Only with the CRT output on, in full screen on the CRT, on Windows.");
                    return;
                }
            } else if (chosen.id == sceneCommand + 2) {
                showScenesFolder();
            } else if (chosen.id == attractCommand) {
                attractWanted = true;
            } else if (chosen.id == replayCommand || chosen.id == replayCommand + 1) {
                replayAsk(chosen.id == replayCommand ? 1 : 2);
            } else if (chosen.id == replayCommand + 2) {
                replayAsk(3); // (power-on: the board made anew, then recorded from there)
            } else if (chosen.id == replayCommand + 3) {
                keepReplay();
            } else if (chosen.id == replayCommand + 4) {
                showFolder(replaysFolder());
            } else if (chosen.id >= firstGameCommand) {
                gameCommandWanted = chosen.id - firstGameCommand;
            } else {
                (chosen.id == beginCommand ? beginWanted : hostWanted) = true;
            }
            menu.Close();
            break;
        case recomp::Menu::Chosen::Action:
            if (chosen.id == 1) {
                controls.coinFrames = 4;
            } else if (chosen.id == 2) {
                controls.testFrames = controls.kTestPressFrames;
                say("TEST SWITCH HELD  THE TEST MENU OPENS IN A FEW SECONDS");
            }
            menu.Close();
            break;
        case recomp::Menu::Chosen::Reset:
            resetWanted = true;
            if (ThisGame().command) {
                ThisGame().command(-1); // (a plain reset: no mode)
            }
            menu.Close();
            break;
        case recomp::Menu::Chosen::ResetOptions:
            resetOptions();
            menu.Note("Every option is back as it first was.");
            break;
        default: break;
        }
        speed = menu.Speed() < 0 ? recomp::layout::kFull : menu.Speed();
    };

    // ---- Straight to the title (the Game page's Start feature, on unless the player says the whole boot): from the
    // board's power-on to game.cfg's title_frame the game runs unseen and unheard, as fast as the machine goes, with no
    // controls but a check's scripted ones; the picture comes with the title. The frames are the board's own, run as
    // they always are: the game is where a shown boot leaves it, frame for frame, so the checks' runs (whose presses
    // come later) are the same either way. In an online match both sides have the board at power-on (the host's,
    // sent whole: small, VRAM still empty) and the host's choice of this (a Game page feature); each runs the boot
    // itself (bootUnseen) with no controls before the match's first frame, so the two are alike at the title. (The
    // host's state taken at the title instead would be some 11 MB to send on a CV1000, its VRAM full)
    // (which title frame it is goes by the board's own EEPROM at power-on, so both sides of a match have the same)
    uint64_t titleFrame = titleKept;
    auto lookAtEeprom = [&]() {
        size_t size = 0;
        const uint8_t *saved = hw.Saved(size);
        titleFrame = std::equal(saved, saved + size, eepromNew.begin(), eepromNew.end()) ? titleNew : titleKept;
    };
    lookAtEeprom();
    const size_t bootAt = FeatureIndex("boot");
    auto skipBoot = [&]() { return titleFrame > 0 && bootAt < features.size() && features[bootAt] == 0; };
    bool booting = skipBoot();
    if (!startState.empty()) {
        std::vector<uint8_t> data;
        if (!ReadWholeFile(startState, data)) {
            fprintf(stderr, "cannot read %s\n", startState.c_str());
            return 1;
        }
        Archive ar(data, false);
        board->Serialize(ar);
        if (!ar.Ok()) {
            fprintf(stderr, "%s is not a state of this game and build\n", startState.c_str());
            return 1;
        }
        hw.AfterLoad();
        hw.ToolsLost();
        gadgets.ScoresLost();
        booting = false;
    }
    auto resetBoard = [&]() {
        if (aheadKept.taken) {
            hw.NetBack(aheadKept.took.place); // (what the new board keeps of this one is as of the game's own frame, not the one after it)
        }
        aheadForget(); // (frames run ahead are not the new board's)
        plays.End();
        gadgets.Over();
        std::string why;
        auto fresh = std::make_unique<Board>();
        if (LoadSet(romFolder, config, *fresh, why)) {
            saveScores();
            scores.BoardMade();
            hw.CarryOver(*fresh);
            Hw::StartCpu(*fresh);
            board = std::move(fresh);
            {
                SettingsStore store = hw.Store(); // (the Board page's settings, as they are chosen now)
                boardSettings.Apply(store, features);
            }
            attach();
            hw.Attach();
            hw.ToolsLost();
            lookAtEeprom();
            booting = skipBoot();
            lag.look = 0; // (a look under way: let go)
            replayRun.lost = true;
        }
    };

    // ---- Replay files (ReplayRun): in the saves folder, a slot each as the save states have (the menu's Slot) ----
    // (a feature a replay keeps: one that changes the game, not one the player has their own, as online play has them)
    // (the tools that leave the game as it is, though not each player's own online, are not)
    auto replayKeeps = [&](size_t i) {
        for (ToolkitFeature tool : {ToolkitFeature::RunAhead, ToolkitFeature::InputLag, ToolkitFeature::PracticePoint, ToolkitFeature::Rewind,
                                    ToolkitFeature::FastForward}) {
            if (i == FeatureIndex(tool)) {
                return false;
            }
        }
        return i < AllFeatures().size() && AllFeatures()[i].category != kReplaysPage && AllFeatures()[i].category != kReplayViewerPage && !port::Netplay::OwnFeature(AllFeatures()[i]);
    };
    auto replayBegin = [&](const std::string &path) {
        endAttract();
        replayRun = {};
        hw.BeforeSave();
        Archive ar(replayRun.state, true);
        board->Serialize(ar);
        replayRun.start = board->frame;
        replayRun.features = features;
        replayRun.table = scores.Kept();
        replayRun.path = path;
        replayRun.recording = true;
    };
    // (name=value lines: read back by name, so a feature added since leaves the rest in place)
    auto replayFeatures = [&](const std::vector<int> &values) {
        std::string kept;
        for (size_t i = 0; i < values.size(); i++) {
            if (replayKeeps(i)) {
                kept += AllFeatures()[i].name + "=" + std::to_string(values[i]) + "\n";
            }
        }
        return kept;
    };
    auto replayWrite = [&]() {
        port::ReplayBody body;
        body.features = replayFeatures(replayRun.features);
        body.state = std::move(replayRun.state);
        body.frames = std::move(replayRun.frames);
        body.endHash = replayRun.endHash;
        body.parts = std::move(replayRun.parts);
        body.table = std::move(replayRun.table);
        const bool wrote = port::WriteReplay(replayRun.path, replayHeader, body, static_cast<int64_t>(std::time(nullptr)), Z_BEST_SPEED);
        replayRun.frames = std::move(body.frames);
        return wrote;
    };
    // ---- Save all replays (frontend/play_keeper.h): every play kept by itself, whatever else is recorded ----
    const size_t keepPlaysAt = FeatureIndex("match_replays");
    auto keepsPlays = [&]() { return !plays.folder.empty() && keepPlaysAt < features.size() && features[keepPlaysAt] != 0; };
    // (a round is fought, or the player's game is on: what a play is made of)
    auto inPlay = [&]() {
        const Game &game = ThisGame();
        return game.fighting ? game.fighting(*board) : game.playing && game.playing(*board);
    };
    auto playSaved = [&](bool made) {
        if (made) {
            say("RECORDING SAVED");
        }
    };
    // (after a frame of the game's own: the board's number then, its controls and its part of RAM's hash)
    auto keepPlay = [&](uint64_t frame, const uint32_t held[3], uint64_t part, bool allowed) {
        if (plays.Recording()) {
            bool same = !plays.Online();
            for (size_t i = 0; same && i < features.size(); i++) {
                same = features[i] == plays.Values()[i] || !replayKeeps(i);
            }
            if (!allowed || !same) {
                playSaved(plays.End()); // (an option that changes the game changed, say: the play up to here, and another from here)
            }
        }
        if (allowed) {
            playSaved(plays.Frame(frame, held, part, inPlay()));
        } else {
            plays.Drop();
        }
    };
    // (--replay-test: a check of the viewer, every frame's hash as it first plays and as it does after seeks, steps, rewind and
    // a side taken over; --replay-viewer FRAME:COUNT:ACT: its controls held, for pictures of it)
    const bool viewerScripted = replayTest || !viewerActs.empty();
    std::vector<uint64_t> viewerHashes;
    size_t viewerWrong = 0, viewerSame = 0;
    auto viewerTest = [&](uint32_t at, bool taken) {
        if (!replayTest || taken || at >= replayRun.frames.size()) {
            return;
        }
        viewerHashes.resize(replayRun.frames.size(), 0);
        const uint64_t h = board->StateHash();
        if (!viewerHashes[at]) {
            viewerHashes[at] = h;
        } else if (viewerHashes[at] == h) {
            viewerSame++;
        } else if (viewerWrong++ == 0) {
            port::LogLine(stderr, "replay test: frame %u differs\n", at);
        }
    };
    auto testViewer = [&]() {
        using V = port::ReplayViewer;
        const uint32_t frames = viewer.Frames();
        const auto toEnd = [&](const char *what) {
            for (viewer.GoOn(); !viewer.Over();) {
                viewer.Tick(V::kOn); // (fast)
            }
            port::LogLine(stderr, "replay test: %s: %s, %zu frames the same, %zu not, %zu states kept\n", what, viewer.OutOfStep() ? "OUT OF STEP" : "in step", viewerSame,
                    viewerWrong, viewer.KeptStates());
        };
        toEnd("played");
        viewer.Seek(frames * 2 / 5, true);
        viewer.Settle();
        toEnd("a seek back");
        viewer.Seek(frames / 3, true);
        viewer.Settle();
        for (int n = 0; n < 306; n++) { // (rewind held: past every moment kept lately)
            viewer.Back(n < 6 ? 1 : V::kRewindFrames);
        }
        toEnd("frames back and rewind");
        viewer.Seek(frames / 4, true);
        viewer.Settle();
        viewer.Seek(frames * 3 / 4);
        viewer.Settle();
        toEnd("a seek on");
        viewer.Seek(frames / 2, true);
        viewer.Settle();
        for (int n = 0; n < 60 && viewer.At() > 0; n++) { // (seeking held, back and then on)
            viewer.SeekBy(-V::kSeekFrames);
        }
        for (int n = 0; n < 40 && viewer.At() < frames * 3 / 4; n++) {
            viewer.SeekBy(V::kSeekFrames);
        }
        toEnd("seeking held");
        viewer.Seek(frames / 3, true);
        viewer.Settle();
        viewer.Tick(V::kTake1);
        uint32_t seed = 12345;
        for (int n = 0; n < 200; n++) {
            seed = seed * 1103515245u + 12345u;
            controls.scripted[0] = (seed >> 16) & kInPlayerBits;
            viewer.Tick(n == 100 ? V::kRetry : 0);
        }
        controls.scripted[0] = 0;
        viewer.Tick(V::kTake1);
        toEnd("a side taken over and given back");
        // (the computer's side, in a round, where the game can give it: made a person's, and the computer's again when it is given back)
        for (uint32_t eighth = 7; ThisGame().person && ThisGame().fighting && eighth > 0; eighth--) {
            viewer.Seek(frames / 8 * eighth, true);
            viewer.Settle();
            if (!ThisGame().fighting(*board)) {
                continue;
            }
            viewer.Tick(V::kTake2);
            const bool given = viewer.TakenBy(1) == 0;
            for (int n = 0; given && n < 200; n++) {
                seed = seed * 1103515245u + 12345u;
                controls.scripted[0] = (seed >> 16) & kInPlayerBits;
                viewer.Tick(n == 100 ? V::kRetry : 0);
            }
            controls.scripted[0] = 0;
            if (given) {
                viewer.Tick(V::kTake2);
                toEnd("the computer's side taken over and given back");
                break;
            }
        }
        return !viewerWrong && !viewer.OutOfStep() && viewerSame > frames;
    };
    // (the board as the replay began, its features set, played from its first frame; false: no replay there, or one of
    // another build or game, and the game as it was. The player's board is kept, and what it holds written out first)
    auto replayPlay = [&](const std::string &path) {
        // (where one doesn't open, stderr says which part didn't read: a check that waits on it otherwise sees nothing)
        const auto fail = [&](const char *why) {
            port::LogLine(stderr, "replay: %s does not open: %s\n", path.c_str(), why);
            return false;
        };
        std::vector<uint8_t> data;
        if (!ReadWholeFile(path, data)) {
            return fail("the file can't be read");
        }
        Archive ar(data, false);
        const ReplayInfo info = replayInfoOf(ar);
        ReplayRun run;
        std::vector<char> text;
        if (info.ours) {
            std::vector<uint8_t> packed;
            ar.Vec(packed);
            // (a body of a size no replay has, from a file damaged, say: not made room for)
            if (!ar.Ok() || info.bodySize > (uint64_t(1) << 31)) {
                return fail(ar.Ok() ? "its body is larger than any replay's" : "its header or packed body is cut short");
            }
            std::vector<uint8_t> body(static_cast<size_t>(info.bodySize));
            uLongf bodySize = static_cast<uLongf>(body.size());
            if (uncompress(body.data(), &bodySize, packed.data(), static_cast<uLong>(packed.size())) != Z_OK || bodySize != body.size()) {
                return fail("its body doesn't unpack to the size its header says");
            }
            Archive bodyAr(body, false);
            bodyAr.Vec(text);
            bodyAr.Vec(run.state);
            bodyAr.Vec(run.frames);
            bodyAr.Pod(run.endHash);
            bodyAr.Vec(run.blocks);
            bodyAr.Vec(run.table);
            if (!bodyAr.AtEnd()) {
                bodyAr.Vec(run.rounds);
            }
            if (!bodyAr.Ok()) {
                return fail("its body's parts (settings, state, controls, checks, scores) don't read");
            }
            if (!scores.Fits(run.table)) {
                return fail("its score table isn't this game's");
            }
        } else {
            // (0.9.0-beta.1's, format 2: the same body uncompressed after its header, without the check's blocks, so
            // checked only at its end, as it was then)
            Archive old(data, false);
            uint64_t length = 0;
            old.Pod(length);
            std::string header(length < 256 ? length : 0, ' ');
            old.Bytes(header.data(), header.size());
            old.Vec(text);
            old.Vec(run.state);
            old.Vec(run.frames);
            old.Pod(run.endHash);
            old.Vec(run.table);
            if (!old.Ok()) {
                return fail("not a replay of this program's (nor of 0.9.0-beta.1's): its parts don't read");
            }
            if (port::TodaysHeader(header) != port::kReplayMagicV2 + stateHeader) {
                return fail("made by another version of the game's program (its header)");
            }
            if (!scores.Fits(run.table)) {
                return fail("its score table isn't this game's");
            }
        }
        plays.End();
        // (the player's own EEPROM, flash and scores written as they are, before the replay's are on the board; started to
        // watch one, --replay, nothing has been played yet, and the board's score RAM is not the game's table yet)
        if (!replayAtLaunch) {
            saveKept();
            saveFlash(true);
            saveScores();
            saveWriter.Flush();
        }
        replayAtLaunch = false;
        std::vector<uint8_t> before; // (kept as it is first, so a state that does not read leaves the game as it was)
        Archive keep(before, true);
        hw.BeforeSave();
        board->Serialize(keep);
        const uint64_t homeFrame = board->frame, homeHash = board->StateHash();
        Archive state(run.state, false);
        board->Serialize(state);
        if (!state.Ok()) {
            Archive back(before, false);
            board->Serialize(back);
            return fail("its first moment, the board's state, doesn't read (another version's, or cut short)");
        }
        endAttract();
        aheadForget();
        hw.AfterLoad();
        hw.ToolsLost();
        homeScores = gadgets.Scores();
        gadgets.ScoresLost();
        booting = false;
        replaying = false;
        run.start = board->frame;
        run.own = features;
        const std::string kept(text.begin(), text.end());
        // (one from before Slowdown: Off was there doesn't name it: made as the board, whatever the player has now)
        if (const size_t off = FeatureIndex(std::string("slowdown_off")); off < features.size()) {
            features[off] = 0;
        }
        for (size_t at = 0; at < kept.size();) {
            const size_t end = std::min(kept.find('\n', at), kept.size()), eq = kept.find('=', at);
            if (eq < end) {
                const size_t i = FeatureIndex(kept.substr(at, eq - at));
                if (i < features.size() && replayKeeps(i)) {
                    features[i] = atoi(kept.substr(eq + 1, end - eq - 1).c_str());
                }
            }
            at = end + 1;
        }
        run.path = path;
        run.playing = true;
        run.home = std::move(before);
        run.ownTable = scores.Kept();
        scores.Keep(run.table); // (the game given the table it was given as this was recorded, not the player's now)
        port::LogLine(stderr, "replay: the player's board kept at frame %llu (%016llx)\n", static_cast<unsigned long long>(homeFrame),
                static_cast<unsigned long long>(homeHash));
        replayRun = std::move(run);
        replayRun.parts.assign(replayRun.frames.size(), 0);
        replayShown = true;
        controls.forced = nullptr;
        if (ThisGame().watch) {
            ThisGame().watch(Game::kWatch);
        }
        viewerControls.Begin();
        viewer.host.fighting = ThisGame().fighting ? std::function<bool()>([&] { return ThisGame().fighting(*board); }) : nullptr;
        const std::time_t when = static_cast<std::time_t>(info.when);
        char stamp[24] = "";
        if (const std::tm *local = when ? std::localtime(&when) : nullptr) {
            std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", local);
        }
        std::vector<uint8_t> first;
        viewer.host.keep(first); // (with what the readouts count beside the board, as every moment of it kept)
        viewer.Open(std::move(first), static_cast<uint32_t>(replayRun.frames.size()), {replayRun.rounds.begin(), replayRun.rounds.end()},
                    1 / std::chrono::duration<double>(Hw::kFrameTime).count(), stamp, stopAfter != 0 && !viewerScripted);
        return true;
    };
    struct {
        uint64_t ns = 0, count = 0;
    } boardTime; // (the board's frames run, the game's own, rollbacks and those ahead, and their time: Auto's measure)
    // (the host's own time a frame, frontend/host_time.h: what it goes to with the options in use, for game.log (perf_log.h), and the
    // speed readout's second number)
    port::HostTime hostTime(std::chrono::duration<double, std::milli>(Hw::kFrameTime).count());
    port::PerfLog &perf = hostTime.log;
    perf.inside = [&, sharpSeen = uint64_t{0}, sentSeen = uint64_t{0}, earlySeen = uint64_t{0}]() mutable {
        const auto since = [](uint64_t &seen, uint64_t now) {
            const uint64_t was = std::exchange(seen, now);
            return now > was ? now - was : 0; // (a new board counts from 0 again)
        };
        const uint64_t sharp = since(sharpSeen, board->sharpNs);
        const uint64_t sent = since(sentSeen, hw.gpu.SharpNs()), early = since(earlySeen, hw.earlyNs);
        if (perf.Under() == port::PerfLog::kReadout) {
            return; // (a look's pictures are part of the look)
        }
        perf.Move(port::PerfLog::kLarger, sharp + sent);
        perf.Move(port::PerfLog::kSooner, early - std::min(early, sharp)); // (the larger picture is taken inside it)
    };
    FILE *inputs = inputLog.empty() ? nullptr : fopen(inputLog.c_str(), "w");
    FILE *states = stateLog.empty() ? nullptr : fopen(stateLog.c_str(), "w");
    // (the viewer's board: frontend/replay_viewer.h)
    viewer.host.keep = [&](std::vector<uint8_t> &to) {
        hw.BeforeSave();
        std::vector<uint8_t> counted;
        if (ThisGame().watched) {
            ThisGame().watched(*board, counted, false);
        }
        port::WriteMoment(to, *board, std::move(counted));
    };
    viewer.host.putBack = [&](const std::vector<uint8_t> &from) {
        std::vector<uint8_t> counted;
        const bool read = port::ReadMoment(from, *board, counted);
        hw.AfterLoad();
        if (read && ThisGame().watched) {
            ThisGame().watched(*board, counted, true);
        }
        return read;
    };
    // Who has the side about to be taken over: a person, having pressed anything on it all through; else the computer, in a fight that isn't
    // two people's (a side of it the game can give to a player is, each frame of a round: `viewerHanded`); else, out of fights, nobody
    bool viewerHanded[2] = {false, false};
    bool viewerGiven[2] = {false, false}; // (and has been, in the round on now)
    viewer.host.refuses = [&](int side) -> const char * {
        viewerHanded[side] = viewerGiven[side] = false;
        if (std::any_of(replayRun.frames.begin(), replayRun.frames.end(), [side](const FrameControls &f) { return f.held[side] != 0; })) {
            return nullptr;
        }
        if (!ThisGame().fighting) {
            return side == 0 ? "P1 ISN'T IN THIS REPLAY" : "P2 ISN'T IN THIS REPLAY";
        }
        if (ThisGame().versus && ThisGame().versus(*board).people) {
            // (between rounds not every game says so of its own two people: given each frame of the next round then, which changes
            // nothing where a person has it already)
            viewerHanded[side] = ThisGame().person && !ThisGame().fighting(*board);
            return nullptr;
        }
        viewerHanded[side] = ThisGame().person != nullptr;
        return viewerHanded[side] ? nullptr : side == 0 ? "THE COMPUTER PLAYS P1 HERE" : "THE COMPUTER PLAYS P2 HERE";
    };
    viewer.host.run = [&](uint32_t at, bool drawn) {
        const bool taken = viewer.AnyTaken();
        const FrameControls none{};
        const uint32_t *was = at < replayRun.frames.size() ? replayRun.frames[at].held : none.held;
        std::copy(was, was + 3, viewerHeld);
        SDL_PumpEvents();
        for (int side = 0; side < 2; side++) {
            const int by = viewer.TakenBy(side);
            if (by < 0) {
                continue;
            }
            // (the side is the player's: the stick and buttons as they are now, cleaned and with autofire as in play; Start and
            // the coin are the viewer's)
            const uint32_t host = port::CleanSocd(controls.socd[by], controls.SocdMode(), controls.HeldNow(by) & ~controls.heldOver[by]);
            viewerHeld[side] = Autofire((host & kBoardBits) | controls.scripted[by], board->frame, features);
            viewerHeld[2] &= ~static_cast<uint32_t>(side == 0 ? kSysStart1 | kSysCoin1 : kSysStart2 | kSysCoin2);
        }
        if (taken) {
            if (replayRun.taken.empty() || at < replayRun.takenAt) {
                replayRun.takenAt = at;
            }
            replayRun.taken.resize(at - replayRun.takenAt);
            replayRun.taken.push_back({{viewerHeld[0], viewerHeld[1], viewerHeld[2]}});
        } else {
            replayRun.taken.clear();
        }
        for (int side = 0; side < 2; side++) {
            const bool given = viewer.TakenBy(side) >= 0 && viewerHanded[side] && ThisGame().fighting(*board);
            if (given) {
                ThisGame().person(*board, side);
            } else if (viewerGiven[side] && viewer.TakenBy(side) >= 0 && ThisGame().computer) {
                ThisGame().computer(*board, side); // (the round is over)
            }
            viewerGiven[side] = given;
        }
        controls.forced = viewerHeld;
        controls.readThisFrame = false;
        beforeFrame();
        if (drawn) {
            const auto part = perf.In(port::PerfLog::kBoard);
            const uint64_t from = SDL_GetTicksNS();
            hw.BeforeFrame();
            board->RunFrame();
            viewerLate = hw.AfterFrame(false);
            boardTime.ns += SDL_GetTicksNS() - from;
            boardTime.count++;
        } else {
            hw.NetFrame(); // (on the way to a place: no picture made)
        }
        if (!controls.readThisFrame) {
            controls.Read();
        }
        if (ThisGame().afterFrame) {
            ThisGame().afterFrame(*board, features);
        }
        if (states) {
            fprintf(states, "%llu %016llx\n", static_cast<unsigned long long>(board->frame), static_cast<unsigned long long>(board->StateHash()));
        }
        if (!taken && at < replayRun.parts.size()) {
            replayRun.parts[at] = board->StateHashPart(at % kReplayParts, kReplayParts);
        }
        if (viewerScripted) {
            viewerTest(at, taken);
        }
    };
    // (a block of its frames whose hashes are not the recording's, or its end: the replay goes another way)
    viewer.host.differs = [&] { say("PLAYS DIFFERENTLY THAN RECORDED"); };
    viewer.host.inStep = [&](uint32_t frames) {
        if (frames == replayRun.frames.size() && replayRun.endHash && board->StateHash() != replayRun.endHash) {
            return false;
        }
        const size_t b = frames / kReplayBlock;
        if (frames % kReplayBlock || b == 0 || b > replayRun.blocks.size() || !replayRun.blocks[b - 1]) {
            return true;
        }
        uint64_t h = 0xCBF29CE484222325ull;
        for (size_t i = (b - 1) * kReplayBlock; i < b * kReplayBlock; i++) {
            if (!replayRun.parts[i]) {
                return true; // (a frame not run: sought past)
            }
            h = (h ^ replayRun.parts[i]) * 0x100000001B3ull;
        }
        if (h != replayRun.blocks[b - 1] && !replayRun.differs) {
            replayRun.differs = true;
            port::LogLine(stderr, "replay: not as recorded from frame %llu\n", static_cast<unsigned long long>(replayRun.start + (b - 1) * kReplayBlock));
        }
        return h == replayRun.blocks[b - 1];
    };
    viewer.host.dropSound = [&] {
        hw.Sound().clear();
        if (audio) {
            SDL_ClearAudioStream(audio);
            if (music) {
                SDL_ClearAudioStream(music); // (the custom soundtrack's too: it takes up where the game is)
            }
        }
    };
    // (the readouts: the Replay viewer page's switches)
    static const char *const kViewerReadouts[] = {"replay_boxes", "replay_inputs", "replay_data"};
    viewer.host.has = [&](port::ReplayViewer::Readout r) { return FeatureIndex(kViewerReadouts[static_cast<int>(r)]) < features.size(); };
    viewer.host.on = [&](port::ReplayViewer::Readout r) {
        const size_t at = FeatureIndex(kViewerReadouts[static_cast<int>(r)]);
        return at < features.size() && features[at] != 0;
    };
    viewer.host.set = [&](port::ReplayViewer::Readout r, bool on) {
        const size_t at = FeatureIndex(kViewerReadouts[static_cast<int>(r)]);
        features[at] = on;
        if (!settingsPath.empty()) {
            recomp::Ini ini(settingsPath);
            ini.load();
            recomp::SetFeature(ini, AllFeatures(), at, on);
            ini.save();
        }
    };
    // (recording ended and the file written, or playing ended and the player's board and features given back; `atEnd`:
    // the board is where the replay's last frame left it, so its hash is the replay's end. `home`: false where the board
    // is no longer the replay's (a state loaded), so it stays as it is. A reset or an online match ends the replay first)
    auto replayStop = [&](bool atEnd, bool home = true) {
        if (replayRun.recording) {
            replayRun.recording = false;
            replayRun.endHash = atEnd ? board->StateHash() : 0;
            const bool wrote = replayWrite();
            port::LogLine(stderr, "replay: %llu frames %s %s\n", static_cast<unsigned long long>(replayRun.frames.size()),
                    wrote ? "written to" : "NOT written to", replayRun.path.c_str());
            say(wrote ? "RECORDING SAVED" : "RECORDING NOT SAVED");
        }
        replayRun.playing = false;
        if (viewer.IsOpen()) {
            viewer.Close();
            viewerJumping = 0;
            controls.forced = nullptr;
            controls.MenuClosed(); // (what is held is the viewer's, not the player's own game's)
        }
        if (ThisGame().watch) {
            ThisGame().watch(0);
        }
        for (size_t i = 0; i < features.size() && i < replayRun.own.size(); i++) {
            features[i] = replayKeeps(i) ? replayRun.own[i] : features[i];
        }
        if (replayShown) {
            // (played, or taken over and recorded on: the player's board back, or where the game goes on, the player's
            // score table in it; neither in an online match)
            replayShown = false;
            scores.Keep(std::move(replayRun.ownTable));
            if (home && !replayRun.lost && !replayRun.home.empty()) {
                aheadForget();
                Archive back(replayRun.home, false);
                board->Serialize(back);
                if (scores.Any()) {
                    scores.PutOver(hw.ScoreRam(scoreBase), scoreBase);
                }
                hw.AfterLoad();
                hw.ToolsLost();
                gadgets.PutScores(homeScores);
                booting = skipBoot(); // (watched as the game started: its boot run unseen after it, as ever)
                port::LogLine(stderr, "replay: the player's board back at frame %llu (%016llx)\n", static_cast<unsigned long long>(board->frame),
                        static_cast<unsigned long long>(board->StateHash()));
            } else if ((home || replayRun.lost) && scores.Any()) {
                scores.PutOver(hw.ScoreRam(scoreBase), scoreBase); // (a state loaded in it, a reset, or a run taken over ended)
            }
            replayRun.home.clear();
        }
        replayRun.own.clear();
        replayRun.lost = false;
    };
    // The loading screen, while the game is run unseen to where something begins: drawn a few times a second whatever the
    // speed the frames go at (called after any of them)
    auto loadingShown = std::chrono::steady_clock::time_point{};
    int loadingStep = 0;
    auto loading = [&]() {
        const auto now = std::chrono::steady_clock::now();
        const auto since = now - loadingShown;
        if (since < std::chrono::milliseconds(66)) {
            return;
        }
        loadingStep = since > std::chrono::seconds(1) ? 3 : loadingStep + 1; // (a new one: from its beginning)
        loadingShown = now;
        int w = 0, h = 0;
        writingSize(w, h);
        // (upright on a monitor turned on its side, as the words over the picture are)
        const int turn = recomp::turn::Normal(menuTurnNow());
        int uw = w, uh = h;
        if (turn) {
            recomp::turn::TurnedSize(turn, w, h, uw, uh);
        }
        std::vector<uint32_t> upright(static_cast<size_t>(uw) * uh, 0xFF000000u);
        port::DrawLoading(upright.data(), uw, uh, compactMenu(), loadingStep, recomp::i18n::Tr("Loading"), port::TheMenuLetters());
        shown.resize(static_cast<size_t>(w) * h);
        if (turn) {
            recomp::turn::TurnPixels(upright.data(), uw, uh, turn, shown.data());
        } else {
            shown = upright;
        }
        show(shown, w, h);
    };
    // (an online match: the boot run here and now on both sides, from the power-on both have, before the match's first
    // frame; the other side kept told this one is still here)
    auto bootUnseen = [&](port::Netplay *keepAlive) {
        if (!skipBoot()) {
            return;
        }
        if (board->frame == 0) {
            lookAtEeprom(); // (the host's, sent with its board)
        }
        const uint32_t none[3] = {0, 0, 0};
        const uint32_t *forcedBefore = controls.forced;
        controls.forced = none;
        while (board->frame < titleFrame) {
            controls.readThisFrame = false;
            beforeFrame();
            hw.NetFrame();
            hw.Sound().clear();
            if (!controls.readThisFrame) {
                controls.Read();
            }
            if (ThisGame().afterFrame) {
                ThisGame().afterFrame(*board, features);
            }
            if (keepAlive && board->frame % 30 == 0) {
                keepAlive->KeepAlive();
            }
            loading();
        }
        controls.forced = forcedBefore;
        booting = false;
    };

    // ---- Online play (frontend/netplay.h, frontend/online.h): Netplay runs the match's frames through netGame ----
    std::unique_ptr<port::Netplay> net;
    fixedForMatch = [&net](size_t i) { return net && i < AllFeatures().size() && !port::Netplay::OwnFeature(AllFeatures()[i]); };
    // (hosting from the in-game menu: the match waited for while the game is the player's own, offline; when someone
    // comes it becomes `net`, and after the match the player's game goes on alone, their features as they were)
    std::unique_ptr<port::Netplay> waitingHost;
    port::Netplay::Settings hostSettings;
    bool hostedFromMenu = false;
    std::vector<int> ownFeatures;
    std::string hostNote;
    uint64_t hostNoteUntil = 0;
    bool netOn = false, localIn = false, netLate = false;
    std::string netEnded;
    port::OnlineScreen netScreen;
    port::PadInUse padInUse; // (what the player used last: the match's lines name its buttons)
    const auto matchNames = [&] {
        return port::MatchNamesOf(padInUse.Now(controls.pads[0] ? controls.pads[0] : controls.pads[1]), bindings,
                                  recomp::ActionNamed(table.table, recomp::kMenuAction.name), table.table.players, controls.pads);
    };
    uint64_t tick = 0;
    auto next = std::chrono::steady_clock::now(); // (when the next frame is due)
    bool netCoinHeld = false;
    int netResetsSeen = 0; // (Netplay::Resets, as far as the chat has said)
    int netCoinFrames = 0;
    port::FnGame netGame;
    netGame.id = gameId;
    netGame.title = title;
    {
        // (what both sides must have the same of: the sources and the translation this program is made of, whatever release it is from; the
        // game's config, which names the set's files by their checksums; and the board's state's layout and timing)
        const uint32_t made = mare::OnlineBuild();
        const char *cfg = BuiltInGameConfigText();
        uLong h = crc32(0, reinterpret_cast<const Bytef *>(cfg), static_cast<uInt>(strlen(cfg)));
        h = crc32(h, reinterpret_cast<const Bytef *>(stateHeader.data()), static_cast<uInt>(stateHeader.size()));
        const auto timing = static_cast<Bytef>(Board::kTiming);
        h = crc32(h, &timing, 1);
        for (int at = 0; at < 4; at++) { // (the same order of bytes on every machine)
            const auto byte = static_cast<Bytef>(made >> (8 * at));
            h = crc32(h, &byte, 1);
        }
        netGame.build = static_cast<uint32_t>(h);
    }
    netGame.frameSeconds = std::chrono::duration<double>(Hw::kFrameTime).count();
    netGame.mostAhead = Hw::kNetMostAhead;
    netGame.features = &features;
    netGame.keep = [&](std::vector<uint8_t> &out) {
        out.clear();
        Archive ar(out, true);
        hw.BeforeSave();
        board->Serialize(ar);
        netScores = gadgets.Scores();
    };
    netGame.putBack = [&](const std::vector<uint8_t> &in) {
        std::vector<uint8_t> data(in);
        Archive ar(data, false);
        board->Serialize(ar);
        if (!ar.Ok()) {
            return false;
        }
        hw.AfterLoad();
        hw.ToolsLost();
        gadgets.PutScores(netScores);
        return true;
    };
    // (someone has come to a match hosted from the menu: it begins from the board's reset, as one hosted from the
    // launcher does)
    netGame.coming = [&]() {
        if (waitingHost) {
            fprintf(stderr, "online: someone joined: the match starts from the board's reset\n");
            endAttract();
            if (replayRun.playing) {
                replayStop(false); // (the match is made from the player's board and features, not the replay's)
            }
            ownFeatures = features;
            menu.Close();
            stop(false);
            speed = recomp::layout::kFull;
            menu.SetSpeed(recomp::layout::kFull);
            replaying = false;
            attempt.clear();
            saveScores();
            scoresOff = true;
            net = std::move(waitingHost); // (Netplay::Waiting goes on, as the match's)
            hostedFromMenu = true;
            setHostRow(false);
        }
        resetBoard();
    };
    // (Reset game, either player's, from Esc's question: both sides at the same frame, from the same board made anew and
    // run to the title as a match begins; Netplay::AskReset)
    netGame.reset = [&]() {
        resetBoard();
        bootUnseen(net.get());
        localIn = false;
    };
    netGame.keepAt = [&](int which) { hw.NetKeep(which); };
    netGame.back = [&](int which) { hw.NetBack(which); };
    netGame.drop = [&](int which) { hw.NetDrop(which); };
    netGame.keepEarly = [&]() { hw.EarlyKeep(); };
    netGame.backEarly = [&]() { hw.EarlyBack(); };
    netGame.dropEarly = [&]() { hw.EarlyDrop(); };
    netGame.hash = [&]() {
        const uint64_t h = board->StateHash();
        return static_cast<uint32_t>(h ^ (h >> 32));
    };
    if (ThisGame().versus) {
        netGame.versus = [&]() { return ThisGame().versus(*board); };
    }
    // (what the board is given for them on its frame `at`)
    auto netHeld = [&](const uint16_t *players, uint64_t at) {
        const int me = net ? net->Local() : 0;
        static const std::vector<int> none;
        const std::vector<int> &theirs = net ? net->TheirFeatures() : none;
        return FrameControls{{Autofire(players[0] & kBoardBits, at, me == 0 ? features : theirs),
                              Autofire(players[1] & kBoardBits, at, me == 1 ? features : theirs),
                              ((players[0] & port::kStartBit) ? kSysStart1 : 0u) | ((players[1] & port::kStartBit) ? kSysStart2 : 0u) |
                                  ((players[0] & port::kCoinBit) ? kSysCoin1 : 0u) | ((players[1] & port::kCoinBit) ? kSysCoin2 : 0u)}};
    };
    // (Save all replays, online: the match from the game as rollback has it kept, and the frames both sides have the real
    // controls for)
    netGame.wantsStart = [&]() { return keepsPlays() && plays.Wants(); };
    netGame.startKept = [&](int which, uint64_t back) {
        plays.Begin(board->frame - back, board->Kept(which), replayFeatures(features), features, scores.Kept(), true);
    };
    netGame.confirmed = [&](const uint16_t *players) {
        if (!keepsPlays()) {
            playSaved(plays.End());
            return;
        }
        if (plays.Recording() && !plays.Online()) {
            plays.End();
        }
        const bool on = plays.Recording();
        playSaved(plays.Frame(on ? plays.Next() : 0, netHeld(players, on ? plays.Next() - 1 : 0).held, 0, inPlay()));
    };
    // A frame of the match: player 1's and 2's controls (their stick and buttons, Start and the coin), shown and heard
    // or run unseen and unheard (its sound dropped)
    netGame.step = [&](const uint16_t *players, bool shown) {
        // (autofire, each player's own, put in here on both sides alike by the board's frame: the controls sent are as
        // held, so the other side's guesses of them stay right; Netplay::TheirFeatures)
        const FrameControls forced = netHeld(players, board->frame);
        controls.forced = forced.held;
        controls.readThisFrame = false;
        beforeFrame();
        const auto part = perf.In(port::PerfLog::kBoard);
        const uint64_t netBoardFrom = SDL_GetTicksNS();
        if (shown) {
            hw.BeforeFrame();
            board->RunFrame();
            netLate = hw.AfterFrame(false);
        } else {
            const size_t sound = hw.Sound().size();
            hw.NetFrame();
            hw.Sound().resize(sound);
        }
        boardTime.ns += SDL_GetTicksNS() - netBoardFrom;
        boardTime.count++;
        if (!controls.readThisFrame) {
            controls.Read();
        }
        if (ThisGame().afterFrame) {
            ThisGame().afterFrame(*board, features);
        }
        controls.forced = nullptr;
    };
    // (naomi/port/online_taps.h: the stick's and buttons' changes seen while the match waits for the other player, kept
    // for the frames after it in turn, so a short tap then still counts. Always: it was a choice, Input during network
    // waits, until 2026-12-29; its other choice only lost those taps)
    port::OnlineTaps netTaps;
    port::SocdCleaner netSocd;
    constexpr uint16_t kTapBits = 0x03FF; // (the stick and the six buttons: frontend/bindings.h)
    auto netKeepTaps = [&]() {
        return net && !net->Watching() && !menu.IsOpen();
    };
    // (since when the next frame has waited for the other side, ms; 0: not waiting)
    uint64_t netStalledSince = 0;
    // (checks, tools/check_online_window.sh: MARE_TAP_IN_WAIT=BITS, in hex, pressed 5 ms into each wait and let go at 20,
    // as NAOMI's NAOMICOMP_TAP_IN_WAIT; what came of each said on stderr in its words)
    const uint16_t tapInWait = getenv("MARE_TAP_IN_WAIT") ? static_cast<uint16_t>(strtoul(getenv("MARE_TAP_IN_WAIT"), nullptr, 16) & kTapBits) : 0;
    int tapState = 0;
    uint64_t tapHad = 0;
    // (the stick and buttons held now, cleaned as the frame's are, without moving the frame's SOCD cleaner on)
    auto netStickNow = [&]() -> uint16_t {
        SDL_PumpEvents();
        static const bool none[SDL_SCANCODE_COUNT] = {};
        const bool *keys = netScreen.Typing() || netScreen.leaving ? none : SDL_GetKeyboardState(nullptr);
        port::SocdCleaner cleaner = netSocd;
        uint16_t held = static_cast<uint16_t>(port::CleanSocd(cleaner, controls.SocdMode(), port::BoundBits(table, bindings, 0, keys, controls.pads[0])) & kTapBits);
        const uint64_t waited = netStalledSince ? SDL_GetTicks() - netStalledSince : 0;
        if (tapInWait && netStalledSince && board->frame > tapHad + 3 && waited >= 5 && waited < 20) {
            held |= tapInWait;
            tapState = 1;
        } else if (tapState == 1) {
            tapState = 0; // (let go, still waiting: the whole tap was inside the wait)
            if (netStalledSince) {
                fprintf(stderr, "taps: a whole tap in the wait at frame %llu\n", static_cast<unsigned long long>(board->frame));
            }
        }
        return held;
    };
    // This side's player's controls for the match: player 1's (keys and player 1's gamepad), whichever side it plays
    auto netControls = [&]() -> uint16_t {
        SDL_PumpEvents();
        static const bool none[SDL_SCANCODE_COUNT] = {};
        const bool *keys = netScreen.Typing() || netScreen.leaving ? none : SDL_GetKeyboardState(nullptr);
        uint32_t bits = port::CleanSocd(netSocd, controls.SocdMode(), port::BoundBits(table, bindings, 0, keys, controls.pads[0])) | controls.scripted[0];
        if (netKeepTaps()) {
            bits = (bits & ~static_cast<uint32_t>(kTapBits)) | netTaps.Look(static_cast<uint16_t>(bits & kTapBits), SDL_GetTicks());
        } else {
            netTaps.Clear();
        }
        bits |= (controls.scriptedSystem & (kSysStart1 | kSysStart2)) ? port::kStartBit : 0;
        bits |= (controls.scriptedSystem & (kSysCoin1 | kSysCoin2)) ? port::kCoinBit : 0;
        const bool coin = (bits & port::kCoinBit) != 0;
        if (coin && !netCoinHeld) {
            netCoinFrames = 4; // (a coin is a pulse a few frames long)
        }
        netCoinHeld = coin;
        bits &= ~port::kCoinBit;
        if (netCoinFrames > 0) {
            netCoinFrames--;
            bits |= port::kCoinBit;
        }
        localIn = localIn || (bits & port::kStartBit);
        if (netScreen.rematch && net && net->Set().Winner() >= 0) {
            bits |= port::kRematchBit;
        }
        return static_cast<uint16_t>(bits & (kInPlayerBits | port::kRematchBit | port::kStartBit | port::kCoinBit | port::kRapidBit | port::kRapid2Bit));
    };
    FILE *netHashes = online.hashes.empty() ? nullptr : fopen(online.hashes.c_str(), "w");
    FILE *netLog = online.log.empty() ? nullptr : fopen(online.log.c_str(), "w");
    // (the Online page's Unlisted match: a match hosted here kept out of the lobby; its code alone lets anyone in)
    auto netUnlisted = [&]() {
        const size_t at = FeatureIndex("online_unlisted");
        return at < features.size() && features[at] != 0;
    };
    auto netBegin = [&](const port::Netplay::Settings &settings) {
        saveScores();
        scoresOff = true;
        port::Netplay::Settings asked = settings;
        asked.listed = asked.listed && !netUnlisted();
        netTaps.Clear();
        netStalledSince = 0;
        net = std::make_unique<port::Netplay>(asked);
        net->hashFile = netHashes;
        net->controlsLog = netLog;
        std::string why;
        if (!net->Begin(netGame, why)) {
            netEnded = why;
            fprintf(stderr, "online: %s\n", why.c_str());
        }
        netOn = false;
    };
    if (online.wanted && onePlayer) {
        fprintf(stderr, "online: %s is a game for one player: no online play\n", title.c_str());
        online.wanted = false;
    }
    if (online.wanted) {
        netBegin(online.net);
    }
    // What the launcher's Online page has, from its launcher.ini (`name`: the player's own for the lobby; `spectators`): beside
    // settings.ini or a folder up, in a collection)
    auto launcherPref = [&](const char *key) -> std::string {
        if (settingsPath.empty()) {
            return "";
        }
        namespace fs = std::filesystem;
        fs::path at = fs::path(settingsPath).parent_path();
        for (int up = 0; up < 3 && !at.empty(); up++, at = at.parent_path()) {
            std::error_code error;
            if (fs::exists(at / "launcher.ini", error)) {
                recomp::Ini prefs((at / "launcher.ini").string());
                prefs.load();
                if (!prefs.get("online", key).empty()) {
                    return prefs.get("online", key);
                }
            }
        }
        return "";
    };
    auto launcherName = [&]() { return online.net.name.empty() ? launcherPref("name") : online.net.name; };
    auto stopHosting = [&]() {
        waitingHost.reset(); // (the socket closed: the code stops working)
        setHostRow(false);
        fprintf(stderr, "online: stopped hosting\n");
    };
    auto startHosting = [&](const port::Netplay::Settings &settings) {
        waitingHost = std::make_unique<port::Netplay>(settings);
        waitingHost->hashFile = netHashes;
        waitingHost->controlsLog = netLog;
        std::string why;
        if (!waitingHost->Begin(netGame, why)) {
            waitingHost.reset();
            fprintf(stderr, "online: %s\n", why.c_str());
            hostNote = recomp::i18n::TrFormat("COULDN'T HOST: {}", {recomp::i18n::Tr(why)});
            hostNoteUntil = tick + 300;
            setHostRow(false);
            return;
        }
        hostSettings = settings;
        setHostRow(true);
    };
    // The menu's row: hosting begun (the game plays on), or stopped
    auto hostFromMenu = [&]() {
        if (waitingHost) {
            stopHosting();
            return;
        }
        endAttract(); // (the match's features are the player's own)
        if (net) {
            return; // (online already)
        }
        port::Netplay::Settings settings = online.net;
        settings.hosting = true;
        settings.solo = true;
        settings.address.clear();
        settings.name = launcherName();
        settings.listed = !settings.name.empty() && !netUnlisted();
        settings.spectators = settings.spectators || launcherPref("spectators") != "0"; // (allowed unless switched off on the launcher's Online page)
        settings.renewCode.clear();
        settings.renewSecret.clear();
        settings.invite.clear();
        settings.inviteName.clear();
        startHosting(settings);
        if (waitingHost) {
            fprintf(stderr, "online: hosting from the menu; playing alone until someone joins\n");
        }
    };
    // After a match hosted from the menu (or the wait for its player given up): the player's game alone again, as the
    // match left it, with their own features; still hosted with the same code if the other player left or dropped
    auto backToSolo = [&](bool stillHosting) {
        port::Netplay::Settings settings = hostSettings;
        if (net) {
            if (!net->code.empty()) {
                settings.renewCode = net->code.substr(0, 3) + net->code.substr(4);
                settings.renewSecret = net->Secret();
            }
            if (netOn && net->ended.empty()) {
                net->Leave();
                net->Report(true);
            }
        }
        net.reset(); // (the socket closed: the port is free for hosting again)
        netOn = false;
        netEnded.clear();
        netScreen.leaving = false;
        netGuest = false;
        if (scoresOff) {
            scoresOff = false;
            if (scores.Any()) {
                scores.PutOver(hw.ScoreRam(scoreBase), scoreBase); // (the player's own table again, not the match's)
            }
        }
        if (!ownFeatures.empty()) {
            features = ownFeatures;
            ownFeatures.clear();
        }
        hostedFromMenu = false;
        next = std::chrono::steady_clock::now();
        fprintf(stderr, "online: playing alone again%s\n", stillHosting ? ", still hosting" : "");
        if (stillHosting) {
            startHosting(settings);
        } else {
            setHostRow(false);
        }
    };
    // While no match is on (waiting, or after one has ended): the wait, the code, or why it ended, on black
    auto netWaitScreen = [&]() {
        int w = 0, h = 0;
        writingSize(w, h);
        hud.Begin(w, h, menuTurnNow(), compactMenu());
        hud.Opacity(overlayOpacity());
        hud.Font(overlayRetro());
        hud.TextSize(overlayTextSize());
        netScreen.names = matchNames();
        netScreen.Wait(hud, net.get(), netEnded, tick);
        hud.Changed();
        shown.assign(static_cast<size_t>(w) * h, 0xFF000000u);
        hud.Over(shown.data());
        show(shown, w, h);
    };

    // The board's picture made ready to show (read back, and turned with the tools' writing over it, where it is shown
    // by the CPU's way: wantPixels), and shown: by the frame's run, and again while stopped (pauseShown)
    bool shadeReading = false; // (the picture is on its way to the shader's thread: hw.StartShadeRead)
    std::vector<uint32_t> shadePicture(Hw::kWidth * Hw::kHeight); // (that thread's, between shading->Wait()s; `standing` too)
    // (the reads of the board's picture for it: which are being made, waiting or being shown. A picture has its own until it is
    // shown or a newer one took its place: Shading::ShowNewest)
    std::atomic<bool> shadeReads[Hw::kShadeReads] = {};
    std::shared_ptr<int> shadeRead;
    // (whether pictures go to that thread without waiting for the ones before. Not with VSync or paced by the screen: there the
    // screen's refresh is what the game waits for. MARE_SHADE_WAIT=1: always waited for, to compare;
    // and as fast as it goes, --frames, which measures the shader's part too)
    const bool shadeWaits = getenv("MARE_SHADE_WAIT") != nullptr;
    bool shadeNewest = false;
    struct ShadeDone {
        std::unique_ptr<port::Shading> &shading;
        ~ShadeDone() {
            if (shading) {
                shading->Wait(); // (the pictures it draws from go before it does)
            }
        }
    } shadeDone{shading};
    auto turnPicture = [&](bool wantPixels) {
        // (a shader with a thread of its own: the picture only asked for here, and waited for there; once the one before is
        // shown, where each is to be)
        shadeReading = shading && shading->Threaded() && useGpu && !wantPixels;
        shadeNewest = shadeReading && !shadeWaits && !(stopAfter && !realTime) && !shading->Vsync() && !shading->keepLast && windowShotNow.empty();
        if (shading && !shadeNewest) {
            shading->Wait();
        }
        if (shadeReading) {
            // (a free one: at most one is being shown and one waits)
            int which = 0;
            while (which < Hw::kShadeReads - 1 && shadeReads[which].load(std::memory_order_acquire)) {
                which++;
            }
            shadeReads[which].store(true);
            shadeRead = std::shared_ptr<int>(new int(which), [&shadeReads](int *p) {
                shadeReads[*p].store(false, std::memory_order_release);
                delete p;
            });
            hw.StartShadeRead(which);
        } else if (wantPixels || shading) {
            readScreen(picture.data());
        }
        if (wantPixels) {
            if (hud.Any()) {
                // (with words over it, the picture is made their size, in the shape shown)
                turnedW = hud.width;
                turnedH = hud.height;
                TurnTo(picture.data(), turnNow(), turnedW, turnedH, turned);
                hud.Over(turned.data());
            } else {
                Turn(picture.data(), turnNow(), 1, turned, turnedW, turnedH);
            }
        }
    };
    auto presentPicture = [&]() {
        if (shading) {
            // Through the shader: the board's picture as it sends it, the shader's drawing then stood up (the lines
            // along the game's own, as on the cabinet's turned monitor); or (Scanline direction: Horizontal, or Auto on
            // a screen wider than tall) stood up first, so the lines run across the screen. The tools' writing over it, not through the shader
            const int turn = turnNow();
            touchLayer();
            if (!shadeNewest) {
                shading->Wait();
                shading->keepLast = !windowShotNow.empty();
            }
            // (Auto: across on a screen wider than tall, the cabinet's way on one shaped like the cabinet's)
            int ow = 0, oh = 0;
            SDL_GetWindowSizeInPixels(window, &ow, &oh);
            const int lines = linesAt < features.size() ? features[linesAt] : 0;
            const bool across = lines == 2 || (lines == 0 && ow > oh); // (Auto 0, Vertical 1, Horizontal 2)
            const bool stand = across && turn;
            if (!shadeReading) {
                shadePicture = picture;
            }
            auto made = [&, stand, turn, reading = std::move(shadeRead)](int &w, int &h) -> const uint32_t * {
                    if (reading && !hw.EndShadeRead(*reading, shadePicture.data())) {
                        return nullptr;
                    }
                    if (stand) {
                        Turn(shadePicture.data(), turn, 1, standing, w, h);
                        return standing.data();
                    }
                    w = Hw::kWidth;
                    h = Hw::kHeight;
                    return shadePicture.data();
                };
            if (shadeNewest) {
                shading->ShowNewest(std::move(made), place(), stand ? 0 : turn / 90);
            } else {
                shading->ShowLater(std::move(made), place(), stand ? 0 : turn / 90);
            }
            shadeRead = nullptr;
            shadeReading = false;
            if (!windowShotNow.empty()) {
                shadedShot();
            }
        } else if (useGpu) {
            touchLayer();
            hw.PresentScreen(turnNow(), place());
        } else {
            show(turned, turnedW, turnedH);
        }
    };
    auto presentRepeat = [&]() {
        if (shading) {
            shading->Repeat();
        } else if (useGpu) {
            hw.PresentScreen(turnNow(), place());
        } else if (renderer && texture) {
            const SDL_FRect to = place();
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderClear(renderer);
            SDL_RenderTexture(renderer, texture, nullptr, &to);
            if (touchTexture) {
                SDL_RenderTexture(renderer, touchTexture, nullptr, nullptr);
            }
            SDL_RenderPresent(renderer);
        }
    };
    auto presentBlack = [&](bool sync) {
        if (shading) {
            shading->ShowBlack(sync);
        } else if (useGpu) {
            hw.gpu.PresentBlack();
        } else if (renderer) {
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderClear(renderer);
            SDL_RenderPresent(renderer);
        }
    };
    FILE *pictures = pictureLog.empty() ? nullptr : fopen(pictureLog.c_str(), "w");
    const auto frameTime = Hw::kFrameTime;
    // (for pipelined BFI: the black subframes for the previous lit frame are presented right before the next lit frame,
    // so the game's CPU/GPU work runs during the lit refresh and the presenter/shader runs during the black refresh)
    bool bfiNeedBlack = false;
    double hostShown = 0;
    next = std::chrono::steady_clock::now();
    // The FPS counter (Display): frames handed to the screen, counted over the last half second (as Soulcalibur II's)
    const size_t fpsAt = FeatureIndex("fps_counter");
    const size_t vsyncAt = FeatureIndex("display_vsync");
    uint64_t fpsFrom = SDL_GetTicksNS();
    unsigned fpsFrames = 0;
    double fpsRate = 0;
    // The Frame time graph (recomp-common/frame_time.h): each frame's work, told where the frame has been shown
    recomp::FrameTimeGraph frameTimeGraph;
    const size_t frameTimeAt = FeatureIndex(port::kFrameTimeGadget.name);
    // (a gadget beside the picture where the window has room, frontend/gadget_panels.h; over it, top right, where not)
    gadgets.frameTime.title = "FRAME TIME";
    gadgets.frameTime.high = recomp::FrameTimeGraph::kPanelHeight;
    gadgets.frameTime.paint = [&frameTimeGraph](uint32_t *pixels, int width, int height, int x, int y, int w, const port::GadgetPanels &panels) {
        const recomp::FrameTimeGraph::Letters letters{[&panels](const std::string &s) { return panels.Wide(s); },
                                                      [&panels](float at, float top, const std::string &s, uint32_t colour) { panels.Words(at, top, s, colour); }};
        frameTimeGraph.DrawPanel(pixels, width, height, x, y, w, "FRAME TIME", &letters);
    };
    uint64_t lastShownAt = 0; // (the last frame handed to the screen at the board's pace, for the FPS gadget)
    // The open menu answers a finger itself, the touch controls on or off (with them off and no gamepad, it is the only
    // way back to them): a finger put down on it chooses the row under it, lifted where it went down does what a click
    // does there, and slid up or down moves through the rows a row at a time. A finger on one of the touch controls'
    // buttons is still theirs (Menu closes it, the first two choose and go back). What it chose is done in the loop,
    // not where the finger was read (which can be in the game's read of its controls)
    std::vector<recomp::Menu::Chosen> menuTaps;
    struct MenuFinger {
        SDL_FingerID id = 0;
        bool down = false, slid = false;
        float x0 = 0, y0 = 0, stepY = 0;
    } menuFinger;
    touch.before = [&](const SDL_Event &e, float windowX, float windowY) {
        const recomp::sdl::MenuPlace at = menuPlace();
        // (where the finger is in the menu's own picture, through its turn: a slide is up or down the menu as it stands)
        float x = 0, y = 0;
        at.ToMenu(windowX, windowY, x, y);
        auto tell = [&](recomp::MenuMouse what) {
            if (at.w > 0 && at.h > 0) {
                menuTaps.push_back(menu.Mouse(what, x, y));
            }
        };
        if (e.type == SDL_EVENT_FINGER_DOWN) {
            if (net || !menu.IsOpen() || touch.OnButton(windowX, windowY)) {
                return false;
            }
            menuFinger = {e.tfinger.fingerID, true, false, x, y, y};
            tell(recomp::MenuMouse::Move);
            return true;
        }
        if (!menuFinger.down || e.tfinger.fingerID != menuFinger.id) {
            return false;
        }
        if (e.type == SDL_EVENT_FINGER_MOTION) {
            // (a row's worth of sliding, about a twentieth of the menu's height, is a row)
            const float row = std::max(1.0f, at.height / 20.0f);
            menuFinger.slid = menuFinger.slid || std::hypot(x - menuFinger.x0, y - menuFinger.y0) > row * 0.5f;
            for (; menu.IsOpen() && menuFinger.slid && y - menuFinger.stepY <= -row; menuFinger.stepY -= row) {
                tell(recomp::MenuMouse::WheelDown);
            }
            for (; menu.IsOpen() && menuFinger.slid && y - menuFinger.stepY >= row; menuFinger.stepY += row) {
                tell(recomp::MenuMouse::WheelUp);
            }
            return true;
        }
        menuFinger.down = false;
        if (e.type == SDL_EVENT_FINGER_UP && !menuFinger.slid && menu.IsOpen()) {
            tell(recomp::MenuMouse::Click);
        }
        return true;
    };
    const bool aheadKeep = !getenv("MARE_NO_AHEAD_KEEP");
    // ---- Run-ahead's Auto (frontend/auto_ahead.h): the frames ahead as this machine keeps up, from 0 to 2, chosen at
    // each frame's end for the frames from the next on. MARE_AHEAD_LOG=1: each change said, with why;
    // MARE_AHEAD_FORCE_CYCLE=N (a check's): the level 0, 2, 1, 0, 1, 2 by turns, changed every N frames, whatever
    // the time
    mare::AutoAhead autoAhead(std::chrono::duration<double, std::milli>(Hw::kFrameTime).count());
    bool autoWas = false;
    const int aheadCycle = getenv("MARE_AHEAD_FORCE_CYCLE") ? atoi(getenv("MARE_AHEAD_FORCE_CYCLE")) : 0;
    const bool aheadLog = getenv("MARE_AHEAD_LOG") != nullptr;
    uint64_t boardNsTop = 0, boardNsSeen = 0, boardCountSeen = 0;
    const size_t earlyFrameAt = FeatureIndex(ToolkitFeature::EarlyFrame);
    auto earlyFrameOn = [&]() { return earlyFrameAt < features.size() && features[earlyFrameAt] != 0; };
    auto hideable = [&]() { return lag.game > 0 ? lag.game - 1 : -1; };
    // (the frames ahead as set: the setting's, or Auto's level, capped at what can be hidden)
    auto aheadSet = [&]() {
        const int set = features[FeatureIndex(ToolkitFeature::RunAhead)];
        return mare::AheadFrames(set, autoAhead.Level(), hideable());
    };
    struct Early {
        bool started = false, pending = false;
        uint64_t before = 0, read = 0;
        uint32_t readPads[3] = {};
        uint16_t netRead = 0;
        size_t attemptSize = 0, replaySize = 0;
        uint64_t frames = 0, agains = 0;
        uint64_t aheadNs = 0; // (how long before its turn the frame being run was started)
    } early;
    auto earlySettle = [&]() {
        if (early.pending) {
            early.pending = false;
            hw.EarlyDrop();
        }
        if (net) {
            net->SendHeld();
        }
    };
    auto anyAutofire = [&]() {
        const auto &all = AllFeatures();
        for (size_t i = 0; i < features.size() && i < all.size(); i++) {
            if (features[i] != 0 && all[i].name.rfind("autofire_", 0) == 0) {
                return true;
            }
        }
        return false;
    };
    // (a mode under way to its beginning, or a session keeping more than the board: asked, never told a frame has passed)
    auto gameKeepsMore = [&]() { return ThisGame().keepsMore ? ThisGame().keepsMore() : ThisGame().unseen && ThisGame().unseen(*board, features) >= 0; };
    auto earlyMay = [&]() {
        return !checkVideo && !paused && !menu.IsOpen() && speed == recomp::layout::kFull && !booting &&
               !gameKeepsMore() &&
               !replaying && !replayRun.playing && !plays.Wants() && !rollbackTest && !attract &&
               !(controls.touch && controls.touch->Shown()) && !anyAutofire();
    };
    // (the scripted controls, --press and --system, as they are at frame `f`: checks)
    // (MARE_PRESS_SPREAD=1, a check's: a press or a release comes at some moment of the time since the last frame read the controls, another
    // one each frame, as a player's does, not at that time's beginning: until then the controls are the frame before's)
    static const bool pressSpread = getenv("MARE_PRESS_SPREAD") != nullptr;
    auto scriptReadAt = std::chrono::steady_clock::now(); // (when a frame last read them)
    auto scriptAt = [&](uint64_t f, bool waiting = false) {
        if (waiting && pressSpread && f > 0) {
            const uint64_t part = (f * 0x9E3779B97F4A7C15ull) >> 32; // (0 to 1 of a frame, over 2^32)
            const auto comes = std::chrono::nanoseconds(static_cast<int64_t>(static_cast<double>(hw.FrameTime().count()) * static_cast<double>(part) / 4294967296.0));
            f -= std::chrono::steady_clock::now() < scriptReadAt + comes;
        }
        controls.scripted[0] = controls.scripted[1] = controls.scriptedSystem = 0;
        for (const Held &h : held) {
            if (f >= h.from && f < h.from + h.count) {
                (h.player < 0 ? controls.scriptedSystem : controls.scripted[h.player]) |= h.bits;
            }
        }
    };
    // (whether the board may run on kept: run-ahead 1 or 2 and nothing else wanting the game's own frames, or the board. Rewind
    // doesn't while it only keeps its moments: the board as it was before the first frame ahead is the game's own frame)
    auto aheadFree = [&]() {
        const bool toolsOn = features[FeatureIndex(ToolkitFeature::PracticePoint)] || features[FeatureIndex(ToolkitFeature::FastForward)];
        return aheadKeep && !earlyFrameOn() && !checkVideo && !paused && !menu.IsOpen() &&
               speed == recomp::layout::kFull && !toolsOn && !rollbackTest && !replaying && !net && !waitingHost &&
               !replayWanted && !replayRun.recording && !replayRun.playing && !plays.Wants() &&
               !attract && !booting && !gameKeepsMore();
    };
    // (One frame less in a game with one picture runs the whole next frame for it: that is a frame of run-ahead's, and kept as one where the
    // board may run on, so it costs no second frame for each shown. With two or more ahead there is no place left to keep it in)
    auto lessAhead = [&]() { return ThisGame().onePicture && hw.OneFrameLess() > 0 && aheadSet() < 2 && aheadFree() ? 1 : 0; };
    auto aheadAll = [&]() { return aheadSet() + lessAhead(); };
    auto aheadKeepable = [&]() { return (aheadAll() == 1 || aheadAll() == 2) && aheadFree(); };
    // (one frame ahead run as the game's own would be, kept before it is run: aheadKept)
    double aheadFrameNs = 0; // (a frame ahead's time, as run lately: whether there is time for them before the frame)
    // `shown`: the last of them, whose picture is; the others' are never seen, and not made
    auto aheadRun = [&](const uint32_t held[3], bool shown) {
        const auto part = perf.In(port::PerfLog::kAhead);
        const auto from = std::chrono::steady_clock::now();
        AheadKept::Frame f;
        f.place = aheadKept.frames.empty() ? 0 : 1 - aheadKept.frames.back().place;
        std::copy(held, held + 3, f.held);
        hw.NetKeep(f.place);
        uint32_t given[3] = {held[0], held[1], held[2]};
        controls.forced = given;
        controls.forcedAutofire = true;
        controls.readThisFrame = false;
        beforeFrame();
        const size_t soundBefore = hw.Sound().size();
        hw.BeforeFrame();
        board->noPicture = !shown;
        board->RunFrame();
        f.late = hw.AfterFrame(false);
        board->noPicture = false;
        f.after = board->frame;
        if (plays.Recording() && f.after > plays.Start()) {
            f.part = board->StateHashPart(static_cast<uint32_t>((f.after - plays.Start() - 1) % kReplayParts), kReplayParts);
        }
        if (states) {
            f.frame = board->frame;
            f.hash = board->StateHash();
        }
        if (!controls.readThisFrame) {
            controls.Read();
        }
        if (ThisGame().afterFrame) {
            ThisGame().afterFrame(*board, features);
        }
        controls.forced = nullptr;
        controls.forcedAutofire = false;
        f.sound.assign(hw.Sound().begin() + static_cast<std::ptrdiff_t>(soundBefore), hw.Sound().end());
        hw.Sound().resize(soundBefore);
        aheadKept.frames.push_back(std::move(f));
        const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count());
        aheadFrameNs = aheadFrameNs == 0 ? ns : std::max(ns, aheadFrameNs * 0.9 + ns * 0.1); // (a busy frame counts at once)
        boardTime.ns += static_cast<uint64_t>(ns);
        boardTime.count++;
    };
    // ---- Run-ahead's frames run again early (MARE_NO_AHEAD_EARLY=1: never): in the wait for the next frame, the
    // controls are looked at every half millisecond; when they are no longer those the frames ahead were run with, the
    // board is put back and they are run again with the controls as they are now, as the next frame would have to, as
    // many as there is time for. At that frame, if the controls are still those, its frame is taken as kept and only
    // what is missing is run, the one frame more at least: a change of the stick costs less work at the frame than
    // run-ahead's frames and one more. The same frames, picture and sound: they are what the next frame
    // would run with those controls, and are run again there as ever if the controls have changed once more
    const bool aheadEarlyOn = !getenv("MARE_NO_AHEAD_EARLY");
    // (MARE_AHEAD_EARLY_LATE=1, a check's: the controls looked at only in the wait's last millisecond, and the frames
    // run again there whatever the time: nearly every early run goes past the frame's time)
    const bool aheadEarlyLateTest = getenv("MARE_AHEAD_EARLY_LATE") != nullptr;
    uint64_t aheadEarly = 0, aheadEarlyLate = 0;
    uint64_t presentNs = 0, presentWaitNs = 0; // (the last frame's present, and its wait for the display)
    uint64_t aheadPastNs = 0; // (an early run's time past the frame's: the frame's own time, as the port's)
    auto waitAhead = [&](std::chrono::steady_clock::time_point until) {
        const int ahead = aheadAll();
        const auto slice = std::chrono::microseconds(500);
        for (;;) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= until) {
                return;
            }
            if (aheadEarlyOn && !aheadKept.frames.empty() && static_cast<int>(aheadKept.frames.size()) <= ahead &&
                (!aheadEarlyLateTest || now + std::chrono::milliseconds(1) >= until)) {
                scriptAt(frameCount, true);
                uint32_t held[3] = {};
                // (one frame at a time, the controls looked at again before each. The next frame has to run what is missing anyway, so
                // one goes past the frame's time rather than wait for it: counted in its time. But with a quarter of one left at
                // least, not in the last moment before the controls are read)
                const auto need = std::chrono::nanoseconds(static_cast<int64_t>(aheadFrameNs * 0.25));
                if (aheadFrameNs > 0 && (now + need < until || aheadEarlyLateTest) && controls.Sample(held) && aheadKeepable()) {
                    const bool changed = !std::equal(held, held + 3, aheadKept.frames.front().held);
                    if (changed) {
                        hw.NetBack(aheadKept.frames.front().place);
                        for (const AheadKept::Frame &f : aheadKept.frames) {
                            hw.NetDrop(f.place);
                        }
                        aheadKept.frames.clear();
                        aheadEarly++;
                    }
                    if (static_cast<int>(aheadKept.frames.size()) < ahead) {
                        aheadRun(held, static_cast<int>(aheadKept.frames.size()) + 1 == ahead);
                        const auto done = std::chrono::steady_clock::now();
                        if (done > until) {
                            aheadEarlyLate++;
                            aheadPastNs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(done - until).count());
                        }
                        continue;
                    }
                }
            }
            const auto to = std::min(until, std::chrono::steady_clock::now() + slice);
            if (awake::Mode() >= 2 || (awake::Mode() == 1 && to > until - std::chrono::milliseconds(3))) {
                awake::SpinWhile([&]() { return std::chrono::steady_clock::now() >= to; });
            } else {
                std::this_thread::sleep_until(to);
            }
        }
    };
    // A look's next frame in the spare time before `until`, if it fits, with time left over to run the frames ahead again should
    // the controls change after it. Not known yet how long one takes: only into half a frame's time or more
    auto lagSpare = [&](std::chrono::steady_clock::time_point until) {
        lagPacedAt = frameCount;
        if (!lag.due) {
            return;
        }
        const double ahead = aheadKept.frames.empty() ? 0 : aheadFrameNs * (static_cast<double>(aheadKept.frames.size()) * 1.25 - 1);
        const double half = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(Hw::kFrameTime).count()) / 2;
        const auto need = std::chrono::nanoseconds(static_cast<int64_t>(lookTime.Need(half) + std::max(ahead, 0.0)));
        const auto from = std::chrono::steady_clock::now();
        if (from + need >= until) {
            return;
        }
        const int step = lag.look;
        lagTurn();
        const auto done = std::chrono::steady_clock::now();
        if (step && lag.look != step) { // (a frame was run; the last one's picture only looked at is shorter)
            lagInSpare++;
            if (lag.look) {
                const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(done - from).count());
                lookTime.Ran(ns);
            }
        }
        if (done > until) {
            aheadPastNs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(done - until).count());
            lagPast = true;
        }
    };
    // The CRT picture (the menu's command: recomp-common's crt_picture.h): a test grid in place of the game, which doesn't
    // run meanwhile; the player's presses its own
    recomp::sdl::CrtPictureAdjust crtPicture;
    std::vector<uint32_t> crtGrid;
    auto crtPress = [&](recomp::sdl::CrtAction action) {
        using Result = recomp::sdl::CrtPictureAdjust::Result;
        const Result result = crtPicture.Press(action, SDL_GetTicksNS());
        if (result == Result::Kept) {
            recomp::sdl::SaveCrtGeometry(crtPicture.Now());
            if (crtPicture.Applied() != crtPicture.Now()) {
                arcade.SetGeometry(crtPicture.Now());
            }
        } else if (result == Result::Cancelled && crtPicture.Applied() != crtPicture.Was()) {
            arcade.SetGeometry(crtPicture.Was());
        }
        if (result != Result::Open) {
            next = std::chrono::steady_clock::now();
            arcade.Menu(); // (its time not the game's)
        }
    };
    // (an event of the CRT picture's: true where it took it)
    auto crtEvent = [&](const SDL_Event &ev) {
        using recomp::sdl::CrtAction;
        if (ev.type == SDL_EVENT_KEY_DOWN) {
            switch (ev.key.scancode) {
            case SDL_SCANCODE_LEFT: crtPress(CrtAction::Left); break;
            case SDL_SCANCODE_RIGHT: crtPress(CrtAction::Right); break;
            case SDL_SCANCODE_UP: crtPress(CrtAction::Up); break;
            case SDL_SCANCODE_DOWN: crtPress(CrtAction::Down); break;
            case SDL_SCANCODE_Q: crtPress(CrtAction::Narrower); break;
            case SDL_SCANCODE_E: crtPress(CrtAction::Wider); break;
            case SDL_SCANCODE_DELETE: case SDL_SCANCODE_BACKSPACE: crtPress(CrtAction::Reset); break;
            case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: if (!ev.key.repeat) crtPress(CrtAction::Keep); break;
            case SDL_SCANCODE_ESCAPE: if (!ev.key.repeat) crtPress(CrtAction::Cancel); break;
            default: break;
            }
            return true;
        }
        if (ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            switch (ev.gbutton.button) {
            case SDL_GAMEPAD_BUTTON_DPAD_LEFT: crtPress(CrtAction::Left); break;
            case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: crtPress(CrtAction::Right); break;
            case SDL_GAMEPAD_BUTTON_DPAD_UP: crtPress(CrtAction::Up); break;
            case SDL_GAMEPAD_BUTTON_DPAD_DOWN: crtPress(CrtAction::Down); break;
            case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: crtPress(CrtAction::Narrower); break;
            case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: crtPress(CrtAction::Wider); break;
            case SDL_GAMEPAD_BUTTON_WEST: crtPress(CrtAction::Reset); break;
            case SDL_GAMEPAD_BUTTON_SOUTH: crtPress(CrtAction::Keep); break;
            case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_BACK: crtPress(CrtAction::Cancel); break;
            default: break;
            }
            return true;
        }
        return ev.type == SDL_EVENT_KEY_UP || ev.type == SDL_EVENT_GAMEPAD_BUTTON_UP || ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION ||
               ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN || ev.type == SDL_EVENT_MOUSE_BUTTON_UP || ev.type == SDL_EVENT_TEXT_INPUT;
    };
    recomp::QuitPress quitPress; // (Quit to launcher: true once as its key or button goes down)
    recomp::QuitPress menuPress; // (Open the menu, the same way: the player's own key or button for it)
    // Set up buttons (recomp-common's button_panel.h; the Controls page's command): the panel over the picture, the menu
    // open beneath; drawn each frame (what is held lights up, the button asked for blinks)
    recomp::sdl::ButtonSetup buttonSetup;
    auto drawSetup = [&]() {
        refitMenu();
        if (menuTurnNow() != menuTurn) {
            standMenu();
        }
        if (!menuTurn) {
            shown = frozen;
            buttonSetup.Draw(shown.data(), frozenW, frozenH, SDL_GetTicks(), compactMenu(), port::TheMenuLetters());
            return;
        }
        menuOwn = menuUnder;
        buttonSetup.Draw(menuOwn.data(), menuW, menuH, SDL_GetTicks(), compactMenu(), port::TheMenuLetters());
        shown.resize(frozen.size());
        recomp::turn::TurnPixels(menuOwn.data(), menuW, menuH, menuTurn, shown.data());
    };
    // The steps: the stick's four ways, the game's buttons (as many as game.cfg's `buttons` names, by those
    // names; the board's four without them), Start, and the coin, each by its place in the table
    auto buttonSetupSteps = [&]() {
        const auto at = [&](const char *name) {
            for (int i = 0; i < table.table.count; i++) {
                if (!strcmp(table.table.actions[i].name, name)) {
                    return i;
                }
            }
            return -1;
        };
        const std::string named = config.count("buttons") ? config["buttons"] : "";
        const int count = named.empty() ? port::kButtons
                                        : std::min<int>(port::kButtons, static_cast<int>(std::count(named.begin(), named.end(), '|')) + 1);
        std::vector<std::string> names, labels;
        std::vector<int> buttons;
        for (int b = 0; b < count; b++) {
            const int action = at(port::kBoundActions[port::kFirstButton + b].name);
            const std::string name = action >= 0 ? table.table.actions[action].title : "";
            // (on the key, in capitals: a word of up to five letters whole, a longer one's first four, two words or more
            // their first letters as a fighting game's LP and MP: Full auto FA, Guard barrier GB; Button C as C)
            std::string label;
            if (name.compare(0, 7, "Button ") == 0) {
                label = name.substr(7);
            } else if (name.find(' ') == std::string::npos) {
                label = name.size() <= 5 ? name : name.substr(0, 4);
            } else {
                for (size_t w = 0; w < name.size(); w = name.find(' ', w) == std::string::npos ? name.size() : name.find(' ', w) + 1) {
                    label += name[w];
                }
            }
            for (char &c : label) {
                c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
            }
            names.push_back(name);
            labels.push_back(label);
            buttons.push_back(action);
        }
        const int directions[4] = {at("up"), at("down"), at("left"), at("right")};
        return std::make_pair(recomp::sdl::SixButtonSteps(names, labels, directions, buttons, at("start"), at("coin")), count);
    };
    // (whose a gamepad is: the players' own; a check's made-up one is the first player's)
    constexpr SDL_JoystickID kTestPad = 4242;
    auto setupPlayerOf = [&](SDL_JoystickID id) {
        for (int p = 0; p < 2; p++) {
            if (controls.pads[p] && SDL_GetGamepadID(controls.pads[p]) == id) {
                return p;
            }
        }
        return !setupTests.empty() && id == kTestPad ? 0 : -1;
    };
    auto startButtonSetup = [&]() {
        auto [steps, count] = buttonSetupSteps();
        buttonSetup.Start(
            std::move(steps), 2, setupPlayerOf,
            [&](int player, bool gamepad, int action) {
                return gamepad ? recomp::sdl::PanelInput{bindings.pad[player][action].button, bindings.pad[player][action].axis, SDL_SCANCODE_UNKNOWN}
                               : recomp::sdl::PanelInput{-1, -1, bindings.key[player][action]};
            },
            // (up to three in one row, as on the cabinet's panel; a fourth under the first, as on a Japanese cabinet's two
            // rows of three, so that the keys keep the width for their names)
            count <= 3 ? recomp::sdl::PanelLayout{std::max(count, 1), 1} : recomp::sdl::PanelLayout{});
    };
    // (an event while it is open: true where it took it. What it sets goes into the bindings at once and into settings.ini,
    // as the launcher's Controllers page keeps it)
    auto buttonSetupEvent = [&](const SDL_Event &ev) {
        switch (ev.type) {
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: case SDL_EVENT_TEXT_INPUT:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_MOUSE_WHEEL:
            break;
        default:
            return false; // (a window's, a gamepad coming or going, quitting: as always)
        }
        const recomp::sdl::MenuPlace where = menuPlace();
        const recomp::sdl::ButtonSetup::Result result = buttonSetup.Event(ev, window, &where);
        if (result == recomp::sdl::ButtonSetup::Result::Done) {
            const bool gamepad = buttonSetup.Gamepad();
            const auto changed = recomp::sdl::ApplyButtonSetup(bindings, table.table, buttonSetup.Player(), gamepad, buttonSetup.Given(),
                                                                [&](int action) { return port::ToolAction(table, action); });
            if (!changed.empty() && !settingsPath.empty()) {
                recomp::Ini file(settingsPath);
                file.load();
                for (const auto &[player, action] : changed) {
                    file.set(recomp::BindingSection(gamepad, player), table.table.actions[action].name,
                             gamepad ? recomp::PadText(bindings.pad[player][action]) : recomp::KeyText(bindings.key[player][action]));
                }
                file.save();
            }
            menu.Note(changed.empty() ? "Your buttons are as they were." : "Your buttons are set.");
            if (!setupTests.empty()) {
                fprintf(stderr, "setup-test: kept, %zu changed\n", changed.size());
            }
        }
        return true;
    };
    recomp::StatePresses statePresses; // (Save state, Load state, the slot before and after: the player's keys or buttons)
    // (one of those, or F5, F9, F6 and F7: as the menu's rows, and a word on the picture of the slot it was)
    auto stateKey = [&](unsigned press) {
        if (!menuConfigured) {
            ownMenuRow();
            shaderSettingsRows();
            menu.Configure(menuConfig); // (the menu's slot words need its slotInfo, before it is first opened)
            menuConfigured = true;
        }
        auto upper = [](std::string words) { // (the picture's writing has capitals alone)
            for (char &c : words) {
                c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
            }
            return words;
        };
        const int slot = menu.Slot();
        if (press & recomp::kStateSave) {
            saveState(slot);
            menu.ForgetSlots();
            say(recomp::i18n::TrFormat("STATE SAVED  SLOT {}", {std::to_string(slot)}));
        } else if (press & recomp::kStateLoad) {
            say(recomp::i18n::TrFormat(loadState(slot) ? "STATE LOADED  SLOT {}" : "NO STATE IN SLOT {}", {std::to_string(slot)}));
        } else if (press & (recomp::kStateSlotPrev | recomp::kStateSlotNext)) {
            menu.SetSlot(slot + (press & recomp::kStateSlotNext ? 1 : -1));
            say(upper(menu.SlotLine(menu.Slot())));
        }
    };
    // (the states written since the last look: what the menu says of their slots read again, and one that could not be
    // written, a full disk's, said)
    auto stateResults = [&]() {
        for (const port::StateSaver::Result &result : stateSaver.Results()) {
            menu.ForgetSlots();
            if (!result.saved) {
                stateScores.erase(result.slot);
                say("STATE NOT SAVED");
                if (menu.IsOpen()) {
                    menu.Note("The state could not be saved.");
                }
            }
        }
    };
    // The mouse pointer hidden while it is still (recomp-common's idle_cursor.h), kept while something takes the mouse
    recomp::sdl::IdleMouse idleMouse;
    // The countdown over the held picture, for the menu's and rewind's: draws it, shows it and waits a frame's time, the
    // game's own clock started over (this time is not the game's)
    auto showResuming = [&](uint64_t left) {
        touch.Read(false); // (a tap in the countdown is over with it, as it would be in play)
        lag.pressedAt = 0; // (a press in it waits for the game, not for the port)
        int w = 0, h = 0;
        writingSize(w, h);
        hud.Begin(w, h, menuTurnNow(), compactMenu());
        hud.Opacity(overlayOpacity());
        hud.Font(overlayRetro());
        hud.TextSize(overlayTextSize());
        hud.Text(0.5f, 0.45f, 0, recomp::i18n::TrFormat("RESUMING IN {}", {std::to_string(left)}), 0xFFB469FFu); // (pink: red in the low byte)
        hud.Changed();
        hw.SetOverlay(hud);
        if (shading) {
            shading->SetOverlay(hud.pixels.data(), hud.width, hud.height);
        }
        turnPicture(!useGpu && !shading);
        presentPicture();
        SDL_Delay(16);
        next = std::chrono::steady_clock::now();
        arcade.Menu(); // (held: as the menu's time)
    };
    // What a Controls row waiting for a key or button heard (control_rows.h), said on the menu's bottom line
    auto rowAnswered = [&](port::ControlRows::Heard heard, const std::string &said) {
        if (heard == port::ControlRows::Heard::Refused) {
            const bool pad = controls.pads[0] || controls.pads[1];
            menu.Note(recomp::i18n::Tr(said.c_str()) + std::string("   ") + recomp::i18n::Tr(pad ? "Hold B: unchanged." : "Esc: unchanged."));
        } else if (heard != port::ControlRows::Heard::Nothing) {
            bindListening = false;
            setHostRow(commandsHosting); // (the rows say what each action has now)
            menu.Note(heard == port::ControlRows::Heard::Cancelled ? std::string(recomp::i18n::Tr("Unchanged."))
                      : heard == port::ControlRows::Heard::Already ? said
                                                                   : controlRows.Row(bindPlayer, bindAction));
        }
    };
    padScript.look = [&]() { return menu.IsOpen() ? menu.Line() : std::string("menu closed"); };
    padScript.Attach();
    while (running) {
        if (bindListening && menu.IsOpen()) {
            rowAnswered(controlRows.Held(bindPlayer, bindAction), {}); // (B or X held long enough)
        }
        {
            // (a check's virtual gamepad: this turn's press, and the window's picture when it asks)
            bool quit = false;
            padScript.Turn(windowShotNow, quit, frameCount);
            running = running && !quit;
        }
        idleMouse.Frame(menu.IsOpen() || buttonSetup.IsOpen() || crtPicture.IsOpen() || netScreen.leaving || netScreen.Typing());
        const uint64_t workCpuFrom = ThreadCpuNs();
        const uint64_t waitedFrom = port::waits::shownNs;
        const uint64_t workFrom = SDL_GetTicksNS() - aheadPastNs; // (with an early run's time past the frame's)
        port::waits::frameBegunNs = workFrom;
        [[maybe_unused]] const uint64_t pastNs = aheadPastNs;
        perf.Begin();
        perf.Move(lagPast ? port::PerfLog::kReadout : port::PerfLog::kAhead, aheadPastNs);
        aheadPastNs = 0;
        lagPast = false;
        lag.due = false;
        // (checks: a slow machine made of this one, FRAME:MS, so long more of work in every frame from that one on; NAOMI's NAOMICOMP_TEST_SLOW)
        static const char *const slowBy = getenv("MARE_TEST_SLOW");
        static const uint64_t slowFrom = slowBy ? strtoull(slowBy, nullptr, 10) : 0;
        static const double slowNs = slowBy && strchr(slowBy, ':') ? atof(strchr(slowBy, ':') + 1) * 1e6 : 0;
        while (slowNs > 0 && frameCount >= slowFrom && !paused && static_cast<double>(SDL_GetTicksNS() - workFrom) < slowNs) {
        }
        // (CPU use while waiting, frontend/keep_awake.h: Full (0), Light (1), Off (2); Light is Full with run-ahead's 2
        // frames or more, and with Auto, whatever its level: its measure is the machine at its speed, frontend/auto_ahead.h)
        {
            static const size_t keepAwakeAt = FeatureIndex(std::string("keep_awake"));
            const int chosen = keepAwakeAt < features.size() ? features[keepAwakeAt] : 0;
            const int runAhead = features[FeatureIndex(ToolkitFeature::RunAhead)];
            awake::Use(chosen == 2 ? 0 : chosen == 0 || (net == nullptr && (mare::RunAheadFrames(runAhead) >= 2 || runAhead == mare::kRunAheadAuto)) ? 2 : 1);
        }
        boardNsTop = boardTime.ns; // (the board's frames run in this frame's time: Auto's)
        // (run-ahead's kept frame: taken as the game's next, or the board put back, before anything else of the loop
        // can touch the board)
        if (!aheadKept.frames.empty()) {
            const auto part = perf.In(port::PerfLog::kAhead);
            scriptAt(frameCount);
            scriptReadAt = std::chrono::steady_clock::now();
            uint32_t now[3] = {};
            const bool quiet = controls.Sample(now);
            AheadKept::Frame &first = aheadKept.frames.front();
            if (quiet && aheadKeepable() && std::equal(now, now + 3, first.held)) {
                hw.NetDrop(first.place); // (the game's own frame is now the one after it)
                aheadKept.took = std::move(first);
                aheadKept.frames.pop_front();
                aheadKept.taken = true;
                aheadKept.kept++;
            } else {
                hw.NetBack(first.place); // (the game's own frame, as it was before the first frame ahead)
                for (const AheadKept::Frame &f : aheadKept.frames) {
                    hw.NetDrop(f.place);
                }
                aheadKept.frames.clear();
                aheadKept.again++;
            }
        }
        // (another preset chosen in the open menu: its Shader settings rows, now that the menu has done with the choice)
        if (shaderRowsStale && menu.IsOpen()) {
            shaderSettingsRows();
            menu.Configure(menuConfig);
        }
        if (netOn) {
            online.Press(frameCount);
        }
        const bool leavingBefore = netScreen.leaving;
        if (pauseTestAt && (paused ? --pauseTestLoops == 0 : frameCount == pauseTestAt)) {
            SDL_Event p{};
            p.type = SDL_EVENT_KEY_DOWN;
            p.key.scancode = SDL_SCANCODE_P;
            SDL_PushEvent(&p);
            pauseTestAt = paused ? 0 : pauseTestAt;
        }
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (preview) {
                running = running && e.type != SDL_EVENT_QUIT; // (a preview takes no keys or buttons: they are the launcher's)
                continue;
            }
            idleMouse.Event(e);
            padInUse.Event(e);
            if (net && e.type != SDL_EVENT_QUIT && e.type != SDL_EVENT_GAMEPAD_ADDED && e.type != SDL_EVENT_GAMEPAD_REMOVED &&
                e.type != SDL_EVENT_JOYSTICK_ADDED) {
                // (online: the chat and Esc's "Leave the match?" in a match; Esc gives up the wait, or closes after it)
                if (netOn) {
                    bool leave = false;
                    netScreen.Event(e, *net, window, tick, leave);
                    if (netScreen.resetAsked) {
                        netScreen.resetAsked = false;
                        net->AskReset();
                    }
                    if (leave && hostedFromMenu) {
                        backToSolo(false); // (a match hosted from the menu: the player's game goes on alone)
                    } else if (leave) {
                        running = false;
                    }
                } else if ((e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) ||
                           (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)) {
                    if (hostedFromMenu) {
                        backToSolo(false);
                    } else {
                        running = false;
                    }
                }
                continue;
            }
            if (buttonSetup.IsOpen() && buttonSetupEvent(e)) {
                continue; // (Set up buttons: every key and gamepad event its own until it closes)
            }
            if (bindListening && !menu.IsOpen()) {
                bindListening = false; // (the menu gone from under it)
            }
            if (bindListening) {
                // (a Controls row waits: the next key or button is the action's, control_rows.h)
                bool taken = false;
                std::string said;
                rowAnswered(controlRows.Listen(e, bindPlayer, bindAction, taken, said), said);
                answerHeld = true;
                if (taken) {
                    continue;
                }
            }
            if (touch.Event(e)) {
                continue; // (a finger: the touch controls')
            }
            if (viewer.IsOpen() && !menu.IsOpen()) {
                // (a replay playing: the viewer's own keys, and the mouse on its bar)
                if (viewerControls.Event(e, viewer)) {
                    continue;
                }
                float x = 0, y = 0;
                int wheel = 0;
                port::ReplayViewer::Mouse what{};
                if (port::ReplayControls::MouseOf(e, what, x, y, wheel)) {
                    recomp::sdl::MenuPlace over = menuPlace();
                    over.width = over.height = 1; // (fractions of the picture)
                    const float density = SDL_GetWindowPixelDensity(window);
                    over.ToMenu(x * (density > 0 ? density : 1.0f), y * (density > 0 ? density : 1.0f), x, y);
                    if (viewer.MouseAt(what, x, y, wheel)) {
                        toggleMenu();
                    }
                    continue;
                }
            }
            if (crtPicture.IsOpen() && crtEvent(e)) {
                continue;
            }
            // Hotkeys: while the menu asks for one (H or Y on an option's row) the key or button pressed is the answer, any
            // but those that play the game or this program's own; in the game (not online: the match decides its options)
            // a hotkey steps its option, as a change in the menu does (the Shader, the Screen follow at this frame's end)
            if (menu.IsOpen() && menu.Listening() >= 0) {
                bool changed = false;
                const bool answered = recomp::sdl::HotkeyListen(e, menu, hotkeys, hotkeyIds, hotkeyTaken, changed);
                if (changed && !settingsPath.empty()) {
                    recomp::Ini ini(settingsPath);
                    ini.load();
                    ini.set("menu", "hotkeys", hotkeys.Save());
                    ini.save();
                }
                if (answered) {
                    continue;
                }
            } else if (kHotkeys && !menu.IsOpen() && !net && hotkeys.Any() && !hotkeys.Find(recomp::sdl::HotkeyOf(e)).empty()) {
                if (!menuConfigured) {
                    ownMenuRow();
                    shaderSettingsRows();
                    menu.Configure(menuConfig); // (the menu's options, for Step, before it is first opened)
                    menuConfigured = true;
                }
                std::string said = recomp::sdl::HotkeyPress(e, menu, hotkeys, hotkeyIds);
                if (!said.empty()) {
                    for (char &c : said) {
                        c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
                    }
                    port::LogLine(stderr, "hotkey: %s\n", said.c_str());
                    say(said);
                    continue;
                }
            }
            recomp::Menu::Chosen clicked;
            if (e.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (menu.IsOpen() && recomp::sdl::MouseEvent(e, window, menuPlace(), menu, clicked)) {
                handleChosen(clicked); // (the mouse over the menu: the menu's picture shown into place())
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && !menu.IsOpen() && recomp::sdl::EscQuits(e.key.scancode)) {
                running = false; // (started from the launcher's Big Picture: Esc goes back to it)
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && recomp::sdl::MenuKey(e.key.scancode, tabFree)) {
                toggleMenu();
            } else if (e.type == SDL_EVENT_KEY_DOWN && menu.IsOpen()) {
                // (the menu's buttons are asked as held, below)
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
                       (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
                if (shading) {
                    shading->Wait();
                }
                goFullScreen(window, !isFullScreen(window));
            } else if (e.type == SDL_EVENT_KEY_DOWN && keyBound(e.key.scancode)) {
                // (a key the player has given to the game does only that)
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_P) {
                stop(!paused);
            } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_O) {
                if (paused) {
                    steps++; // (held: frame after frame)
                } else {
                    stop(true);
                }
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F5) {
                stateKey(recomp::kStateSave);
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F9) {
                stateKey(recomp::kStateLoad);
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F8) {
                replayAsk(e.key.mod & SDL_KMOD_SHIFT ? 2 : 1); // (F8: Record replay or its end; Shift+F8: Play replay)
            } else if (e.type == SDL_EVENT_KEY_DOWN && (e.key.scancode == SDL_SCANCODE_F6 || e.key.scancode == SDL_SCANCODE_F7)) {
                stateKey(e.key.scancode == SDL_SCANCODE_F7 ? recomp::kStateSlotNext : recomp::kStateSlotPrev);
            } else if (e.type == SDL_EVENT_KEY_DOWN && (e.key.scancode == SDL_SCANCODE_MINUS || e.key.scancode == SDL_SCANCODE_EQUALS)) {
                // (slower, faster: the menu's Speed row's speeds)
                const int now = menu.Speed() < 0 ? recomp::layout::kFull : menu.Speed();
                menu.SetSpeed(std::clamp(now + (e.key.scancode == SDL_SCANCODE_EQUALS ? 1 : -1), 0, recomp::layout::kSpeedCount - 1));
                speed = menu.Speed() < 0 ? recomp::layout::kFull : menu.Speed();
                say(recomp::i18n::TrFormat("SPEED {}", {recomp::i18n::Tr(std::string(recomp::layout::SpeedOf(speed).name))}));
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.scancode == SDL_SCANCODE_F12) {
                if (e.key.mod & SDL_KMOD_SHIFT) {
                    saveScene(); // (Shift+F12: the scene export's Save scene)
                } else if (e.key.mod & SDL_KMOD_CTRL) {
                    sceneClip(); // (Ctrl+F12: Record clip, or its end)
                } else {
                    screenshot();
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                if (recomp::sdl::MenuButton(static_cast<SDL_GamepadButton>(e.gbutton.button))) {
                    toggleMenu();
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                seatPad(e.gdevice.which);
            } else if (e.type == SDL_EVENT_JOYSTICK_ADDED) {
                // (one SDL has no mapping for, given a generic one: a gamepad from now on, SDL may not say so itself)
                if (recomp::MapUnknownJoystick(e.jdevice.which) || SDL_IsGamepad(e.jdevice.which)) {
                    seatPad(e.jdevice.which);
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                for (auto &p : seats) {
                    if (p && SDL_GetGamepadID(p) == e.gdevice.which) {
                        SDL_CloseGamepad(p);
                        p = nullptr;
                    }
                }
                seated();
            }
            if (((e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) && !menu.IsOpen() && !lag.pressedAt &&
                lagOn()) {
                lag.pressedAt = e.common.timestamp; // (the input lag readout: the port's part)
            }
        }
        // (the menu's taps, taken with the fingers: menuFinger)
        for (const recomp::Menu::Chosen &chosen : menuTaps) {
            handleChosen(chosen);
        }
        menuTaps.clear();
        // Quit to launcher, a key or button of the Controllers page's (nothing until one is chosen): quits as the menu's
        // Quit game does (not while the menu asks for a hotkey: that press is the answer)
        {
            int keyCount = 0;
            const bool *quitKeys = SDL_GetKeyboardState(&keyCount);
            if (quitPress.Step(!(menu.IsOpen() && menu.Listening() >= 0) && !buttonSetup.IsOpen() &&
                               recomp::QuitHeld(bindings, table.table, quitKeys, keyCount, controls.pads))) {
                keepPicture();
                running = false;
            }
            // (Open the menu, a key or button of the Controllers page's too: opens and closes it as Esc does)
            if (menuPress.Step(!(menu.IsOpen() && menu.Listening() >= 0) && !buttonSetup.IsOpen() &&
                               recomp::MenuActionHeld(bindings, table.table, quitKeys, keyCount, controls.pads))) {
                if (!net) {
                    toggleMenu();
                } else if (netOn && !netScreen.Typing() && netScreen.leaving == leavingBefore) {
                    netScreen.leaving = !netScreen.leaving; // (in a match, "Leave the match?" as Esc asks it; not if the press answered it)
                }
            }
            // (Save state, Load state, the slot before and after: alone, not online nor with the menu open)
            const unsigned statePress = statePresses.Step(bindings, table.table, quitKeys, keyCount, controls.pads);
            if (statePress && !net && !menu.IsOpen()) {
                stateKey(statePress);
            }
            stateResults();
        }
        // (what the game's buttons are before the menu's are asked: a press that closes it is not among the last frame's)
        const uint32_t heldBefore[2] = {menu.IsOpen() ? controls.HostBits(0) : 0u, menu.IsOpen() ? controls.HostBits(1) : 0u};
        // The menu's buttons (not in an online match's screens, which have the events above): Start and Select together
        // open it and close it; in it, what is newly pressed, and the arrows again and again while held
        if (!net) {
            // (the touch controls' Menu opens it, and closes it)
            if (buttonSetup.IsOpen()) {
                menuRepeat.Step(menuHeld()); // (the panel has its own buttons: the menu's are not asked, nor its chord)
            } else if (touch.TakeMenuPress()) {
                toggleMenu();
            } else if (chord.Step(controls.pads, 2)) {
                toggleMenu();
            } else if (menu.IsOpen() && (bindListening || answerHeld)) {
                // (a Controls row waits, or what was pressed for it is still held: not also the menu's)
                const unsigned held = menuHeld();
                menuRepeat.Step(held);
                answerHeld = answerHeld && (held != 0 || bindListening);
            } else if (menu.IsOpen() && !chord.held) {
                if (const unsigned pressed = menuRepeat.Step(menuHeld())) {
                    handleChosen(menu.Buttons(pressed));
                }
            }
        } else if (netOn && !netScreen.Typing() && chord.Step(controls.pads, 2)) {
            // (in a match, Start and Select together ask "Leave the match?" as Esc does, and take it back: a gamepad whose
            // Guide Steam has, with no other menu button, can still leave)
            netScreen.leaving = !netScreen.leaving;
        }
        followShader();
        if (!shaderProblem.empty()) {
            // (a preset that couldn't be drawn: why, over the picture for ten seconds, and in the menu if it is open)
            say(shaderProblem);
            noteFrames = 600;
            if (menu.IsOpen()) {
                menu.Note(shaderProblem);
            }
            shaderProblem.clear();
        }
        followShape();
#ifndef __ANDROID__
        // (the Arcade monitor page's screen or resolution, or the Display page's Full screen as, changed: the menu can put
        // the first back to off; the window to that screen, full screen in that mode: ArcadeScreen::Follow's work, with the
        // borderless window too)
        {
            static recomp::sdl::ArcadeChoices shown = arcadeChoices();
            static bool shownBorderless = borderlessChosen();
            const recomp::sdl::ArcadeChoices now = arcadeChoices();
            if (now.screen != shown.screen || now.mode != shown.mode || now.switchres != shown.switchres || now.monitor != shown.monitor ||
                borderlessChosen() != shownBorderless) {
                const bool full = isFullScreen(window);
                goFullScreen(window, false);
                if (now.screen != shown.screen) {
                    recomp::sdl::CentreOnScreen(window, now.screen);
                }
                arcade.SetFullscreen(window, now, false); // (the mode kept for full screen; a mode Switchres made taken back)
                goFullScreen(window, full);
                SDL_SyncWindow(window);
                shown = now;
                shownBorderless = borderlessChosen();
            }
        }
#endif
        bfi.Follow(window, bfiMode(), arcadeChoices().mode != recomp::sdl::ArcadeMode::Off);
        if (!running) {
            break;
        }
        if (rendererAt < features.size() && features[rendererAt] != rendererNoted) {
            rendererNoted = features[rendererAt];
            if (rendererNoted != rendererAtStart) {
                say("RENDERER: WHEN THE GAME STARTS AGAIN"); // (the menu's change, used at the next start)
            }
        }
        if (beginNowAt && frameCount == beginNowAt && ThisGame().beginNow) {
            beginNowAt = 0;
            beginWanted = true;
        }
        if (commandAt && frameCount == commandAt && ThisGame().command) {
            commandAt = 0;
            gameCommandWanted = commandAtWhich;
        }
        const bool attractNow = attractWanted || (attractAt && frameCount == attractAt);
        if (replayRun.playing && !netOn && (beginWanted || gameCommandWanted >= 0 || resetWanted || attractNow)) {
            replayStop(false); // (the new board is made from the player's, with their EEPROM, flash and features, not the replay's)
        }
        if (beginWanted && !netOn) {
            if (ThisGame().command) {
                ThisGame().command(-1); // (the game itself at the stage: no mode)
            }
            ThisGame().beginNow(); // (the board made anew is run on unseen to the stage: Game::unseen)
            resetWanted = true;
        }
        beginWanted = false;
        if (gameCommandWanted >= 0 && !netOn) {
            if (!ThisGame().commandInPlace || !ThisGame().commandInPlace(*board, gameCommandWanted)) {
                ThisGame().command(gameCommandWanted); // (an alternative mode begun: the board made anew is run to it)
                resetWanted = true;
            }
        }
        gameCommandWanted = -1;
        if (replayWanted == 3 && netOn) {
            replayWanted = 0; // (Record from power-on: not online)
        }
        resetWanted = resetWanted || replayWanted == 3;
        if (resetWanted) {
            resetWanted = false;
            controls.testFrames = 0; // (a press still under way is not the new board's)
            endAttract();
            resetBoard();
        }
        if (exportAt && frameCount == exportAt && hasPictures) {
            wantExport();
        }
        if (attractNow && !netOn) {
            // (attract mode: no other mode, the board started again with no coin in)
            if (ThisGame().command) {
                ThisGame().command(-1);
            }
            endAttract();
            beginAttract();
            resetBoard();
            say("ATTRACT MODE  START OR A COIN ENDS IT");
        }
        attractWanted = false;
        controls.online = netOn;
        tick++;
        // Hosting from the menu: the row chosen (or --net-menu-host's frame), and the wait for a player kept going while
        // the game is played (when one comes, netGame.coming makes the wait the match's: `net`)
        if (hostWanted || (netMenuHostAt && frameCount == netMenuHostAt && !net && !waitingHost)) {
            hostWanted = false;
            hostFromMenu();
        }
        if (waitingHost) {
            std::string why;
            port::Netplay *host = waitingHost.get();
            if (host->Waiting(netGame, why) < 0 && waitingHost.get() == host) {
                port::LogLine(stderr, "online: stopped hosting: %s\n", why.c_str());
                hostNote = recomp::i18n::TrFormat("STOPPED HOSTING: {}", {recomp::i18n::Tr(why)});
                hostNoteUntil = tick + 300;
                stopHosting();
            }
        }
        if (net && !netOn && hostedFromMenu && !net->Found() && netEnded.empty()) {
            // (the one who came went quiet before the match began: the player's own game again, still hosted)
            port::LogLine(stderr, "online: the other player went quiet before the match began; still hosting\n");
            waitingHost = std::move(net);
            scoresOff = false; // (no match was played: the board is the player's, made anew)
            hostedFromMenu = false;
            if (!ownFeatures.empty()) {
                features = ownFeatures;
                ownFeatures.clear();
            }
            setHostRow(true);
        }
        if (net && !netOn) {
            // (the wait for the other player; the match begins when Waiting says so)
            std::string why;
            const int state = netEnded.empty() ? net->Waiting(netGame, why) : 0;
            if (state == 0 && netEnded.empty() && net->Hosting() && !net->Crossed().empty() && !net->Found()) {
                // (the invited player had invited this one to the same game at about the same moment: their match is
                // joined, this one let go, so that the two don't both wait for the other)
                port::Netplay::Settings joining = online.net;
                joining.hosting = false;
                joining.address = net->Crossed();
                joining.invite.clear();
                joining.from.clear();
                joining.inviteName.clear();
                joining.listed = false;
                joining.renewCode.clear();
                joining.renewSecret.clear();
                online.net = joining;
                net.reset(); // (the socket closed, and the service's question about the code no longer asked)
                netBegin(joining);
                continue;
            }
            if (state < 0 && hostedFromMenu) {
                port::LogLine(stderr, "online: %s\n", why.c_str());
                hostNote = recomp::i18n::TrFormat("STOPPED HOSTING: {}", {recomp::i18n::Tr(why)});
                hostNoteUntil = tick + 300;
                backToSolo(false);
                continue;
            } else if (state < 0) {
                netEnded = why;
                port::LogLine(stderr, "online: %s\n", why.c_str());
            } else if (state > 0) {
                if (ThisGame().command) {
                    ThisGame().command(-1); // (no training session, nor other mode, in a match)
                }
                netOn = true;
                netResetsSeen = 0;
                netScreen.Began();
                netGuest = !net->Hosting();
                localIn = false;
                if (net->Watching()) {
                    localIn = true; // (a viewer has the host's game as it is: no boot to run, and no one to start)
                } else {
                    bootUnseen(net.get()); // (straight to the title, as the host has it: both sides alike)
                }
                frameCount = 0;
                // (this player wanted a side and hasn't it: the other wanted it too, and the host picked at random)
                if (const int wanted = net->SideWanted(); wanted && net->SidesByPreference() && !net->Watching() && net->Local() != wanted - 1) {
                    netScreen.Told(recomp::i18n::Tr(wanted == 1 ? "Both players wanted player 1, so the sides were picked at random: you're player 2."
                                                                  : "Both players wanted player 2, so the sides were picked at random: you're player 1."),
                                   tick);
                }
                port::LogLine(stderr, "online: player 1 %s, player 2 %s\n", net->Name(0).empty() ? "(no name)" : net->Name(0).c_str(),
                        net->Name(1).empty() ? "(no name)" : net->Name(1).c_str());
            }
            if (!netOn) {
                if (stopAfter && !netEnded.empty()) {
                    running = false;
                }
                netWaitScreen();
                SDL_Delay(16);
                next = std::chrono::steady_clock::now();
                continue;
            }
            next = std::chrono::steady_clock::now();
        }
        if (netOn) {
            netScreen.Hear(*net, tick);
            netScreen.rematch = netScreen.rematch || (online.rematch && net->Set().Winner() >= 0);
            if (!online.say.empty() && frameCount == online.sayAt) {
                netScreen.Said(*net, online.say, tick);
            }
            if (!net->Ready()) {
                if (!net->ended.empty()) {
                    // (the match is over: a host waits for the other player again with the same code, and a joiner whose
                    // connection dropped goes back to the host; the two then begin again from the board's reset)
                    port::LogLine(stderr, "online: %s\n", net->ended.c_str());
                    net->Report(true);
                    if (hostedFromMenu) {
                        // (a match hosted from the menu: the player's game goes on alone, still hosted if the other
                        // player left or dropped)
                        hostNote = net->ended;
                        hostNoteUntil = tick + 300;
                        backToSolo(net->left || net->lost);
                        continue;
                    }
                    const bool again = !stopAfter && !net->Watching() && (net->Hosting() ? net->left || net->lost : net->lost);
                    if (again) {
                        port::Netplay::Settings settings = online.net;
                        if (net->Hosting() && !net->code.empty()) {
                            settings.renewCode = net->code.substr(0, 3) + net->code.substr(4);
                            settings.renewSecret = net->Secret();
                        }
                        net.reset(); // (the socket closed: the port is free again)
                        if (settings.hosting) {
                            resetBoard();
                        }
                        netBegin(settings);
                    } else {
                        netEnded = net->ended;
                        netOn = false;
                    }
                    continue;
                }
                // (waiting a tick: the other side's controls are too far behind, or this side is ahead of it in time. The
                // controls looked at each millisecond of it, so that a tap made meanwhile is kept for the frames after it;
                // the network's own ticks as they were, a frame apart)
                if (!netStalledSince) {
                    netStalledSince = SDL_GetTicks();
                }
                next += frameTime;
                while (std::chrono::steady_clock::now() < next) {
                    const uint16_t held = netStickNow();
                    if (netKeepTaps()) {
                        netTaps.Look(held, SDL_GetTicks());
                    }
                    std::this_thread::sleep_until(std::min(next, std::chrono::steady_clock::now() + std::chrono::milliseconds(1)));
                }
                continue;
            }
        }
        // Set up buttons asked for in the menu: over it, the menu open beneath (the game stands still)
        if (buttonSetupAsked) {
            buttonSetupAsked = false;
            if (!net && menu.IsOpen()) {
                startButtonSetup();
            }
        }
        if (buttonSetup.IsOpen() && (net || !menu.IsOpen())) {
            buttonSetup = recomp::sdl::ButtonSetup(); // (the menu gone from under it: a match begun, say)
        }
        // The CRT picture asked for in the menu: the menu closed, the grid in place of the game (which doesn't run)
        if (crtPictureAsked) {
            crtPictureAsked = false;
            if (menu.IsOpen()) {
                menu.Close();
            }
            if (net) {
                say("NOT IN AN ONLINE MATCH"); // (the game goes on under the menu there: no grid in its place)
            } else {
                crtPicture.Start(arcade.Geometry());
            }
        }
        if (crtPicture.IsOpen()) {
            recomp::sdl::CrtGeometry due;
            if (crtPicture.Due(SDL_GetTicksNS(), due)) {
                arcade.SetGeometry(due);
            }
            crtGrid.assign(static_cast<size_t>(Hw::kWidth) * Hw::kHeight, 0);
            crtPicture.Draw(crtGrid.data(), Hw::kWidth, Hw::kHeight, port::TheMenuLetters());
            show(crtGrid, Hw::kWidth, Hw::kHeight);
            SDL_Delay(8);
            next = std::chrono::steady_clock::now();
            arcade.Menu();
            continue;
        }
        if (menu.IsOpen()) {
            setVsync(false);
            bfiNeedBlack = false;
            controls.menuHeld[0] = heldBefore[0];
            controls.menuHeld[1] = heldBefore[1];
            menuWasOpen = true;
            if (buttonSetup.IsOpen()) {
                drawSetup();
            } else {
                drawMenu();
            }
            followSideArt(); // (Side art and its rows changed in the menu: seen at once, beside it)
            show(shown, frozenW, frozenH);
            SDL_Delay(16);
            next = std::chrono::steady_clock::now();
            arcade.Menu(); // (the menu's time is not the game's: the rates measured, and the frame delay, start again)
            pauseShown = !paused; // (stopped, the picture comes back from under the menu)
            continue;
        }
        if (menuWasOpen) {
            menuWasOpen = false;
            controls.MenuClosed();
            viewerControls.Begin();
            const int seconds = resumeCountdownAt < features.size() ? features[resumeCountdownAt] : 0;
            resumeAt = seconds > 0 ? SDL_GetTicksNS() + static_cast<uint64_t>(seconds) * 1000000000ull : 0;
            resumeAfterRewind = false; // (after the menu, its own countdown alone)
        }
        controls.FollowHeldOver();
        if (netOn || paused || board->frame == 0) {
            resumeAt = 0; // (nothing to be ready for: a match, which waits for nobody, a game stopped, a board just made anew)
        }
        if (resumeAt && resumeAfterRewind) {
            // (rewind's countdown ends where the player does something with the game: rewind again, which goes on
            // further back, a tool, or the board moved by a state loaded or the like)
            SDL_PumpEvents();
            const bool *keys = SDL_GetKeyboardState(nullptr);
            const uint32_t toolBits = controls.scripted[0] | controls.scripted[1] |
                                      (port::BoundBits(table, bindings, 0, keys, controls.pads[0]) & ~controls.heldOver[0]) |
                                      (port::BoundBits(table, bindings, 1, keys, controls.pads[1]) & ~controls.heldOver[1]);
            if ((toolBits & (port::kRewindBit | port::kPointBackBit | port::kPointSetBit | port::kReplayBit | port::kFastBit)) ||
                board->frame != resumeFrame || replayRun.playing) {
                resumeAt = 0;
            }
        }
        if (resumeAt) {
            const uint64_t now = SDL_GetTicksNS();
            if (now < resumeAt) {
                showResuming((resumeAt - now + 999999999ull) / 1000000000ull); // (the seconds still to wait)
                continue;
            }
            resumeAt = 0;
        }
        if (!resumeAt) {
            resumeAfterRewind = false;
        }
        if (stepTestAt && frameCount == stepTestAt && !paused) {
            fprintf(stderr, "step test: stopped at frame %llu, %llu frames on one at a time\n", static_cast<unsigned long long>(frameCount),
                    static_cast<unsigned long long>(stepTestLeft));
            stop(true);
        }
        if (paused && viewer.IsOpen() && !stepTestAt) {
            stop(false); // (a replay has its own)
        }
        if (paused) {
            // (--step-test: a frame on at a time, then on as before)
            if (stepTestAt && !steps) {
                if (stepTestLeft) {
                    stepTestLeft--;
                    steps = 1;
                } else {
                    fprintf(stderr, "step test: on again at frame %llu\n", static_cast<unsigned long long>(frameCount));
                    stop(false);
                    stepTestAt = 0;
                }
            }
            // (fast forward's controls go on by a frame while stopped: held, frame after frame after a moment)
            SDL_PumpEvents();
            const bool *keys = SDL_GetKeyboardState(nullptr);
            const bool stepping = ((port::BoundBits(table, bindings, 0, keys, controls.pads[0]) |
                                    port::BoundBits(table, bindings, 1, keys, controls.pads[1])) & port::kFastBit) != 0;
            stepHeld = stepping ? stepHeld + 1 : 0;
            if (stepHeld == 1 || (stepHeld > 24 && stepHeld % 4 == 0)) {
                steps++;
            }
        }
        if (paused && !steps && (!stopAfter || stepTestAt || pauseTestLoops)) {
            if (!pauseShown) {
                // (the frame shown again, with its number: the game's own frame, as run-ahead's are not shown stopped)
                pauseShown = true;
                int w = 0, h = 0;
                writingSize(w, h);
                hud.Begin(w, h, menuTurnNow(), compactMenu());
                hud.Opacity(overlayOpacity());
                hud.Font(overlayRetro());
                hud.TextSize(overlayTextSize());
                hud.Note(recomp::i18n::TrFormat("STOPPED  FRAME {}", {std::to_string(frameCount)}).c_str());
                hud.Changed();
                hw.SetOverlay(hud);
                if (shading) {
                    shading->SetOverlay(hud.pixels.data(), hud.width, hud.height);
                }
                turnPicture(!useGpu && !shading);
                presentPicture();
            }
            SDL_Delay(16);
            next = std::chrono::steady_clock::now();
            arcade.Menu(); // (stopped: as the menu's time)
            continue;
        }
        steps -= steps > 0;

        if (!drags.empty()) {
            int ow = 0, oh = 0;
            SDL_GetWindowSizeInPixels(window, &ow, &oh);
            for (const Drag &d : drags) {
                const uint64_t end = d.from + d.count + d.hold;
                if (frameCount >= d.from && frameCount <= end) {
                    const float t = std::min(1.0f, static_cast<float>(frameCount - d.from) / static_cast<float>(d.count));
                    const float x = (d.x0 + (d.x1 - d.x0) * t) * ow, y = (d.y0 + (d.y1 - d.y0) * t) * oh;
                    touch.Scripted(frameCount == d.from ? SDL_EVENT_FINGER_DOWN : frameCount == end ? SDL_EVENT_FINGER_UP : SDL_EVENT_FINGER_MOTION, x,
                                   y);
                }
            }
            if (const std::string steering = touch.Steering(); !steering.empty()) {
                printf("drag %llu: %s%s\n", static_cast<unsigned long long>(frameCount), steering.c_str(), touchAutoShot ? (" [" + touch.TopLabel() + "]").c_str() : "");
            }
        }
        controls.scripted[0] = controls.scripted[1] = controls.scriptedSystem = 0;
        for (const Held &h : held) {
            if (frameCount >= h.from && frameCount < h.from + h.count) {
                (h.player < 0 ? controls.scriptedSystem : controls.scripted[h.player]) |= h.bits;
            }
        }
        // (attract mode: ended by Start or a coin, before the frame, so that the frame reads them as the game's)
        if (attract) {
            SDL_PumpEvents();
            const bool *keys = SDL_GetKeyboardState(nullptr);
            const uint32_t bits = port::BoundBits(table, bindings, 0, keys, controls.pads[0]) | port::BoundBits(table, bindings, 1, keys, controls.pads[1]) |
                                  (controls.touch ? controls.touch->Read(false) : 0u);
            if ((bits & (port::kStartBit | port::kCoinBit)) || controls.coinFrames > 0 ||
                (controls.scriptedSystem & (kSysStart1 | kSysStart2 | kSysCoin1))) {
                endAttract();
                say("ATTRACT MODE ENDED");
            }
        }
        controls.attract = attract || preview;
        // The training tools' buttons (either player's), each only with its feature on
        const bool pointOn = features[FeatureIndex(ToolkitFeature::PracticePoint)] != 0;
        const bool rewindOn = features[FeatureIndex(ToolkitFeature::Rewind)] != 0;
        const bool fastOn = features[FeatureIndex(ToolkitFeature::FastForward)] != 0;
        uint32_t tools = controls.scripted[0] | controls.scripted[1];
        if (pointOn || rewindOn || fastOn) {
            SDL_PumpEvents();
            const bool *keys = SDL_GetKeyboardState(nullptr);
            tools |= (port::BoundBits(table, bindings, 0, keys, controls.pads[0]) & ~controls.heldOver[0]) |
                     (port::BoundBits(table, bindings, 1, keys, controls.pads[1]) & ~controls.heldOver[1]);
        }
        const uint32_t toolsAll = tools;
        tools &= (pointOn ? port::kPointBackBit | port::kPointSetBit : 0) | (rewindOn ? port::kRewindBit : 0) | (fastOn ? port::kFastBit : 0);
        tools |= pointOn ? toolsAll & port::kReplayBit : 0;
        if (viewer.IsOpen()) {
            tools = 0; // (a replay has its own)
        }
        // A game being run unseen to where a mode begins (the game says so, and with what controls): the loading
        // screen in its place, no sound, as fast as the machine goes
        const int unseenBits = ThisGame().unseen ? ThisGame().unseen(*board, features) : -1;
        const bool unseen = unseenBits >= 0;
        if (unseen) {
            unseenControls = {{static_cast<uint32_t>(unseenBits) & 0xFFFFu, 0,
                                (unseenBits & kUnseenStart ? kSysStart1 : 0u) | (unseenBits & kUnseenStart2 ? kSysStart2 : 0u) | (unseenBits & kUnseenCoin ? kSysCoin1 : 0u)}};
            if (unseenFrames++ == 0 && audio) {
                SDL_ClearAudioStream(audio);
                if (music) {
                    SDL_ClearAudioStream(music); // (the custom soundtrack's too: it takes up where the game is)
                }
            }
        } else if (unseenFrames) {
            // (there: this is where practice begins, and past the boot, however soon it was)
            unseenFrames = 0;
            booting = false;
            if (pointOn) {
                hw.PointSet();
                pointScores = gadgets.Scores();
                attempt.clear();
                say("PRACTICE POINT SET HERE");
            }
            next = std::chrono::steady_clock::now();
        }
        // (straight to the title: until the board's frame there; turned off meanwhile, the picture comes back at once)
        if (booting && (netOn || !skipBoot() || board->frame >= titleFrame)) {
            booting = false;
            next = std::chrono::steady_clock::now();
        }
        const uint32_t bootControls[3] = {controls.scripted[0], controls.scripted[1], controls.scriptedSystem};
        if (paused) {
            tools &= ~port::kFastBit; // (stopped, fast forward's controls go on by a frame: not faster)
        }
        const bool fast = (tools & port::kFastBit) != 0;
        if (fast && !unseen) {
            note = recomp::i18n::Tr("FAST FORWARD");
            noteFrames = 2;
        }
        const uint32_t toolsPressed = tools & ~toolsBefore;
        toolsBefore = tools;
        if (!rewindOn && !replayRun.playing && timeline.Begun()) {
            timeline.Clear();
        }
        if (!pointOn && point.IsSet()) {
            point.Clear();
        }
        if (toolsPressed & port::kPointSetBit) {
            timed("point set", [&] { hw.PointSet(); });
            pointScores = gadgets.Scores();
            attempt.clear();
            replaying = false;
            say("PRACTICE POINT SET");
        }
        if ((toolsPressed & port::kReplayBit) && point.IsSet()) {
            // (the attempt just made, or the one being replayed again)
            if (!replaying) {
                replay.swap(attempt);
            }
            hw.PointBack();
            gadgets.PutScores(pointScores, true);
            attempt.clear();
            replayAt = 0;
            replaying = !replay.empty();
            if (audio) {
                SDL_ClearAudioStream(audio);
                if (music) {
                    SDL_ClearAudioStream(music); // (the custom soundtrack's too: it takes up where the game is)
                }
            }
        }
        if (toolsPressed & port::kPointBackBit) {
            if (point.IsSet()) {
                timed("point back", [&] { hw.PointBack(); });
                gadgets.PutScores(pointScores, true);
                if (audio) {
                    SDL_ClearAudioStream(audio);
                    if (music) {
                        SDL_ClearAudioStream(music); // (the custom soundtrack's too: it takes up where the game is)
                    }
                }
                if (!replaying && !attempt.empty()) {
                    replay.swap(attempt);
                }
                attempt.clear();
                replaying = false;
                say("BACK TO THE PRACTICE POINT");
            } else {
                say("NO PRACTICE POINT SET YET");
            }
        }
        // Rewind: while held, a moment further back every other frame (three times the speed of play, backwards)
        const bool rewinding = (tools & port::kRewindBit) != 0;
        if (rewinding) {
            if (!aheadKept.frames.empty()) {
                // (the frames ahead are not where the game is: back from its own frame)
                hw.NetBack(aheadKept.frames.front().place);
                for (const AheadKept::Frame &f : aheadKept.frames) {
                    hw.NetDrop(f.place);
                }
                aheadKept.frames.clear();
            }
            rewindFrom = rewindHeld == 0 ? board->frame : rewindFrom;
            if (rewindHeld++ % 2 == 0) {
                bool went = false;
                timed("step back", [&] { went = hw.TimelineStepBack(); });
                rewoundMoments += went && rewindHeld > 1;
                if (went) {
                    aheadKept.taken = false; // (the frame just taken is gone back over)
                }
            }
            char words[48];
            snprintf(words, sizeof words, "REWIND  -%.1f s", rewoundMoments * kMomentFrames / 60.0);
            note = words;
            noteFrames = 2;
            if (audio) {
                SDL_ClearAudioStream(audio);
                if (music) {
                    SDL_ClearAudioStream(music); // (the custom soundtrack's too: it takes up where the game is)
                }
            }
            hw.Sound().clear();
        } else {
            // (let go after rewinding: the countdown, if the Training page has one, before the game goes on; not online,
            // not in a replay file's playback, not stopped. The frame this pass would run waits for it)
            const int choice = rewindCountdownAt < features.size() ? features[rewindCountdownAt] : 0;
            static const int kRewindCountdownSeconds[] = {0, 1, 3, 5};
            const int seconds = choice > 0 && choice < 4 ? kRewindCountdownSeconds[choice] : 0;
            const bool countdown = rewindHeld > 0 && seconds > 0 && rewindOn && !netOn && !paused && !replayRun.playing;
            if (rewindHeld > 0) {
                // (in game.log: how far it went, the board's frames before and after; tools/check_menu_pad.sh reads it)
                printf("rewind: %.1f s back, board frame %llu to %llu\n", rewoundMoments * kMomentFrames / 60.0,
                       static_cast<unsigned long long>(rewindFrom), static_cast<unsigned long long>(board->frame));
                fflush(stdout);
            }
            rewindHeld = rewoundMoments = 0;
            if (countdown) {
                resumeAt = SDL_GetTicksNS() + static_cast<uint64_t>(seconds) * 1000000000ull;
                resumeAfterRewind = true;
                resumeFrame = board->frame;
                continue;
            }
        }

        int lessNow = 0;       // (lessAhead's, for this frame)
        bool wasTaken = false; // (this frame was run ahead, and kept)
        bool viewed = false; // (a replay's tick, not a frame of the player's)
        int viewerRan = 0;
        if (!rewinding) {
        // (a replay file: a check's, at its frame; online, none)
        if (replayRecordAt && frameCount >= replayRecordAt) {
            replayRecordAt = 0;
            replayWanted = 1;
            replayWantedPath = replayRecordFile;
        }
        // (a check's save state, through the slot's file as a player's: boards/zn/checks/state.sh)
        if (saveSlotAt && frameCount >= saveSlotAt) {
            saveSlotAt = 0;
            saveState(menu.Slot());
            port::LogLine(stderr, "state: slot %d saved at frame %llu (%016llx)\n", menu.Slot(), static_cast<unsigned long long>(board->frame),
                          static_cast<unsigned long long>(board->StateHash()));
        }
        if (loadSlotAt && frameCount >= loadSlotAt) {
            loadSlotAt = 0;
            if (!loadState(menu.Slot())) {
                port::LogLine(stderr, "state: slot %d did not load\n", menu.Slot());
                return 3;
            }
            port::LogLine(stderr, "state: slot %d loaded, the board at frame %llu (%016llx)\n", menu.Slot(), static_cast<unsigned long long>(board->frame),
                          static_cast<unsigned long long>(board->StateHash()));
        }
        if (replayPlayAt && frameCount >= replayPlayAt) {
            replayPlayAt = 0;
            replayWanted = 2;
            replayWantedPath = replayPlayFile;
        }
        if (netOn && (replayWanted || replayRun.recording || replayRun.playing)) {
            replayWanted = 0;
            replayStop(false, false);
        }
        if (replaying && replayAt >= replay.size()) {
            replaying = false;
            say("YOURS FROM HERE");
        }
        // (the input lag readout's look at the game, in play, now and then: also runs when Run-ahead is on so its cap knows the game's lag)
        const bool lagSearchOn = lagOn() || features[FeatureIndex(ToolkitFeature::RunAhead)] != 0;
        const int oneFrameLessNow = hw.OneFrameLess();
        if (lagSearchOn != lag.wasOn || oneFrameLessNow != lag.wasOneFrameLess) {
            lag = {};
            lag.wasOn = lagSearchOn;
            lag.wasOneFrameLess = oneFrameLessNow;
            hw.LookDrop();
        }
        if (lag.wasOn && !unseen && !booting && !replaying && !replayRun.playing && !fast && !checkVideo) {
            const auto part = perf.In(port::PerfLog::kReadout);
            const bool inPlay = !ThisGame().playing || ThisGame().playing(*board);
            if (inPlay && lag.away >= kLagAway && !lagSteady() && lag.tries < kLagMostTries) {
                lag.nextAt = std::min(lag.nextAt, frameCount); // (back in play after a while out of it: a look soon)
            }
            lag.away = inPlay ? 0 : lag.away + 1;
            // (none begun for run-ahead alone while Auto runs none: there is no time for one there, and nothing for what is found to hold back)
            if (lag.look || (frameCount >= lag.nextAt && inPlay && !lagStopped() && (lagOn() || aheadSet() > 0))) {
                if (!lag.look && lag.ranAt < lag.nextAt) {
                    lag.ranAt = frameCount; // (fell due now)
                }
                lag.due = true; // (for this frame's spare time: lagSpare)
                if (lagPacedAt == ~0ull || frameCount > lagPacedAt + 1) { // (not paced, a check's run: no frame of it is late)
                    const int step = lag.look;
                    lagTurn();
                    lagInFrame += step != 0;
                } else if (frameCount >= lag.ranAt + kLagNoSpare) {
                    lag.ranAt = frameCount;
                    lookTime.Waited();
                }
            }
        }
        bool lateFrame = false;
        viewed = false;
        const bool earlyRun = early.started && earlyMay() && !(net && net->Watching());
        early.started = false;
        earlySettle();
        const bool frameTaken = aheadKept.taken && !netOn;
        lessNow = rewinding || unseen || viewed ? 0 : lessAhead();
        wasTaken = frameTaken;
        hw.SetLessByAhead(lessNow > 0);
        if (frameTaken) {
            // (the frame ahead, run last time, is this one: its sound now)
            aheadKept.taken = false;
            lateFrame = aheadKept.took.late;
            if (rewindOn) {
                timeline.Note();
            }
            hw.Sound().insert(hw.Sound().end(), aheadKept.took.sound.begin(), aheadKept.took.sound.end());
        } else if (netOn) {
            if (tapInWait && netStalledSince && SDL_GetTicks() - netStalledSince >= 20) {
                fprintf(stderr, "taps: the wait at frame %llu was %llu ms\n", static_cast<unsigned long long>(board->frame),
                        static_cast<unsigned long long>(SDL_GetTicks() - netStalledSince));
            }
            netStalledSince = 0;
            early.netRead = netControls();
            if (tapInWait && (early.netRead & tapInWait) == tapInWait) {
                tapHad = board->frame; // (no tap again until it has been let go a few frames)
                fprintf(stderr, "taps: frame %llu has it\n", static_cast<unsigned long long>(board->frame));
            }
            net->Frame(netGame, early.netRead, earlyRun); // (online: rollback first if a guess was wrong, then the frame: netGame.step)
            netTaps.Taken();
            if (earlyRun) {
                early.pending = true;
            }
            if (net->Resets() != netResetsSeen) {
                // (Reset game was done before this frame, on both sides alike: who asked, said where the chat is)
                netResetsSeen = net->Resets();
                const std::string by = net->Name(net->ResetBy());
                netScreen.Told(by.empty() ? recomp::i18n::TrFormat("Player {} reset the game", {std::to_string(net->ResetBy() + 1)})
                                          : recomp::i18n::TrFormat("{} reset the game", {by}),
                               tick);
                port::LogLine(stderr, "online: player %d reset the game\n", net->ResetBy() + 1);
            }
            lateFrame = netLate;
        } else {
        // (a replay file begun, ended or played as asked, with the board as the game's own frame left it; then where
        // one being played is)
        if (replayRun.lost) {
            replayStop(false, false);
        }
        if (stopReplayWanted) {
            stopReplayWanted = false;
            if (replayRun.playing) {
                replayStop(false);
            }
        }
        if (replayWanted) {
            const int wanted = replayWanted;
            replayWanted = 0;
            const bool wasRecording = replayRun.recording;
            if (wanted == 1 && replayRun.playing && ((viewer.TakenBy(0) >= 0 && viewerHanded[0]) || (viewer.TakenBy(1) >= 0 && viewerHanded[1]))) {
                // (a side the computer played: a replay file has controls only, not that the side was given to a player, so it
                // would play back as another fight)
                say("THE COMPUTER'S SIDE CAN'T BE RECORDED");
            } else if (wanted == 1 && replayRun.playing) {
                // (recording while one plays: taken over, and recorded on from here, the replay's frames before kept, into
                // the Replay slot's file; its features as they are, the player's own again at its end)
                // (a side taken over: what was played since, with it)
                viewer.Settle();
                const uint64_t done = viewer.AnyTaken() && !replayRun.taken.empty() ? replayRun.takenAt : board->frame - replayRun.start;
                replayRun.frames.resize(std::min<uint64_t>(done, replayRun.frames.size()));
                replayRun.parts.resize(std::min<uint64_t>(done, replayRun.parts.size()));
                if (viewer.AnyTaken()) {
                    replayRun.frames.insert(replayRun.frames.end(), replayRun.taken.begin(), replayRun.taken.end());
                    replayRun.parts.resize(replayRun.frames.size(), 0);
                }
                viewer.Close();
                viewerJumping = 0;
                if (ThisGame().watch) {
                    ThisGame().watch(0);
                }
                replayRun.features = features;
                replayRun.playing = false;
                replayRun.home.clear(); // (the game goes on from here; its scores and EEPROM not kept until the recording ends)
                replayRun.recording = true;
                replayRun.endHash = 0;
                replayRun.path = replayWantedPath;
                port::LogLine(stderr, "replay: taken over at frame %llu, recorded on\n", static_cast<unsigned long long>(board->frame));
                say("YOURS FROM HERE  RECORDING");
            } else {
                replayStop(true);
                if (wanted == 2) {
                    const bool begun = replayPlay(replayWantedPath);
                    if (replayTest && (!begun || !viewer.IsOpen())) { // (a check: an error, not a run that waits for ever)
                        port::LogLine(stderr, "replay test: FAILED: the recording did not open%s\n", begun ? " in the viewer" : "");
                        return 3;
                    }
                    if (begun && !viewer.IsOpen()) { // (its first moment did not read: the player's game again, not a still picture)
                        port::LogLine(stderr, "replay: the viewer did not open\n");
                        replayStop(false);
                        say("THIS RECORDING CAN'T BE PLAYED");
                    } else {
                        say(begun ? "PLAYBACK" : "NO RECORDING IN THAT SLOT (OR ONE FROM ANOTHER VERSION)");
                    }
                } else if (wanted == 3) {
                    replayBegin(replayWantedPath); // (the board just made anew: the replay begins at power-on)
                    say("RECORDING FROM POWER-ON");
                } else if (!wasRecording) {
                    replayBegin(replayWantedPath);
                    say("RECORDING A REPLAY");
                }
            }
        }
        replayCorner.clear();
        viewed = replayRun.playing;
        if (viewed) {
            // One being played (frontend/replay_viewer.h): the players' controls work the viewer, or play a side taken over
            if (replayTest) {
                const bool good = testViewer();
                port::LogLine(stderr, "replay test: %s\n", good ? "passed" : "FAILED");
                return good ? 0 : 3;
            }
            SDL_PumpEvents();
            port::ReplayControls::Bound bound[2];
            for (int p = 0; p < 2; p++) {
                const uint32_t host = controls.HeldNow(p) | (viewer.AnyTaken() ? 0u : controls.scripted[p]);
                bound[p] = {(host & kInUp) != 0, (host & kInDown) != 0, (host & (kInLeft | port::kRewindBit)) != 0, (host & (kInRight | port::kFastBit)) != 0,
                            (host & port::kStartBit) != 0, (host & port::kCoinBit) != 0};
            }
            uint32_t held = viewerControls.Held(viewer, controls.pads, bound);
            for (const ViewerAct &act : viewerActs) {
                held |= frameCount >= act.from && frameCount < act.from + act.count ? act.act : 0u;
            }
            viewer.names = viewerControls.Names(controls.pads[0]);
            const auto choice = [&](const char *name) { return FeatureIndex(name) < features.size() ? features[FeatureIndex(name)] : 0; };
            viewer.bar = static_cast<port::ReplayViewer::Bar>(std::clamp(choice("replay_bar"), 0, 2)); // (its choices' order)
            viewer.high = viewer.host.fighting && choice("replay_data"); // (the frame data and its meter are along the bottom)
            if (ThisGame().watch) {
                // (a side taken over: the player's own readouts)
                const bool own = viewer.AnyTaken();
                ThisGame().watch(Game::kWatch | (choice(own ? "fight_inputs" : "replay_inputs") ? Game::kWatchInputs : 0) |
                                 (choice(own ? "frame_data" : "replay_data") ? Game::kWatchData : 0));
            }
            viewerRan = viewer.Tick(held);
            lateFrame = viewerRan > 0 && viewerLate;
            viewerJumping = viewer.Jumping();
            if (viewer.Over() && stopAfter && !viewerScripted) {
                // (a check's: ended here; its last frame's hash says whether it went as recorded)
                port::LogLine(stderr, "replay: ended at frame %llu%s\n", static_cast<unsigned long long>(board->frame),
                        !replayRun.endHash ? "" : board->StateHash() == replayRun.endHash ? ", exactly as recorded" : ", NOT as recorded");
                replayStop(false);
            }
        }
        if (replayRun.recording) {
            // (while it records, how long so far: after the note that it began, until it ends; where Recording time
            // puts it: at the top as the notes are (0), in the top left corner (1), or not shown (2))
            const size_t clockAt = FeatureIndex("record_clock");
            const int where = clockAt < features.size() ? features[clockAt] : 0;
            const int at = static_cast<int>(replayRun.frames.size() * std::chrono::duration<double>(Hw::kFrameTime).count());
            char words[32];
            snprintf(words, sizeof words, "REC  %d:%02d", at / 60, at % 60);
            if (where == 1) {
                replayCorner = words;
            } else if (where == 0 && noteFrames <= 2) {
                note = words;
                noteFrames = 2;
            }
        }
        if (!viewed) {
        touchDirectLet = !replayRun.recording; // (a replay keeps the controls read, not where the ship was put)
        touch.Direct(touchDirectOn() && touchDirectLet);
        controls.forced = unseen         ? unseenControls.held
                          : replaying    ? replay[replayAt++].held
                          : booting      ? bootControls
                                         : nullptr;
        if (replaying) {
            note = "REPLAY";
            noteFrames = 2;
        }
        if (rollbackTest) {
            // (--rollback-test: the frame run first unseen with the controls changed, as a wrong guess of online play's,
            // and the game put back: what follows must be as if it had never been)
            const uint32_t *before = controls.forced;
            const uint32_t wrong[3] = {board->inputs[0] ^ 0x1D, board->inputs[1] ^ 0x3B, board->system ^ kSysStart2};
            hw.NetKeep(0);
            controls.forced = wrong;
            controls.readThisFrame = false;
            beforeFrame();
            const size_t sound = hw.Sound().size();
            hw.NetFrame();
            hw.Sound().resize(sound);
            hw.NetBack(0);
            hw.NetDrop(0);
            controls.forced = before;
        }
        if (earlyRun) {
            hw.EarlyKeep();
            early.attemptSize = attempt.size();
            early.replaySize = replayRun.frames.size();
            early.pending = true;
        }
        controls.readThisFrame = false;
        beforeFrame();
        std::optional<port::PerfLog::Scope> part(std::in_place, perf, port::PerfLog::kBoard);
        const uint64_t boardFrom = SDL_GetTicksNS();
        hw.BeforeFrame();
        // (with run-ahead the frame ahead is what is shown, so this one's picture is not made, for the boards that can leave
        // it out. It is for a moment rewind keeps and a replay's start, which show it, for a check's pictures, and where the readout looks at it)
        const bool ownUnseen = aheadSet() + lessNow > 0 && !netOn && !checkVideo && !unseen && !booting && !paused && !replayRun.playing && !replayRun.recording &&
                               speed == recomp::layout::kFull && !lag.look && !menu.IsOpen() && !plays.Wants() && !(rewindOn && (!timeline.Begun() || timeline.Frames() + 1 >= kMomentFrames));
        // (nor of a frame run unseen: ST-V draws a picture as the frame runs, so it is known before whether a check, a shot or
        // side art wants this one)
        const bool bootHidden = booting && board->frame + 31 < titleFrame; // (its number after it has run, and 30)
        const uint64_t number = frameCount + 1;                            // (what it is counted as below)
        const bool wanted = checkVideo || pictures || shots.count(number) || sideArtAt.count(number) || windowShots.count(number) || gpuWindowShots.count(number) ||
                            std::any_of(menuTests.begin(), menuTests.end(), [&](const MenuTest &t) { return t.frame == number; });
        board->noPicture = ownUnseen || ((unseen || bootHidden) && !wanted);
        board->RunFrame();
        // (no picture of a frame run unseen: Virtua Fighter 2's start took 42 s with those at 2x on an i7-7700K. Of the boot's last
        // ones there is: the larger picture is made from those before it, and the first shown is to have it)
        lateFrame = hw.AfterFrame(rewindOn, !(unseen || bootHidden));
        board->noPicture = false;
        boardTime.ns += SDL_GetTicksNS() - boardFrom;
        boardTime.count++;
        part.reset();
        } // (not a replay's)
        }
        early.before = early.read;
        early.readPads[0] = board->inputs[0];
        early.readPads[1] = board->inputs[1];
        early.readPads[2] = board->system;
        early.read = port::PackEarlyControls(board->inputs[0], board->inputs[1]);
        // (the game's own speed: whether it had a new picture this frame, over the last second)
        gameSpeed.Frame(!lateFrame);
        if (static const bool speedLog = getenv("MARE_SPEED_LOG") != nullptr; speedLog && board->frame % 60 == 0) {
            fprintf(stderr, "speed: frame %llu %d%% (every frame with no new picture slow: %d%%)%s\n",
                    static_cast<unsigned long long>(board->frame), gameSpeed.Percent(), gameSpeed.RawPercent(), Board::Translated() ? "" : " NOT TRANSLATED");
        }
        if (inputs) {
            fprintf(inputs, "%llu %02X %02X %03X\n", static_cast<unsigned long long>(board->frame), board->inputs[0], board->inputs[1], board->system);
        }
        if (states && !netOn && !viewed) {
            // (the game's frame just run, or the one ahead taken as it: its frame and hash as they were after it)
            const uint64_t f = frameTaken ? aheadKept.took.frame : board->frame, h = frameTaken ? aheadKept.took.hash : board->StateHash();
            fprintf(states, "%llu %016llx\n", static_cast<unsigned long long>(f), static_cast<unsigned long long>(h));
        }
        if (point.IsSet() && !viewed && attempt.size() < 60 * 60 * 30) {
            attempt.push_back({{board->inputs[0], board->inputs[1], board->system}});
        }
        if (replayRun.recording && !netOn && !frameTaken) {
            // (taken back by rewind or the practice point: what came after is no longer what led here)
            const uint64_t at = board->frame - replayRun.start - 1;
            if (board->frame <= replayRun.start) {
                replayStop(false); // (taken back before its start: what it had)
            } else {
                replayRun.frames.resize(std::min<uint64_t>(at, replayRun.frames.size()));
                if (at == replayRun.frames.size()) {
                    replayRun.frames.push_back({{board->inputs[0], board->inputs[1], board->system}});
                } else {
                    replayStop(false); // (a frame missed: the replay is what it was before it)
                }
            }
            for (size_t i = 0; replayRun.recording && i < features.size(); i++) {
                if (replayKeeps(i) && features[i] != replayRun.features[i]) {
                    replayStop(true); // (a feature that changes the game changed: the replay up to here)
                }
            }
        }
        if (!netOn) {
            // (a play kept: not a session's, the attract show's, a replay's, the way run unseen, or with the ship put where the
            // finger is, which is not among the controls)
            const bool allowed = keepsPlays() && !attract && !booting && !unseen && !viewed && !replayRun.playing && !gameKeepsMore() && !touchDirectOn() &&
                                 !(board->system & kSysTest);
            uint32_t given[3] = {board->inputs[0], board->inputs[1], board->system};
            if (frameTaken) {
                std::copy(aheadKept.took.held, aheadKept.took.held + 3, given);
            }
            const uint64_t after = frameTaken ? aheadKept.took.after : board->frame;
            const uint64_t part = !plays.Recording() || after <= plays.Start() ? 0
                                  : frameTaken ? aheadKept.took.part
                                               : board->StateHashPart(static_cast<uint32_t>((after - plays.Start() - 1) % kReplayParts), kReplayParts);
            keepPlay(after, given, part, allowed);
        }
        if (replayRun.recording && !netOn && !frameTaken && board->frame > replayRun.start &&
            board->frame - replayRun.start <= replayRun.frames.size()) {
            // (the check: a part of RAM hashed for this frame, 0 for any not hashed)
            const uint64_t k = board->frame - replayRun.start - 1;
            replayRun.parts.resize(k, 0);
            replayRun.parts.push_back(board->StateHashPart(static_cast<uint32_t>(k % kReplayParts), kReplayParts));
        }
        hw.CheckFrame(frameCount);
        if (!netOn && !frameTaken && !viewed && !controls.readThisFrame) {
            controls.Read(); // (a frame in which the game read nothing: the switches still follow the host)
        }
        if (!netOn && !frameTaken && !viewed && ThisGame().afterFrame) {
            ThisGame().afterFrame(*board, features);
        }
        if (!netOn && !frameTaken && !viewed && ThisGame().jump) {
            if (const std::vector<uint8_t> *to = ThisGame().jump()) {
                aheadForget();
                plays.Jumped();
                hw.JumpTo(*to);
                ThisGame().jumped(*board);
                attempt.clear();
                replaying = false;
                replayRun.lost = true;
                if (audio) {
                    SDL_ClearAudioStream(audio);
                    if (music) {
                        SDL_ClearAudioStream(music); // (the custom soundtrack's too: it takes up where the game is)
                    }
                }
            }
        }
        } // (not rewinding)
        frameCount++;
        port::TestCrashAt(frameCount); // (only with SPELUNKOMP_TEST_CRASH_AT_FRAME set: frontend/crash_log.h)
        if (frameCount % 300 == 0) {
            saveKept();
            saveFlash(false);
            saveScores();
        }
#ifdef __ANDROID__
        // (a phone's speed, in game.log every ten seconds: the frames the port ran a second, and the longest frame)
        {
            static uint64_t speedFrom = SDL_GetTicksNS(), speedFrames = 0, longest = 0, before = SDL_GetTicksNS();
            const uint64_t now = SDL_GetTicksNS();
            longest = std::max(longest, now - before);
            before = now;
            if (++speedFrames >= 600) {
                printf("speed: %.1f frames a second, longest frame %.1f ms%s\n", speedFrames * 1e9 / static_cast<double>(now - speedFrom),
                       longest / 1e6, Board::Translated() ? "" : " NOT TRANSLATED");
                speedFrom = now;
                speedFrames = longest = 0;
            }
        }
#endif

        // Run-ahead: the game run on unseen for the picture a few frames from now (the controls as they are), then put
        // back as it was
        // (a replay's jump: the last picture stays up, and the loading screen only once it has been a while)
        if ((unseen || viewerJumping) && !sideArtAt.count(frameCount) && !shots.count(frameCount) && !windowShots.count(frameCount) &&
            !gpuWindowShots.count(frameCount) && !(pictures && (unseen ? unseenFrames : board->frame) % 20 == 1)) {
            // (a side art moment is made even in a frame not shown, and a check's picture of one)
            hw.Sound().clear();
            if (unseen || viewerJumping == 2) {
                loading();
            }
            continue;
        }
        if (booting && !pictures && !shots.count(frameCount) && !sideArtAt.count(frameCount) && !windowShots.count(frameCount) && !ramDumps.count(frameCount) &&
            std::none_of(menuTests.begin(), menuTests.end(), [&](const MenuTest &t) { return t.frame == frameCount; })) {
            hw.Sound().clear();
            if (stopAfter && frameCount >= stopAfter && !waitingHost) {
                running = false;
            }
            loading(); // (the boot takes a few seconds even so)
            continue; // (straight to the title: the boot not shown; a check's picture of a frame of it still is)
        }
        if (unseen || booting) {
            hw.Render(); // (a check's, or side art's: not made above)
        }
        // (nor stopped, a frame on at a time, slowed or faster: there the frame shown is the game's own, as cps2recomp's)
        const bool aheadMay = !(checkVideo || rewinding || unseen || booting || paused || (viewed && !viewer.AnyTaken()) || speed != recomp::layout::kFull);
        const int ahead = aheadMay ? aheadSet() + lessNow : 0;
        const bool wantPixels = (!useGpu && !shading) || pictures || shots.count(frameCount) || sideArtAt.count(frameCount);
        uint32_t aheadHeld[3] = {};
        const bool keepAhead = (ahead == 1 || ahead == 2) && !netOn && controls.Sample(aheadHeld) && aheadKeepable() &&
                               static_cast<int>(aheadKept.frames.size()) <= ahead;
        if (!keepAhead && !aheadKept.frames.empty()) {
            // (run-ahead 2's second frame still ahead, and now not to be kept: the board back to the game's own)
            hw.NetBack(aheadKept.frames.front().place);
            aheadForget();
        }
        bool aheadBegun = false;
        size_t aheadSound = 0; // (the sound before the frames ahead: theirs is never heard)
        if (keepAhead) {
            // (the frames ahead run as the game's own, each kept before it is run, and the board left at the last:
            // aheadKept. Those still ahead from the last frame are kept as they are: their controls are these)
            while (static_cast<int>(aheadKept.frames.size()) < ahead) {
                const uint64_t from = SDL_GetTicksNS();
                aheadRun(aheadHeld, static_cast<int>(aheadKept.frames.size()) + 1 == ahead);
                if (lessNow && !wasTaken && static_cast<int>(aheadKept.frames.size()) == ahead) {
                    hw.earlyNs += SDL_GetTicksNS() - from; // (what One frame less took: nothing where a kept frame was the game's own)
                }
            }
        } else if (ahead > 0) {
            uint16_t netShown[2] = {};
            if (!netOn || net->ShownFrame(netShown)) {
                const auto part = perf.In(port::PerfLog::kAhead);
                aheadSound = hw.Sound().size();
                hw.BeginAhead();
                aheadBegun = true;
                for (int i = 0; i < ahead; i++) {
                    uint32_t forcedNet[3];
                    const uint32_t *forcedWas = controls.forced;
                    if (netOn) {
                        const int me = net->Local();
                        const std::vector<int> &theirs = net->TheirFeatures();
                        forcedNet[0] = Autofire(netShown[0] & kBoardBits, board->frame, me == 0 ? features : theirs);
                        forcedNet[1] = Autofire(netShown[1] & kBoardBits, board->frame, me == 1 ? features : theirs);
                        forcedNet[2] = ((netShown[0] & port::kStartBit) ? kSysStart1 : 0u) | ((netShown[1] & port::kStartBit) ? kSysStart2 : 0u) |
                                       ((netShown[0] & port::kCoinBit) ? kSysCoin1 : 0u) | ((netShown[1] & port::kCoinBit) ? kSysCoin2 : 0u);
                        controls.forced = forcedNet;
                        controls.readThisFrame = false;
                    }
                    beforeFrame();
                    const uint64_t from = SDL_GetTicksNS();
                    hw.AheadFrame(i + 1 == ahead); // (of two, the first is not shown either)
                    boardTime.ns += SDL_GetTicksNS() - from;
                    boardTime.count++;
                    if (lessNow && i + 1 == ahead) {
                        hw.earlyNs += SDL_GetTicksNS() - from;
                    }
                    if (netOn) {
                        controls.forced = forcedWas;
                    }
                }
            }
        }
        // What is written over the picture (the tools' notes), from the frame shown (with run-ahead, the frame ahead)
        {
            int canvasW = 0, canvasH = 0;
            writingSize(canvasW, canvasH);
            hud.Begin(canvasW, canvasH, menuTurnNow(), compactMenu());
            hud.Opacity(overlayOpacity());
            hud.Font(overlayRetro());
            hud.TextSize(overlayTextSize());
            if (paused) {
                hud.Note(recomp::i18n::TrFormat("STOPPED  FRAME {}", {std::to_string(frameCount)}).c_str()); // (a frame on: which it is)
            } else if (noteFrames > 0) {
                noteFrames--;
                hud.Note(note.c_str());
            }
            if (features[viewed && !viewer.AnyTaken() && !ThisGame().watch ? FeatureIndex("replay_inputs") : FeatureIndex(ToolkitFeature::InputDisplay)]) {
                hud.Inputs(board->inputs[0]);
            }
            const int readout = features[FeatureIndex(ToolkitFeature::SpeedReadout)];
            if (readout && gameSpeed.Percent() >= 0) { // (none known yet: none shown)
                char words[40];
                if (readout == 2) {
                    // (the host's time as the last second's mean, changed once a second as the percentage is read)
                    if (frameCount % 60 == 0 || hostShown == 0) {
                        hostShown = hostTime.RecentMs();
                    }
                    snprintf(words, sizeof words, "%3d%%  HOST %.1f MS", gameSpeed.Percent(), hostShown);
                } else {
                    snprintf(words, sizeof words, "%3d%%", gameSpeed.Percent());
                }
                hud.Corner(words);
            }
            gadgets.lagLine.clear();
            gadgets.fpsLine.clear();
            if (lagOn() && !replaying && !replayRun.playing) {
                gadgets.lagLine = lagLine(ahead - (aheadMay ? lessNow : 0), features[FeatureIndex(ToolkitFeature::RunAhead)] == mare::kRunAheadAuto);
                if (!gadgets.ReadoutShown(port::GadgetPanels::kInputLag)) { // (beside the picture where there is room)
                    hud.Line(gadgets.lagLine.c_str());
                }
            }
            if (replayRun.recording && !replayCorner.empty()) {
                hud.Text(0.015f, 0.015f, -1, replayCorner); // (a recording's time, where Recording time puts it: a corner)
            }
            if (fpsAt < features.size() && features[fpsAt]) {
                char words[16];
                snprintf(words, sizeof words, "%.0f FPS", fpsRate);
                gadgets.fpsLine = words;
                if (!gadgets.FpsShown()) {
                    hud.Text(0.985f, 0.015f, 1, words);
                }
            }
            // (a picture of the game's own over the board's: a mode's counter)
            if (ThisGame().drawOver) {
                static std::vector<uint32_t> over, overTurned;
                over.assign(static_cast<size_t>(Hw::kWidth) * Hw::kHeight, 0);
                if (ThisGame().drawOver(*board, over)) {
                    int w = 0, h = 0;
                    Turn(over.data(), turnNow(), 1, overTurned, w, h);
                    hud.Under(overTurned, w, h);
                }
            }
            // (not in a fighting game's online matches: the other player hasn't got them; a shooter's two play together)
            static const bool fighter = FeatureIndex("dummy_does") < features.size();
            const size_t boxesAt = viewer.IsOpen() && !viewer.AnyTaken() ? FeatureIndex("replay_boxes") : hitBoxesAt;
            if (boxesAt < features.size() && features[boxesAt] && ThisGame().hitBoxes && !(netOn && fighter)) {
                MarkHitBoxes(hud, *board, turnNow(), features, hw.ShownEarly());
            }
            // (the scoring readouts: the game's hidden counters, down the left side (1) or the right (2), under the
            // tools' notes and the FPS)
            if (const size_t at = FeatureIndex("readouts"); at < features.size() && features[at]) {
                const bool right = features[at] == 2;
                float y = 0.10f;
                for (const Readout &r : ThisGame().readouts) {
                    if (const std::string value = r.value(*board); !value.empty()) {
                        hud.Text(right ? 0.985f : 0.015f, y, right ? 1 : -1, std::string(r.name) + " " + value, 0xFFFFFFFFu, true);
                        y += compactMenu() ? 0.06f : 0.045f; // (the large letters' rows: compactMenu)
                    }
                }
            }
            // (an alternative mode's readout: Dodge training's pattern and hits, over the boss's life bar, clear of the tools' notes)
            if (ThisGame().readout) {
                if (const std::string words = ThisGame().readout(*board); !words.empty()) {
                    hud.Text(0.5f, 0.036f, 0, words, 0xFFFFFFFFu, true);
                }
            }
            if (ThisGame().hud && !netOn) {
                static HudDrawing drawing;
                drawing.lines.clear();
                drawing.boxes.clear();
                ThisGame().hud(*board, drawing);
                const auto w = static_cast<float>(hud.width), h = static_cast<float>(hud.height);
                for (const HudDrawing::Box &b : drawing.boxes) {
                    hud.Mark(static_cast<int>(b.x0 * w), static_cast<int>(b.y0 * h), static_cast<int>(b.x1 * w), static_cast<int>(b.y1 * h), b.colour, 0);
                }
                for (const HudDrawing::Line &l : drawing.lines) {
                    hud.Text(l.x, l.y, l.align, l.words, l.colour, true);
                }
            }
            // (hosting from the menu, the game the player's own meanwhile: the match's code to give; or why it stopped)
            if (waitingHost) {
                const std::string &code = waitingHost->code;
                hud.Text(0.5f, 0.955f, 0,
                         code.empty() ? recomp::i18n::TrFormat("HOSTING  UDP PORT {}", {std::to_string(hostSettings.port)})
                                      : recomp::i18n::TrFormat(waitingHost->Listed() ? "HOSTING  CODE {}  IN THE LOBBY" : "HOSTING  CODE {}", {code}),
                         0xFF78E660u);
            } else if (!netOn && tick < hostNoteUntil) {
                hud.Text(0.5f, 0.955f, 0, hostNote, 0xFF40FFFFu);
            }
            if (netOn) {
                auto on = [&](const char *name) { return FeatureIndex(name) < features.size() && features[FeatureIndex(name)] != 0; };
                netScreen.names = matchNames();
                netScreen.Match(hud, *net, localIn, on("online_ping"), on("online_delay"), on("online_stats"), on("online_hide_names"), on("online_hide_spectators"), tick, frameCount);
            }
            // (the gadgets beside the picture: frontend/gadgets.h)
            if (AnyGadget(features) || (frameTimeAt < features.size() && features[frameTimeAt]) || !gadgets.fpsLine.empty() || !gadgets.lagLine.empty()) {
                gadgets.frameTime.version = frameTimeGraph.Made();
                int ow = 0, oh = 0;
                SDL_GetWindowSizeInPixels(window, &ow, &oh);
                // (a game that does not count towards the player's bests: not theirs alone, gone back in, slowed or gone on
                // by a frame at a time, an alternative mode's, or with a training feature that makes it easier)
                auto on = [&](const char *name) { return FeatureIndex(name) < features.size() && features[FeatureIndex(name)] != 0; };
                // (MARE_COUNT_HELPED: a check's, whose played stages are out of harm)
                static const bool countHelped = getenv("MARE_COUNT_HELPED") != nullptr;
                const bool helped = !countHelped && (netOn || replaying || replayRun.playing || rewinding || paused || speed < recomp::layout::kFull ||
                                    (ThisGame().readout && !ThisGame().readout(*board).empty()) || on("out_of_harm") || on("endless_ships") ||
                                    on("endless_bombs") || on("to_boss") || on("start_stage") ||
                                    std::any_of(ThisGame().easier.begin(), ThisGame().easier.end(), [&](const std::string &name) { return on(name.c_str()); }));
                if (gadgets.Frame(ThisGame(), *board, board->inputs[0], gameSpeed.Percent(), place(), ow, oh, features,
                                  overlayOpacity(), helped)) {
                    gadgetsStale = true;
                }
                saveBests();
            } else if (gadgets.Off()) {
                gadgetsStale = true;
            }
            // (the Frame time graph over the picture, top right, where it found no room beside it: after the gadgets' layout,
            // which says so)
            if (frameTimeAt < features.size() && features[frameTimeAt] && !gadgets.FrameTimeShown()) {
                hud.Graph(frameTimeGraph, fpsAt < features.size() && features[fpsAt] && !gadgets.FpsShown());
            }
            if (viewer.IsOpen()) {
                static std::vector<port::ReplayViewer::Picture> bar;
                const bool across = menuTurnNow() % 180 != 0;
                if (viewer.Draw(bar, across ? canvasH : canvasW, across ? canvasW : canvasH, {hud.OwnCapital(), overlayRetro() || compactMenu(), hud.LeastCapital()})) {
                    for (port::ReplayViewer::Picture &one : bar) {
                        hud.Panel(std::move(one.pixels), one.x, one.y, one.width, one.height);
                    }
                }
            }
            followSideArt();
            const bool changed = hud.Changed();
            if (changed) {
                hw.SetOverlay(hud);
            }
            if (shading && (changed || overlayStale)) {
                shading->SetOverlayNext(hud.Any() ? hud.pixels.data() : nullptr, hud.width, hud.height);
                overlayStale = false;
            }
        }

        // (a scene clip's frame: the picture as shown, run-ahead's too, taken apart; and what the clip's writers say)
        if (sceneExport.Recording()) {
            port::Scene scene;
            if (takeScene(scene, port::kSceneEntryMap)) {
                sceneExport.Frame(std::move(scene));
            } else {
                sceneExport.Missed();
            }
        }
        if (std::string said; sceneExport.TakeSaid(said)) {
            say(said);
        }
        if (const auto it = sceneShots.find(frameCount); it != sceneShots.end()) {
            if (it->second) {
                sceneClip();
            } else {
                saveScene();
            }
        }
        turnPicture(wantPixels);
        if (pictures) {
            uint64_t h = 0xCBF29CE484222325ull;
            for (uint32_t p : picture) {
                h = (h ^ p) * 0x100000001B3ull;
            }
            fprintf(pictures, "%llu %016llx\n", static_cast<unsigned long long>(frameCount), static_cast<unsigned long long>(h));
        }
        if (const auto it = windowShots.find(frameCount); it != windowShots.end()) {
            windowShotNow = it->second;
        }
        if (const auto it = gpuWindowShots.find(frameCount); it != gpuWindowShots.end() && useGpu && !shading) {
            hw.gpu.SetWindowShot(it->second);
        }
        if (useGpu && !shading && !windowShotNow.empty()) {
            int shotW = 0, shotH = 0;
            canvasSize(shotW, shotH);
            hw.WindowShot(windowShotNow, turnNow(), shotW, shotH);
            windowShotNow.clear();
        }
        // Paced by the screen (full screen at an arcade monitor's mode, Keep the board's pace off, not online; at the
        // board's speed, not a check's run): the picture waits for the screen's refresh, and the frame delay then holds
        // the next frame, its controls read where the game reads them, as late before its refresh as the work allows
        const bool paced = !bfi.OwnsFullscreenMode() && arcade.Paced(window, arcadeChoices(), net != nullptr) && !fast &&
                           speed == recomp::layout::kFull && !(stopAfter && !realTime);
#ifdef __APPLE__
        // macOS WindowServer caps windowed/borderless Metal (SDL_GPU) at ~60-70 Hz even on a 120 Hz display;
        // true SDL_WINDOW_FULLSCREEN is required for 120 Hz+ Metal BFI (OpenGL/Shading reaches 120 Hz in both).
        const bool bfiBackendOk = shading != nullptr || !useGpu || ((SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0);
#else
        const bool bfiBackendOk = true;
#endif
        const bool bfiActive = !paced && bfiBackendOk && bfi.Cadence().active() && net == nullptr && !fast &&
                               speed == recomp::layout::kFull && !(stopAfter && !realTime) && !unseen && !booting;
        // (or the Display page's VSync, chosen: every picture waits for the screen's refresh, so it never tears)
        const bool vsyncNow = paced || bfiActive || (vsyncAt < features.size() && features[vsyncAt]);
        setVsync(vsyncNow);
        arcade.WorkDone();
        const bool frameCounted = !paused && !menu.IsOpen();
        uint64_t frameWorkNs = 0;
        if (!frameCounted) {
            perf.Away();
        }
        if (frameCounted) {
            const uint64_t workTo = SDL_GetTicksNS();
            const uint64_t frameNs = workTo - workFrom, waitedNs = std::min(port::waits::shownNs - waitedFrom, frameNs);
            frameWorkNs = frameNs - waitedNs; // (the wait is the display's, and more or less work changes nothing about it)
            {
                // (the options that cost time, and what they come to: the larger picture's size and the picture had sooner may have given way)
                static const char *const kCosts[] = {"internal_resolution", "resolution", "widescreen", "run_ahead", "early_frame", "one_frame_less", "draw_at_once", "newest_controls",
                                                     "shader", "rewind", "display_vsync", "black_frame_insertion", "input_lag"};
                static const std::vector<size_t> costs = [] {
                    std::vector<size_t> at;
                    for (const char *name : kCosts) {
                        if (const size_t i = FeatureIndex(std::string(name)); i < AllFeatures().size()) {
                            at.push_back(i);
                        }
                    }
                    return at;
                }();
                static std::vector<int> key; // (its memory kept)
                key.assign({sharpNow, hw.OneFrameLess(), shading ? 2 : useGpu, vsyncNow, netOn});
                for (const size_t at : costs) {
                    key.push_back(features[at]);
                }
                perf.Options(key, [&] {
                    static const char *const kSooner[] = {"no", "one frame", "two frames"};
                    return port::PerfWords(AllFeatures(), features, kCosts) + "; Renderer=" + (shading ? "OpenGL" : useGpu ? "GPU" : "software") + "; Larger picture now=" +
                           (sharpNow > 1 ? std::to_string(sharpNow) + "x" : "no") + "; Sooner now=" + kSooner[std::clamp(hw.OneFrameLess(), 0, 2)] + "; VSync now=" +
                           (vsyncNow ? "On" : "Off") + (netOn ? "; Online" : "");
                });
            }
            lookTime.Worked(static_cast<double>(frameWorkNs), static_cast<double>(frameWorkNs));
            hostTime.Add(frameWorkNs, waitedNs, !fast && speed == recomp::layout::kFull && !unseen && !booting && !rewinding && !viewerJumping);
            // (debugging aid, MARE_FRAME_LOG=FILE: a line a frame: its number, 1 if the controls are not the last one's, its work in
            // milliseconds; since the last line, the board's frames run, their time and that of states saved and put back; and how
            // much of its work this thread was on a processor for: the rest it waited)
            static FILE *const frameLog = getenv("MARE_FRAME_LOG") ? fopen(getenv("MARE_FRAME_LOG"), "w") : nullptr;
            if (frameLog) {
                static uint32_t was[3] = {};
                const uint32_t is[3] = {board->inputs[0], board->inputs[1], board->system};
                const uint64_t workCpuNs = ThreadCpuNs() - workCpuFrom;
                fprintf(frameLog, "%llu %d %.2f", static_cast<unsigned long long>(frameCount), !std::equal(is, is + 3, was), frameNs / 1e6);
                [](auto &b) {
                    if constexpr (requires { b.parts; }) {
                        fprintf(frameLog, " %llu %.2f %.2f %.2f", static_cast<unsigned long long>(b.parts.runs), b.parts.run / 1e6, b.parts.save / 1e6, b.parts.load / 1e6);
                        b.parts = {};
                    }
                }(*board);
                fprintf(frameLog, " %.2f", workCpuNs / 1e6);
                // (then: the work's wait for the display, waits.h; the last frame's present and the wait in it; the shader's thread
                // since the last line, its pictures, their time and the window's part of that; when this line was; and 1 while a fight is on)
                const uint64_t shaded = port::waits::shaded, shadedNs = port::waits::shadedNs, swapNs = port::waits::swapNs;
                static uint64_t shadedWas = 0, shadedNsWas = 0, swapNsWas = 0;
                fprintf(frameLog, " %.2f %.2f %.2f %llu %.2f %.2f %.2f %d\n", waitedNs / 1e6, presentNs / 1e6, presentWaitNs / 1e6,
                        static_cast<unsigned long long>(shaded - shadedWas), (shadedNs - shadedNsWas) / 1e6, (swapNs - swapNsWas) / 1e6, workTo / 1e6, ThisGame().fighting && ThisGame().fighting(*board));
                shadedWas = shaded, shadedNsWas = shadedNs, swapNsWas = swapNs;
                std::copy(is, is + 3, was);
            }
            // (MARE_PART_LOG=FILE, for tools like boards/zn/checks/smooth.py: a line a frame: its number, 1 if the controls are not the last one's, 1 if it
            // had been run ahead and was taken; the board's frames run since the last line and their time, those in the wait before the frame too; how
            // far an early run went past the frame's time; then what of the frame's work went to each of perf_log.h's parts, all in milliseconds)
            static FILE *const partLog = getenv("MARE_PART_LOG") ? fopen(getenv("MARE_PART_LOG"), "w") : nullptr;
            if (partLog) {
                static uint32_t was[3] = {};
                static uint64_t runs = 0, runNs = 0;
                const uint32_t is[3] = {board->inputs[0], board->inputs[1], board->system};
                fprintf(partLog, "%llu %d %d %llu %.2f %.2f", static_cast<unsigned long long>(frameCount), !std::equal(is, is + 3, was), wasTaken,
                        static_cast<unsigned long long>(boardTime.count - runs), (boardTime.ns - runNs) / 1e6, pastNs / 1e6);
                for (int i = 0; i < port::PerfLog::kRest; i++) {
                    fprintf(partLog, " %.2f", perf.PartMs(static_cast<port::PerfLog::Part>(i)));
                }
                fputc('\n', partLog);
                runs = boardTime.count, runNs = boardTime.ns;
                std::copy(is, is + 3, was);
            }
            if (stopAfter && frameWorkNs > 100000000ULL) {
                fprintf(stderr, "slow frame %llu: %.1f ms\n", static_cast<unsigned long long>(frameCount), frameWorkNs / 1e6);
            }
        }
        if (bfiActive && bfiNeedBlack) {
            const port::BfiCadence &c = bfi.Cadence();
            for (int i = 0; i < c.black; i++) {
                presentBlack(false);
            }
            bfiNeedBlack = false;
        } else if (!bfiActive) {
            bfiNeedBlack = false;
        }
        port::waits::pressedNs = lag.pressedAt;
        const uint64_t presentFrom = SDL_GetTicksNS(), presentWaitFrom = port::waits::shownNs;
        presentPicture();
        presentNs = SDL_GetTicksNS() - presentFrom;
        if (!shading) {
            port::waits::Picture::Next().Taken(SDL_GetTicksNS());
        }
        presentWaitNs = port::waits::shownNs - presentWaitFrom;
        if ((paced || bfiActive) && shading) {
            shading->Wait(); // (the screen's refresh is what paces the game)
        }
        fpsFrames++;
        {
            // (the FPS gadget's: the wall-clock time between presents, at the board's pace only; not the pause, the menu,
            // fast forward, a check's run as fast as it goes)
            // (a frame Early frame started before its turn: as if at its turn. The next keeps the board's clock, up to two
            // frames after it, and is not late)
            const uint64_t shownAt = SDL_GetTicksNS() + early.aheadNs;
            early.aheadNs = 0;
            const bool atPace = frameCounted && !fast && speed == recomp::layout::kFull && !unseen &&
                                !((stopAfter && !realTime && !netOn && !waitingHost));
            const double targetMs = std::chrono::duration<double, std::milli>(frameTime).count();
            gadgets.HostFrame(atPace && lastShownAt ? (static_cast<double>(shownAt) - static_cast<double>(lastShownAt)) / 1e6 : 0.0, targetMs, fpsRate);
            // (the frame's work against the board's frame time; the gap since the last shown marks a frame late although its
            // work was in time)
            frameTimeGraph.Frame(atPace ? static_cast<double>(frameWorkNs) / 1e6 : 0.0, targetMs,
                                 atPace && lastShownAt ? (static_cast<double>(shownAt) - static_cast<double>(lastShownAt)) / 1e6 : 0.0);
            lastShownAt = atPace ? shownAt : 0;
        }
        if (const uint64_t now = SDL_GetTicksNS(); now - fpsFrom >= 500000000ull) {
            fpsRate = fpsFrames * 1e9 / static_cast<double>(now - fpsFrom);
            fpsFrom = now;
            fpsFrames = 0;
        }
        if (lag.pressedAt && !rewinding) {
            // (the frame that read the press is on its way to the screen)
            const double ms = static_cast<double>(SDL_GetTicksNS() - lag.pressedAt) / 1e6;
            lag.pressedAt = 0;
            if (ms >= 0 && ms < 250) {
                lag.portMs = lag.presses ? lag.portMs * 0.9 + ms * 0.1 : ms;
                lag.presses++;
                port::waits::Readout(ms);
            }
        }
        if (aheadBegun) { // (after the present, so not in the frame's time: none of the split)
            hw.EndAhead();
            if (hw.Sound().size() > aheadSound) {
                hw.Sound().resize(aheadSound);
            }
        }
        // (run-ahead's Auto: its level for the frames from the next on, from this frame's time, frontend/auto_ahead.h. Only
        // here, between frames: the frames still ahead are kept or put back at the next as at a change in the menu)
        if (features[FeatureIndex(ToolkitFeature::RunAhead)] == mare::kRunAheadAuto) {
            if (!autoWas) {
                autoAhead.Reset();
                autoWas = true;
            }
            autoAhead.Cap(mare::AutoCap(hideable()));
            const double hostMs = static_cast<double>(frameWorkNs) / 1e6;
            bool changed = false;
            if (aheadCycle > 0) {
                static const int kCycle[] = {0, 2, 1, 0, 1, 2}; // (every change of level: 0-2, 2-1, 1-0, 0-1, 1-2, 2-0)
                changed = autoAhead.Force(kCycle[(frameCount / static_cast<uint64_t>(aheadCycle)) % 6], hostMs);
            } else if (frameCounted && aheadMay && !fast) {
                const double boardFrameMs = std::chrono::duration<double, std::milli>(Hw::kFrameTime).count();
                // Double-buffered OpenGL (Shading) with BFI must finish game work within one display refresh (8.33 ms
                // at 120 Hz) before presenting the black subframe; cap AutoAhead's budget so it never misses a refresh.
                autoAhead.SetFrameMs((bfiActive && shading && bfi.DisplayHz() > 0) ? (1000.0 / bfi.DisplayHz()) : boardFrameMs);
                const double inFrame = static_cast<double>(boardTime.ns - boardNsTop) / 1e6;
                const double each = boardTime.count > boardCountSeen
                                        ? static_cast<double>(boardTime.ns - boardNsSeen) / 1e6 / static_cast<double>(boardTime.count - boardCountSeen)
                                        : -1;
                changed = autoAhead.Frame(hostMs, std::max(0.0, hostMs - inFrame), each);
            }
            if (changed && aheadLog) {
                fprintf(stderr, "run-ahead auto: frame %llu: %s\n", static_cast<unsigned long long>(frameCount), autoAhead.Why());
            }
        } else {
            autoWas = false;
        }
        boardNsSeen = boardTime.ns;
        boardCountSeen = boardTime.count;
        // (a moment of the timeline is kept once the frame is on show, so keeping it never holds the picture up)
        if (rewindOn && !viewed && !rewinding && (!timeline.Begun() || timeline.Frames() >= kMomentFrames)) {
            timed("keep", [&] {
                if (aheadKept.frames.empty()) {
                    hw.TimelineKeep();
                } else {
                    hw.TimelineKeepFrom(aheadKept.frames.front().place); // (the game's own frame, before those ahead)
                }
            });
        }

        // (a play begun: the board copied now, with the frame on show, so the copy holds no picture up. That frame was run with
        // none ahead of it and none to run again, plays.Wants, so the board is the game's own)
        if (plays.Wants() && !netOn && !rewinding && !early.pending && aheadKept.frames.empty() && !aheadKept.taken) {
            const uint64_t from = SDL_GetTicksNS();
            hw.BeforeSave();
            board->Save(playState);
            plays.Begin(board->frame, playState, replayFeatures(features), features, scores.Kept(), false);
            if (toolTimes) {
                fprintf(stderr, "tools: frame %llu: a play's start kept: %.2f ms (%.1f MB)\n", static_cast<unsigned long long>(frameCount),
                        static_cast<double>(SDL_GetTicksNS() - from) / 1e6, static_cast<double>(playState.size()) / 1048576.0);
            }
        }

        if (audio && hw.SampleRate() != audioRate) {
            openAudio();
        }
        // Sound (docs/LAG.md's Sound): the frame's, handed to SDL the moment the frame is run. The game makes it at the
        // board's pace and the device takes it at its own, and the two clocks never quite agree: so the stream is played
        // a touch faster when sound piles up and a touch slower when it runs short (half a percent at most: not heard),
        // which keeps kAudioWaiting of it waiting as each frame's comes, no gaps and no growing delay. With more than
        // kAudioMost waiting (the game catching up after the host held it up) the frame's sound is left out. Slowed or
        // faster (the Speed row) it is played slower or faster by as much, as cps2recomp does; stopped, a frame on plays
        // its own frame's.
        const recomp::layout::Speed rate = recomp::layout::SpeedOf(speed);
        if (lateEvery > 0 && frameCount % static_cast<uint64_t>(lateEvery) == 0) {
            SDL_DelayNS(25000000);
        }
        if (audio && !muted && !fast && !unseen && !booting) {
            // (a device taking bigger blocks, Android's, needs more waiting: a block must find what it takes)
            const double audioBase = audioFrames > 256 ? 0.006 + audioFrames / 48000.0 : 0.010;
            const double kAudioWaiting = audioBase + audioMore, kAudioMost = std::max(0.045, kAudioWaiting + 0.035);
            const double bfiScale = bfiActive && bfi.Cadence().effectiveHz > 0 ? bfi.Cadence().effectiveHz / kArcadeBoard.rate : 1.0;
            const double pace = paused ? 1.0 : static_cast<double>(rate.frames) / rate.ticks * bfiScale;
            const double waiting = SDL_GetAudioStreamQueued(audio) / (2.0 * Board::kSoundChannels * audioRate) / pace;
            const uint64_t audioNow = SDL_GetTicksNS();
            const bool gap = audioSteady > 60 && audioDryAt && audioNow > audioDryAt;
            audioSeen.empty += gap;
            if (gap) {
                audioMore = std::min(audioMore + 0.005, 0.030);
                audioClean = 0;
                if (audioLog) {
                    fprintf(stderr, "audio: frame %llu: ran dry, %.0f ms waits from now\n", static_cast<unsigned long long>(frameCount),
                            (audioBase + audioMore) * 1000);
                }
            } else if (audioMore > 0 && ++audioClean >= 3600) {
                audioMore = std::max(0.0, audioMore - 0.005);
                audioClean = 0;
            }
            if (waiting > kAudioMost) {
                audioSeen.dropped++;
            } else {
                const double trim = std::clamp((waiting - kAudioWaiting) * 0.5, -0.005, 0.005);
                SDL_SetAudioStreamFrequencyRatio(audio, static_cast<float>((1.0 + trim) * pace));
                soundFilter.Apply(hw.Sound().data(), hw.Sound().size(), features[soundFilterAt], audioRate, Board::kSoundChannels);
                if (monoAt < features.size() && features[monoAt]) {
                    static_assert(Board::kSoundChannels == 2, "Mono sound mixes two sides");
                    port::MixToMono(hw.Sound().data(), hw.Sound().size() / 2);
                }
                SDL_PutAudioStreamData(audio, hw.Sound().data(), static_cast<int>(hw.Sound().size() * 2));
            }
            audioDryAt = audioNow + static_cast<uint64_t>(SDL_GetAudioStreamQueued(audio) / (2.0 * Board::kSoundChannels * audioRate) / pace * 1e9);
            audioSeen.least = std::min(audioSeen.least, waiting);
            audioSeen.most = std::max(audioSeen.most, waiting);
            audioSeen.sum += waiting;
            audioSeen.frames++;
            audioSteady = paused ? 0 : audioSteady + 1;
        } else {
            audioSteady = 0;
            audioDryAt = 0;
        }
        // The custom soundtrack: the feature followed (the folder opened again, its songs.txt written, when it changes),
        // the music's voices left unheard while a file plays, and the file's samples for the game's time
        // (checks, MARE_MUSIC_LOG=1: a line each time the game asks its sound driver for music, with the song's data, to
        // name a game's songs by; 2: also a line a frame, where the file is and what was made for it)
        static const bool musicLog = getenv("MARE_MUSIC_LOG") != nullptr;
        if (static uint32_t musicSerial = 0; musicLog && board->Music().serial != musicSerial) {
            const naomicomp::MusicAsk logged = board->Music();
            musicSerial = logged.serial;
            fprintf(stderr, "music: frame %llu song %d data %08x\n", static_cast<unsigned long long>(board->frame), logged.song, logged.data);
        }
        if (soundtrackAt < features.size()) {
            naomicomp::Soundtrack &tap = naomicomp::TheSoundtrack();
            soundtrack.percent = soundtrackVolumeAt < features.size() ? 100 - 10 * std::clamp(features[soundtrackVolumeAt], 0, 10) : 100;
            if (const int value = features[soundtrackAt]; value != soundtrackValue) {
                soundtrackValue = value;
                soundtrackOn = false;
                tap.Replace({});
                std::string folder = soundtrackFolder;
                if (folder.empty() && !settingsPath.empty()) {
                    folder = (std::filesystem::path(settingsPath).parent_path() / "soundtrack").string();
                }
                if (value > 0 && !folder.empty()) {
                    std::error_code error;
                    if (soundtrackFolder.empty()) {
                        std::filesystem::create_directories(folder, error);
                    }
                    if (std::filesystem::is_directory(folder, error)) {
                        const std::string list = "The songs of " + title +
                                                 " a custom soundtrack can play: name the file as the first column (or the number, "
                                                 "the second),\nwith .ogg, .flac, .mp3 or .wav; or name it in soundtrack.ini. (With no "
                                                 "file named for a song, the folder's\nfiles play as a playlist instead.)\n\n" +
                                                 port::SongList(tap);
                        std::ifstream had(std::filesystem::path(folder) / "songs.txt");
                        const std::string have((std::istreambuf_iterator<char>(had)), std::istreambuf_iterator<char>());
                        if (have != list) {
                            std::ofstream(std::filesystem::path(folder) / "songs.txt") << list;
                        }
                    }
                    const int found = soundtrack.Open(folder, tap, value == 2);
                    soundtrackOn = found > 0;
                    fprintf(stderr, "soundtrack: %d %s in %s\n", found, soundtrack.IsPlaylist() ? "files (a playlist)" : "songs", folder.c_str());
                }
            }
            const auto [ask, state] = fileNowFor();
            const bool fileNow = soundtrackOn && state.song >= 0; // (a playlist has every song: Open)
            board->SilenceMusic(fileNow);
            if (soundtrackOn && soundtrack.Any()) {
                const bool heard = audio && !muted && !fast && !unseen && !booting;
                soundtrack.Make(state, heard, musicMade);
                static const uint64_t logsFrom = getenv("MARE_LOGS_FROM") ? strtoull(getenv("MARE_LOGS_FROM"), nullptr, 0) : 0; // (the logs from this frame: checks)
                if (!musicLogPath.empty() && heard && board->frame >= logsFrom) {
                    static FILE *musicFile = fopen(musicLogPath.c_str(), "wb");
                    if (musicFile) {
                        // (a frame's worth of silence where none was made, so the file stays in step with the board's sound log)
                        const size_t pairs = musicMade.empty() ? static_cast<size_t>(soundtrack.Rate() / kArcadeBoard.rate + 0.5) : musicMade.size() / 2;
                        const std::vector<float> quiet(musicMade.empty() ? pairs * 2 : 0, 0.0f);
                        fwrite(musicMade.empty() ? quiet.data() : musicMade.data(), sizeof(float), pairs * 2, musicFile);
                        fflush(musicFile);
                    }
                }
                static const bool eachFrame = musicLog && getenv("MARE_MUSIC_LOG")[0] == '2';
                if (eachFrame) {
                    fprintf(stderr, "music: %llu ms frame %llu song %d at %u made %zu%s%s queued %d\n", static_cast<unsigned long long>(SDL_GetTicks()),
                            static_cast<unsigned long long>(board->frame), state.song,
                            state.frames, musicMade.size() / 2, heard ? "" : " (not heard)", paused || menu.IsOpen() ? " (paused)" : "",
                            music ? SDL_GetAudioStreamQueued(music) / 8 : 0);
                }
                if (!musicMade.empty() && heard) {
                    if (!music || soundtrack.Rate() != musicSpec.freq) {
                        musicSpec.freq = soundtrack.Rate();
                        if (!music) {
                            music = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &musicSpec, nullptr, nullptr);
                            if (music) {
                                SDL_ResumeAudioStreamDevice(music);
                            }
                        } else {
                            SDL_SetAudioStreamFormat(music, &musicSpec, nullptr);
                        }
                    }
                    if (music && SDL_GetAudioStreamQueued(music) < static_cast<int>(musicSpec.freq * 8 * 4 / 10)) {
                        const bool mono = monoAt < features.size() && features[monoAt] != 0;
                        if (mono) {
                            musicHeard.assign(musicMade.begin(), musicMade.end());
                            port::MixToMono(musicHeard.data(), musicHeard.size() / 2);
                        }
                        const std::vector<float> &out = mono ? musicHeard : musicMade;
                        SDL_PutAudioStreamData(music, out.data(), static_cast<int>(out.size() * sizeof(float)));
                    }
                }
            }
        }
        static const uint64_t soundLogFrom = getenv("MARE_LOGS_FROM") ? strtoull(getenv("MARE_LOGS_FROM"), nullptr, 0) : 0;
        if (!soundLog.empty() && board->frame >= soundLogFrom) {
            static FILE *soundFile = fopen(soundLog.c_str(), "wb");
            if (soundFile && !hw.Sound().empty()) {
                fwrite(hw.Sound().data(), 2, hw.Sound().size(), soundFile);
                fflush(soundFile);
            }
        }
        if (audioLog && audioSeen.frames >= 60) {
            fprintf(stderr, "audio: frame %llu, waiting %.1f ms (least %.1f, most %.1f), %d left out, %d ran dry\n",
                    static_cast<unsigned long long>(frameCount), audioSeen.sum * 1000 / audioSeen.frames, audioSeen.least * 1000,
                    audioSeen.most * 1000, audioSeen.dropped, audioSeen.empty);
            audioSeen = {};
        }
        hw.Sound().clear();

        if (const auto it = ramDumps.find(frameCount); it != ramDumps.end()) {
            if (FILE *f = fopen(it->second.c_str(), "wb")) {
                for (const auto &[bytes, size] : board->RamParts()) {
                    fwrite(bytes, 1, size, f);
                }
                fclose(f);
            }
        }
        if (const auto it = shots.find(frameCount); it != shots.end()) {
            WritePng(it->second.c_str(), turned.data(), static_cast<uint32_t>(turnedW), static_cast<uint32_t>(turnedH));
        }
        if (preview && !booting && (frameCount & 1) == 0 && turnedW > 0 && turnedH > 0 &&
            !previewOut.Write(turned.data(), static_cast<uint32_t>(turnedW), static_cast<uint32_t>(turnedH))) {
            running = false; // (the launcher has done with it)
        }
        for (auto [it, end] = sideArtAt.equal_range(frameCount); it != end; ++it) {
            // (a part of VRAM: the bitmap as the game holds it, turned as the screen is)
            std::vector<uint32_t> art;
            int artW = 0, artH = 0;
            port::SideArtMoment whole = *it->second;
            whole.x = whole.y = whole.w = whole.h = 0;
            const bool wantsVram = !it->second->vram.empty();
            const bool fromVram = wantsVram && hw.VramArt(it->second->vram, turnNow(), art, artW, artH);
            // (some of the board's layers: drawn alone, turned as the screen is, then cut as a whole picture is)
            std::vector<uint32_t> layers;
            const bool wantsLayers = !it->second->layers.empty();
            const bool fromLayers = wantsLayers && hw.LayerArt(it->second->layers, layers);
            if (fromLayers) {
                Turn(layers.data(), turnNow(), 1, art, artW, artH);
            }
            if (wantsVram && !fromVram) {
                fprintf(stderr, "side art: %s wants VRAM that is not there (a CV1000's alone)\n", it->second->file.c_str());
            } else if (wantsLayers && !fromLayers) {
                fprintf(stderr, "side art: %s wants layers this board does not draw apart (a PGM's alone)\n", it->second->file.c_str());
            } else if (fromLayers ? port::SaveSideArt(sideArtOut, *it->second, art, artW, artH) : (fromVram ? port::SaveSideArt(sideArtOut, whole, art, artW, artH) : port::SaveSideArt(sideArtOut, *it->second, turned, turnedW, turnedH))) {
                sideArtSaved++;
            } else {
                fprintf(stderr, "side art: %s not written\n", it->second->file.c_str());
            }
        }
        // (--setup-test: the menu's Set up buttons played with the events given, as a player would, and its panel shot)
        for (const SetupTest &test : setupTests) {
            if (test.frame != frameCount) {
                continue;
            }
            openMenu();
            startButtonSetup();
            for (size_t from = 0; from < test.events.size();) {
                const size_t comma = test.events.find(',', from);
                const std::string ev = test.events.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
                from = comma == std::string::npos ? test.events.size() : comma + 1;
                const auto key = [&](const std::string &name, bool down) {
                    SDL_Event k{};
                    k.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                    k.key.scancode = SDL_GetScancodeFromName(name.c_str());
                    if (k.key.scancode == SDL_SCANCODE_UNKNOWN) {
                        fprintf(stderr, "setup-test: no key %s\n", name.c_str());
                    }
                    buttonSetupEvent(k);
                };
                if (ev.compare(0, 1, "k") == 0 && ev.size() > 1) {
                    key(ev.substr(1), true);
                    key(ev.substr(1), false);
                } else if (ev.compare(0, 1, "d") == 0 && ev.size() > 1) {
                    key(ev.substr(1), true);
                } else if (ev.compare(0, 1, "b") == 0 && ev.size() > 1) {
                    SDL_Event g{};
                    g.gbutton.which = kTestPad;
                    g.gbutton.button = static_cast<Uint8>(SDL_GetGamepadButtonFromString(ev.c_str() + 1));
                    g.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
                    buttonSetupEvent(g);
                    g.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
                    buttonSetupEvent(g);
                } else if (ev.compare(0, 1, "t") == 0 && ev.size() > 1) {
                    // (tNAME: a trigger pressed all the way and let go, SDL's name: tlefttrigger, trighttrigger)
                    SDL_Event g{};
                    g.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
                    g.gaxis.which = kTestPad;
                    g.gaxis.axis = static_cast<Uint8>(SDL_GetGamepadAxisFromString(ev.c_str() + 1));
                    g.gaxis.value = 32767;
                    buttonSetupEvent(g);
                    g.gaxis.value = 0;
                    buttonSetupEvent(g);
                } else if (ev.compare(0, 4, "shot") == 0) {
                    drawSetup();
                    const std::string file = test.prefix + "-" + ev.substr(4) + ".png";
                    WritePng(file.c_str(), shown.data(), static_cast<uint32_t>(frozenW), static_cast<uint32_t>(frozenH));
                } else if (ev.compare(0, 5, "proof") == 0 || ev.compare(0, 4, "feed") == 0) {
                    // (what the game makes of that key held: its own reading of the controls, with the bindings as they are now)
                    static bool keys[SDL_SCANCODE_COUNT];
                    memset(keys, 0, sizeof(keys));
                    const std::string name = ev.substr(ev[0] == 'p' ? 5 : 4);
                    keys[SDL_GetScancodeFromName(name.c_str())] = true;
                    const uint32_t bits = port::BoundBits(table, bindings, 0, keys, nullptr);
                    fprintf(stderr, "setup-test: %s held: the game is given controls 0x%03X of player 1\n", name.c_str(), bits);
                    if (ev[0] == 'f') {
                        held.push_back({frameCount + 1, 3, bits & 0x3FFu, 0});
                    }
                }
            }
            buttonSetup = recomp::sdl::ButtonSetup();
            menu.Close();
        }
        // (MARE_CHANGES=SEED, a check's: every 40 frames one thing changed as the menu would while the game goes on: the resolution, the shader,
        // Widescreen, the lag options, Rewind, the window's size, a state saved or loaded; boards/zn/checks/changes.sh)
        static const char *const changes = getenv("MARE_CHANGES");
        if (changes && !unseen && !booting && frameCount % 40 == 0) {
            const uint64_t x = (strtoull(changes, nullptr, 0) * 0x9E3779B97F4A7C15ull + frameCount) * 0xBF58476D1CE4E5B9ull, dice = x ^ x >> 31;
            static constexpr struct {
                const char *id;
                int values;
            } kChanged[] = {{"internal_resolution", 4}, {"internal_resolution", 4}, {"shader", 3}, {"widescreen", 2}, {"run_ahead", 3}, {"one_frame_less", 2}, {"draw_at_once", 2}, {"newest_controls", 2}, {"rewind", 2}};
            const size_t which = dice % (std::size(kChanged) + 3);
            const int value = static_cast<int>(dice >> 8 & 0xFFFF);
            if (which < std::size(kChanged)) {
                if (const size_t at = FeatureIndex(kChanged[which].id); at < features.size()) {
                    features[at] = value % kChanged[which].values;
                    fprintf(stderr, "changes: frame %llu %s %d\n", static_cast<unsigned long long>(frameCount), kChanged[which].id, features[at]);
                }
            } else if (which == std::size(kChanged)) {
                static constexpr int kWindows[4][2] = {{640, 480}, {1280, 720}, {960, 720}, {500, 700}};
                SDL_SetWindowSize(window, kWindows[value % 4][0], kWindows[value % 4][1]);
                fprintf(stderr, "changes: frame %llu window %d\n", static_cast<unsigned long long>(frameCount), value % 4);
            } else {
                static bool saved = false;
                (which == std::size(kChanged) + 1 || !saved ? saveSlotAt : loadSlotAt) = frameCount; // (at the next frame, as --save-slot's)
                fprintf(stderr, "changes: frame %llu state\n", static_cast<unsigned long long>(frameCount));
                saved = true;
            }
        }
        for (const MenuTest &test : menuTests) {
            if (test.frame != frameCount) {
                continue;
            }
            openMenu();
            int windowShotsTaken = 0;
            for (char k : test.keys) {
                // (w: the window as it is shown with the menu open, beside it what Side art shows then, written beside
                // the menu's shot as <shot>-window-N.png: --software)
                if (k == 'w') {
                    windowShotNow = test.shot + "-window-" + std::to_string(++windowShotsTaken) + ".png";
                    drawMenu();
                    followSideArt();
                    show(shown, frozenW, frozenH);
                    windowShotNow.clear();
                    continue;
                }
                if (k >= '0' && k <= '9') {
                    // (a finger's tap, half way across and at that tenth of the way down the window: the menu's taps)
                    int ow = 0, oh = 0;
                    SDL_GetWindowSizeInPixels(window, &ow, &oh);
                    drawMenu();
                    touch.Layout(ow, oh, place());
                    const float y = (static_cast<float>(k - '0') + 0.5f) / 10 * static_cast<float>(oh);
                    touch.Scripted(SDL_EVENT_FINGER_DOWN, ow / 2.0f, y);
                    touch.Scripted(SDL_EVENT_FINGER_UP, ow / 2.0f, y);
                    for (const recomp::Menu::Chosen &chosen : menuTaps) {
                        handleChosen(chosen);
                    }
                    menuTaps.clear();
                    if (!menu.IsOpen()) {
                        break;
                    }
                    continue;
                }
                // (h: a hotkey for the option chosen, k: F4 given as the key it asked for, g: the menu closed and F4 pressed in
                // the game, which says what it did on stderr)
                if (k == 'k' || k == 'g') {
                    SDL_Event f3{};
                    f3.type = SDL_EVENT_KEY_DOWN;
                    f3.key.scancode = SDL_SCANCODE_F4;
                    if (k == 'k') {
                        bool changed = false;
                        recomp::sdl::HotkeyListen(f3, menu, hotkeys, hotkeyIds, hotkeyTaken, changed);
                        if (changed && !settingsPath.empty()) {
                            recomp::Ini ini(settingsPath);
                            ini.load();
                            ini.set("menu", "hotkeys", hotkeys.Save());
                            ini.save();
                        }
                    } else {
                        menu.Close();
                        port::LogLine(stderr, "hotkey: %s\n", recomp::sdl::HotkeyPress(f3, menu, hotkeys, hotkeyIds).c_str());
                        break;
                    }
                    drawMenu();
                    continue;
                }
                const unsigned b = k == 'h' ? recomp::kMenuHotkey : k == 'u' ? recomp::kMenuUp : k == 'd' ? recomp::kMenuDown : k == 'l' ? recomp::kMenuLeft
                                 : k == 'r' ? recomp::kMenuRight
                                 : k == 'n' ? recomp::kMenuTabNext : k == 'p' ? recomp::kMenuTabPrev : k == 'c' ? recomp::kMenuConfirm : recomp::kMenuBack;
                drawMenu();
                handleChosen(menu.Buttons(b));
                if (!menu.IsOpen()) {
                    break;
                }
            }
            if (menu.IsOpen()) {
                drawMenu();
            }
            WritePng(test.shot.c_str(), shown.data(), static_cast<uint32_t>(frozenW), static_cast<uint32_t>(frozenH));
            menu.Close();
        }
        if (stopAfter && frameCount >= stopAfter && !unseen && (!waitingHost || frameCount >= stopAfter + 3600)) {
            running = false; // (a check's run ends once a game run unseen is where it was going; hosting from the menu,
                             // once the match has had its frames, or a minute on if nobody came)
        }
        if ((stopAfter && !realTime && !netOn && !waitingHost) || unseen || previewFast) {
            continue; // (checks run as fast as the machine goes, but --real-time's; an online match's at the board's speed)
        }
        if (bfiActive) {
            const port::BfiCadence &c = bfi.Cadence();
            for (int i = 1; i < c.lit; i++) {
                presentRepeat();
            }
            bfiNeedBlack = true;
            lagPacedAt = frameCount; // (no time known to be left: no looks)
            // Safeguard: if VSync did not block (e.g. window minimized/occluded or driver forced VSync off),
            // sleep out the remaining frame time so the game never runs away uncapped.
            const auto expected = std::chrono::nanoseconds(static_cast<int64_t>(1e9 / c.effectiveHz));
            const auto now = std::chrono::steady_clock::now();
            if (now - next < expected * 3 / 4) {
                std::this_thread::sleep_until(next + expected);
                next = std::chrono::steady_clock::now();
            } else {
                next = now;
            }
            continue;
        }
        if (paced) {
            const double frameNs = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(Hw::kFrameTime).count());
            lagSpare(std::chrono::steady_clock::now() + std::chrono::nanoseconds(static_cast<int64_t>(lookTime.LeftBeforeRefresh(frameNs))));
            arcade.Shown(); // (the frame delay's wait)
            next = std::chrono::steady_clock::now();
            continue;
        }
        if (fast || speed != recomp::layout::kFull) {
            arcade.Menu(); // (not the board's pace: nothing measured)
        } else {
            arcade.BoardPace(onArcade()); // (in an arcade mode, the rate as measured goes in the log)
        }
        const auto boardFrame = [&] {
            if constexpr (requires { hw.FrameTime(); }) {
                return hw.FrameTime();
            } else {
                return frameTime;
            }
        }();
        next += fast ? boardFrame / 6 : boardFrame * rate.ticks / rate.frames;
        lagSpare(next);
        const auto now = std::chrono::steady_clock::now();
        if (next > now) {
            if (earlyFrameOn() && !fast && speed == recomp::layout::kFull) {
                // Early frame (frontend/early_frame.h): start the next frame as soon as the controls change (at most a
                // frame early, keeping the board's clock), and run an early frame again if chords arrive before due
                const auto earliest = next - frameTime;
                const auto slice = std::chrono::microseconds(500);
                for (auto at = now; at < next; at = std::chrono::steady_clock::now()) {
                    const bool due = at >= earliest;
                    if (due || early.pending) {
                        if (!held.empty()) {
                            scriptAt(frameCount); // (checks: a --press of the next frame is seen in this wait, as a player's would be)
                        }
                        uint32_t sampled[3] = {};
                        const bool sampledOk = controls.Sample(sampled);
                        const uint64_t heldPacked = sampledOk ? port::PackEarlyControls(sampled[0], sampled[1]) : early.read;
                        const port::EarlyStep step = port::EarlyLook(early.before, early.read, heldPacked, early.pending, due, sampledOk && earlyMay());
                        if (step == port::EarlyStep::Again) {
                            const uint64_t amended = port::EarlyAmendedAll(early.before, early.read, heldPacked);
                            if (amended != early.read) {
                                uint32_t players[3] = {static_cast<uint32_t>(amended & kInPlayerBits),
                                                       static_cast<uint32_t>((amended >> 16) & kInPlayerBits), early.readPads[2]};
                                early.read = amended;
                                early.readPads[0] = players[0];
                                early.readPads[1] = players[1];
                                early.agains++;
                                const size_t soundBefore = hw.Sound().size();
                                if (netOn) {
                                    const uint16_t netCtrl = static_cast<uint16_t>((early.netRead & ~kInPlayerBits) | (players[net->Local()] & kInPlayerBits));
                                    early.netRead = netCtrl;
                                    net->Amend(netGame, netCtrl);
                                    hw.Sound().resize(soundBefore);
                                } else {
                                    hw.EarlyBack();
                                    const uint32_t *forcedWas = controls.forced;
                                    controls.forced = players;
                                    controls.readThisFrame = false;
                                    beforeFrame();
                                    hw.BeforeFrame();
                                    board->RunFrame();
                                    hw.AfterFrame(false);
                                    if (!controls.readThisFrame) {
                                        controls.Read();
                                    }
                                    if (ThisGame().afterFrame) {
                                        ThisGame().afterFrame(*board, features);
                                    }
                                    controls.forced = forcedWas;
                                    hw.Sound().resize(soundBefore);
                                    if (attempt.size() > early.attemptSize) {
                                        attempt.back() = {{players[0], players[1], players[2]}};
                                    }
                                    if (replayRun.recording && replayRun.frames.size() > early.replaySize) {
                                        replayRun.frames.back() = {{players[0], players[1], players[2]}};
                                        if (replayRun.parts.size() == replayRun.frames.size()) {
                                            const uint64_t k = board->frame - replayRun.start - 1; // (the frame's hash is this run's)
                                            replayRun.parts.back() = board->StateHashPart(static_cast<uint32_t>(k % kReplayParts), kReplayParts);
                                        }
                                    }
                                    if (plays.Recording() && board->frame > plays.Start()) {
                                        const uint64_t k = board->frame - plays.Start() - 1;
                                        plays.Amend(board->frame, players, board->StateHashPart(static_cast<uint32_t>(k % kReplayParts), kReplayParts));
                                    }
                                }
                                bool amendAheadBegun = false;
                                size_t amendSound = 0;
                                if (ahead > 0) {
                                    uint16_t netShown[2] = {};
                                    if (!netOn || net->ShownFrame(netShown)) {
                                        amendSound = hw.Sound().size();
                                        hw.BeginAhead();
                                        amendAheadBegun = true;
                                        for (int i = 0; i < ahead; i++) {
                                            uint32_t forcedNet[3];
                                            const uint32_t *forcedWas = controls.forced;
                                            if (netOn) {
                                                const int me = net->Local();
                                                const std::vector<int> &theirs = net->TheirFeatures();
                                                forcedNet[0] = Autofire(netShown[0] & kBoardBits, board->frame, me == 0 ? features : theirs);
                                                forcedNet[1] = Autofire(netShown[1] & kBoardBits, board->frame, me == 1 ? features : theirs);
                                                forcedNet[2] = ((netShown[0] & port::kStartBit) ? kSysStart1 : 0u) | ((netShown[1] & port::kStartBit) ? kSysStart2 : 0u) |
                                                               ((netShown[0] & port::kCoinBit) ? kSysCoin1 : 0u) | ((netShown[1] & port::kCoinBit) ? kSysCoin2 : 0u);
                                                controls.forced = forcedNet;
                                                controls.readThisFrame = false;
                                            }
                                            beforeFrame();
                                            hw.AheadFrame();
                                            if (netOn) {
                                                controls.forced = forcedWas;
                                            }
                                        }
                                    }
                                }
                                turnPicture(wantPixels);
                                presentPicture();
                                if (amendAheadBegun) {
                                    hw.EndAhead();
                                    if (hw.Sound().size() > amendSound) {
                                        hw.Sound().resize(amendSound);
                                    }
                                }
                                boardNsSeen = boardTime.ns;
                                boardCountSeen = boardTime.count;
                            }
                            if (due) {
                                earlySettle();
                            }
                            continue;
                        }
                        if (due && early.pending) {
                            earlySettle();
                        }
                        if (step == port::EarlyStep::Start) {
                            early.frames++;
                            early.started = true;
                            early.aheadNs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(next - at).count());
                            break;
                        }
                    }
                    const auto to = std::min(next, std::chrono::steady_clock::now() + slice);
                    if (awake::Mode() >= 2 || (awake::Mode() == 1 && to > next - std::chrono::milliseconds(3))) {
                        awake::SpinWhile([&]() { return std::chrono::steady_clock::now() >= to; });
                    } else {
                        std::this_thread::sleep_until(to);
                    }
                }
            } else if (!aheadKept.frames.empty() && aheadEarlyOn) {
                waitAhead(next); // (the same, and the frames ahead run again early if the controls change)
            } else {
                awake::PaceUntil(next); // (slept, or the last of it spun: CPU use while waiting, frontend/keep_awake.h)
            }
        } else if (now - next > frameTime * 4) {
            next = now; // (fell behind: start again from now)
        }
    }
    earlySettle();
    if (getenv("MARE_REPORT_LAG")) {
        fprintf(stderr, "input lag: %llu of the looks' frames in spare time, %llu in a frame's own\n", static_cast<unsigned long long>(lagInSpare),
                static_cast<unsigned long long>(lagInFrame));
    }
    if (early.frames) {
        fprintf(stderr, "early frame: %llu frames started early by a press (%llu amended)\n",
                static_cast<unsigned long long>(early.frames), static_cast<unsigned long long>(early.agains));
    }
    arcade.Close(); // (the desktop's mode as it was)
    sceneExport.StopClip(true); // (a scene clip still recording: its frames so far kept, its writers done before the end)
    if (net && netOn) {
        net->Leave();
        net->Report(true);
    }
    if (netHashes) {
        fclose(netHashes);
    }
    if (netLog) {
        fclose(netLog);
    }
    if (sideArtMaking) {
        SDL_KillProcess(sideArtMaking, true);
        SDL_DestroyProcess(sideArtMaking);
    }
    if (!sideArtOut.empty()) {
        // (all the moments' pictures, or the run failed: side-art.txt only for a whole set, so it is tried again)
        if (sideArtSaved != sideArtAt.size()) {
            fprintf(stderr, "side art: %zu of %zu pictures made\n", sideArtSaved, sideArtAt.size());
            return 1;
        }
        // (a pixel's shape: the picture as the player sees it is a 4:3 monitor's, stood up or not)
        const double shown = turnedH > turnedW ? 3.0 / 4.0 : 4.0 / 3.0;
        const double aspect = turnedW > 0 ? shown * turnedH / turnedW : 1.0;
        if (sideArtRun >= 0) {
            // (one run of several: its pictures, and their shape for the side-art.txt the first run's caller writes)
            if (FILE *f = fopen((sideArtOut + "/.pixel-shape").c_str(), "w")) {
                fprintf(f, "%.6f\n", aspect);
                fclose(f);
            }
            printf("side art: run %d, %zu pictures\n", sideArtRun, sideArtSaved);
            return 0;
        }
        port::FinishSideArt(sideArtOut, sideArtPlan, aspect);
        printf("side art: %zu pictures in %s\n", sideArtSaved, sideArtOut.c_str());
        return 0;
    }
    if (replayRun.playing) {
        replayStop(false); // (quitting in a replay: the player's board back first, so what is kept is the player's)
    }
    saveKept();
    saveFlash(true);
    saveScores();
    stateSaver.Flush();
    gadgets.Over();
    saveBests();
    saveWriter.Flush();
    if (inputs) {
        fclose(inputs);
    }
    if (states) {
        fclose(states);
    }
    if (pictures) {
        fclose(pictures);
    }
    hostTime.Report();
    if (!aheadKept.frames.empty()) {
        hw.NetBack(aheadKept.frames.front().place); // (the game's own frame, for what is said and kept at the end)
        aheadForget();
    }
    replayStop(true); // (a replay being recorded is written as it is: quitting ends it)
    plays.End();
    plays.Flush();
    autoAhead.Report(stdout);
    if (aheadKept.kept + aheadKept.again) {
        printf("run-ahead: %llu frames kept, %llu run again\n", static_cast<unsigned long long>(aheadKept.kept),
               static_cast<unsigned long long>(aheadKept.again));
        if (aheadEarly) {
            printf("run-ahead: %llu times run again early, in the wait (%llu of them past the frame's time)\n",
                   static_cast<unsigned long long>(aheadEarly), static_cast<unsigned long long>(aheadEarlyLate));
        }
    }
    const int result = hw.Report();
    if (getenv("MARE_REPORT_INPUT")) {
        fprintf(stderr, "input: %llu reads in %llu frames\n", static_cast<unsigned long long>(controls.reads), static_cast<unsigned long long>(frameCount));
    }
    return result;
}

// The features as the launcher has them (--list-features here, RecompListFeatures on Android: frontend/android.cpp), those
// it shows marked: kInLauncher's and kInBoth's. (Android's list once had none marked, so its launcher showed none of
// them: the user's testers, 2026-12-09)
std::string port::LauncherFeatureList() {
    std::vector<recomp::FeatureInfo> list = AllFeatures();
    for (recomp::FeatureInfo &f : list) {
        if (std::any_of(std::begin(kInLauncher), std::end(kInLauncher), [&f](const char *name) { return f.name == name; }) ||
            std::any_of(std::begin(kInBoth), std::end(kInBoth), [&f](const char *name) { return f.name == name; })) {
            f.flags |= recomp::kFeatureLauncher;
        }
    }
    return FeatureListFor(list);
}
