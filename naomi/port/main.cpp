// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The game in a window: the board's picture each frame, the keyboard and gamepads as the JVS I/O board's controls.
// (First version: SDL's renderer for the picture; the SDL_GPU presenter, the in-game menu and the launcher follow.)
//
//   <game> --roms SET.zip|SET.7z|FOLDER [--settings settings.ini] [--saves FOLDER] [--fullscreen]
// (the launcher starts it so; game.cfg is built in)
//
// Keys: arrows and A S D / Z X C (player 1's stick and six buttons), Enter start, 5 coin, F2 test, 9 (or F3) service,
// Tab player 1's controls on player 2, Esc or F1 the in-game menu (open and close; Backspace a page back; the mouse
// works in it), F5 / F9 save and load a state, F6 / F7 the slot, P pause, O a frame on while paused (held: frame after
// frame), - and = the speed, F11 or Alt+Enter full screen, F12 a screenshot, Backspace start over (training).
// Gamepads: the launcher's Controllers page says which is which player's (or Not used); the rest go, in the order they
// were connected, to the players without one; Guide, the left stick's click, or Start and Select together opens and
// closes the menu (B a page back); the left shoulder starts over (training).
#include "app_version.h"
#include "log_later.h"
#include "../recomp-common/start_launcher.h"
#include "../machine/naomi.h"
#include "../third_party/caique_aica_model.h"
#include "../runtime/dummy.h"
#include "../runtime/game.h"
#include "../runtime/romset.h"
#include "../runtime/model.h"
#include "../runtime/model_panel.h"
#include "../runtime/session.h"
#include "../runtime/soundtrack.h"
#include "../runtime/state.h"
#include "../recomp-common/button_panel.h"
#include "../recomp-common/arcade_screen.h"
#include "../recomp-common/borderless.h"
#include "../recomp-common/crt_picture.h"
#include "../recomp-common/gamepads.h"
#include "../recomp-common/menu.h"
#include "../recomp-common/message_box.h"
#include "../recomp-common/menu_layout.h"
#include "../recomp-common/menu_sdl.h"
#include "../recomp-common/menu_theme_file.h"
#include "../recomp-common/menu_turn.h"
#include "../recomp-common/i18n.h"
#include "../recomp-common/own_shaders.h"
#include "../recomp-common/state_slots.h"
#include "../runtime/own_shader.h"
#include "again.h"
#include "auto_ahead.h"
#include "bindings.h"
#include "chord_coin.h"
#include "online_taps.h"
#include "controls.h"
#include "capture.h"
#include "../recomp-common/hotkey.h"
#include "../recomp-common/icon.h"
#include "../recomp-common/idle_cursor.h"
#include "../../assets/icon/icon_png.h" // (MARE's icon, the window's: naomi/assets/icon is Naomicomp's)
#include "../../launcher/src/logo_picture.h"
#include "../../frontend/menu_places.h"
#include "socd.h"
#include "gpu_render.h"
#include "../../frontend/command_line.h"
#include "../../frontend/crash_log.h"
#include "../video/wide.h"
#include "early_frame.h"
#include "auto_picture.h"
#include "exact_picture.h"
#include "file_url.h"
#include "deflicker.h"
#include "hud.h"
#include "jp_keys.h"
#include "key_script.h"
#include "maple_keys.h"
#include "loading.h"
#include "light_gun.h"
#include "../runtime/gun_aim.h"
#include "../runtime/gun_sight.h"
#include "match_replay.h"
#include "net_game.h"
#include "png_write.h"
#include "first_picture.h"
#include "preview_run.h"
#include "replace_file.h"
#include "ahead_kept.h"
#include "rollback.h"
#include "shading.h"
#include "side_art.h"
#include "side_pictures.h"
#include "../recomp-common/text.h"
#include "../../frontend/gadget_panels.h"
#include "../../frontend/game_mode.h"
#include "../../frontend/menu_letters.h"
#include "game_speed.h"
#include "../../frontend/auto_early.h"
#include "../../frontend/layer_mix.h"
#include "../../frontend/look_time.h"
#include "../../frontend/perf_log.h"
#include "../../frontend/save_writer.h"
#include "../../frontend/warm_program.h"
#include "soundtrack.h"
#include "turn.h"
#include "mono_sound.h"
#include "sound_filter.h"
#include "state_file.h"
#include "state_ring.h"
#define MARE_BACKUP_I18N
#define MARE_I18N_INCLUDED
#include "../../frontend/backup_start.h"
#include "../../frontend/i18n.h"
#include "../../frontend/pad_script.h"
#include "../../frontend/replay_controls.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <utility>
#include <set>
#include <vector>
#include <cstdio>
#include <ctime>
#include <map>
#include <sstream>
#include <string>
#include <thread>

using namespace naomicomp;

namespace {
// (a key a keyboard game takes for itself: letters, numbers, Enter, Backspace, Tab, space and punctuation; not Esc or
// the function keys, which stay the port's)
bool TypedKey(SDL_Scancode code) {
    return code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_SLASH && code != SDL_SCANCODE_ESCAPE;
}
// The board's frame time (from its video timing: 525 lines of 858 pixels at 27 MHz): about 59.94 Hz at 31 kHz
constexpr long long kFrameNanoseconds = 16683350;
// The board's picture for an arcade monitor (recomp-common/arcade_sdl.h): 640 x 480 at its frame rate. (Never fewer than
// 240 lines, so a super resolution is only ever one of its own 480, and ArcadeLines has nothing to do)
const recomp::sdl::ArcadeBoard kArcadeBoard{640, 480, 1e9 / static_cast<double>(kFrameNanoseconds)};

// The Arcade monitor page (recomp-common/arcade_sdl.h; cps2recomp's, with the same names): two choices, set on the
// launcher (kFeatureLauncherOnly: the in-game menu can only turn the CRT output back off, so a mode the monitor may
// not take is never chosen while playing), the rest following from them: full screen on the CRT, 2560 x 480 at the
// board's exact rate (made by Switchres on Windows, else a mode the system lists), synced to the screen, the menu
// compact. (set on the launcher, and shown there)
constexpr unsigned kSetOnLauncher = static_cast<unsigned>(kFeatureLauncherOnly) | static_cast<unsigned>(recomp::kFeatureLauncher);

// What the in-game menu leaves out, to keep it to what a player changes while playing (as cps2recomp's, 2026-11-29): the
// settings that are set once are the launcher's (kFeatureLauncher: the arcade monitor's below), and the board's own
// settings its Board card. Resolution, Slowdown and the SOCD cleaner are on both: the difference is seen at once
bool InGameMenu(const recomp::FeatureInfo &f) {
    return f.category != recomp::layout::kBoard && f.category != "Arcade monitor" && (!(f.flags & recomp::kFeatureLauncher) || f.name == "resolution" || f.name == "screen" || f.name == "slowdown_off" || f.name == "socd");
}
// The order a tab's rows come in: those most often changed first (the rest after them, as the game lists them)
int MenuRank(const std::string &name) {
    static const char *const kOrder[] = {
        "free_play", "slowdown_off", "run_ahead", "early_frame", "one_frame_less", "draw_at_once", "newest_controls", "rewind", "rewind_countdown", "practice_point",                                                 // Game
        "widescreen", "resolution", "screen", "shader", "scaling", "flicker_blend", "display_vsync", "side_art", "side_art_picture", "side_art_size", "side_art_blur", "overlay_opacity", "overlay_text", "overlay_font", "input_lag", "fps_counter",                     // Display
        "unlock_all", "infinite_lives",                                                                       // Cheats
        "boxes", "frame_data", "frame_meter", "input_display", "damage", "infinite_health", "infinite_meter", // Training
        "infinite_time", "start_over_at", "training_stage", "join_two",
    };
    for (size_t i = 0; i < std::size(kOrder); i++) {
        if (name == kOrder[i]) {
            return static_cast<int>(i);
        }
    }
    return static_cast<int>(std::size(kOrder));
}

// The Shader's presets, in the order of its choices after Off (the folders and files of RetroArch's slang-shaders, copied
// to shaders/ beside the program by tools/shaders.py; cps2recomp's and spelunkomp's list), then Your own, which has none
const char *const kShaderPresets[] = {
    "crt/crt-geom-mini.slangp", "crt/crt-lottes.slangp", "crt/crt-royale.slangp", "crt/crt-guest-advanced-fast.slangp",
    "crt/zfast-crt.slangp", "crt/newpixie-crt.slangp",
    "cathode/cathode.slangp", "retro-crisis/crt-dos-clean.slangp", "retro-crisis/crt-dos-dirty.slangp",
    "retro-crisis/crt-dos-scanlines.slangp",
    "scanlines/scanline-fract.slangp",
    "pixel-art-scaling/sharp-bilinear-scanlines.slangp", "scanlines/ossc.slangp",
    "scanlines/integer-scaling-scanlines.slangp", "edge-smoothing/xbrz/xbrz-freescale-multipass.slangp",
    "edge-smoothing/scalefx/scalefx.slangp",
};
static_assert(std::size(kShaderPresets) + 2 == kShaderCount, "a preset for every choice but Off and Your own");
// Your own's presets (recomp-common/own_shaders.h): the folder every game shares, in the launcher's folder (named so; the
// launcher says where in RECOMP_SHADERS), and this game's own, beside its settings.ini
constexpr const char *kLauncherName = "Naomicomp"; // (the shared shaders' folder's name: kept)
// The in-game menu's logo, its side in pixels (the menu draws it smaller, averaging)
constexpr int kMenuLogoSide = 144;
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
// The preset file the Shader's choice `value` names; "" for none (Off; or Your own with none, and `why`)
std::string ShaderPreset(int value, const std::string &settingsPath, const std::string &own, std::string &why) {
    namespace fs = std::filesystem;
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
    if (value < 1 || value > static_cast<int>(std::size(kShaderPresets))) {
        return "";
    }
    const char *const entry = kShaderPresets[value - 1];
    // (beside the program, or in a macOS app its Resources; NAOMICOMP_SHADERS for another folder)
    if (const char *folder = getenv("NAOMICOMP_SHADERS")) {
        return (fs::path(folder) / entry).string();
    }
    const std::string &base = port::AppBase();
    const fs::path program = !base.empty() ? fs::path(base) : fs::path(".");
    std::error_code error;
    for (const fs::path &at : {program / "shaders", program / ".." / "Resources" / "shaders"}) {
        if (fs::exists(at / entry, error)) {
            return (at / entry).string();
        }
    }
    return (program / "shaders" / entry).string();
}

// Hotkeys for the menu's options are off for now, as in cps2recomp (the code stays)
constexpr bool kHotkeys = false;

constexpr const char *kControlsPage = "Controls"; // (the menu's tab and page of the player's keys and buttons)

std::vector<recomp::FeatureInfo> ArcadeFeatures() {
    namespace sdl = recomp::sdl;
    // (The board sends 640 x 480 at 31 kHz; on a 15 kHz CRT that is its 480 lines interlaced, as the board does for a 15 kHz
    // cabinet. Never fewer than 240 lines, so a super resolution is only ever one of its own 480)
    static const std::string output = sdl::CrtOutputDescription(kArcadeBoard);
    // (Display, set on the launcher: how F11, Alt+Enter and the launcher's Full screen take the screen: borderless.h)
    static const std::string borderless = sdl::BorderlessDescription("F11 and Alt+Enter", true);
    return {{sdl::kBorderlessFeature, "Display", sdl::kBorderlessName, borderless.c_str(), recomp::kFeatureLauncher,
             std::vector<std::string>(std::begin(sdl::kBorderlessChoices), std::end(sdl::kBorderlessChoices))},
            {"crt_output", "Arcade monitor", "CRT output", output.c_str(), kSetOnLauncher,
             std::vector<std::string>(std::begin(sdl::kCrtOutputNames), std::end(sdl::kCrtOutputNames))},
            {"crt_display", "Arcade monitor", "CRT screen", sdl::kCrtScreenDescription, kSetOnLauncher,
             std::vector<std::string>(std::begin(sdl::kCrtScreenNames), std::end(sdl::kCrtScreenNames))}};
}
} // namespace

int main(int argc, char **argv) {
#ifndef __ANDROID__
    port::KeepLogOnCrash(); // (the output is written as it goes; a crash's last lines too, and on Windows where it was)
#endif
    if (getenv("NAOMICOMP_LOG_LATE")) { // (for timed checks: the lines kept, and written when the game is closed)
        static char kept[4 << 20];
        setvbuf(stderr, kept, _IOFBF, sizeof kept);
    }
    kVersion = port::AppVersion().c_str();
    AddProgramFeatures(ArcadeFeatures()); // (before anything asks for AllFeatures)
    AddProgramFeatures(Capture::Features());
    Capture capture; // (the Capture tab: scenes, clips, videos; port/capture.h)
    std::string configPath, romFolder = "rom", savesFolder, settingsPath;
    std::string soundtrackFolder;
    bool fullscreen = false, mute = false, softwareOnly = false;
    unsigned scale = 0; // (0: as the Resolution feature says)
    uint64_t stopAfter = 0, coinAt = 0, frameCount = 0;
    bool unpaced = false;
    std::map<uint64_t, std::string> shots, dumps, windowShots;
    port::PadScript padScript; // (--pad-script: a check's virtual gamepad, frontend/pad_script.h)
    port::KeyScript keyScript; // (--key-script: a check's window-only SDL keyboard events, port/key_script.h)
    bool makeSideArt = false;
    bool preview = false, previewFast = false; // (--preview, --preview-video: port/preview_run.h)
    recomp::preview::Writer previewOut;
    int windowWidth = 1280, windowHeight = 960; // (--window-size WxH: the window made so large, for checks)
    uint64_t rewindAt = UINT64_MAX, rewindFor = 0;
    struct Press {
        uint64_t from, count;
        uint16_t bits;
        int player;
    };
    std::vector<Press> presses;
    struct Watch {
        uint32_t address, length;
        std::vector<uint8_t> last;
    };
    std::vector<Watch> watches;
    struct FeatureChange {
        uint64_t frame;
        std::string name;
        int value;
    };
    std::vector<FeatureChange> featureChanges;
    std::vector<uint64_t> controlTwoAt;
    bool startViewer = false;
    std::vector<uint64_t> attractAt; // (checks: Attract mode's command at frames)
    std::vector<std::pair<uint64_t, int>> pointAt; // (checks: the practice point's buttons pressed at frames: 0 set, 1 back, 2 replay)
    std::string forcedFeatures;
    struct Poke {
        uint64_t from;
        uint32_t address;
        uint8_t value;
    };
    std::vector<Poke> pokes;
    struct MenuTest {
        uint64_t frame;
        std::string keys, shot;
    };
    std::vector<MenuTest> menuTests; // (--menu, as many as wanted)
    std::string stateIn;                     // (--state-in FILE: the run starts from a save state, for checks)
    std::map<uint64_t, std::string> stateOut; // (--state-out FRAME:FILE: one saved after that frame)
    Netplay::Settings netSettings;
    bool online = false;
    std::string hashLog;
    struct ViewerAct {
        uint64_t from = 0, count = 1;
        uint32_t act = 0;
    };
    std::vector<ViewerAct> viewerActs; // (--replay-viewer)
    std::string matchReplayPath;
    bool earlyTest = false; // (--early-test: what is pressed together first run with a part of it, then again with all)
    std::map<uint64_t, std::array<uint16_t, 6>> inputPlay; // (--input-play FILE: each frame's controls, as --hash-log wrote them, and player 1's stick and triggers if they follow)
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--preview" || a == "--preview-video") {
            if (!previewOut.Open()) {
                return 1; // (never on to the game itself: the player asked for no window)
            }
            preview = true;
            previewFast = a == "--preview-video";
        } else if (a == "--list-features" && !preview) {
            fputs(recomp::FeatureListText(AllFeatures()).c_str(), stdout); // (the launcher's Features page)
            return 0;
        }
        if (a == "--game" && i + 1 < argc) {
            configPath = argv[++i];
        } else if (a == "--roms" && i + 1 < argc) {
            romFolder = argv[++i];
        } else if (a == "--soundtrack" && i + 1 < argc) {
            soundtrackFolder = argv[++i]; // (the custom soundtrack's folder, as the launcher chose it: port/soundtrack.h)
        } else if (a == "--player-files" && i + 1 < argc) {
            naomicomp::playerFiles = argv[++i]; // (the game's own folder: runtime/romset.h)
        } else if ((a == "--settings" || a == "--saves") && i + 1 < argc) {
            (a == "--saves" ? savesFolder : settingsPath) = argv[++i]; // (both kept for the menu and NVRAM saves, to come)
        } else if (a == "--match-replay" && i + 1 < argc) {
            matchReplayPath = argv[++i]; // (a kept match, played as the game starts: the launcher's Tools tab)
        } else if (a == "--replay-viewer" && i + 1 < argc) {
            unsigned long long from = 0, count = 1; // (checks: FRAME:COUNT:ACT, the replay viewer's controls held, port::ReplayViewer::Act)
            unsigned act = 0;
            sscanf(argv[++i], "%llu:%llu:%i", &from, &count, &act);
            viewerActs.push_back({from, count, act});
        } else if (a == "--fullscreen") {
            fullscreen = true;
        } else if (a == "--mute") {
            mute = true;
        } else if (a == "--frames" && i + 1 < argc) {
            stopAfter = strtoull(argv[++i], nullptr, 0); // (checks: quit after this many frames)
        } else if (a == "--shot" && i + 1 < argc) {
            const std::string v = argv[++i]; // FRAME:file.png (the GPU's render, read back)
            shots[strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0)] = v.substr(v.find(':') + 1);
        } else if (a == "--press" && i + 1 < argc) {
            unsigned long long from = 0, count = 0;
            unsigned bits = 0, player = 1;
            sscanf(argv[++i], "%llu:%llu:%x:%u", &from, &count, &bits, &player); // (checks: FRAME:COUNT:BITS[:PLAYER], JVS bits held)
            presses.push_back({from, count, static_cast<uint16_t>(bits), player == 2 ? 1 : 0});
        } else if (a == "--watch-ram" && i + 1 < argc) {
            unsigned address = 0, length = 0; // ADDRESS:LENGTH: printed each frame it changes (for finding things)
            sscanf(argv[++i], "%x:%x", &address, &length);
            watches.push_back({address, length, {}});
        } else if (a == "--dump-ram" && i + 1 < argc) {
            const std::string v = argv[++i]; // FRAME:file (main RAM, for finding things)
            dumps[strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0)] = v.substr(v.find(':') + 1);
        } else if (a == "--menu" && i + 1 < argc) {
            const std::string v = argv[++i]; // FRAME:KEYS:shot.png, or FRAME:KEYS:window:shot.png for the whole window (u d l r a b: the menu's buttons (a confirms), q and e the tab before and after, x an option's default, h a hotkey, k gives it F3, c closes the menu and presses F3 in the game), for checks
            const size_t c1 = v.find(':'), c2 = v.find(':', c1 + 1);
            menuTests.push_back({strtoull(v.substr(0, c1).c_str(), nullptr, 0), v.substr(c1 + 1, c2 - c1 - 1), v.substr(c2 + 1)});
        } else if (a == "--unpaced") {
            unpaced = true; // (as fast as it goes: tools/requirements)
        } else if (a == "--coin-at" && i + 1 < argc) {
            coinAt = strtoull(argv[++i], nullptr, 0);
        } else if (a == "--poke" && i + 1 < argc) {
            unsigned long long f = 0;
            unsigned addr = 0, value = 0;
            sscanf(argv[++i], "%llu:%x:%x", &f, &addr, &value); // FRAME:ADDRESS:BYTE, each frame from FRAME (finding things)
            pokes.push_back({f, addr, static_cast<uint8_t>(value)});
        } else if ((a == "--point-set" || a == "--point-back" || a == "--point-replay") && i + 1 < argc) {
            // FRAME (checks: the practice point's button pressed then)
            pointAt.push_back({strtoull(argv[++i], nullptr, 0), a == "--point-set" ? 0 : a == "--point-back" ? 1 : 2});
        } else if (a == "--attract-at" && i + 1 < argc) {
            attractAt.push_back(strtoull(argv[++i], nullptr, 0));
        } else if (a == "--control-two" && i + 1 < argc) {
            controlTwoAt.push_back(strtoull(argv[++i], nullptr, 0)); // FRAME (checks: as Tab pressed then)
        } else if (a == "--feature-at" && i + 1 < argc) {
            // FRAME:name=N (checks: a feature switched while the game runs, as the menu would)
            const std::string v = argv[++i];
            const size_t colon = v.find(':'), equals = v.find('=');
            if (colon != std::string::npos && equals != std::string::npos) {
                featureChanges.push_back({strtoull(v.c_str(), nullptr, 0), v.substr(colon + 1, equals - colon - 1), atoi(v.c_str() + equals + 1)});
            }
        } else if (a == "--features" && i + 1 < argc) {
            forcedFeatures = argv[++i]; // name,name,-name: on (or off with -) whatever settings.ini says (checks, the launcher)
        } else if (a == "--state-in" && i + 1 < argc) {
            stateIn = argv[++i];
        } else if (a == "--state-out" && i + 1 < argc) {
            const std::string v = argv[++i];
            stateOut[strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0)] = v.substr(v.find(':') + 1);
        } else if (capture.Option(argc, argv, i)) {
            // (--scene, --clip, --video: checks of the Capture tab's, port/capture.h)
        } else if (Netplay::Option(argc, argv, i, netSettings, online)) {
            // (--host [PORT], --join ADDRESS|CODE, --net-*: online play, netplay.h)
        } else if (a == "--early-test") {
            earlyTest = true; // (with Early frame on: --hash-log must not change)
        } else if (a == "--input-play" && i + 1 < argc) {
            std::ifstream in(argv[++i]);
            unsigned long long frame = 0;
            unsigned one = 0, two = 0;
            for (std::string line; std::getline(in, line);) {
                int axes[4] = {};
                if (sscanf(line.c_str(), "%llu %x %x axes %d %d %d %d", &frame, &one, &two, &axes[0], &axes[1], &axes[2], &axes[3]) >= 3) {
                    inputPlay[frame] = {static_cast<uint16_t>(one), static_cast<uint16_t>(two)};
                    std::copy_n(axes, 4, inputPlay[frame].begin() + 2);
                }
            }
        } else if (a == "--hash-log" && i + 1 < argc) {
            hashLog = argv[++i]; // (online: each frame's hash once both players' controls for it are known)
        } else if (a == "--pad-script" && i + 1 < argc) {
            padScript.Parse(argv[++i]);
        } else if (a == "--key-script" && i + 1 < argc) {
            keyScript.Parse(argv[++i]);
        } else if (a == "--window-shot" && i + 1 < argc) {
            const std::string v = argv[++i]; // FRAME:file.png (checks: the window as a shader leaves it)
            windowShots[strtoull(v.substr(0, v.find(':')).c_str(), nullptr, 0)] = v.substr(v.find(':') + 1);
        } else if (a == "--make-side-art-here") {
            makeSideArt = true; // (side_art.h: the launcher's Tools > Make side art runs each game so, unseen)
        } else if (a == "--viewer") {
            startViewer = true; // (checks: the model viewer from the start, as its page's Start begins it)
        } else if (a == "--window-size" && i + 1 < argc) {
            sscanf(argv[++i], "%dx%d", &windowWidth, &windowHeight);
        } else if (a == "--rewind-at" && i + 1 < argc) {
            unsigned long long from = 0, count = 0; // FRAME:TICKS (checks: the rewind button held so long from that frame)
            sscanf(argv[++i], "%llu:%llu", &from, &count);
            rewindAt = from;
            rewindFor = count;
        } else if (a == "--software") {
            softwareOnly = true;
        } else if (a == "--scale" && i + 1 < argc) {
            scale = static_cast<unsigned>(std::max(1, atoi(argv[++i])));
        } else if (const int code = a == "--preview" || a == "--preview-video" || a == "--list-features" ? -1 : port::NotAnOption(a, i + 1 == argc); code >= 0) {
            return code; // (--help, or one it does not know: said, and no game started)
        }
    }
    if (preview) {
        // (a new board's: none of the player's settings, saves or music read or written)
        settingsPath.clear();
        savesFolder.clear();
        soundtrackFolder.clear();
    }
    if (!preview && !makeSideArt) {
        port::WarmProgram(); // (its code read from the disk now, not a piece at a time in play: frontend/warm_program.h)
    }
    // (before anything of the player's is read: a copy of it, when another build ran last)
    const bool notBackedUp = !makeSideArt && !preview && mare::backup::GameStart(settingsPath, port::AppBase().c_str(), getenv("NAOMICOMP_HIDDEN_WINDOW") == nullptr);
    GameConfig config;
    std::string error;
    auto naomi = std::make_unique<Naomi>();
    bool ok = true;
    if (configPath.empty()) {
        ParseGameConfig(BuiltInGameConfig(), config);
        if (config.count("id") && recomp::StartLauncher(argc, config.at("id"), "naomicomp-launcher")) {
            return 0;
        }
    } else {
        ok = ReadGameConfig(configPath, config, error);
    }
    if (online && ((config.count("players") && config["players"] == "1") ||
                   (config.count("maple_keyboards") && !config["maple_keyboards"].empty()))) {
        const std::string title = config.count("name") ? config["name"] : (config.count("id") ? config["id"] : "game");
        fprintf(stderr, "online: %s has no online play\n", title.c_str());
        online = false;
    }
    if (!ok || !LoadNaomiSet(romFolder, config, *naomi, error) || !naomi->Start(error)) {
        fprintf(stderr, "%s\n", error.c_str());
        if (!preview && !makeSideArt) {
            recomp::ShowMessage(SDL_MESSAGEBOX_ERROR, "MARE", "Could not start: " + error + ".\n\nChoose it again in MARE.");
        }
        return 1;
    }
    naomi->logUnknown = false;
    // (the card reader's card, Initial D's: kept in the saves folder)
    if (naomi->hasCardReader && !savesFolder.empty() && !makeSideArt) {
        naomi->cardReader.cardPath = savesFolder + "/card.bin";
    }
    // (the menu's colours, its cog: one choice for the collection's games, kept beside the launcher's settings)
#ifdef __ANDROID__
    recomp::KeepTheme(settingsPath); // (no desktop to show the themes' folder on)
#else
    recomp::KeepTheme(settingsPath, recomp::sdl::OpenFolder);
#endif
    // The features, as settings.ini (from the launcher) has them
    std::vector<int> features(AllFeatures().size(), 0);
    if (!settingsPath.empty()) {
        recomp::Ini ini(settingsPath);
        ini.load();
        features = recomp::FeatureValues(ini, AllFeatures());
        // (settings a player changed before there was Save all replays say nothing of it: on, as for a new player)
        if (const size_t at = FeatureIndex("match_replays"); at < features.size() && recomp::Preset(ini) == "custom" && ini.get("features", "match_replays").empty()) {
            features[at] = 1;
            ini.set("features", "match_replays", "1");
            ini.save();
        }
        port::KeepOldPicture(ini, features);
        frameLogPath = (std::filesystem::path(settingsPath).parent_path() / "frame_data.csv").string(); // (the Frame data log's)
    } else {
        // (no settings file: as the Enhanced preset has them)
        for (size_t i = 0; i < features.size(); i++) {
            features[i] = recomp::FeatureDefault(AllFeatures()[i]);
        }
    }
    // (--features: as the launcher or a check asks, whatever settings.ini says; before the window is made, which the
    // Arcade monitor page places)
    for (size_t from = 0; !forcedFeatures.empty() && from <= forcedFeatures.size();) {
        const size_t comma = forcedFeatures.find(',', from);
        std::string name = forcedFeatures.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
        const bool off = !name.empty() && name[0] == '-';
        if (off) {
            name.erase(0, 1);
        }
        int value = off ? 0 : 1;
        if (const size_t equals = name.find('='); equals != std::string::npos) {
            value = atoi(name.c_str() + equals + 1); // (name=N: a choice's number)
            name.resize(equals);
        }
        for (size_t i = 0; i < AllFeatures().size(); i++) {
            if (AllFeatures()[i].name == name) {
                features[i] = value;
            }
        }
        if (comma == std::string::npos) {
            break;
        }
        from = comma + 1;
    }
    // The board's memories that keep things (the BIOS's and the game's settings, records): from the saves folder when
    // there, written back when they change and at the end
    struct Kept {
        const char *name;
        uint8_t *data;
        size_t size;
    };
    // (the board's as it is now: a reset, as a training session's Start does, puts a new board in the old one's place)
    auto keptNow = [&]() -> std::array<Kept, 3> {
        return {{{"main_eeprom.bin", naomi->mainEeprom.data.data(), naomi->mainEeprom.data.size()},
                 {"mie_eeprom.bin", naomi->mie.eeprom.data.data(), naomi->mie.eeprom.data.size()},
                 {"sram.bin", naomi->sram.data(), naomi->sram.size()}}};
    };
    auto keptPath = [&](const Kept &k) { return savesFolder + "/" + k.name; };
    // (written by a thread of their own, so that no frame waits for the disk: frontend/save_writer.h)
    port::SaveWriter saveWriter([](const std::string &path, const std::vector<uint8_t> &data) {
        const std::string temp = path + ".new";
        FILE *f = fopen(temp.c_str(), "wb");
        if (!f) {
            return false;
        }
        const bool wrote = fwrite(data.data(), 1, data.size(), f) == data.size();
        return fclose(f) == 0 && wrote && ReplaceFileWith(temp, path);
    });
    if (!savesFolder.empty() && !makeSideArt) { // (side art: a new board's run, or its moments would be at other frames)
        for (const Kept &k : keptNow()) {
            if (FILE *f = fopen(keptPath(k).c_str(), "rb")) {
                std::vector<uint8_t> data(k.size);
                if (fread(data.data(), 1, k.size, f) == k.size) {
                    std::memcpy(k.data, data.data(), k.size);
                    saveWriter.Read(keptPath(k), std::move(data));
                }
                fclose(f);
            }
        }
    }
    std::vector<std::vector<uint8_t>> keptLast;
    for (const Kept &k : keptNow()) {
        keptLast.emplace_back(k.data, k.data + k.size);
    }
    bool attract = false; // (attract mode running: port/main.cpp's Attract mode command)
    // Match replays (port/match_replay.h): the matches played, kept, and the viewer that plays one back
    port::MatchReplays matchReplays;
    matchReplays.naomi = &naomi;
    matchReplays.features = &features;
    model::Use(&features);
    model::SavesFolder(savesFolder);
    if (startViewer) {
        session::BeginViewer();
    }
    // (the Widescreen choice; the model viewer is 4:3: its picture's polygons are not where the wide one's rules look)
    auto wideWanted = [&features] { return session::Viewer() ? 0 : WidescreenNow(features); };
    auto saveKept = [&]() {
        if (savesFolder.empty() || online || attract || matchReplays.Playing()) {
            return;
        }
        const auto kept = keptNow();
        for (size_t i = 0; i < kept.size(); i++) {
            const Kept &k = kept[i];
            if (keptLast[i].size() == k.size && std::memcmp(keptLast[i].data(), k.data, k.size) == 0) {
                continue;
            }
            // (as last kept only once a look finds these very bytes in the file: one that could not be written is given again)
            std::vector<uint8_t> now(k.data, k.data + k.size);
            if (saveWriter.OnDisk(keptPath(k), now)) {
                keptLast[i] = std::move(now);
            } else {
                saveWriter.Keep(keptPath(k), std::move(now));
            }
        }
    };
    naomi->cpu.mode = SH4::Mode::Native;
    naomi->cpu.InstallTranslations();
    rewrite::Install(naomi->cpu, ThisGame().rewrites);
    if (ThisGame().onBoard) {
        ThisGame().onBoard(*naomi);
    }

    if (preview) { // (before SDL is started: no window, no sound, no gamepads)
        return RunPreview(*naomi, features, port::QuarterTurns(config.count("rotate") ? atoi(config["rotate"].c_str()) : 0),
                                std::chrono::nanoseconds(kFrameNanoseconds), previewFast, previewOut);
    }

    // --make-side-art-here (port/side_art.h): the board run unseen, from the power on, to each frame game.cfg's side_art lines
    // name, the part of the picture kept written to side-art/ in the saves folder. 0 done (or made already), 2 none for this game
    if (makeSideArt) {
        const std::vector<SideArtMoment> moments = ReadSideArtPlan(config);
        if (moments.empty()) {
            fprintf(stderr, "side art: none for this game (game.cfg has no side_art_1)\n");
            return 2;
        }
        if (SideArtMade(savesFolder, moments)) {
            fprintf(stderr, "side art: made already\n");
            return 0;
        }
        uint64_t last = 0;
        for (const SideArtMoment &m : moments) {
            last = std::max(last, m.frame);
        }
        std::string text;
        size_t made = 0;
        // (game.cfg's side_art_press: presses on the way, FRAME:COUNT:BITS each, by commas: a game that waits for Start
        // before its title; and a game made for a monitor on its side has its pictures stood up, the parts kept counted
        // in the picture standing)
        struct ArtPress {
            uint64_t from = 0, count = 0;
            unsigned bits = 0;
        };
        std::vector<ArtPress> artPresses;
        if (config.count("side_art_press")) {
            const std::string list = config["side_art_press"];
            for (size_t from = 0; from < list.size();) {
                const size_t comma = std::min(list.find(',', from), list.size());
                ArtPress p;
                unsigned long long f = 0, n = 0;
                if (sscanf(list.substr(from, comma - from).c_str(), " %llu:%llu:%x", &f, &n, &p.bits) == 3) {
                    p.from = f;
                    p.count = n;
                    artPresses.push_back(p);
                }
                from = comma + 1;
            }
        }
        const int artTurn = port::QuarterTurns(config.count("rotate") ? atoi(config["rotate"].c_str()) : 0);
        for (uint64_t f = 0; f <= last; f++) {
            naomi->mie.inputs.player[0] = 0;
            for (const ArtPress &p : artPresses) {
                if (f >= p.from && f < p.from + p.count) {
                    naomi->mie.inputs.player[0] = static_cast<uint16_t>(naomi->mie.inputs.player[0] | p.bits);
                }
            }
            naomi->RunFrame();
            for (const SideArtMoment &m : moments) {
                if (m.frame != f || naomi->picture.empty()) {
                    continue;
                }
                int pw = naomi->pictureWidth, ph = naomi->pictureHeight;
                const std::vector<uint32_t> shown = port::Turned(naomi->picture.data(), pw, ph, artTurn);
                if (WriteSideArtPicture(savesFolder, m, shown, pw, ph, text, artTurn % 2 != 0)) {
                    made++;
                }
            }
        }
        if (made != moments.size() || !WriteSideArtText(savesFolder, moments, text)) {
            fprintf(stderr, "side art: could not make the pictures\n");
            return 1;
        }
        fprintf(stderr, "side art: %zu picture(s) in %s\n", made, SideArtFolder(savesFolder).string().c_str());
        return 0;
    }
#if defined(__linux__) && !defined(__ANDROID__)
    // (started by Steam, as on a Steam Deck in Game Mode: the Deck's own controller through Steam Input's pad, not SDL's
    // HIDAPI driver for it, whose feature reports to the controller hold a frame up for about 8 ms, every 101st or 202nd
    // here: frontend/main.cpp has the same. SDL_JOYSTICK_HIDAPI_STEAMDECK set by hand wins)
    if ((getenv("SteamGameId") || getenv("SteamAppId")) && !getenv(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK)) {
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_STEAMDECK, "0");
    }
#endif
    if (padScript.On()) {
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); // (a check's hidden window is never in front)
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
    // A game made for a monitor on its side (game.cfg's rotate: port/turn.h): its picture turned upright, in a 3:4 window
    const int boardTurn = port::QuarterTurns(config.count("rotate") ? atoi(config["rotate"].c_str()) : 0);
    // (Rotate screen, the game's own feature where it has one: stood up, or turned right or left for a monitor on its
    // side; the readouts turned with the picture, port/hud.h. Changed while playing: followTurn, below)
    const size_t screenAt = FeatureIndex("screen");
    // (on a CRT, the arcade monitor's output: as the board sends it, unless Screen says the other way round, as a vertical
    // game's own monitor is a CRT turned on its side)
    const size_t crtOutputAt = FeatureIndex("crt_output");
    auto turnWanted = [&]() {
        const int choice = boardTurn && screenAt < features.size() ? features[screenAt] : 0;
        if (choice) {
            return (boardTurn + (choice == 1 ? 1 : 3)) % 4;
        }
        return crtOutputAt < features.size() && features[crtOutputAt] != 0 ? 0 : boardTurn;
    };
    int turn = turnWanted();
    bool sideways = turn % 2 != 0;
    int shownWidth = sideways ? 480 : 640, shownHeight = sideways ? 640 : 480; // (the picture as the window shows it)
    // Menu orientation (recomp-common/menu_turn.h, a game made for a monitor on its side): the menu, the notes and the
    // readouts turned with the picture (Auto) or as chosen
    const size_t menuTurnAt = FeatureIndex("menu_orientation");
    auto menuTurnNow = [&]() {
        return boardTurn && menuTurnAt < features.size() ? recomp::turn::MenuTurn(features[menuTurnAt], turn * 90, boardTurn * 90) : 0;
    };
    auto turnWords = [&]() {
        SetHudTurn(menuTurnNow() / 90);
        SetBoxTurn(boardTurn ? recomp::turn::MenuTurn(recomp::turn::kAuto, turn * 90, boardTurn * 90) / 90 : 0);
    };
    turnWords();
    // (Scanline direction, runtime/features.cpp: a shader's lines down the picture stood up, as on the cabinet's turned
    // monitor: the board's picture shaded as it is made and the shader's drawing turned; else turned first and shaded
    // standing, the lines across the screen. Auto: across on a window wider than tall, the cabinet's way on one taller)
    const size_t scanAt = FeatureIndex("scanline_direction");
    // The Arcade monitor page's choices as the features have them now (the menu can put the CRT output back to off)
    const size_t crtOutput = FeatureIndex("crt_output"), crtDisplay = FeatureIndex("crt_display");
    auto featureValue = [&](size_t i) { return i < features.size() ? features[i] : 0; };
    auto arcadeChoices = [&]() {
        recomp::sdl::ArcadeChoices c;
        const int output = std::clamp(featureValue(crtOutput), 0, 2);
        c.mode = recomp::sdl::CrtMode(output);
        c.screen = recomp::sdl::CrtScreen(featureValue(crtDisplay), output);
        c.switchres = recomp::sdl::SwitchresBuilt() && output != 0;
        c.monitor = recomp::sdl::CrtMonitorPreset(output);
        c.boardPace = false; // (synced to the screen in an arcade mode: at the board's rate where Switchres made it)
        return c;
    };
    recomp::sdl::ArcadeScreen arcade(kArcadeBoard);
    // Full screen as the Display page's Full screen as says: SDL's full screen, or a window with no edges as large as the
    // chosen screen (never with the CRT output on, which always takes the screen over)
    const size_t borderlessAt = FeatureIndex(recomp::sdl::kBorderlessFeature);
    auto borderlessChosen = [&]() { return featureValue(borderlessAt) == 1 && arcadeChoices().mode == recomp::sdl::ArcadeMode::Off; };
    recomp::sdl::BorderlessWindow borderlessWindow;
    port::GameModeScreen gameModeScreen; // (Steam's Game Mode never tells SDL that the window is full screen: ../../frontend/game_mode.h)
    auto isFullScreen = [&](SDL_Window *at) { return borderlessWindow.IsFullScreen(at) || gameModeScreen.full; };
    // (full screen, or a window again, either way as chosen now; the Arcade monitor's mode goes on just before SDL's full
    // screen and, where Switchres made one, comes off just after it)
    auto goFullScreen = [&](SDL_Window *at, bool full) {
        borderlessWindow.Go(at, full, borderlessChosen(), recomp::sdl::ChosenDisplay(arcadeChoices().screen), [&](SDL_Window *w, bool entering) {
            if (entering || recomp::sdl::SwitchresActive()) {
                arcade.SetFullscreen(w, arcadeChoices(), entering);
            }
        });
    };
    // The window, in the middle of the chosen screen. Full screen in an arcade resolution: made a window, given its mode
    // (or the desktop switched to Switchres's), then made full screen (SDL takes the mode only for a window that has it
    // before it goes full screen)
    auto makeWindow = [&](bool opengl, int x, int y, int w, int h, bool full) {
        // (with the CRT output on, always full screen on it: a window there would be larger than its few lines)
        // (a borderless window: made a window, then made to cover the screen)
        const bool borderless = full && borderlessChosen();
        const bool fullscreenAlways = (full && !borderless) || arcadeChoices().mode != recomp::sdl::ArcadeMode::Off;
        const bool fullscreenNow = full && !borderless && arcadeChoices().mode == recomp::sdl::ArcadeMode::Off;
        SDL_PropertiesID properties = SDL_CreateProperties();
        SDL_SetStringProperty(properties, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title.c_str());
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, w);
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, h);
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X_NUMBER, x);
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_Y_NUMBER, y);
        SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullscreenNow ? SDL_WINDOW_FULLSCREEN : 0) |
                                  (opengl ? SDL_WINDOW_OPENGL : 0) | (getenv("NAOMICOMP_HIDDEN_WINDOW") ? SDL_WINDOW_HIDDEN : 0));
        SDL_Window *made = SDL_CreateWindowWithProperties(properties);
        SDL_DestroyProperties(properties);
        if (made) {
            recomp::sdl::SetWindowIcon(made, kIconPng, kIconPngSize);
            arcade.SetFullscreen(made, arcadeChoices(), fullscreenAlways);
            if (fullscreenAlways && !fullscreenNow) {
                SDL_SetWindowFullscreen(made, true);
                SDL_SyncWindow(made);
            }
            if (borderless) {
                // (made again, for or without a shader: as large as the screen again, where it was before kept)
                if (borderlessWindow.On()) {
                    recomp::sdl::BorderlessWindow::Cover(made, recomp::sdl::ChosenDisplay(arcadeChoices().screen));
                } else {
                    goFullScreen(made, true);
                }
            }
        }
        return made;
    };
    // The Shader's preset, "" for none or when librashader is not there to draw it (port/shading.h). It draws in an OpenGL
    // window, so the window is made again when a shader is first chosen or turned off. `ownShader`: Your own's, by name
    // (settings.ini's [shader] own); `shaderProblem`: why one could not be drawn, to be said over the picture
    const size_t shaderAt = FeatureIndex("shader");
    std::string ownShader, shaderProblem;
    if (!settingsPath.empty()) {
        recomp::Ini ini(settingsPath);
        ini.load();
        ownShader = recomp::shaders::Chosen(ini);
    }
    auto presetNow = [&]() -> std::string {
        std::string why;
        std::string file = softwareOnly ? "" : ShaderPreset(features[shaderAt], settingsPath, ownShader, why);
        if (!why.empty()) {
            shaderProblem = "Your own shader: " + why;
        }
        if (!file.empty() && !port::Shading::Available(why)) {
            shaderProblem = "No shader: " + why;
            file.clear();
        }
        if (!shaderProblem.empty()) {
            fprintf(stderr, "%s\n", shaderProblem.c_str());
        }
        return file;
    };
    std::string preset = presetNow();
    int shaderValue = features[shaderAt];
    std::string shaderOwn = ownShader; // (the name the preset was found by)
    SDL_Window *window = nullptr;
    // How wide a window so tall is made: the picture's shape; with gadgets or side art's pictures on, 16:9 at the least, for the
    // room beside the picture they are drawn in (as the front end's)
    auto windowAcross = [&](int down, bool wide) {
        const int picture = sideways ? down * 3 / 4 : wide ? down * video::kWideWidth / 480 : down * 4 / 3;
        const auto on = [&](const char *name) { return FeatureIndex(name) < features.size() && features[FeatureIndex(name)] != 0; };
        const bool panels = on(port::kCountersGadget) || on("side_art") ||
                            std::any_of(std::begin(port::kCommonGadgets), std::end(port::kCommonGadgets), [&](const port::CommonGadget &g) { return on(g.name); });
        return panels ? std::max(picture, down * 16 / 9) : picture;
    };
    auto scanDown = [&]() {
        if (turn % 2 == 0 || scanAt >= features.size()) {
            return false;
        }
        if (features[scanAt] != 0) {
            return features[scanAt] == 1; // (Auto 0, Vertical 1, Horizontal 2)
        }
        int ww = 0, wh = 0;
        SDL_GetWindowSizeInPixels(window, &ww, &wh);
        return ww <= wh;
    };
    {
        const int centred = static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(recomp::sdl::ChosenDisplay(arcadeChoices().screen)));
        // (a game made for a monitor on its side: 3:4, unless --window-size said otherwise)
        const bool ownSize = windowWidth != 1280 || windowHeight != 960;
        // (Steam's Game Mode: full screen, or there is no room beside the picture, ../../frontend/game_mode.h)
        if (port::InGameMode()) {
            fullscreen = fullscreen || (!preview && !makeSideArt && !ownSize);
            gameModeScreen.full = fullscreen;
        }
        int across = ownSize ? windowWidth : windowAcross(windowHeight, false), down = windowHeight;
        if (SDL_Rect usable{}; !ownSize && across * 3 > down * 4 && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) {
            // (made wide for the panels: no more of the display than it may take)
            const float part = std::min({1.0f, usable.w * 0.9f / across, usable.h * 0.9f / down});
            across = static_cast<int>(across * part), down = static_cast<int>(down * part);
        }
        window = makeWindow(!preset.empty(), centred, centred, across, down, fullscreen);
        if (!window) {
            fprintf(stderr, "SDL: %s\n", SDL_GetError());
            return 1;
        }
        SDL_RaiseWindow(window); // (to the front: started from a full screen launcher, it opens behind it otherwise)
    }
    // Full screen asked for at the start: on macOS a launcher that is full screen itself is in a Space of its own, and a
    // window made full screen while its program is not yet the active one stays a window. So until the window is full
    // screen (or the player switches it, F11), it is asked again as it gains the focus, for the first few seconds
    bool fullscreenWanted = fullscreen && arcadeChoices().mode == recomp::sdl::ArcadeMode::Off;
    const uint64_t fullscreenUntil = SDL_GetTicksNS() + 5000000000ull;
    arcade.Follow(window, arcadeChoices()); // (what it starts with)
    // Whether the window is full screen in an arcade resolution now: the picture then fills the screen (the monitor
    // gives it its shape), and the menu is compact
    bool onArcade = arcade.OnArcade(window);
    // The picture: on the GPU (the board's drawing at `scale` times its resolution), else SDL's renderer showing the
    // software renderer's frame buffer. SDL is shut down by `quitSdl`, made before the renderer so that it goes after
    // it: SDL_Quit unloads the GPU's library (Vulkan on Linux), and the renderer releasing its device after that
    // jumped into code no longer there
    struct QuitSdl {
        ~QuitSdl() { SDL_Quit(); }
    } quitSdl;
    GpuRenderer gpu;
    gpu.turn = turn;
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *texture = nullptr;
    bool rendererVSync = false;
    std::unique_ptr<port::Shading> shading;
    // The preset's own settings (the menu's Shader settings page, recomp-common/shader_params.h): kept for each preset in
    // the launcher's shader_settings.ini, the same in every game,
    // by its key (the Shader's choice by its id, Your own's preset by its name), set in the chain each
    // time a preset is loaded. shaderValues: each parameter's value now, in Parameters()' order
    std::vector<float> shaderValues;
    std::string aheadWords;       // (the Run-ahead row's: how many of the chosen frames run, and why no more)
    bool shaderRowsStale = false; // (the menu's rows to be made again for another preset, after what the menu is doing now)
    auto shaderKey = [&]() -> std::string {
        const int value = features[shaderAt];
        if (value == kYourOwnShader) {
            return "own:" + ownShader;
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
    // (the window made again, for OpenGL or not, where it is and as large)
    auto remakeWindow = [&](bool opengl) {
        int x = 0, y = 0, w = 0, h = 0;
        SDL_GetWindowPosition(window, &x, &y);
        SDL_GetWindowSize(window, &w, &h);
        const bool full = isFullScreen(window);
        SDL_DestroyWindow(window);
        window = makeWindow(opengl, x, y, w, h, full);
        return window != nullptr;
    };
    // (the picture's way into the window: through `preset` if there is one and it can be made, else the GPU's own)
    auto openPresenter = [&]() {
        if (!preset.empty()) {
            auto made = std::make_unique<port::Shading>();
            std::string why;
            if (made->Open(window, why) && made->Load(preset, why)) {
                made->framesPerSecond = 1e9f / static_cast<float>(kFrameNanoseconds);
                shading = std::move(made);
                applyShaderSettings();
                return true;
            }
            shaderProblem = "The shader didn't load: " + why;
            fprintf(stderr, "%s: %s\n", preset.c_str(), shaderProblem.c_str());
            made.reset();
            preset.clear();
            if (!remakeWindow(false)) {
                return false;
            }
        }
        return gpu.SetWindow(window);
    };
    // The resolution the GPU draws at: the Resolution option's, the board's own while a shader draws the picture
    auto drawScale = [&]() { return shading ? 1u : scale ? scale : ResolutionScale(features[FeatureIndex(ToolkitFeature::Resolution)]); };
    // (game.cfg's deck_picture = exact: a game whose Fast picture can be told apart keeps the Exact one on a Steam Deck too)
    const bool exactOnDeck = config.count("deck_picture") && config.at("deck_picture") == "exact";
    // (Automatic: Exact, until it is seen to be too slow here: port/auto_picture.h; kept in the settings file for the next run)
    port::AutoPicture autoPicture(static_cast<double>(kFrameNanoseconds) / 1e6);
    // (while a replay is watched, a measure of its own, begun from the game's: what it finds is for the watching, neither the
    // game's after it nor kept)
    port::AutoPicture watchedPicture = autoPicture;
    bool pictureWatched = false;
    port::AfterJump afterJump;
    auto pictureNow = [&]() -> port::AutoPicture & { return pictureWatched ? watchedPicture : autoPicture; };
    int autoResolution = features[FeatureIndex(ToolkitFeature::Resolution)];
    auto keepAutoPicture = [&](const std::string &what, int late = -1) { // (`late`: ExactLate, with Fast)
        if (!settingsPath.empty()) {
            recomp::Ini ini(settingsPath);
            ini.load();
            if (ini.get("auto", "picture") != what) {
                ini.set("auto", "picture", what);
                ini.set("auto", "picture_exact_late", late < 0 ? "" : std::to_string(late));
                ini.save();
            }
        }
    };
    auto today = []() { return static_cast<int64_t>(std::time(nullptr)) / 86400; };
    auto autoPictureKept = [&](bool exact = false) { return port::AutoPicture::Kept(today(), port::AppBuild(), gpu.CardName(), SDL_GetNumLogicalCPUCores(), autoResolution, exact); };
    // (Automatic also goes by all a frame takes, the lag options and run-ahead beside Exact: ../../frontend/auto_early.h)
    mare::KeepsUp exactKeepsUp; // (Automatic's Exact beside them)
    std::vector<int> choicesSeen;
    auto followChoices = [&]() {
        if (features != choicesSeen) {
            choicesSeen = features;
            exactKeepsUp.Forget();
        }
    };
    auto followScale = [&]() {
        followChoices();
        if (const int now = features[FeatureIndex(ToolkitFeature::Resolution)]; now != autoResolution) {
            autoResolution = now;
            autoPicture.Forget();
            watchedPicture.Forget();
            keepAutoPicture("");
        }
        if (matchReplays.Playing() != pictureWatched) {
            pictureWatched = matchReplays.Playing();
            watchedPicture = autoPicture;
            afterJump.Jumped();
            shaderRowsStale = true; // (the menu's line says which)
        }
        gpu.scale = drawScale();
        gpu.fineDepth = !naomi->naomi2;
        // (1x is drawn by the board's rules on the CPU, but for a NAOMI 2 game's: those are too much for it, a race at 57
        // frames a second on an M4 with nothing else on and 35 with run-ahead, and the GPU draws them as it does at 2x, issue
        // #114. NAOMICOMP_GPU_1X, NAOMICOMP_BOARD_1X: always one or the other, to compare)
        static const bool byGpu = getenv("NAOMICOMP_GPU_1X") != nullptr, byBoard = getenv("NAOMICOMP_BOARD_1X") != nullptr;
        // (at 1x alone: at 2x to 4x a late frame is never Exact's doing, and nothing of its gives way for it)
        gpu.boardPicture = gpu.scale == 1 && !byGpu && (byBoard || (!naomi->naomi2 && port::ExactPicture(features, exactOnDeck, pictureNow().Fast())));
    };
    bool running = true;
    // (the Shader, or Your own's preset, changed: another preset in the same window, or the window made again)
    auto followShader = [&]() {
        if (renderer || (features[shaderAt] == shaderValue && (shaderValue != kYourOwnShader || ownShader == shaderOwn))) {
            return;
        }
        shaderValue = features[shaderAt];
        shaderOwn = ownShader;
        const std::string wanted = presetNow();
        if (wanted == preset) {
            return;
        }
        if (!wanted.empty() && shading) {
            std::string why;
            if (shading->Load(wanted, why)) {
                preset = wanted;
                applyShaderSettings();
            } else {
                shaderProblem = "The shader didn't load, the one before is kept: " + why;
                fprintf(stderr, "%s: %s\n", wanted.c_str(), shaderProblem.c_str());
            }
            return;
        }
        shading.reset();
        shaderValues.clear();
        shaderRowsStale = true;
        gpu.SetWindow(nullptr);
        preset = wanted;
        if (!remakeWindow(!preset.empty()) || !openPresenter()) {
            fprintf(stderr, "SDL: %s\n", SDL_GetError());
            running = false;
        }
    };
    // Draw at once (drawAhead below): the picture drawn as a frame ended, which the game then draws as its next begins, and
    // is not drawn again: the board's time as that frame begins and the last render's. `running`: being drawn; `again`: the
    // frame being run is the one that draws it again
    struct DrawnAhead {
        uint64_t from = 0, until = 0;
        bool running = false, again = false;
    } drawnAhead;
    if (!softwareOnly && gpu.Init(nullptr, 1) && openPresenter()) {
        if (!settingsPath.empty() && !naomi->naomi2) {
            recomp::Ini ini(settingsPath);
            ini.load();
            const std::string kept = ini.get("auto", "picture"), late = ini.get("auto", "picture_exact_late");
            if (port::AutoPicture::Holds(kept, autoPictureKept(true), today())) {
                autoPicture.RememberedExact();
            } else if (!late.empty() && port::AutoPicture::Holds(kept, autoPictureKept(), today())) {
                autoPicture.Remembered(std::atoi(late.c_str())); // (one without the count, from before it was kept: Exact is tried again)
            } else if (!kept.empty()) {
                keepAutoPicture(""); // (30 days ago, or another build, graphics card or resolution since: Exact is tried again)
            }
        }
        followScale();
        naomi->onRender = [&gpu, &capture, &naomi, &drawnAhead](Pvr &pvr) {
            const bool skip = gpu.skipDrawing;
            const uint64_t at = naomi->cpu.cycles;
            if (drawnAhead.running) {
                drawnAhead.until = at;
            } else if (drawnAhead.again && at <= drawnAhead.until) {
                gpu.skipDrawing = true; // (drawn already, as the frame before ended)
            }
            capture.Rendered(pvr, !gpu.skipDrawing);
            gpu.Render(pvr);
            gpu.skipDrawing = skip;
        };
        naomi->onReleaseScene = [&gpu] { gpu.ReleaseScene(); };
        naomi->texturesByBoard = true; // (the GPU's pictures are its own: renders into a texture go into video memory)
        gpu.fill = onArcade;
    } else {
        if (!preset.empty() && !remakeWindow(false)) { // (a shader needs the GPU's drawing)
            return 1;
        }
        preset.clear();
        renderer = SDL_CreateRenderer(window, nullptr);
        SDL_SetRenderVSync(renderer, 0);
        SDL_SetRenderLogicalPresentation(renderer, shownWidth, shownHeight, onArcade ? SDL_LOGICAL_PRESENTATION_STRETCH : SDL_LOGICAL_PRESENTATION_LETTERBOX);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, shownWidth, shownHeight);
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
        naomi->onRender = [&naomi, &capture](Pvr &pvr) {
            capture.Rendered(pvr, true);
            naomi->DrawSoft(pvr);
        };
    }

    // Sound: the AICA's 44.1 kHz stereo, through a DC-blocking filter (as the board's output stage has)
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 44100};
    SDL_AudioStream *audio = mute ? nullptr : SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) {
        SDL_ResumeAudioStreamDevice(audio);
    }
    float dcIn[2] = {}, dcOut[2] = {};
    std::vector<int16_t> sound;
    // The custom soundtrack (port/soundtrack.h, runtime/soundtrack.h): the player's files, a stream of their own at
    // their rate, opened when one first plays; the feature followed as it changes
    port::SoundtrackPlayer soundtrack;
    SDL_AudioStream *music = nullptr;
    SDL_AudioSpec musicSpec{SDL_AUDIO_F32, 2, 44100};
    std::vector<float> musicMade;
    int soundtrackValue = -1;
    bool soundtrackOn = false;
    TheSoundtrack().SetSongs(ThisGame().songs, ThisGame().songVariant, 1e9 / static_cast<double>(kFrameNanoseconds));
    const size_t soundtrackAt = FeatureIndex("custom_soundtrack"), soundtrackVolumeAt = FeatureIndex("custom_soundtrack_volume");


    // ---- The in-game menu (recomp-common/menu.h) and save states ----
    const std::string gameId = config.count("id") ? config["id"] : "naomi";
    auto statePath = [&](int slot) { return (savesFolder.empty() ? std::string(".") : savesFolder) + "/state" + std::to_string(slot) + ".bin"; };
    StatePacking packing;
    auto saveStateTo = [&](const std::string &path) {
        std::vector<uint8_t> data;
        Archive ar(data, true);
        std::string header = kStateHead + std::to_string(kStateVersion) + " " + gameId;
        uint64_t length = header.size();
        ar.Pod(length);
        ar.Bytes(header.data(), header.size());
        naomi->Serialize(ar);
        session::State(ar); // (version 2: the training session after the board)
        ar.Pod(TheSoundtrack().state); // (version 3: the custom soundtrack's song after it)
        packing.Wait(); // (a save just before this one: not over the new file)
        const std::string temp = path + ".new";
        FILE *f = fopen(temp.c_str(), "wb");
        if (!f) {
            return false;
        }
        const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
        fclose(f);
        if (!ok || !ReplaceFileWith(temp, path)) {
            return false;
        }
        packing.Start(path, std::move(data)); // (made smaller behind the game: it takes most of a second)
        return true;
    };
    // (the picture as shown, for the slot's picture beside the state: defined below, with the screenshot's)
    std::function<bool(std::vector<uint32_t> &, int &, int &)> slotPicture;
    auto saveState = [&](int slot) {
        const std::string path = statePath(slot);
        if (!saveStateTo(path)) {
            return false;
        }
        // (beside it, what the menu says of the slot: when, and the picture as the player sees it; no stage or score here)
        std::vector<uint32_t> pixels;
        int w = 0, h = 0;
        if (slotPicture && slotPicture(pixels, w, h) && w > 0 && h > 0) {
            recomp::slots::Write(path, "", pixels.data(), w, h, w, recomp::slots::Pixels::Abgr);
        } else {
            recomp::slots::Write(path, "", nullptr, 0, 0, 0, recomp::slots::Pixels::Abgr);
        }
        return true;
    };
    auto loadStateFrom = [&](const std::string &path) {
        std::vector<uint8_t> data;
        FILE *f = fopen(path.c_str(), "rb");
        if (!f) {
            return false;
        }
        fseek(f, 0, SEEK_END);
        data.resize(static_cast<size_t>(ftell(f)));
        fseek(f, 0, SEEK_SET);
        const bool read = fread(data.data(), 1, data.size(), f) == data.size();
        fclose(f);
        if (!read || !UnpackState(data)) {
            return false;
        }
        // (checked on a copy first, so a state from another build leaves the game as it was)
        Archive check(data, false);
        // (the version: 1, then 2 with the training session, 3 with the soundtrack's song, 4 with the controls and the
        // C++ BIOS in the board's part; an older state's board read as it was written)
        const uint32_t stateVersion = ReadStateHead(check, gameId);
        const bool withSoundtrack = stateVersion >= 3;
        const bool withSession = stateVersion >= 2;
        if (!stateVersion) {
            return false;
        }
        check.version = stateVersion;
        std::vector<uint8_t> before;
        Archive keep(before, true);
        naomi->Serialize(keep);
        naomi->Serialize(check);
        if (!check.Ok()) {
            Archive back(before, false);
            naomi->Serialize(back);
            return false;
        }
        if (withSession) {
            session::State(check);
        }
        if (withSoundtrack) {
            check.Pod(TheSoundtrack().state);
        } else {
            TheSoundtrack().state = {}; // (an older state: the board's music until the next song)
        }
        if (!withSession || !check.Ok()) {
            session::End(); // (a state from before training sessions, or a session's that did not read: no session)
        }
        return true;
    };
    bool stateLoaded = false; // (the rewind's states are from before it)
    auto loadState = [&](int slot) {
        const bool loaded = loadStateFrom(statePath(slot));
        stateLoaded = stateLoaded || loaded;
        return loaded;
    };
    // Where on the window (its pixels) a picture goes: 4:3, or 16:9 (`wide`), in the middle, as large as fits; `wholePixels`,
    // the largest whole multiple of the board's 480 lines that fits; an arcade resolution's screen filled
    auto placeOf = [&](bool wide, bool wholePixels) {
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(window, &pw, &ph);
        const float columns = sideways ? 480.0f : wide ? static_cast<float>(video::kWideWidth) : 640.0f;
        const float rows = sideways ? 640.0f : 480.0f;
        float sw = static_cast<float>(pw), sh = static_cast<float>(ph);
        if (gpu.fill && !sideways) {
            return wide ? SDL_FRect{0, sh * (1 - 640 / columns) / 2, sw, sh * 640 / columns} : SDL_FRect{0, 0, sw, sh};
        }
        float times = std::min(sw / columns, sh / rows);
        times = wholePixels && times >= 1 ? std::floor(times) : times;
        return SDL_FRect{std::floor((sw - columns * times) / 2), std::floor((sh - rows * times) / 2), columns * times, rows * times};
    };
    std::string shadeShot; // (--window-shot: the window as a shader or the GPU presenter leaves it, written here)
    // Side art, from the features as they are now: Blurred game (port/backdrop.h), which the GPU's presenter and the shader's
    // draw under the picture where it leaves room, or pictures beside it (port/side_pictures.h), a layer of the window made
    // again when they, the window's size or the picture's place (`where`) change; nothing at all when it is off
    const size_t sideArtAt = FeatureIndex("side_art"), sideArtBlurAt = FeatureIndex("side_art_blur");
    const size_t sidePictureAt = FeatureIndex("side_art_picture"), sideSizeAt = FeatureIndex("side_art_size");
    SidePictures sidePictures;
    bool noCoverShown = false;
    bool sidesOn = false;
    // (after Show side art folder: the player's own pictures looked at every 30th time, shown as soon as one is put there)
    bool sideArtWatch = false;
    unsigned sideArtWatchPolls = 0;
    std::string sideArtOwnStamp;
    const void *sidesWith = nullptr; // (the shader's presenter that has the layer, or none: the GPU's)
    // The gadgets (the Gadgets page, ../frontend/gadget_panels.h, as the front end's): panels beside the picture, in the
    // same window layer as the side art's pictures, over them; their items made as each frame is shown (below), laid out
    // here where the picture is
    port::GadgetPanels gadgets;
    std::vector<port::GadgetPanels::Item> gadgetItems;
    std::vector<uint32_t> gadgetsMixed; // (the side art's pictures with the gadgets over them, as handed on)
    bool gadgetsShown = false, gadgetsStale = false;
    auto followSideArt = [&](const SDL_FRect &where) {
        const bool blurred = features[sideArtAt] == 3;
        const int strength = std::clamp(features[sideArtBlurAt], 0, 2);
        gpu.backdropStrength = blurred ? strength : -1;
        if (shading) {
            shading->SetBackdrop(blurred, strength);
        }
        const bool wanted = features[sideArtAt] == 1 || features[sideArtAt] == 2;
        bool changed = false, others = false; // (others: more than what the gadgets say of their own)
        // (the gadgets first: the pictures fit below them)
        if (!gadgetItems.empty() || gadgetsShown) {
            int ow = 0, oh = 0;
            SDL_GetWindowSizeInPixels(window, &ow, &oh);
            changed |= gadgets.Lay(gadgetItems, {}, where, ow, oh, port::OverlayOpacityOf(features[FeatureIndex("overlay_opacity")]));
            others = gadgetsStale || (sidesWith != shading.get() && !gadgets.pixels.empty());
            gadgetsStale = false;
            gadgetsShown = !gadgets.pixels.empty();
        }
        if (wanted != sidesOn) {
            sidesOn = wanted;
            if (wanted) {
                sidePictures.Load(SideArtFolder(savesFolder));
            } else {
                sidePictures.Clear();
                others = true;
            }
        }
        if (wanted && sideArtWatch && ++sideArtWatchPolls % 30 == 0) {
            if (std::string stamp = OwnSideArtStamp(SideArtFolder(savesFolder)); stamp != sideArtOwnStamp) {
                sideArtOwnStamp = std::move(stamp);
                sidePictures.Load(SideArtFolder(savesFolder)); // (made again at the next Frame: Load clears the shape)
            }
        }
        if (wanted) {
            if (!noCoverShown && !sidePictures.HasCover() && (features[sidePictureAt] != 2 || !sidePictures.HasTitle())) {
                noCoverShown = true;
                SetNotice("NO COVER FOR THIS GAME: SEE THE LAUNCHER, SETTINGS > DOWNLOAD COVERS");
            }
            sidePictures.Choose(features[sideArtAt] == 2, features[sideSizeAt] == 1, features[sidePictureAt] == 2, features[sidePictureAt] == 1);
            int ow = 0, oh = 0;
            SDL_GetWindowSizeInPixels(window, &ow, &oh);
            const bool panels = !gadgets.pixels.empty();
            others = sidePictures.Frame(where, ow, oh, panels ? gadgets.bottom[0] : 0, panels ? gadgets.bottom[1] : 0) || sidesWith != shading.get() ||
                     others; // (a shader chosen or left: handed on again)
        }
        sidesWith = shading.get();
        if (others) {
            gadgets.changed.Whole();
        }
        if (changed || others) {
            // (one layer: the pictures, the gadgets over them; the gadgets alone sharp, each of their dots a block of pixels)
            const bool both = !gadgets.pixels.empty() && !sidePictures.pixels.empty();
            if (both) {
                port::MixLayers(sidePictures.pixels, sidePictures.width, sidePictures.height, gadgets.pixels, gadgets.width, gadgets.height, gadgetsMixed, &gadgets.changed);
            }
            const std::vector<uint32_t> &layer = both ? gadgetsMixed : !gadgets.pixels.empty() ? gadgets.pixels : sidePictures.pixels;
            const int lw = both || gadgets.pixels.empty() ? sidePictures.width : gadgets.width, lh = both || gadgets.pixels.empty() ? sidePictures.height : gadgets.height;
            const bool sharp = !gadgets.pixels.empty();
            if (shading) {
                shading->SetWindowLayer(layer.empty() ? nullptr : layer.data(), lw, lh, sharp);
            } else {
                gpu.SetSides(layer, lw, lh, sharp, &gadgets.changed);
            }
            gadgets.changed.Handed();
        }
    };
    // A picture as the window shows it, by SDL's renderer. One smaller than the texture (a game's 478 lines) leaves the rest
    // black
    std::vector<uint32_t> rendererPicture;
    // Flicker blend (port/deflicker.h) for the pictures the CPU shows; the GPU's own in its presenter
    port::Deflicker deflicker;
    std::vector<uint32_t> deflicked;
    const size_t flickerBlendAt = FeatureIndex("flicker_blend");
    auto renderPicture = [&](const std::vector<uint32_t> &pixels, int width, int height) {
        rendererPicture.assign(static_cast<size_t>(shownWidth) * shownHeight, 0xFF000000u);
        const bool whole = pixels.size() >= static_cast<size_t>(width) * height;
        for (int y = 0; whole && y < std::min(height, shownHeight); y++) {
            std::copy_n(pixels.data() + static_cast<size_t>(y) * width, std::min(width, shownWidth), rendererPicture.data() + static_cast<size_t>(y) * shownWidth);
        }
        SDL_UpdateTexture(texture, nullptr, rendererPicture.data(), shownWidth * 4);
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, texture, nullptr, nullptr);
        if (!shadeShot.empty()) {
            // (the whole window, with its bars: read without the logical presentation, which would give only the picture)
            int w = 0, h = 0;
            SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
            SDL_GetRenderLogicalPresentation(renderer, &w, &h, &mode);
            SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
            if (SDL_Surface *read = SDL_RenderReadPixels(renderer, nullptr)) {
                if (SDL_Surface *rgba = SDL_ConvertSurface(read, SDL_PIXELFORMAT_ABGR8888)) {
                    std::vector<uint32_t> window(static_cast<size_t>(rgba->w) * rgba->h);
                    for (int y = 0; y < rgba->h; y++) {
                        std::memcpy(window.data() + static_cast<size_t>(y) * rgba->w,
                                    static_cast<const uint8_t *>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch,
                                    static_cast<size_t>(rgba->w) * 4);
                    }
                    WritePng(shadeShot.c_str(), window.data(), static_cast<uint32_t>(rgba->w), static_cast<uint32_t>(rgba->h));
                    SDL_DestroySurface(rgba);
                }
                SDL_DestroySurface(read);
            }
            SDL_SetRenderLogicalPresentation(renderer, w, h, mode);
            shadeShot.clear();
        }
        SDL_RenderPresent(renderer);
    };
    // A picture of the port's own in the game's place (the menu, the CRT picture, the wait for a match), as large as fits.
    // It is as the window shows it: for a game stood up, taller than wide (shownWidth x shownHeight)
    auto showPicture = [&](const std::vector<uint32_t> &pixels, int width, int height) {
        if (renderer) {
            if (width > shownWidth) {
                return; // (the CRT picture over a game stood up: the texture has no place for it)
            }
            renderPicture(pixels, width, height);
        } else if (shading) {
            followSideArt(placeOf(false, false));
            shading->Show(pixels.data(), width, height, placeOf(false, false), false, 0, false);
        } else {
            followSideArt(gpu.shownAt);
            gpu.windowShot = shadeShot;
            shadeShot.clear();
            gpu.whole = false;
            gpu.asShown = true; // (already as the window shows it: not turned again)
            gpu.Present(naomi->Video(), pixels, width, height, true);
            gpu.asShown = false;
        }
    };
    // The game's picture with the readouts over it: the GPU's own render, or else the frame buffer, read already into
    // naomi->picture (`drawn` says which)
    // What a shader's picture is made from, its own until the shader's thread lets it go: one is shown, one waits, and one or two
    // overtaken are still to be let go
    struct ShadeWork {
        std::vector<uint32_t> picture, overlay;
        std::vector<HudPanel> panels;
        std::function<bool(std::vector<uint32_t> &)> take; // (called once, always: GpuRenderer::Reading)
        std::atomic<bool> used{false};
    };
    std::array<ShadeWork, 5> shadeWork;
    auto freeShadeWork = [&]() -> std::shared_ptr<ShadeWork> {
        for (ShadeWork &one : shadeWork) {
            if (!one.used.load(std::memory_order_acquire)) {
                one.used.store(true);
                return std::shared_ptr<ShadeWork>(&one, [](ShadeWork *done) {
                    if (const auto take = std::exchange(done->take, nullptr)) {
                        take(done->picture);
                    }
                    done->used.store(false, std::memory_order_release);
                });
            }
        }
        return nullptr;
    };
    std::vector<HudPanel> shadePanels; // (the readouts of the last picture given to it, and the size they were laid out for)
    uint32_t shadeOverlayWidth = 0, shadeOverlayHeight = 0, shadeOverlayLeft = 0;
    double shadeReadMs = 0; // (the last picture read back from the GPU for a shader, for run-ahead's Auto)
    auto showGame = [&](bool drawn) {
        const bool anyHud = AnyHud();
        const bool wholePixels = features[FeatureIndex("scaling")] == 1;
        if (!shading) {
            followSideArt(gpu.shownAt); // (where the picture before was: it only moves with the window or a setting)
            gpu.windowShot = shadeShot; // (--window-shot, written by the presenter after this frame is drawn)
            shadeShot.clear();
            // (the readout laid out on the picture as shown: 480 x 640 for a game on its side, upright; twice the
            // picture's size at least, as the shader's path has it, so the Overlay font's letters are fine: Retro's dots
            // whole pixels of it)
            const float hudScale = std::max(2.0f, static_cast<float>(gpu.scale));
            const int hudWidth = static_cast<int>((sideways ? 480 : 640) * hudScale), hudHeight = static_cast<int>((sideways ? 640 : 480) * hudScale);
            // (the hit boxes over the wide picture's sides too)
            const int hudSide = drawn && !turn && !Boxes().empty() ? gpu.ShownSide(naomi->Video()) * static_cast<int>(hudScale) : 0;
            gpu.whole = wholePixels;
            gpu.Present(naomi->Video(), drawn ? std::vector<uint32_t>{} : naomi->picture, naomi->pictureWidth, naomi->pictureHeight, !drawn,
                        anyHud ? HudPanels(hudWidth, hudHeight, kHudAll, hudSide) : std::vector<HudPanel>{}, hudWidth, hudHeight);
            return;
        }
        const uint64_t readFrom = SDL_GetTicksNS(), waitedFrom = port::waits::shownNs;
        // (the picture goes to the shader's thread without a wait for the ones before, shown or not: Shading::ShowNewest. Not with
        // VSync or paced by the screen, whose refresh the game waits for then. NAOMICOMP_SHADE_WAIT=1: always waited for, to compare;
        // and with --unpaced, which measures the shader's part too)
        static const bool shadeWaits = getenv("NAOMICOMP_SHADE_WAIT") != nullptr;
        bool newest = shading->Threaded() && !shadeWaits && !unpaced && !shading->Vsync() && !shading->keepLast && shadeShot.empty();
        std::shared_ptr<ShadeWork> work = newest ? freeShadeWork() : nullptr;
        if (!work) {
            newest = false;
            shading->Wait(); // (what the pictures before were made from is used again)
            work = freeShadeWork();
        }
        std::vector<uint32_t> &shadePicture = work->picture;
        uint32_t w = 0, h = 0, left = 0;
        bool wideScene = false; // (the scene is drawn left of the board's part, and right of it: the hit boxes go on there)
        // (a picture the CPU is still drawing is waited for on the shader's thread, while the game goes on; turned first, here)
        const int after = scanDown() ? turn : 0; // (the shader's drawing turned after it, its lines down the picture)
        std::function<bool(std::vector<uint32_t> &)> take;
        if (drawn && shading->Threaded() && (!turn || after)) {
            GpuRenderer::Reading read = gpu.BoardLater(naomi->Video());
            take = std::move(read.take);
            w = read.width, h = read.height, left = read.boardLeft;
            wideScene = read.side != 0;
        }
        if (!take && (!drawn || !gpu.Capture(naomi->Video(), shadePicture, w, h, &left))) {
            shadePicture = naomi->picture;
            w = static_cast<uint32_t>(naomi->pictureWidth);
            h = static_cast<uint32_t>(naomi->pictureHeight);
            left = 0;
        } else if (!take) {
            wideScene = gpu.ShownSide(naomi->Video()) != 0;
        }
        shadeReadMs = static_cast<double>(SDL_GetTicksNS() - readFrom - (port::waits::shownNs - waitedFrom)) / 1e6; // (its work: not the display's wait)
        if ((!take && shadePicture.empty()) || !w || !h) {
            return;
        }
        if (turn && !after) {
            // (a game made for a monitor on its side: the picture turned upright before the shader has it, and the
            // readouts laid out on it as it is shown)
            int tw = static_cast<int>(w), th = static_cast<int>(h);
            shadePicture = port::Turned(shadePicture.data(), tw, th, turn);
            w = static_cast<uint32_t>(tw);
            h = static_cast<uint32_t>(th);
            left = 0;
        }
        // (the readouts twice the board's size, on the board's part of the picture as it is shown: drawn on the shader's
        // thread, and only when they have changed)
        const uint32_t ow = (after % 2 ? h : w) * 2, oh = (after % 2 ? w : h) * 2, oleft = after ? 0 : left * 2;
        const int oside = wideScene ? static_cast<int>(oleft) : 0;
        std::vector<HudPanel> panels = anyHud ? HudPanels(static_cast<int>(ow - 2 * oleft), static_cast<int>(oh), kHudAll, oside) : std::vector<HudPanel>{};
        port::Shading::Overlay overlay = port::Shading::Overlay::None;
        if (!panels.empty()) {
            const bool same = shading->HasOverlay() && ow == shadeOverlayWidth && oh == shadeOverlayHeight && oleft == shadeOverlayLeft && panels == shadePanels;
            overlay = same ? port::Shading::Overlay::Same : port::Shading::Overlay::New;
        }
        shadePanels = panels;
        work->panels = std::move(panels);
        shadeOverlayWidth = ow, shadeOverlayHeight = oh, shadeOverlayLeft = oleft;
        if (!newest) {
            shading->keepLast = !shadeShot.empty();
        }
        // (16:9 where the picture is: a frame buffer's, and a 4:3 one, is 4:3)
        const bool wide = gpu.wideOutput && !sideways && w * 3 > h * 4 + 8;
        followSideArt(placeOf(wide, wholePixels));
        work->take = std::move(take);
        port::Shading::Pixels picture = [work, w, h](int &width, int &height) -> const uint32_t * {
            if (work->take) {
                const auto taking = std::exchange(work->take, nullptr);
                if (!taking(work->picture)) {
                    return nullptr;
                }
            }
            width = static_cast<int>(w);
            height = static_cast<int>(h);
            return work->picture.data();
        };
        port::Shading::Pixels drawOverlay = [work, ow, oh, oleft, oside](int &width, int &height) -> const uint32_t * {
            work->overlay.assign(static_cast<size_t>(ow) * oh, 0);
            CopyPanels(work->panels, work->overlay.data() + oleft, static_cast<int>(ow - 2 * oleft), static_cast<int>(oh), static_cast<int>(ow), oside);
            width = static_cast<int>(ow);
            height = static_cast<int>(oh);
            return work->overlay.data();
        };
        work = nullptr;
        if (newest) {
            shading->ShowNewest(std::move(picture), placeOf(wide, wholePixels), after, overlay, std::move(drawOverlay));
        } else {
            shading->ShowLater(std::move(picture), placeOf(wide, wholePixels), after, overlay, std::move(drawOverlay));
        }
        if (!shadeShot.empty()) {
            std::vector<uint32_t> pixels;
            int pw = 0, ph = 0;
            if (shading->ReadBack(pixels, pw, ph)) {
                WritePng(shadeShot.c_str(), pixels.data(), static_cast<uint32_t>(pw), static_cast<uint32_t>(ph));
            }
            shadeShot.clear();
        }
    };
    struct ShadeDone {
        std::unique_ptr<port::Shading> &shading;
        ~ShadeDone() {
            shading.reset(); // (before the pictures it draws from, and the window's OpenGL before SDL goes)
        }
    } shadeDone{shading};
    // The controls, as the player chose them in the launcher or the menu's Controls tab (the usual layout where not)
    const port::BoundTable &table = port::MakeBoundTable(2, config.count("buttons") ? config["buttons"] : "",
                                                         config.count("pad_buttons") ? config["pad_buttons"] : "",
                                                         config.count("pad_rewind") ? config["pad_rewind"] : "");
    recomp::Bindings bindings = port::LoadBoundTable(settingsPath, table);
    // (Rewind on with no key or button for it, as this game has them: "No button set" on its row, MenuConfig::note; a
    // gamepad's player is asked of its button, else of a key. Set once the gamepads are, below)
    std::function<bool()> rewindPad;
    const size_t rewindFeatureAt = FeatureIndex("rewind");
    // (the Controls gadget's buttons: as many as game.cfg names, six where it names none)
    port::GadgetPanels::s_buttons = config.count("buttons") ? 1 + static_cast<int>(std::count(config["buttons"].begin(), config["buttons"].end(), '|')) : 6;
    // The menu's Controls tab (port/controls.h): a row chosen waits for its key or button. And its Set up buttons
    // (recomp-common's button_panel.h): a panel over the open menu, every key and button its until it closes
    port::Controls controls(bindings, table, settingsPath);
    recomp::sdl::ButtonSetup buttonSetup;
    bool buttonSetupAsked = false;
    bool bindListening = false;
    int bindPlayer = 0, bindAction = 0;
    size_t buttonSetupCommand = SIZE_MAX, bindBase = SIZE_MAX; // (their places among the menu's commands)
    bool answerHeld = false; // (what answered is still held: not the menu's, nor a quit, until let go)
    auto controlsBusy = [&]() { return bindListening || buttonSetupAsked || buttonSetup.IsOpen() || answerHeld; };
    recomp::Menu menu;
    menu.SetFont(port::TheMenuLetters());
    // Hotkeys for the menu's options (recomp-common/hotkey.h): settings.ini's [menu] hotkeys, by the feature's id
    recomp::Hotkeys hotkeys;
    std::vector<std::string> hotkeyIds; // (by the menu's rows: set when it is laid out)
    if (!settingsPath.empty()) {
        recomp::Ini ini(settingsPath);
        ini.load();
        hotkeys.Load(ini.get("menu", "hotkeys"));
    }
    int speed = recomp::layout::kFull; // (the menu's speed: recomp::layout::kSpeeds)
    bool menuMuted = mute;
    bool controllingTwo = false; // (Tab: player 1's controls work player 2)
    // The buttons still held as the menu closes (the one that chose its row, above all): kept from the game until they
    // are let go, so "Control player 2" or "Resume" does not also press it in the game
    bool menuWasOpen = false;
    uint16_t heldFromMenu[2] = {};
    const bool training = ThisGame().session != nullptr;
    enum { kCommandStart, kCommandStartOver };
    size_t crtPictureCommand = 0; // (the CRT picture's place among the menu's commands, set where they are made)
    size_t attractCommand = SIZE_MAX; // (Attract mode's, the same)
    size_t sideArtFolderCommand = SIZE_MAX; // (Show side art folder's, the same)
    bool attractWanted = false;
    bool crtPictureAsked = false; // (the menu's CRT picture: the loop below opens it, recomp-common's crt_picture.h)
    enum { kActionCoin = 1, kActionTest = 2, kActionControlTwo = 4, kActionLeave = 8, kActionReset = 16, kActionRematch = 32, kActionPick = 64, kActionTrain = 128 };
    recomp::shaders::Choices ownChoices; // (Your own preset's row: what the shaders folders had when the menu was laid out)
    std::string ownDescription;
    std::vector<recomp::shaders::Row> shaderRows; // (the Shader settings page's rows now: shaderRowAt and on in the menu's features)
    // Online (again.h): the match menu's Rematch, Pick characters again and Training together, the host's training options, and
    // the frames of controls that say them, to go one with each of the next frames
    constexpr const char *kTogetherPage = "Training together";
    std::unique_ptr<Netplay> net;
    Again again;
    std::vector<int> trainWanted(AllFeatures().size(), 0);
    std::deque<uint16_t> netFrames;
    const auto sendOption = [&](size_t feature) {
        const std::vector<size_t> &options = Again::Options();
        if (const auto at = std::find(options.begin(), options.end(), feature); at != options.end()) {
            netFrames.push_back(Again::ByteOf(static_cast<uint8_t>(at - options.begin())));
            netFrames.push_back(Again::ByteOf(static_cast<uint8_t>(std::clamp(trainWanted[feature], 0, 255))));
        }
    };
    auto configureMenu = [&]() {
        recomp::MenuConfig mc;
        mc.slotInfo = [&](int slot) { return recomp::slots::Read(statePath(slot)); }; // (when, a picture)
        // (MARE's logo at the command row's left, drawn from its shape, as the other boards' games have it)
        mc.icon.width = mc.icon.height = kMenuLogoSide;
        mc.icon.pixels = mare::LogoPicture(kMenuLogoSide);
        if (training) {
            // The Training mode page (under the Training tab, recomp::layout::Tabbed puts it there): Start, Start
            // over, and the game's training features; the Dummy page under it
            mc.pages.push_back({session::kPage, "",
                                "Start: straight to the character select for two players, then a fight with no clock, training on.",
                                false});
            mc.pages.push_back({session::kDummyPage, session::kPage, "What player 2 does in a training session.", false});
            mc.commands.push_back({session::kPage, "Start",
                                   "Resets the board and goes straight to the character select: choose for player 1, then player 2. No "
                                   "clock, and health stays full. Reset game ends the session."});
            mc.commands.push_back({session::kPage, "Start over",
                                   "Puts the round back as it began, the players where \"Start over at\" says. Backspace or the left "
                                   "shoulder too; hold the stick to choose: left or right a corner, down swapped, up the middle."});
        }
        model::AddMenu(mc); // (the Model viewer page, under Alternative modes: runtime/model.h)
        // Attract mode: the board started again on its own and left to run its show, as a cabinet with no coin in does
        attractCommand = mc.commands.size();
        mc.commands.push_back({"Game", "Attract mode",
                               "Plays the game's own attract show, sound on, without your settings. Start or a coin ends it, and your "
                               "game is back as you left it."});
        // The Training mode page (a training session's, or a game's training features with no session: Ikaruga's), as
        // spelunkomp's: the Speed row at its top (slow motion for study). P stops the game and O goes on a frame; those are
        // keys alone, never a row here
        if (training || std::any_of(AllFeatures().begin(), AllFeatures().end(), [](const recomp::FeatureInfo &f) { return f.category == session::kPage; })) {
            recomp::layout::Place(mc, session::kPage, "", "", {recomp::MenuRow::Speed});
        }
        // (the Hit boxes page under it, a fighter's or a shooter's)
        if (std::any_of(AllFeatures().begin(), AllFeatures().end(), [](const recomp::FeatureInfo &f) { return f.category == session::kBoxPage; })) {
            mc.pages.push_back({session::kBoxPage, session::kPage, "Hit boxes drawn over the picture: each kind's color, or hidden.", false});
        }
        // The CRT picture (recomp-common's crt_picture.h): the picture's size and place on the CRT, set on the CRT itself
        mc.pages.push_back({"Arcade monitor", port::kAdvancedPageName, "A CRT at the board's own resolution: set on the launcher.", false});
        crtPictureCommand = mc.commands.size();
        mc.commands.push_back({"Arcade monitor", "CRT picture",
                               "Sets the picture's size and place on the CRT with a test grid: the d-pad or arrows move it, the "
                               "shoulders or Q and E change its width. Kept for every game; only with CRT output on Windows."});
        // The Gadgets page, under Display: the panels beside the picture, each on or off (../frontend/gadget_rows.h)
        mc.pages.push_back({kGadgetsPage, recomp::layout::kDisplay, port::kGadgetsPageDescription});
        // The Side art page, under Display, and its Show side art folder, after the Side art rows: side-art/ beside the saves, where the player's own pictures go
        mc.pages.push_back({kSideArtPage, recomp::layout::kDisplay, "What fills the room beside a 4:3 picture: the cover, the title, your own pictures, or the game blurred.", false});
        sideArtFolderCommand = mc.commands.size();
        mc.commands.push_back({kSideArtPage, "Show side art folder",
                               "Opens side-art beside your saves. Your own left.png, right.png or split.png there shows at once."});
        // (Display's two pages of what fewer players change: ../frontend/menu_places.h)
        mc.pages.push_back({port::kShadersPageName, recomp::layout::kDisplay, "CRT looks, scanlines and smoother edges, and their settings.", false});
        mc.pages.push_back({port::kAdvancedPageName, recomp::layout::kDisplay, "VSync, the text over the picture, and other options.", false});
        capture.AddToMenu(mc); // (the Capture tab's Video and Scene export pages)
        // The Input latency page, under Game (run-ahead and early frame), as cps2recomp's
        mc.pages.push_back({kInputLatencyPage, recomp::layout::kGame, "Ways to cut input lag. The game plays the same."});
        // The Controls tab: Set up buttons, then a page for each player's keys and gamepad buttons
        if (!online) {
            mc.pages.push_back({kControlsPage, "", "Each player's keys and gamepad buttons, changed here as on the launcher's Controllers page.", false});
            buttonSetupCommand = mc.commands.size();
            mc.commands.push_back({kControlsPage, "Set up buttons",
                                   "Set your buttons by where they are: press the one you want as each lights up, then try them. Start "
                                   "keeps them."});
            bindBase = mc.commands.size();
            for (int player = 0; player < controls.Players(); player++) {
                const std::string page = "Player " + std::to_string(player + 1) + " controls";
                mc.pages.push_back({page, kControlsPage, "Choose an action, then press its key or gamepad button.", false});
                for (int action = 0; action < controls.Actions(); action++) {
                    mc.commands.push_back({page, controls.Row(player, action),
                                           "Choose, then press the key or gamepad button for it."});
                }
                mc.commands.push_back({page, "Usual layout", "Puts this player's keys and gamepad buttons back as they first were."});
            }
        }
        recomp::layout::Rows rows;
        rows.actions = {recomp::MenuRow(recomp::MenuRow::Action, kActionCoin, recomp::layout::kInsertCoin, "A coin into slot 1."),
                        recomp::MenuRow(recomp::MenuRow::Action, kActionTest, recomp::layout::kTestMenu,
                                        "The board's test switch: its test menu, with the board's and the game's settings, tests and "
                                        "bookkeeping. F2 does the same while playing."),
                        recomp::MenuRow(recomp::MenuRow::Action, kActionControlTwo, "Control player 2",
                                        naomi->mapleKeyboards
                                            ? "Your keyboard works player 2 instead, until chosen again."
                                            : "Your controls work player 2 instead (to choose their team, or play them), until chosen again. Tab does the same.")};
        rows.resetDescription = "Starts the board again from the BIOS (and ends a training session).";
        // (the menu's rows are the features the in-game menu keeps, InGameMenu, most often changed first, MenuRank: `of` maps
        // a row back to its place in AllFeatures())
        std::vector<size_t> of;
        for (size_t i = 0; i < AllFeatures().size(); i++) {
            // (an online match: its own tab, Match, of what the match is played with, the host's settings shown as they are)
            if (InGameMenu(AllFeatures()[i]) && (!online || Again::Option(i) || NetShared(AllFeatures()[i].name, AllFeatures()[i].category) != NetShare::Off)) {
                of.push_back(i);
            }
        }
        std::stable_sort(of.begin(), of.end(), [](size_t a, size_t b) { return MenuRank(AllFeatures()[a].name) < MenuRank(AllFeatures()[b].name); });
        const size_t base = mc.features.size();
        hotkeyIds.assign(base, "");
        // (Your own's presets, a row under the Shader: recomp-common/own_shaders.h; no feature of its own, SIZE_MAX in `of`)
        size_t ownRow = SIZE_MAX;
        if (const auto at = std::find(of.begin(), of.end(), shaderAt); at != of.end()) {
            ownRow = base + static_cast<size_t>(at - of.begin()) + 1;
            of.insert(at + 1, SIZE_MAX);
            const OwnShaderFolders folders = OwnShaderFoldersOf(settingsPath);
            ownChoices = recomp::shaders::MakeChoices(recomp::shaders::Find(folders.game, folders.shared), ownShader);
            ownDescription = recomp::shaders::MenuDescription(folders.shared, folders.game);
        }
        for (const size_t i : of) {
            if (i == SIZE_MAX) {
                mc.features.push_back({online ? std::string("Match") : std::string(port::kShadersPageName), recomp::shaders::kTitle, ownDescription, ownChoices.labels});
                hotkeyIds.push_back("shader_own");
                continue;
            }
            const recomp::FeatureInfo &f = AllFeatures()[i];
            std::string now; // (Accuracy at 1x is the launcher's alone; at Automatic, which it is now is said here, first: the text is longer than its panel)
            if (i == FeatureIndex(ToolkitFeature::Resolution) && !naomi->naomi2 && port::PictureChoice(features) == 0) {
                now = recomp::i18n::Tr(port::ExactPicture(features, exactOnDeck, pictureNow().Fast()) ? "Accuracy at 1x: Automatic, Exact now (Fast if that is too slow here). "
                      : pictureNow().Fast() ? "Accuracy at 1x: Automatic, Fast now (Exact was too slow here). "
                                           : "Accuracy at 1x: Automatic, Fast now (as on every Steam Deck). ");
            }
            if (i == FeatureIndex("run_ahead") && !aheadWords.empty()) {
                now = aheadWords + " ";
            }
            const bool together = online && Again::Option(i); // (training together: the host's, changed while the match goes on)
            mc.features.push_back({together ? std::string(kTogetherPage) : online ? std::string("Match") : port::MenuPlace(f.name, f.category), f.title,
                                   online && !together && NetShared(f.name, f.category) != NetShare::Own
                                       ? f.description + " During an online match it stays as the host has it, and can't be changed here."
                                       : now.empty() ? controls.Description(f.name, f.description) // (Rewind's: its button now)
                                                     : now + recomp::i18n::Tr(controls.Description(f.name, f.description).c_str()),
                                   f.choices, false, (f.flags & recomp::kFeatureSlider) != 0});
            hotkeyIds.push_back(f.name);
        }
        // The Shader settings page's rows, after the game's features (at shaderRowAt and on): the preset drawing now's
        // parameters, made again whenever the menu is configured (the loop does it when the preset changes, never from inside
        // a menu callback). An online match's menu has no such page
        const size_t shaderRowAt = mc.features.size();
        shaderRows.clear();
        if (!online) {
            shaderRows = recomp::shaders::RowsOf(shading ? shading->Parameters() : std::vector<recomp::shaders::Parameter>());
            shaderRows.resize(std::min(shaderRows.size(), shaderValues.size()));
            for (const recomp::shaders::Row &row : shaderRows) {
                mc.features.push_back({recomp::shaders::kParametersPage, row.title, row.description, row.steps.labels});
                hotkeyIds.push_back("");
            }
            mc.pages.push_back({recomp::shaders::kParametersPage, port::kShadersPageName, recomp::shaders::kParametersPageSharedDescription, false});
        }
        shaderRowsStale = false;
        const auto featureOf = [of, base](size_t row) { return row >= base && row - base < of.size() ? of[row - base] : SIZE_MAX; };
        // (Health refills and Infinite time show On while a training session keeps them on)
        mc.value = [&, featureOf, ownRow, shaderRowAt](size_t row) {
            if (row == ownRow) {
                return ownChoices.IndexOf(ownShader);
            }
            if (row >= shaderRowAt) {
                const size_t k = row - shaderRowAt;
                return k < shaderRows.size() && k < shaderValues.size() ? shaderRows[k].steps.IndexOf(shaderValues[k]) : 0;
            }
            const size_t i = featureOf(row);
            if (i != SIZE_MAX && online && net && net->Hosting() && Again::Option(i)) {
                return trainWanted[i]; // (as the host has them, for the training on now or begun later)
            }
            return i == SIZE_MAX ? 0 : session::Shown(AllFeatures()[i].name, features[i]);
        };
        const auto rewindNote = [&, featureOf](size_t row) -> std::string {
            const size_t i = featureOf(row);
            const bool rewind = i == rewindFeatureAt;
            return rewind && features[i] && !port::RewindHasInput(table, bindings, rewindPad && rewindPad()) ? std::string("No button set") : std::string();
        };
        mc.note = rewindNote;
        const auto drawShader = [&]() {
            // (drawn with at once, and one that won't load said here, in the menu)
            followShader();
            if (!shaderProblem.empty()) {
                menu.Note(shaderProblem);
                shaderProblem.clear();
            }
        };
        mc.setValue = [&, featureOf, ownRow, drawShader, shaderRowAt, rewindNote](size_t row, int v) {
            if (row >= shaderRowAt) {
                // (a Shader settings row: the chain's value at once, and kept for this preset)
                const size_t k = row - shaderRowAt;
                if (!shading || shaderRowsStale || k >= shaderRows.size() || k >= shaderValues.size() || k >= shading->Parameters().size()) {
                    return;
                }
                const recomp::shaders::Parameter &parameter = shading->Parameters()[k];
                shaderValues[k] = shaderRows[k].steps.ValueAt(v);
                shading->SetParameter(parameter.name, shaderValues[k]);
                recomp::shaders::KeepValue(settingsPath, shaderKey(), parameter, shaderValues[k]);
                return;
            }
            if (row == ownRow) {
                ownShader = ownChoices.NameAt(v);
                features[shaderAt] = kYourOwnShader;
                if (!settingsPath.empty()) {
                    recomp::Ini ini(settingsPath);
                    ini.load();
                    recomp::shaders::Choose(ini, ownShader);
                    recomp::SetFeature(ini, AllFeatures(), shaderAt, kYourOwnShader);
                    ini.save();
                }
                drawShader();
                return;
            }
            const size_t i = featureOf(row);
            if (i == SIZE_MAX) {
                return;
            }
            if (online && Again::Option(i)) {
                if (!net || !net->Hosting()) {
                    menu.Note("The host chooses the training's options.");
                } else {
                    trainWanted[i] = v;
                    if (again.Training()) {
                        sendOption(i);
                    }
                }
                return;
            }
            if (online && NetShared(AllFeatures()[i].name, AllFeatures()[i].category) != NetShare::Own) {
                menu.Note("Not during an online match: it is the host's, or off.");
                return;
            }
            features[i] = v;
            if (v && (AllFeatures()[i].flags & recomp::kFeatureExclusive)) {
                // (one of a page's exclusive switches on: the others off, as recomp::SetFeature leaves the file;
                // Replay on stops Record, Record on stops Replay)
                for (size_t j = 0; j < AllFeatures().size() && j < features.size(); j++) {
                    if (j != i && (AllFeatures()[j].flags & recomp::kFeatureExclusive) && AllFeatures()[j].category == AllFeatures()[i].category) {
                        features[j] = 0;
                    }
                }
            }
            if (!settingsPath.empty()) {
                recomp::Ini ini(settingsPath);
                ini.load();
                recomp::SetFeature(ini, AllFeatures(), i, v);
                ini.save();
            }
            if (i == shaderAt) {
                drawShader();
            }
            if (const std::string note = rewindNote(row); !note.empty()) {
                menu.Note(std::string(recomp::i18n::Tr(note.c_str())) + ". " + recomp::i18n::Tr("Set one on the Controls tab."));
            }
        };
        // (a feature set on the launcher, kFeatureLauncherOnly: none of its choices but the one chosen and off, which the
        // menu always offers, so the row can only be put back to off)
        // (and of the Shader's many, those the launcher lets the menu go through)
        std::vector<bool> offeredShaders;
        if (!settingsPath.empty()) {
            recomp::Ini ini(settingsPath);
            ini.load();
            offeredShaders = recomp::MenuChoices(ini, AllFeatures()[shaderAt]);
        }
        mc.offered = [featureOf, this_online = online, offeredShaders, shaderAt](size_t row, int choice) {
            const size_t i = featureOf(row);
            if (i == shaderAt && choice >= 0 && choice < static_cast<int>(offeredShaders.size())) {
                return static_cast<bool>(offeredShaders[static_cast<size_t>(choice)]);
            }
            if (i != SIZE_MAX && ChoiceHidden(AllFeatures()[i].name, choice)) {
                return false; // (a way the game has not)
            }
            if (i != SIZE_MAX && this_online && Again::Option(i)) {
                return true;
            }
            if (i != SIZE_MAX && this_online && NetShared(AllFeatures()[i].name, AllFeatures()[i].category) != NetShare::Own) {
                return false; // (the host's: only the one it is, Left and Right pass it by)
            }
            return i == SIZE_MAX || !(AllFeatures()[i].flags & kFeatureLauncherOnly);
        };
        // (the board can be run faster than it goes: frames are not waited for)
        recomp::layout::Speeds(mc, true);
        mc.speedDescription = recomp::layout::kSpeedDescription;
        mc.muted = [&]() { return menuMuted; };
        mc.setMuted = [&](bool m) { menuMuted = m; };
        mc.confirmName = recomp::sdl::kConfirmName;
        mc.closeName = recomp::sdl::kCloseName;
        // (each option's hotkey, shown on its row: H or Y there gives it one)
        if (kHotkeys) {
            mc.hotkey = [&](size_t feature) { return feature < hotkeyIds.size() ? hotkeys.Of(hotkeyIds[feature]).Name() : std::string(); };
            mc.hotkeyName = recomp::sdl::kHotkeyName;
        }
        mc.tabsName = recomp::sdl::kTabsName;
        mc.backName = recomp::sdl::kBackName;
        // (an option's default, which X puts back and against which a row shows as changed: as the Enhanced preset has it)
        {
            std::vector<int> defaults(AllFeatures().size(), 0);
            for (size_t i = 0; i < defaults.size(); i++) {
                defaults[i] = recomp::FeatureDefault(AllFeatures()[i]);
            }
            mc.defaultValue = [&, defaults = std::move(defaults), featureOf, shaderRowAt](size_t row) {
                if (row >= shaderRowAt) {
                    // (a Shader settings row: the preset's own value)
                    return row - shaderRowAt < shaderRows.size() ? shaderRows[row - shaderRowAt].steps.initial : 0;
                }
                const size_t feature = featureOf(row);
                return feature < defaults.size() ? defaults[feature] : 0;
            };
        }
        // (the tabbed layout, which lays out the pages as Standard does as well: Training mode under the Training tab)
        recomp::layout::Tabbed(mc, rows);
        for (recomp::MenuPage &page : mc.pages) {
            if (training && page.name == session::kPage) {
                page.commandsFirst = true; // (Start the Training mode page's first row, above Reset all and Speed)
            }
        }
        if (!online) {
            // (the Controls tab, before System)
            mc.tabs.insert(std::find_if(mc.tabs.begin(), mc.tabs.end(), [](const recomp::MenuTab &t) { return t.name == recomp::layout::kTabSystem; }),
                           recomp::MenuTab{kControlsPage, {kControlsPage}});
            // (Tabbed gave the page, which none of its tabs has, a row of the Game tab: its own tab has it)
            for (recomp::MenuTab &tab : mc.tabs) {
                tab.rows.erase(std::remove_if(tab.rows.begin(), tab.rows.end(),
                                              [](const recomp::MenuRow &row) { return row.kind == recomp::MenuRow::Page && row.title == kControlsPage; }),
                               tab.rows.end());
            }
            port::ArrangeMenu(mc, kInputLatencyPage); // (the tabs' order, and which rows come first)
            matchReplays.AddToMenu(mc); // (the Replays tab, its kept matches as they are now)
        }
        if (online) {
            // An online match's menu: the tabbed menu with the command row of Mute and leaving (a state, a reset or the
            // board's test switch would part the two games), and one tab, Match, of what the match is played with
            mc.bar = {{recomp::MenuRow::Mute},
                      recomp::MenuRow(recomp::MenuRow::Action, kActionLeave, "Leave the match",
                                      "Ends the match: the game closes for you, and the other player is told."),
                      recomp::MenuRow(recomp::MenuRow::Action, kActionReset, "Reset game",
                                      "The game starts again from the board's reset, for both players at once: for a game that "
                                      "got stuck. The other player is told that you reset it.")};
            if (net && net->Watching()) {
                mc.bar.pop_back(); // (a viewer changes nothing: Leave the match alone)
            } else if (Again::Has()) {
                mc.bar.insert(mc.bar.begin() + 1, {recomp::MenuRow(recomp::MenuRow::Action, kActionRematch, "Rematch",
                                                                   "Asks to play this match's first round again, same characters, once the other player asks too. The "
                                                                   "set's score stays."),
                                                   recomp::MenuRow(recomp::MenuRow::Action, kActionPick, "Pick characters again",
                                                                   "Asks to go back to where you both choose your characters, once the other player "
                                                                   "chooses it too. The set's score stays. Chosen again: taken back.")});
                if (net && net->Hosting()) {
                    mc.bar.insert(mc.bar.begin() + 3, recomp::MenuRow(recomp::MenuRow::Action, kActionTrain, "Training together",
                                                                      "Training on or off for both players. While it is on, Rematch starts the round over at once, and wins "
                                                                      "don't count."));
                }
            }
            mc.groups = {{recomp::MenuRow(recomp::MenuRow::Page, 0, "Match")}, {recomp::MenuRow(recomp::MenuRow::Resume)}};
            mc.pages.clear();
            mc.pages.push_back({"Match", "", "What the match is played with: the host's settings, which stay as they are until it ends.", false});
            mc.tabs = {{"Match", {"Match"}}};
            if (!Again::Options().empty()) {
                mc.pages.push_back({kTogetherPage, "", "Training together: the host turns it on with the row above, and chooses these for both "
                                                       "players, at any time.", false});
                mc.tabs.push_back({"Training", {kTogetherPage}});
            }
            mc.commands.clear();
        }
        menu.Configure(std::move(mc));
        // (compact on the CRT itself)
        menu.SetCompact(onArcade);
    };
    configureMenu();
    std::vector<uint32_t> frozen, shown;
    int frozenWidth = 640, frozenHeight = 480;
    // The menu at the window's own pixels: the picture under it is captured at the board's 640 x 480, and the menu drawn on
    // that was blown up with it, blurred (a 4K window: six times). So the picture is first made as large as it is shown,
    // each of its pixels a block, and the menu drawn on that. Again if the window changes size while it is open. (The
    // software renderer's texture is the board's size: left so.)
    std::vector<uint32_t> frozenSmall, frozenBoard; // (frozenBoard: as the board sends it, before its turn)
    int boardWidth = 640, boardHeight = 480;
    int smallWidth = 640, smallHeight = 480;
    auto fitFrozen = [&]() {
        if (renderer || frozenSmall.size() < static_cast<size_t>(smallWidth) * smallHeight) {
            return;
        }
        const SDL_FRect where = placeOf(false, false);
        const int width = std::max(smallWidth, static_cast<int>(std::lround(where.w)));
        const int height = std::max(smallHeight, static_cast<int>(std::lround(where.h)));
        if (width == frozenWidth && height == frozenHeight && frozen.size() == static_cast<size_t>(width) * height) {
            return;
        }
        frozen.resize(static_cast<size_t>(width) * height);
        for (int y = 0; y < height; y++) {
            const uint32_t *row = frozenSmall.data() + static_cast<size_t>(y * smallHeight / height) * smallWidth;
            uint32_t *to = frozen.data() + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; x++) {
                to[x] = row[x * smallWidth / width];
            }
        }
        frozenWidth = width;
        frozenHeight = height;
    };
    // The menu over the picture (frozen), turned by the Menu orientation: drawn on the picture turned back, so it lays
    // itself out for the screen as the player has it, then turned onto the picture as shown
    std::vector<uint32_t> menuOwn;
    int menuTurn = 0, menuW = 640, menuH = 480;
    auto drawMenuOn = [&](uint32_t *pixels, int width, int height) {
        if (buttonSetup.IsOpen()) {
            buttonSetup.Draw(pixels, width, height, SDL_GetTicks(), menu.Compact(), port::TheMenuLetters()); // (what is held lights up)
        } else {
            menu.Draw(pixels, width, height);
        }
    };
    auto drawMenu = [&]() {
        menuTurn = menuTurnNow();
        SetHudTurn(menuTurn / 90);
        if (!menuTurn) {
            menuW = frozenWidth;
            menuH = frozenHeight;
            shown = frozen;
            drawMenuOn(shown.data(), frozenWidth, frozenHeight);
            return;
        }
        recomp::turn::TurnedSize(menuTurn, frozenWidth, frozenHeight, menuW, menuH);
        menuOwn.resize(frozen.size());
        recomp::turn::TurnPixels(frozen.data(), frozenWidth, frozenHeight, 360 - menuTurn, menuOwn.data());
        drawMenuOn(menuOwn.data(), menuW, menuH);
        shown.resize(frozen.size());
        recomp::turn::TurnPixels(menuOwn.data(), menuW, menuH, menuTurn, shown.data());
    };
    // The loading screen, in the game's place while it is run unseen to where something begins: drawn a few times a second
    // whatever the speed the frames go at (called after any of them). `now`: drawn whatever the time (--window-shot)
    uint64_t loadingShownAt = 0;
    int loadingStep = 0;
    std::vector<uint32_t> loadingPicture, loadingTurned;
    auto loading = [&](bool now) {
        const uint64_t at = SDL_GetTicksNS();
        if (!now && at - loadingShownAt < 66'000'000ull) {
            return;
        }
        loadingStep = at - loadingShownAt > 1'000'000'000ull ? 3 : loadingStep + 1; // (a new one: from its beginning)
        loadingShownAt = at;
        // (turned as the menu and the notes are, on a game made for a monitor on its side)
        const int quarters = menuTurnNow();
        int w = shownWidth, h = shownHeight;
        if (quarters) {
            recomp::turn::TurnedSize(quarters, shownWidth, shownHeight, w, h);
        }
        loadingPicture.assign(static_cast<size_t>(w) * h, 0xFF000000u);
        port::DrawLoading(loadingPicture.data(), w, h, menu.Compact(), loadingStep, "Loading", port::TheMenuLetters());
        if (quarters) {
            loadingTurned.resize(loadingPicture.size());
            recomp::turn::TurnPixels(loadingPicture.data(), w, h, quarters, loadingTurned.data());
            showPicture(loadingTurned, shownWidth, shownHeight);
        } else {
            showPicture(loadingPicture, shownWidth, shownHeight);
        }
    };
    // (the picture under the menu turned as the window shows it, so that the menu is drawn on it the way up it is seen)
    auto turnFrozen = [&]() {
        frozen = frozenBoard;
        frozenWidth = boardWidth;
        frozenHeight = boardHeight;
        if (turn) {
            frozen = port::Turned(frozen.data(), frozenWidth, frozenHeight, turn);
        }
        frozenSmall = frozen;
        smallWidth = frozenWidth;
        smallHeight = frozenHeight;
        fitFrozen();
    };
    auto openMenu = [&]() {
        training::Dummy::MenuOpens(naomi->frame, features);
        if (!online || shaderRowsStale) {
            configureMenu(); // (the Replays tab's matches as they are now, the preset's settings)
        }
        // (the picture as it is now, at the board's resolution, to draw the menu over)
        std::vector<uint32_t> rgba;
        uint32_t w = 0, h = 0, left = 0;
        if (shading) {
            shading->Wait();
        }
        if (!renderer && gpu.Capture(naomi->Video(), rgba, w, h, &left) && w >= 640 && h >= 480) {
            const uint32_t step = (w - 2 * left) / 640;
            frozenWidth = 640;
            frozenHeight = static_cast<int>(h / step);
            frozen.resize(static_cast<size_t>(frozenWidth) * frozenHeight);
            for (int y = 0; y < frozenHeight; y++) {
                for (int x = 0; x < frozenWidth; x++) {
                    frozen[static_cast<size_t>(y) * frozenWidth + x] = rgba[static_cast<size_t>(y) * step * w + left + x * step];
                }
            }
        } else {
            naomi->ReadFrameBuffer(frozen, frozenWidth, frozenHeight);
        }
        frozenBoard = frozen;
        boardWidth = frozenWidth;
        boardHeight = frozenHeight;
        turnFrozen();
        menu.Open();
    };
    int testHeld = 0;
    bool resetWanted = false;
    bool netResetAsked = false; // (online: the match menu's Reset game, to go with the next frame's controls)
    uint64_t netStalledSince = 0; // (online: since when the next frame has waited for the other side, ms; 0 not waiting)
    port::OnlineTaps onlineTaps;
    // (checks, tools/check_online_window.sh: buttons, in hexadecimal, held from 5 to 20 ms into a wait for the other player)
    int tapState = 0;
    uint64_t tapHad = 0;
    const uint32_t tapInWait = getenv("NAOMICOMP_TAP_IN_WAIT") ? static_cast<uint32_t>(strtoul(getenv("NAOMICOMP_TAP_IN_WAIT"), nullptr, 16)) & 0xFFFCu : 0;
    bool startOverWanted = false; // (Start over: done between frames, with the stick as it is held then)
    // The practice point (Practice point, the Game page): the board as it was when it was set, kept in memory to go back
    // to; the controls of each frame since it was set or gone back to, and the attempt before, replayed from it
    int pointWanted = -1; // (between frames: 0 set, 1 back, 2 replay)
    std::vector<uint8_t> point;
    // (each frame: both players' buttons, then player 1's pad's stick and triggers, for a game that reads them: Crazy
    // Taxi's wheel and pedals)
    std::vector<std::array<uint16_t, 6>> attempt, replay;
    // (attract mode: the player's point and attempt kept while it runs; asked to end, by Start or a coin)
    std::vector<uint8_t> attractPoint;
    std::vector<std::array<uint16_t, 6>> attractAttempt;
    bool attractEnds = false;
    Soundtrack::State homeSoundtrack; // (the attract show's board is not the player's: their soundtrack's place)
    std::vector<int> attractValues;
    size_t replayAt = 0;
    bool replaying = false;
    bool paused = false; // (P; O steps a frame while paused, as cps2recomp's ports do)
    int steps = 0;
    bool stepTrigger = false;   // (a gamepad's right trigger pulled: a frame on while stopped)
    bool frameNumbered = false; // (stopped: the frame's number shown at the bottom of the picture)

    std::vector<std::string> featureNames;
    for (const recomp::FeatureInfo &f : AllFeatures()) {
        featureNames.push_back(f.name);
    }
    // The gamepads: every one connected, each in a seat (a let-go one's seat stays empty for the next), and each
    // player's from them: those the launcher's Controllers page gave a player, then the rest in their seats' order
    // (recomp-common bindings.h: [controllers]); given out again when one comes or goes
    const recomp::PadChoices padChoices = settingsPath.empty() ? recomp::PadChoices{} : recomp::LoadPadChoices(settingsPath);
    SDL_Gamepad *seats[8] = {};
    SDL_Gamepad *pads[recomp::kBindMaxPlayers] = {}; // (player 1's, player 2's; nullptr: none)
    rewindPad = [&]() { return pads[0] != nullptr; };
    auto givePads = [&]() {
        int count = 0;
        for (int i = 0; i < 8; i++) {
            count = seats[i] ? i + 1 : count;
        }
        recomp::AssignPads(padChoices, seats, count, 2, pads);
    };
    auto padAdded = [&](SDL_JoystickID id) {
        if (padScript.On() && !padScript.Ours(id)) {
            return; // (a check's virtual gamepad is the only one)
        }
        for (SDL_Gamepad *p : seats) {
            if (p && SDL_GetGamepadID(p) == id) {
                return; // (one given its mapping after it came can be told of twice)
            }
        }
        for (auto &p : seats) {
            if (!p) {
                p = SDL_OpenGamepad(id);
                break;
            }
        }
        givePads();
    };
    auto padRemoved = [&](SDL_JoystickID id) {
        for (auto &p : seats) {
            if (p && SDL_GetGamepadID(p) == id) {
                SDL_CloseGamepad(p);
                p = nullptr;
            }
        }
        givePads();
    };
    // The controllers as the launcher has them: a layout set there (Controllers, Set up buttons), and a generic one for
    // what SDL knows only as a joystick (recomp-common's gamepads.h)
    if (!settingsPath.empty()) {
        recomp::AddGamepadMappings(recomp::GamepadMappingFolders(settingsPath));
        recomp::MapUnknownJoysticks();
    }
    // The coin, as each reading of the controls has it: a gamepad's Select that is half of the menu's chord is no coin
    // (port/chord_coin.h); chordSince, the chord held since the last reading
    port::ChordCoin chordCoin, netChordCoin;
    // (the training session's "on its way" line: up, and when it was last shown)
    bool chordSince = false;
    auto selectHeld = [&]() {
        for (SDL_Gamepad *pad : pads) {
            if (pad && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK)) {
                return true;
            }
        }
        return false;
    };
    // The board's frame rate (from its video timing): about 59.94 Hz at 31 kHz
    const auto frameTime = std::chrono::nanoseconds(kFrameNanoseconds);
    auto next = std::chrono::steady_clock::now();
    // The start: what a game does before its first picture (black screens, "Now loading") is run as fast as the machine
    // goes, not shown and not heard, behind the loading screen; then the game plays as usual. (Made to hide the BIOS's
    // twelve seconds of checks and screens. The board starts in the game's own code now, machine/boot.cpp, and the old
    // end, the BIOS's jump to 0x0C021000, never came in the games that start elsewhere: 3,000 frames of theirs were
    // hidden.) With "Straight to the title" turned off where it is normally
    // on, a player has asked for the board's whole start: nothing is hidden.
    constexpr uint64_t kStartMost = 2400; // (shown all the same after so many frames)
    const size_t wholeStartAt = [] {
        const size_t at = FeatureIndex("straight_to_title");
        return at < AllFeatures().size() && (AllFeatures()[at].flags & recomp::kFeatureEnhanced) ? at : SIZE_MAX;
    }();
    bool booting = true;
    uint64_t bootFrom = 0;
    auto watchBoot = [&]() {
        booting = true;
        bootFrom = frameCount;
    };
    watchBoot();
    // A new board in the old one's place, as a reset starts it (its memories, the settings, kept)
    std::unique_ptr<Naomi> homeBoard; // (attract mode: the player's board, kept aside while the show runs on a fresh one)
    std::unique_ptr<Naomi> loadedBoard; // (one loaded and started beforehand, for the next fresh board: online, below)
    auto freshBoard = [&](bool keepHome = false) {
        std::string why;
        const bool loaded = loadedBoard != nullptr;
        auto fresh = loaded ? std::move(loadedBoard) : std::make_unique<Naomi>();
        if (loaded || (LoadNaomiSet(romFolder, config, *fresh, why) && fresh->Start(why))) {
            fresh->mainEeprom.data = naomi->mainEeprom.data;
            fresh->mie.eeprom.data = naomi->mie.eeprom.data;
            fresh->sram = naomi->sram;
            fresh->cardReader.cardPath = naomi->cardReader.cardPath;
            if (session::On()) {
                // (a training session's board: no credits kept from before. An Atomiswave game's library keeps the
                // credits in SRAM through a reset, as a board does through power off ("SXA_COIN_NUM": two counts and a
                // check, twice). Fist of the North Star with credits kept took no choice on the session's select
                // screen, so either player's (free play's coins kept them). Each copy is made the empty one, whose
                // check is 0x750B81A9; the session puts its own coins in)
                static const char kTag[] = "SXA_COIN_NUM";
                static const uint8_t kEmpty[8] = {0, 0, 0, 0, 0x75, 0x0B, 0x81, 0xA9};
                for (size_t at = 8; at + sizeof(kTag) - 1 <= fresh->sram.size(); at++) {
                    if (std::memcmp(&fresh->sram[at], kTag, sizeof(kTag) - 1) == 0) {
                        std::memcpy(&fresh->sram[at - 8], kEmpty, sizeof(kEmpty));
                    }
                }
            }
            fresh->logUnknown = false;
            fresh->cpu.mode = SH4::Mode::Native;
            fresh->cpu.InstallTranslations();
            rewrite::Install(fresh->cpu, ThisGame().rewrites);
            if (ThisGame().onBoard) {
                ThisGame().onBoard(*fresh);
            }
            fresh->onRender = naomi->onRender;
            fresh->onReleaseScene = naomi->onReleaseScene;
            fresh->texturesByBoard = naomi->texturesByBoard;
            saveKept();
            if (keepHome) {
                homeBoard = std::move(naomi);
                homeSoundtrack = TheSoundtrack().state; // (the custom soundtrack's place in the player's game, kept too)
            }
            TheSoundtrack().Reset(); // (a new board: its music from the start)
            if (naomi && naomi->onReleaseScene) {
                naomi->onReleaseScene(); // (the board let go may be the one the GPU is reading)
            }
            naomi = std::move(fresh);
            watchBoot();
        }
    };
    // Reset all options: every feature as the launcher's Enhanced preset has it (settings.ini's own values taken out)
    auto resetFeatures = [&]() {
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
    };
    // What a menu choice does (the menu's own buttons, the mouse, or a check's --menu keys)
    std::function<void()> keepPicture; // (set once the picture can be written, below)
    std::string replayError;
    bool replayCoin = false;               // (a coin put in since the last frame kept, for the recording: told where it goes in, as a state
                                           // loaded or rewound to brings a count of its own, which is no coin)
    uint32_t replayHeldFromMenu[2] = {};   // (watching one: what closed the menu, held, is not a press)
    auto handleChosen = [&](const recomp::Menu::Chosen &chosen) {
        if (online && chosen.kind == recomp::Menu::Chosen::Action && chosen.id == kActionLeave) {
            keepPicture();
            running = false;
            return;
        }
        if (online && chosen.kind == recomp::Menu::Chosen::Action && chosen.id == kActionReset) {
            netResetAsked = true; // (the next frame's controls carry it)
            menu.Close();
            return;
        }
        if (online && net && chosen.kind == recomp::Menu::Chosen::Action && (chosen.id == kActionRematch || chosen.id == kActionPick)) {
            const Again::Ask ask = chosen.id == kActionRematch ? Again::kRematch : Again::kPick;
            if (!again.Ready(ask)) {
                menu.Note(ask == Again::kRematch ? "Once a match between you two has begun." : "Once you both have been at the character select.");
                return;
            }
            netFrames.push_back(Again::Controls(again.Asked(net->Local()) == ask ? Again::kTakenBack : ask));
            menu.Close();
            return;
        }
        if (online && net && net->Hosting() && chosen.kind == recomp::Menu::Chosen::Action && chosen.id == kActionTrain) {
            const bool on = !again.Training();
            for (size_t n = 0; on && n < Again::Options().size(); n++) {
                sendOption(Again::Options()[n]);
            }
            netFrames.push_back(Again::ByteOf(Again::kTraining));
            netFrames.push_back(Again::ByteOf(on ? 1 : 0));
            menu.Close();
            return;
        }
        if (online && (chosen.kind == recomp::Menu::Chosen::Save || chosen.kind == recomp::Menu::Chosen::Load ||
                       chosen.kind == recomp::Menu::Chosen::Action || chosen.kind == recomp::Menu::Chosen::Command ||
                       chosen.kind == recomp::Menu::Chosen::Reset || chosen.kind == recomp::Menu::Chosen::ResetOptions)) {
            menu.Note("Not during an online match.");
            return;
        }
        if (matchReplays.Playing() && chosen.kind == recomp::Menu::Chosen::Save) {
            menu.Note("Not while watching a recording.");
            return;
        }
        if (matchReplays.Playing() && (chosen.kind == recomp::Menu::Chosen::Load || chosen.kind == recomp::Menu::Chosen::Reset ||
                                       (chosen.kind == recomp::Menu::Chosen::Command && static_cast<size_t>(chosen.id) == attractCommand))) {
            matchReplays.Stop(); // (the player's own game again first)
        }
        switch (chosen.kind) {
        case recomp::Menu::Chosen::Save:
            if (session::Viewer()) {
                menu.Note("Not in the model viewer: its fight is not one to come back to.");
            } else if (saveState(menu.Slot())) {
                menu.Close();
            } else {
                menu.Note("The state could not be saved.");
            }
            break;
        case recomp::Menu::Chosen::Load:
            if (loadState(menu.Slot())) {
                menu.Close();
            } else {
                menu.Note("No state in that slot (or one from another version).");
            }
            break;
        case recomp::Menu::Chosen::Quit:
            keepPicture();
            running = false;
            break;
        case recomp::Menu::Chosen::Action:
            if (chosen.id == kActionCoin) {
                naomi->mie.inputs.coins[0]++;
                replayCoin = true;
            } else if (chosen.id == kActionTest) {
                testHeld = 10;
            } else if (chosen.id == kActionControlTwo) {
                controllingTwo = !controllingTwo;
            }
            menu.Close();
            break;
        case recomp::Menu::Chosen::Reset:
            session::End();
            resetWanted = true;
            menu.Close();
            break;
        case recomp::Menu::Chosen::ResetOptions:
            resetFeatures();
            menu.Note("Every option is back as it first was.");
            break;
        case recomp::Menu::Chosen::Command: {
            std::string note;
            bool close = false, back = false;
            if (static_cast<size_t>(chosen.id) == sideArtFolderCommand) {
                // (made if there is none yet, and opened)
                const std::filesystem::path folder = SideArtFolder(savesFolder);
                std::error_code error;
                std::filesystem::create_directories(folder, error);
                if (!OpenInSystem(folder)) {
                    menu.Note("The folder could not be opened.");
                }
                sideArtWatch = true;
                sideArtOwnStamp = OwnSideArtStamp(folder);
            } else if (capture.Command(static_cast<size_t>(chosen.id), features, note, close)) {
                if (!note.empty()) {
                    menu.Note(note);
                }
                if (close) {
                    menu.Close();
                }
            } else if (matchReplays.MenuCommand(static_cast<size_t>(chosen.id), close, back, replayError)) {
                // (a kept match's row: played, from the start, stopped)
                if (!replayError.empty()) {
                    menu.Note(replayError);
                    replayError.clear();
                } else if (back) {
                    menu.Buttons(recomp::kMenuBack);
                } else if (close) {
                    menu.Close();
                    configureMenu();
                    paused = false; // (the game's own pause: the viewer has its own)
                    steps = 0;
                    if (audio) {
                        SDL_ClearAudioStream(audio);
                    }
                }
            } else if (static_cast<size_t>(chosen.id) == crtPictureCommand) {
                if (recomp::sdl::SwitchresActive()) {
                    crtPictureAsked = true;
                } else {
                    menu.Note("Only with the CRT output on, in full screen on the CRT, on Windows.");
                }
            } else if (static_cast<size_t>(chosen.id) == buttonSetupCommand) {
                buttonSetupAsked = true;
            } else if (bindBase != SIZE_MAX && static_cast<size_t>(chosen.id) >= bindBase &&
                       static_cast<size_t>(chosen.id) < bindBase + static_cast<size_t>(controls.Players() * (controls.Actions() + 1))) {
                // (a Controls row: an action, waiting for its key or button; or the player's Usual layout)
                const int row = static_cast<int>(static_cast<size_t>(chosen.id) - bindBase);
                bindPlayer = row / (controls.Actions() + 1);
                bindAction = row % (controls.Actions() + 1);
                controls.Listening();
                if (bindAction == controls.Actions()) {
                    controls.Reset(bindPlayer);
                    configureMenu();
                    menu.Note(recomp::i18n::TrFormat("Player {}'s controls are back as they first were.", {std::to_string(bindPlayer + 1)}));
                } else {
                    bindListening = true;
                    menu.Note(recomp::i18n::TrFormat(pads[0] || pads[1] ? "Press a key or button for {}. Hold B: unchanged. Hold X: none."
                                                                          : "Press a key or button for {}. Esc: unchanged. Backspace: none.",
                                                     {recomp::i18n::Tr(std::string(controls.ActionTitle(bindAction)))}));
                }
            } else if (static_cast<size_t>(chosen.id) == attractCommand) {
                if (session::On()) {
                    menu.Note("Not in a training session.");
                } else {
                    attractWanted = true;
                    menu.Close();
                }
            } else if (const model::Command viewer = model::CommandOf(static_cast<size_t>(chosen.id)); viewer != model::Command::None) {
                if (viewer == model::Command::Start || viewer == model::Command::EditStart) {
                    // (the board reset, then driven unseen to the viewer's round: session.h)
                    session::BeginViewer(viewer == model::Command::EditStart);
                    controllingTwo = false;
                    resetWanted = true;
                    menu.Close();
                } else if (viewer == model::Command::ShowFolder) {
                    if (!OpenInSystem(std::filesystem::path(model::ExportsFolder()))) {
                        menu.Note("The folder could not be opened.");
                    }
                } else if (viewer == model::Command::EditFolder) {
                    if (!OpenInSystem(std::filesystem::path(model::PalettesFolder()))) {
                        menu.Note("The folder could not be opened.");
                    }
                } else if (viewer == model::Command::EditReload) {
                    model::Do(viewer, naomi.get());
                    menu.Note("Color files loaded again.");
                } else if (viewer == model::Command::Reset) {
                    model::Do(viewer);
                    menu.Note("The viewer's choices are back as they first were.");
                } else if (!session::Viewer()) {
                    menu.Note("Start the viewer first (Start, on the Model viewer page).");
                } else if (viewer == model::Command::Leave) {
                    session::End();
                    resetWanted = true;
                    menu.Close();
                } else {
                    model::Do(viewer);
                    menu.Close();
                }
            } else if (training && chosen.id == kCommandStart) {
                // A training session: the board reset, then driven unseen to the choices (session.h)
                session::Begin();
                controllingTwo = false;
                resetWanted = true;
                menu.Close();
            } else if (training && chosen.id == kCommandStartOver) {
                if (session::On() && !session::Viewer()) {
                    startOverWanted = true;
                    menu.Close();
                } else {
                    menu.Note("Start a training session first (Start, above).");
                }
            }
            break;
        }
        default: break;
        }
        speed = online || menu.Speed() < 0 ? recomp::layout::kFull : menu.Speed();
    };
    if (!stateIn.empty()) {
        if (loadStateFrom(stateIn)) {
            booting = false;
        } else {
            fprintf(stderr, "could not load %s\n", stateIn.c_str());
        }
    }

    // Online play (port/netplay.h): the other player found and the match's settings agreed (the joining side takes
    // the host's board memories and the features that change play), then both boards start from their reset
    BoardNetGame netGame;
    // Reset game (the match menu's row): asked here, it goes to the other side as a bit of this side's controls for one
    // frame (kResetBit), and each side's step starts the board again at that frame. The board as the match began it, kept
    // at its first frame, is what a reset puts back (with the board's memories and the frame as they are: the match's
    // frame count goes on); the frames a reset was said at, so that a frame run again does not say it again
    static_assert(port::kResetBit == Netplay::kResetControl, "the guess leaves out the Reset game bit");
    std::vector<uint8_t> netBootState;
    std::set<uint64_t> netResetSaid;
    const bool hiddenWindow = getenv("NAOMICOMP_HIDDEN_WINDOW") != nullptr;
    // What the player used last (each loop that takes the events tells it): the buttons an online match's lines name
    port::PadInUse padInUse;
    const auto padNow = [&] { return padInUse.Now(pads[0] ? pads[0] : pads[1]); };
    const auto menuName = [&] {
        // (a keyboard game's keys are its own: only Esc there)
        const int own = naomi && naomi->mapleKeyboards ? -1 : recomp::ActionNamed(table.table, recomp::kMenuAction.name);
        return port::MenuPressName(padNow(), bindings, own, table.table.players, pads);
    };
    const auto stopName = [&] { return port::Capital(padNow().Name(port::PadKey::B, "Esc")); };
    auto showWaiting = [&](const std::vector<std::string> &text) {
        // (a black picture with the lines in the middle)
        std::vector<HudLine> lines;
        for (size_t i = 0; i < text.size(); i++) {
            lines.push_back({0.5f, 0.40f + 0.07f * static_cast<float>(i), 0, text[i]});
        }
        SetHud(lines);
        shown.assign(static_cast<size_t>(shownWidth) * shownHeight, 0xFF000000u);
        DrawHud(shown.data(), shownWidth, shownHeight);
        SetHud({});
        showPicture(shown, shownWidth, shownHeight);
    };
    // Why an online match ended or could not begin, in the game's own window until any button, key or click: the system's box can't be
    // closed with a gamepad, and may be behind a full screen game
    auto showEnded = [&](const std::string &why) {
        if (hiddenWindow) {
            return;
        }
        std::vector<std::string> text(1);
        std::istringstream words(why);
        for (std::string word; words >> word;) {
            if (!text.back().empty() && text.back().size() + 1 + word.size() > 40) {
                text.emplace_back();
            }
            text.back() += (text.back().empty() ? "" : " ") + word;
        }
        text.push_back("");
        text.push_back("Press any button");
        const Uint64 since = SDL_GetTicks();
        for (bool read = false; !read;) {
            for (SDL_Event e; SDL_PollEvent(&e);) {
                switch (e.type) {
                case SDL_EVENT_QUIT:
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED: read = true; break;
                case SDL_EVENT_KEY_DOWN:
                    if (e.key.repeat) {
                        break;
                    }
                    [[fallthrough]];
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    read = read || SDL_GetTicks() - since > 700; // (not a press meant for the match)
                    break;
                case SDL_EVENT_GAMEPAD_ADDED: padAdded(e.gdevice.which); break;
                case SDL_EVENT_GAMEPAD_REMOVED: padRemoved(e.gdevice.which); break;
                default: break;
                }
            }
            showWaiting(text);
            SDL_Delay(16);
        }
    };
    // Match replays: where they are kept, and a frame of one as the board runs any
    matchReplays.folder = savesFolder.empty() ? std::string() : savesFolder + "/replays/";
    matchReplays.game = gameId;
    matchReplays.version = kVersion;
    matchReplays.said = [](const std::string &text) { SetNotice(recomp::i18n::Tr(text.c_str())); };
    if (online) {
        netGame.naomi = &naomi;
        netGame.features = &features;
        netGame.id = gameId;
        netGame.name = config.count("name") ? config["name"] : gameId;
        netGame.set = config.count("rom_set") ? config["rom_set"] : gameId;
        netGame.step = [&](const uint16_t players[2], bool drawing) {
            // (the frame as offline, but for the controls: both players', from the match; 0x0001 a coin)
            if (naomi->frame == 0 && netBootState.empty()) {
                rollback::Keep(*naomi, netBootState); // (both sides' board as it starts: the same)
            }
            if (((players[0] | players[1]) & port::kResetBit) && !netBootState.empty()) {
                // (either player's Reset game: the board as it began, at this frame on both sides, and again when the frame is run
                // again after a rollback. Everything a reset changes is what a rollback keeps: the board, its inputs and the
                // soundtrack's place; the memories the board keeps its settings in and the frame number stay as they are)
                const std::vector<uint8_t> memories = rollback::BoardMemories(*naomi);
                const uint64_t frame = naomi->frame;
                if (rollback::PutBack(*naomi, netBootState)) {
                    rollback::TakeBoardMemories(*naomi, memories);
                    naomi->frame = frame;
                    if (netResetSaid.insert(frame).second) {
                        const int who = (players[0] & port::kResetBit) ? 0 : 1;
                        const std::string name = net ? net->Name(who) : std::string();
                        SetNotice(name.empty() ? recomp::i18n::TrFormat("Player {} reset the game", {std::to_string(who + 1)}) : recomp::i18n::TrFormat("{} reset the game", {name}));
                    }
                }
            }
            JvsInputs &in = naomi->mie.inputs;
            uint16_t held[2] = {players[0], players[1]};
            again.Before(*naomi, held, features);
            for (int k = 0; k < 2; k++) {
                in.coins[0] = static_cast<uint16_t>(in.coins[0] + (held[k] & 1));
                in.player[k] = static_cast<uint16_t>(held[k] & ~(1u | port::kResetBit));
            }
            in.system = 0;
            in.testSwitch = in.serviceSwitch = false;
            const int wide = wideWanted();
            naomi->nativeVideo.SetWide({wide != 0, wide == 1});
            const size_t stageAt = FeatureIndex(session::kStage);
            session::BeforeFrame(*naomi, in, stageAt < features.size() ? features[stageAt] : 0);
            SetFrame(*naomi, features);
            // (a frame run again in a rollback is not drawn: what it draws is not part of the game)
            std::function<void(Pvr &)> drawer;
            if (!drawing) {
                drawer = std::move(naomi->onRender);
                naomi->onRender = [](Pvr &) {};
            }
            naomi->RunFrame();
            if (!drawing) {
                naomi->onRender = std::move(drawer);
            }
            if (ThisGame().afterFrame) {
                ThisGame().afterFrame(*naomi, features);
            }
            session::AfterFrame(*naomi);
            again.After(*naomi);
        };
        netGame.asks = Again::Has();
        netGame.forViewers = [&](uint64_t at) { return again.ForViewers(at); };
        netGame.asViewer = [&](const std::vector<uint8_t> &state, const std::vector<uint8_t> &more) { return again.AsViewer(state, more); };
        netGame.training = [&] { return again.Training(); };
        trainWanted = features; // (the host's, before the match turns them off)
        again.said = [&](int player, Again::Ask ask) {
            const std::string name = player < 0 ? "" : !net->Name(player).empty() ? net->Name(player) : recomp::i18n::TrFormat("Player {}", {std::to_string(player + 1)});
            const bool rematch = ask == Again::kRematch;
            SetNotice(player < 0                 ? std::string(rematch ? "Rematch" : "Pick your characters")
                      : ask == Again::kTakenBack ? recomp::i18n::TrFormat("{} took it back", {name})
                      : player == net->Local()   ? std::string(rematch ? "You asked for a rematch" : "You asked to pick characters again")
                                                 : recomp::i18n::TrFormat(rematch ? "{} wants a rematch: {}, then Rematch" : "{} wants to pick characters again: {}, then Pick characters again",
                                                                          {name, menuName()}));
        };
        if (!hashLog.empty()) {
            netGame.hashFile = fopen(hashLog.c_str(), "w");
        }
        netGame.wantStates = [&] { return matchReplays.WantStates(); }; // (the match kept, from the frames both sides have)
        netGame.confirmed = [&](uint64_t at, const uint16_t players[2], bool hashed, uint32_t hash, const rollback::State *before) {
            const std::string other = net->Name(1 - net->Local());
            if (again.PutBackAt(at)) {
                matchReplays.End(); // (a match begun again: another replay)
            }
            matchReplays.Confirmed(at, players, hashed, hash, before, other.empty() ? "Online" : "Online vs " + other);
        };
        // (said to the other player: this machine's Early frame, and whether widescreen is on, for the match to be widescreen
        // only when both have it on; the match's set, for an invitation to say)
        netSettings.earlyFrame = netGame.Feature("early_frame") != 0;
        netSettings.widescreen = netGame.Feature("widescreen");
        netSettings.side = std::clamp(netGame.Feature("online_side"), 0, 2); // (the side wanted: the host gives them, Netplay::PickSides)
        netSettings.listed = netSettings.listed && !netGame.Feature("online_unlisted"); // (its code alone lets anyone in)
        netSettings.set.clear();
        if (const size_t at = FeatureIndex("online_first_to"); at < features.size()) {
            const recomp::FeatureInfo &feature = AllFeatures()[at];
            if (features[at] >= 0 && features[at] < static_cast<int>(feature.choices.size())) {
                netSettings.set = feature.choices[static_cast<size_t>(features[at])];
            }
        }
        net = std::make_unique<Netplay>(netSettings);
        std::string why;
        naomi->StartupReady(); // (the cartridge's key search hurried, beside the wait for the other player)
        int state = net->Begin(netGame, why) ? 0 : -1;
        while (state == 0) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                padInUse.Event(e);
                if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) ||
                    (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)) {
                    state = -2;
                } else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                    padAdded(e.gdevice.which);
                } else if (e.type == SDL_EVENT_JOYSTICK_ADDED) {
                    if (recomp::MapUnknownJoystick(e.jdevice.which) || SDL_IsGamepad(e.jdevice.which)) {
                        padAdded(e.jdevice.which);
                    }
                } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                    padRemoved(e.gdevice.which);
                }
            }
            if (state == 0) {
                state = net->Waiting(netGame, why);
            }
            if (state == 0 && net->Hosting() && !net->Crossed().empty() && !net->Found()) {
                // (the invited player had invited this one to the same game at about the same moment: their match is
                // joined and this one let go, so that the two don't both wait for the other)
                netSettings.hosting = false;
                netSettings.address = net->Crossed();
                netSettings.invite.clear();
                netSettings.from.clear();
                netSettings.inviteName.clear();
                netSettings.listed = false;
                netSettings.renewCode.clear();
                netSettings.renewSecret.clear();
                net = std::make_unique<Netplay>(netSettings); // (the socket closed, and the service's question about the code no longer asked)
                state = net->Begin(netGame, why) ? 0 : -1;
                continue;
            }
            std::vector<std::string> text = {net->waiting};
            if (!net->code.empty()) {
                text.push_back("The match's code: " + net->code);
            }
            if (!net->Invited().empty()) {
                text.push_back(net->Invitation() == "declined" ? net->Invited() + " declined." : "Invited: " + net->Invited());
            }
            if (net->StrictNetwork() == 1) {
                text.push_back("This network looks strict: the relay is used if nothing else works");
            }
            text.push_back(stopName() + ": stop");
            showWaiting(text);
            SDL_Delay(16);
        }
        if (state < 0) {
            if (state == -1) {
                fprintf(stderr, "online: %s\n", why.c_str());
                showEnded(why);
            }
            net->Leave();
            arcade.Close();
            return state == -1 && hiddenWindow ? 1 : 0; // (said to the player: not an error for the launcher to say again)
        }
        again.host = net->Hosting() ? net->Local() : 1 - net->Local();
        configureMenu(); // (the host's rows)
        // The board loaded again and the game made ready before the match's first frame, the connection kept meanwhile and
        // the window answering: a GD-ROM's game is read and deciphered again, and a cartridge's key may still be searched
        // for, seconds in which the other side would hear nothing and end the match. (-1: done; or the program's result)
        auto holdUntil = [&](const auto &done) -> int {
            while (!done()) {
                SDL_Event e;
                bool stop = false;
                while (SDL_PollEvent(&e)) {
                    padInUse.Event(e);
                    if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) ||
                        (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)) {
                        stop = true;
                    } else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                        padAdded(e.gdevice.which);
                    } else if (e.type == SDL_EVENT_JOYSTICK_ADDED) {
                        if (recomp::MapUnknownJoystick(e.jdevice.which) || SDL_IsGamepad(e.jdevice.which)) {
                            padAdded(e.jdevice.which);
                        }
                    } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                        padRemoved(e.gdevice.which);
                    }
                }
                if (stop || !net->Hold()) {
                    if (!stop) {
                        fprintf(stderr, "online: %s\n", net->ended.c_str());
                        showEnded(net->ended);
                    }
                    return stop || !hiddenWindow ? 0 : 1;
                }
                showWaiting({"Getting the game ready...", stopName() + ": stop"});
                SDL_Delay(16);
            }
            return -1;
        };
        auto fresh = std::make_unique<Naomi>();
        std::atomic<bool> loaded{false};
        bool loadedWell = false;
        std::thread loader([&]() {
            std::string error;
            loadedWell = LoadNaomiSet(romFolder, config, *fresh, error) && fresh->Start(error);
            loaded = true;
        });
        int stopped = holdUntil([&]() { return loaded.load(); });
        loader.join();
        if (stopped < 0) {
            if (loadedWell) {
                loadedBoard = std::move(fresh);
            }
            freshBoard();
            stopped = holdUntil([&]() { return naomi->StartupReady(); });
        }
        if (stopped >= 0) {
            net->Leave();
            arcade.Close();
            return stopped;
        }
        frameCount = 0;
        bootFrom = 0;
        next = std::chrono::steady_clock::now();
        // (this player wanted a side and hasn't it: the other wanted it too, and the host picked at random)
        if (const int wanted = net->SideWanted(); wanted && net->SidesByPreference() && net->Local() != wanted - 1) {
            SetNotice(wanted == 1 ? "Both players wanted player 1, so the sides were picked at random: you're player 2."
                                  : "Both players wanted player 2, so the sides were picked at random: you're player 1.");
        }
        if (net->WidescreenOff()) {
            // (widescreen turned off for the match: said, so that the 4:3 picture is not taken for a fault)
            SetNotice("WIDESCREEN IS OFF: ON ONLY WHEN BOTH HAVE IT ON");
        }
    }
    // The picture as the window shows it (the GPU's render read back, or the frame buffer), with the readout: a
    // screenshot's, the video's (port/capture.h)
    auto shownPicture = [&](std::vector<uint32_t> &out, int &outWidth, int &outHeight) {
        // (turned upright, as the window shows it, for a game made for a monitor on its side)
        // (a turned game's readout is drawn on the turned picture, upright; the others' before, on the board's part)
        auto write = [&](const uint32_t *pixels, uint32_t pw, uint32_t ph) {
            outWidth = static_cast<int>(pw), outHeight = static_cast<int>(ph);
            out = port::Turned(pixels, outWidth, outHeight, turn);
            if (turn) {
                DrawHud(out.data(), outWidth, outHeight);
            }
            return true;
        };
        std::vector<uint32_t> rgba;
        uint32_t w = 0, h = 0, left = 0;
        const SoftRenderer::Wide *wide = naomi->renderer.WideFor(naomi->PvrRegisters()[0x50 / 4], naomi->Video().renders);
        if (gpu.HasRenderFor(naomi->Video()) && gpu.Capture(naomi->Video(), rgba, w, h, &left)) {
            // (the readout on the board's part of the picture)
            if (!turn) {
                DrawHud(rgba.data() + left, static_cast<int>(w - 2 * left), static_cast<int>(h), static_cast<int>(w),
                        gpu.ShownSide(naomi->Video()) ? static_cast<int>(left) : 0);
            }
            return write(rgba.data(), w, h);
        } else if (wide) {
            // (widescreen with the software renderer: its wide picture)
            rgba = wide->pixels;
            if (!turn) {
                DrawHud(rgba.data() + wide->side, wide->width - 2 * wide->side, wide->height, wide->width, wide->pillarbox ? 0 : wide->side);
            }
            return write(rgba.data(), static_cast<uint32_t>(wide->width), static_cast<uint32_t>(wide->height));
        } else {
            // (what the window shows then: the frame buffer read back)
            int fw = naomi->pictureWidth, fh = naomi->pictureHeight;
            if (naomi->readPicture) {
                rgba = naomi->picture; // (as scanned out over the frame)
            } else {
                naomi->ReadFrameBuffer(rgba, fw, fh);
            }
            if (renderer && features[flickerBlendAt] == 1) {
                std::vector<uint32_t> raw;
                raw.swap(rgba);
                deflicker.Blend(raw, fw, fh, rgba); // (as the window will show it, with Flicker blend)
            }
            if (fw > 0 && fh > 0) {
                if (!turn) {
                    DrawHud(rgba.data(), fw, fh);
                }
                return write(rgba.data(), static_cast<uint32_t>(fw), static_cast<uint32_t>(fh));
            }
        }
        return false;
    };
    auto writeShot = [&](const std::string &path) {
        std::vector<uint32_t> pixels;
        int w = 0, h = 0;
        return shownPicture(pixels, w, h) && WritePng(path.c_str(), pixels.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h));
    };
    // The same for the video being recorded, the game not waiting for it: read back and the readouts drawn on it later, on
    // the recorder's thread (the readouts as they are now), no larger than the video
    auto shownLater = [&](int lines, bool &full) -> port::VideoRecorder::Maker {
        full = false;
        SetCaptureHidden(true);
        struct Hidden {
            ~Hidden() { SetCaptureHidden(false); }
        } hidden;
        if (gpu.HasRenderFor(naomi->Video())) {
            // (a game stood up: its picture's lines are the columns of what is shown)
            GpuRenderer::Reading read = gpu.ReadLater(naomi->Video(), static_cast<uint32_t>(turn % 2 ? lines * 3 / 4 : lines));
            full = read.full;
            if (full) {
                return {};
            }
            if (read.take) {
                const int w = static_cast<int>(read.width), h = static_cast<int>(read.height), left = turn ? 0 : static_cast<int>(read.boardLeft), side = turn ? 0 : static_cast<int>(read.side);
                const int ow = turn % 2 ? h : w, oh = turn % 2 ? w : h;
                return [take = std::move(read.take), panels = AnyHud() ? HudPanels(ow - 2 * left, oh, kHudAll, side) : std::vector<HudPanel>{}, w, h, ow, oh, left, side,
                        turn](std::vector<uint32_t> &pixels, int &width, int &height) {
                    if (!take(pixels)) {
                        return false;
                    }
                    if (turn) {
                        int tw = w, th = h;
                        pixels = port::Turned(pixels.data(), tw, th, turn);
                    }
                    BlendPanels(panels, pixels.data() + left, ow - 2 * left, oh, ow, side);
                    width = ow;
                    height = oh;
                    return true;
                };
            }
        }
        std::vector<uint32_t> pixels;
        int width = 0, height = 0;
        if (!shownPicture(pixels, width, height)) {
            return {};
        }
        return [pixels = std::move(pixels), width, height](std::vector<uint32_t> &out, int &w, int &h) {
            out = pixels;
            w = width;
            h = height;
            return true;
        };
    };
    capture.Begin({savesFolder, gameId, turn, shownLater});
    // Rotate screen changed (or the CRT output put back to off): the picture, the words, the menu and a window's shape
    auto followTurn = [&]() {
        if (turnWanted() == turn) {
            return;
        }
        if (shading) {
            shading->Wait(); // (the pictures on their way to it were made for the turn before)
        }
        const bool wasSideways = sideways;
        turn = turnWanted();
        sideways = turn % 2 != 0;
        shownWidth = sideways ? 480 : 640;
        shownHeight = sideways ? 640 : 480;
        gpu.turn = turn;
        capture.SetTurn(turn);
        turnWords();
        if (renderer && sideways != wasSideways) {
            SDL_DestroyTexture(texture);
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, shownWidth, shownHeight);
            SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
            SDL_SetRenderLogicalPresentation(renderer, shownWidth, shownHeight, onArcade ? SDL_LOGICAL_PRESENTATION_STRETCH : SDL_LOGICAL_PRESENTATION_LETTERBOX);
        }
        int ww = 0, wh = 0;
        if (sideways != wasSideways && !isFullScreen(window) && !(SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) &&
            SDL_GetWindowSize(window, &ww, &wh) && wh > 0) {
            SDL_SetWindowSize(window, windowAcross(wh, gpu.wideOutput), wh);
        }
        if (menu.IsOpen() && !frozenBoard.empty()) {
            turnFrozen();
        }
    };
    slotPicture = shownPicture;
    // The menu's picture on the window: 4:3 (3:4 for a game stood up) in the middle, as large as fits (SDL's renderer: its
    // logical presentation, letterboxed; the GPU: gpu_render.cpp's Present), in the window's pixels
    auto menuPlace = [&]() {
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(window, &pw, &ph);
        float w = static_cast<float>(pw), h = static_cast<float>(ph);
        if (pw * shownHeight > ph * shownWidth) {
            w = h * static_cast<float>(shownWidth) / static_cast<float>(shownHeight);
        } else {
            h = w * static_cast<float>(shownHeight) / static_cast<float>(shownWidth);
        }
        recomp::sdl::MenuPlace place;
        place.x = (static_cast<float>(pw) - w) / 2;
        place.y = (static_cast<float>(ph) - h) / 2;
        place.w = w;
        place.h = h;
        place.width = menuW;
        place.height = menuH;
        place.turn = menuTurn;
        return place;
    };
    // (opposite directions held together, as the SOCD cleaner says: port/socd.h; each player's own)
    port::SocdCleaner socdCleaners[2];
    // (the low 16 bits are the JVS player's; the coin above them is kept as it is)
    auto socdClean = [&](int player, uint32_t bits) {
        const size_t at = FeatureIndex("socd");
        const auto mode = static_cast<port::Socd>(at < features.size() ? std::clamp(features[at], 0, 3) : 0);
        return (bits & ~0xFFFFu) | socdCleaners[player].Clean(mode, static_cast<uint16_t>(bits));
    };
    recomp::MenuRepeat menuRepeat;
    recomp::sdl::MenuChord menuChord;
    // The menu's buttons held now: the menu's own (menu_sdl.h), A as Confirm (as before), and player 1's stick as
    // the player has it
    auto keysNow = [&]() -> const bool * {
        return keyScript.On() ? keyScript.Keys(SDL_GetKeyboardState(nullptr)) : SDL_GetKeyboardState(nullptr);
    };
    auto menuHeld = [&]() {
        const bool *keys = keysNow();
        unsigned held = recomp::sdl::MenuHeld(keys, pads, 2) | (keys[SDL_SCANCODE_A] ? recomp::kMenuConfirm : 0);
        const uint32_t p1 = port::BoundBits(table, bindings, 0, keys, pads[0]);
        held |= (p1 & 0x2000u) ? recomp::kMenuUp : 0;
        held |= (p1 & 0x1000u) ? recomp::kMenuDown : 0;
        held |= (p1 & 0x0800u) ? recomp::kMenuLeft : 0;
        held |= (p1 & 0x0400u) ? recomp::kMenuRight : 0;
        return held;
    };
    // An event of the Controls tab's: a row waiting for its key or button, or Set up buttons open over the menu (true where
    // it took it)
    auto controlsEvent = [&](const SDL_Event &e) {
        if (!menu.IsOpen()) {
            bindListening = false; // (the menu gone from under it)
            buttonSetup = recomp::sdl::ButtonSetup();
            return false;
        }
        if (buttonSetup.IsOpen()) {
            switch (e.type) {
            case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: case SDL_EVENT_TEXT_INPUT:
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_MOUSE_WHEEL:
                break;
            default: return false; // (a window's, a gamepad coming or going, quitting: as always)
            }
            const recomp::sdl::MenuPlace place = menuPlace();
            const recomp::sdl::ButtonSetup::Result result = buttonSetup.Event(e, window, &place);
            if (result == recomp::sdl::ButtonSetup::Result::Done) {
                const bool gamepad = buttonSetup.Gamepad();
                const int rewindAction = recomp::ActionNamed(table.table, port::kRewindAction);
                const auto changed = recomp::sdl::ApplyButtonSetup(bindings, table.table, buttonSetup.Player(), gamepad, buttonSetup.Given(),
                                                                    [&](int action) { return action == rewindAction; });
                if (!changed.empty()) {
                    controls.Save();
                }
                configureMenu();
                menu.Note(changed.empty() ? "Your buttons are as they were." : "Your buttons are set.");
            }
            answerHeld = true;
            return true;
        }
        if (bindListening) {
            bool taken = false;
            std::string said;
            const port::Controls::Heard heard = controls.Listen(e, bindPlayer, bindAction, taken, said);
            if (heard == port::Controls::Heard::Refused) {
                menu.Note(recomp::i18n::Tr(said) + "   " + recomp::i18n::Tr(pads[0] || pads[1] ? "Hold B: unchanged." : "Esc: unchanged."));
            } else if (heard != port::Controls::Heard::Nothing) {
                bindListening = false;
                configureMenu(); // (the rows say what each action has now)
                menu.Note(heard == port::Controls::Heard::Cancelled ? std::string("Unchanged.")
                          : heard == port::Controls::Heard::Already ? said
                                                                    : controls.Row(bindPlayer, bindAction));
            }
            answerHeld = true;
            return taken;
        }
        return false;
    };
    // Set up buttons asked for in the menu: the game's buttons, Start and Coin, and for a keyboard the directions
    auto startButtonSetup = [&]() {
        std::vector<std::string> names, labels;
        std::vector<int> buttons;
        for (int b = 0; b < table.buttons; b++) {
            const std::string &name = table.titles[static_cast<size_t>(port::kFirstButton + b)];
            std::string label; // ("Light punch": LP; "Jump": JUMP)
            for (size_t c = 0; c < name.size() && name[c] != '('; c++) {
                label += name[c] != ' ' && (c == 0 || name[c - 1] == ' ') ? name.substr(c, 1) : "";
            }
            label = label.size() > 1 ? label : name.substr(0, 4);
            for (char &c : label) {
                c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
            }
            names.push_back(name);
            labels.push_back(label);
            buttons.push_back(port::kFirstButton + b);
        }
        const int directions[4] = {0, 1, 2, 3}; // (the table's first: up, down, left, right)
        buttonSetup.Start(recomp::sdl::SixButtonSteps(names, labels, directions, buttons, recomp::ActionNamed(table.table, "start"),
                                                      recomp::ActionNamed(table.table, "coin")),
                          2,
                          [&](SDL_JoystickID id) {
                              for (int player = 0; player < 2; player++) {
                                  if (pads[player] && SDL_GetGamepadID(pads[player]) == id) {
                                      return player;
                                  }
                              }
                              return -1;
                          },
                          [&](int player, bool gamepad, int action) {
                              return gamepad ? recomp::sdl::PanelInput{bindings.pad[player][action].button, bindings.pad[player][action].axis, SDL_SCANCODE_UNKNOWN}
                                             : recomp::sdl::PanelInput{-1, -1, bindings.key[player][action]};
                          });
    };
    auto toggleMenu = [&]() {
        if (menu.IsOpen()) {
            menu.Close();
        } else {
            openMenu();
            menuRepeat.Step(menuHeld()); // (what is held as it opens is not a press)
        }
    };
    // Watching a replay: the viewer's own keys (../../frontend/replay_controls.h), and the mouse on its bar (on the board's
    // part of the picture), or opening the menu from it
    port::ReplayControls replayControls;
    auto replayEvent = [&](const SDL_Event &e) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.scancode == SDL_SCANCODE_F5 || e.key.scancode == SDL_SCANCODE_F9)) {
            SetNotice("NOT WHILE WATCHING A REPLAY"); // (the menu's Replays tab stops it)
            return true;
        }
        if (replayControls.Event(e, matchReplays.viewer)) {
            return true;
        }
        float x = 0, y = 0;
        int wheel = 0;
        port::ReplayViewer::Mouse what{};
        if (!port::ReplayControls::MouseOf(e, what, x, y, wheel)) {
            return false;
        }
        const float density = SDL_GetWindowPixelDensity(window);
        const SDL_FRect r = placeOf(gpu.wideOutput, features[FeatureIndex("scaling")] == 1);
        const float part = gpu.wideOutput && !sideways ? 640.0f / static_cast<float>(video::kWideWidth) : 1.0f;
        const float left = r.x + r.w * (1 - part) / 2, across = r.w * part;
        if (across > 0 && r.h > 0 && matchReplays.viewer.MouseAt(what, (x * density - left) / across, (y * density - r.y) / r.h, wheel)) {
            toggleMenu();
        }
        return true;
    };
    // The launcher's tile of the game: its last picture, picture.png in the game's folder, as the game is left (not a
    // test's run, nor a start that went straight back out)
    keepPicture = [&]() {
        if (savesFolder.empty() || stopAfter || frameCount < 600) {
            return;
        }
        if (!writeShot(savesFolder + "/picture.png")) {
            fprintf(stderr, "picture: could not write %s/picture.png\n", savesFolder.c_str());
        }
    };
    // F12: the picture as shown, to the saves folder's screenshots/
    auto screenshot = [&]() {
        const std::string folder = (savesFolder.empty() ? std::string(".") : savesFolder) + "/screenshots/";
        SDL_CreateDirectory(folder.c_str());
        char stamp[32] = "";
        const std::time_t now = std::time(nullptr);
        if (const std::tm *local = std::localtime(&now)) {
            std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H.%M.%S", local);
        }
        std::string name = gameId + " " + stamp;
        for (int n = 2; SDL_GetPathInfo((folder + name + ".png").c_str(), nullptr); n++) {
            name = gameId + " " + stamp + " " + std::to_string(n);
        }
        const std::string path = folder + name + ".png";
        fprintf(stderr, writeShot(path) ? "screenshot: %s\n" : "screenshot: could not write %s\n", path.c_str());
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
    // The FPS counter and online play's line, over the picture with the game's own readouts (runtime/hud.cpp)
    const size_t fpsAt = FeatureIndex("fps_counter"), aheadAt = FeatureIndex("run_ahead"), rewindFeature = FeatureIndex("rewind"), rewindCountdownFeature = FeatureIndex("rewind_countdown"),
                 filterAt = FeatureIndex("sound_filter"), pingAt = FeatureIndex("online_ping"), delayAt = FeatureIndex("online_delay"), statsAt = FeatureIndex("online_stats"),
                 hideNamesAt = FeatureIndex("online_hide_names");
    std::deque<uint64_t> shownAt; // (when each picture of the last second was shown)
    // (the gadgets' speed and frame rate: the game's speed over the last 60 frames shown (port/game_speed.h), the board's
    // count of pictures at the last, and when the last was shown)
    port::GameSpeed gadgetSpeed;
    gadgetSpeed.SetRate(config.count("picture_rate") ? atoi(config["picture_rate"].c_str()) : 0); // (game.cfg: measured in play)
    uint64_t gadgetRenders = 0, gadgetShownAt = 0;
    // The input lag readout (the Display page's input_lag), as cps2recomp's, in parts. The game's: how many frames after a
    // press the picture first shows it, found in a fight by running the next frames twice from one state, nothing held
    // and then player 1's first button held: the first frame whose shown render differs (the TA parameters drawn into
    // the frame buffer the display reads). The renders are hashed, not drawn, and the board, its sound and the picture
    // put back after, as rollback does; the game's own hooks are not run (their readouts keep their own counts). A try
    // alone is not trusted (a press that does something at once says 1): the least that two tries agree on. The
    // port's: from a key or button going down (the event's time) to the frame that has it handed to the screen.
    constexpr int kLagFrames = 10, kLagTries = 5, kLagMostTries = 9;
    struct LagSearch {
        int game = 0, tries = 0;
        int found[kLagMostTries] = {};
        uint64_t nextAt = 0;
        bool wasOn = false, wasLess = false, wasAhead = false, wasFresh = false;
        uint64_t pressedAt = 0; // (ns; 0: none waiting to be shown)
        double portMs = 0;
        int presses = 0;
        // (a try under way: its frames run so far, of both ways by turns; -1: none. The game itself while one is run, and each way as
        // far as it has come, with what each frame buffer was last drawn with)
        int step = -1, looks = 0;
        uint64_t ranAt = 0; // (the frame one was last run in, or fell due)
        bool due = false;
        rollback::State state, way[2];
        std::map<uint32_t, uint64_t> drawnInto[2];
        uint32_t newest[2] = {};
        uint64_t atStart[2] = {}, plain[kLagFrames] = {};
    } lag;
    const size_t lagAt = FeatureIndex("input_lag");
    // One frame less: the picture drawn in a frame shown at its end (GpuRenderer::oneFrameLess), which changes nothing in the
    // game. Not with hit boxes on: they are placed over the picture the display has come to
    const size_t lessAt = FeatureIndex("one_frame_less"), boxesAt[] = {FeatureIndex("boxes"), FeatureIndex("hit_boxes")};
    const auto boxesOn = [&]() {
        return std::any_of(std::begin(boxesAt), std::end(boxesAt), [&](size_t at) { return at < features.size() && features[at]; });
    };
    // (what is chosen of the two, or what is left of it: 0 none, 1 One frame less, 2 Draw at once)
    const size_t atOnceAt = FeatureIndex("draw_at_once");
    const auto sooner = [&]() {
        return renderer ? 0 : atOnceAt < features.size() && features[atOnceAt] ? 2 : lessAt < features.size() && features[lessAt] ? 1 : 0;
    };
    const auto lessNow = [&]() {
        if (!sooner() || !ThisGame().pictureWaits) {
            return false;
        }
        return !boxesOn();
    };
    // Draw at once: as a frame ends the board is kept, run on for the moment the game takes to start drawing the picture whose
    // lists it has just finished (0.04 ms of its time), and put back, as run-ahead does with whole frames; the picture is
    // drawn and shown at once. Where the game has none ready (it slows down), nothing is started and the last stays up
    constexpr uint64_t kDrawAheadMost = 200000000 / 2000; // (CPU cycles: half a millisecond)
    const auto drawAhead = [&]() {
        return sooner() == 2 && !paused && speed == recomp::layout::kFull &&
               !matchReplays.Playing() && !naomi->readPicture && !session::Viewer() && // (the viewer: see aheadNow)
               !boxesOn();
    };
    int lagAhead = 0; // (the frames run-ahead ran for the last picture, and whether Auto chose them)
    bool lagAuto = false;
    int lagChosen = 0; // (a fixed choice's frames: fewer are run while the machine can't keep the board's speed with them)
    port::LookTime lookTime;                  // (what one takes, and when there is time for one: look_time.h)
    uint64_t lagInSpare = 0, lagInFrame = 0;  // (its frames run in spare time, and in a frame's own)
    bool lagRan = false;                      // (this frame's time has one's in it)
    constexpr int kLagMostLooks = 30;         // (tries begun, those in which a press changed nothing too)
    constexpr uint64_t kLagNoSpare = 60;
    // One frame of a try, or a try begun. All of a try in one frame made that one a tenth of a second late and more: up to 20 whole
    // frames, every four seconds until the lag was found
    auto lagTurn = [&]() {
        lag.due = false;
        lag.ranAt = frameCount;
        if (lag.step < 0) {
            rollback::Keep(*naomi, lag.way[0]);
            rollback::Keep(*naomi, lag.way[1]);
            for (int way = 0; way < 2; way++) {
                lag.drawnInto[way].clear();
                lag.newest[way] = 0, lag.atStart[way] = 0;
            }
            lag.step = 0;
            lag.looks++;
            return;
        }
        const int way = lag.step % 2, n = lag.step / 2;
        rollback::Keep(*naomi, lag.state);
        const JvsInputs inputs = naomi->mie.inputs;
        const size_t sound = naomi->aica.audio.size();
        const std::vector<uint32_t> picture = naomi->picture;
        const bool readPicture = naomi->readPicture;
        std::function<void(Pvr &)> drawer = std::move(naomi->onRender);
        rollback::PutBack(*naomi, lag.way[way]);
        // (each frame buffer's last render: a hash of its parameters. One frame less: the picture shown is the last one drawn. Draw at
        // once: the picture shown as a frame ends is the last one drawn as the next begins)
        std::map<uint32_t, uint64_t> &drawnInto = lag.drawnInto[way];
        uint32_t &newest = lag.newest[way];
        uint64_t &atStart = lag.atStart[way];
        const uint64_t started = naomi->cpu.cycles;
        naomi->onRender = [&](Pvr &pvr) {
            uint64_t h = 0xCBF29CE484222325ull;
            for (uint32_t w : pvr.renderData) {
                h = (h ^ w) * 0x100000001B3ull;
            }
            const uint32_t to = pvr.regs[0x60 >> 2]; // (FB_W_SOF1; bit 24: into a texture)
            drawnInto[to & (Pvr::kVramSize - 1)] = h;
            newest = to & 0x01000000u ? newest : to & (Pvr::kVramSize - 1);
            if (!(to & 0x01000000u) && naomi->cpu.cycles - started < kDrawAheadMost) {
                atStart = h;
            }
        };
        naomi->mie.inputs.player[0] = way ? ThisGame().lagPress : 0; // (button 1, or the game's own)
        naomi->mie.inputs.player[1] = 0;
        naomi->RunFrame();
        const auto it = drawnInto.find(lag.wasLess && newest ? newest : naomi->Video().regs[0x50 >> 2] & (Pvr::kVramSize - 1)); // (FB_R_SOF1)
        const uint64_t shown = lag.wasAhead ? atStart : it == drawnInto.end() ? 0 : it->second;
        rollback::Keep(*naomi, lag.way[way]);
        rollback::PutBack(*naomi, lag.state);
        naomi->onRender = std::move(drawer);
        naomi->mie.inputs = inputs;
        naomi->aica.audio.resize(sound);
        naomi->picture = picture;
        naomi->readPicture = readPicture;
        lag.step++;
        int found = 0;
        if (!way) {
            lag.plain[n] = shown;
        } else if (shown != lag.plain[n]) {
            found = lag.wasAhead ? std::max(n, 1) : n + 1; // (shown as the frame before ended)
        }
        if (!found && lag.step < 2 * kLagFrames) {
            return;
        }
        lag.step = -1;
        lag.nextAt = frameCount + 240;
        if (!found) {
            return; // (a fighter that cannot move: nothing to say)
        }
        lag.found[lag.tries++] = found;
        int agreed = 0;
        for (int i = 0; i < lag.tries; i++) {
            for (int j = i + 1; j < lag.tries; j++) {
                if (lag.found[i] == lag.found[j] && (!agreed || lag.found[i] < agreed)) {
                    agreed = lag.found[i];
                }
            }
        }
        if (!agreed && lag.tries >= kLagMostTries) {
            int sorted[kLagMostTries];
            std::copy(lag.found, lag.found + lag.tries, sorted);
            std::sort(sorted, sorted + lag.tries);
            agreed = sorted[lag.tries / 2];
        }
        lag.game = agreed;
        port::LogLine(stderr, "input lag: the game shows a press %d frames on (try %d; agreed so far %d)\n", found, lag.tries, lag.game);
    };
    auto lagMeasure = [&]() {
        // (searched for the readout, and for run-ahead's cap (auto_ahead.h's AutoCap), shown only when its row is on: lagLine)
        const bool on = lagAt < features.size() && (features[lagAt] || features[aheadAt]) && !net && !renderer && !session::Viewer();
        const bool ahead = drawAhead(), fresh = naomi->freshControls;
        if (on != lag.wasOn || gpu.oneFrameLess != lag.wasLess || ahead != lag.wasAhead || fresh != lag.wasFresh) {
            lag = {};
            lag.wasOn = on;
            lag.wasLess = gpu.oneFrameLess, lag.wasAhead = ahead; // (the frames counted are to the picture shown)
            lag.wasFresh = fresh;
        }
        lag.due = false;
        const session::Description *game = ThisGame().session;
        const bool done = lag.tries >= kLagMostTries || (lag.game && lag.tries >= kLagTries) || (lag.step < 0 && lag.looks >= kLagMostLooks);
        const bool inPlay = game && game->fighting ? game->fighting(*naomi) : ThisGame().playing && ThisGame().playing(*naomi);
        // (only run-ahead asks, and none runs: nothing for what is found to hold back. Where a frame has no time to spare the search makes
        // one late every second, and there run-ahead has just been given up for want of time)
        const bool wanted = lagAt < features.size() && (features[lagAt] || lagAhead > 0);
        if (!on || !wanted || done || paused || (lag.step < 0 && (frameCount < lag.nextAt || !inPlay))) {
            return;
        }
        if (lag.step < 0 && lag.ranAt < lag.nextAt) {
            lag.ranAt = frameCount; // (fell due now)
        }
        lag.due = true; // (for the spare time after this frame's picture: lagSpare)
        if (unpaced) { // (a check's run: no frame of it is late)
            lagInFrame += lag.step >= 0;
            lagTurn();
            lagRan = true;
        } else if (frameCount >= lag.ranAt + kLagNoSpare) { // (none to be had: it waits, for good if need be: look_time.h)
            lag.ranAt = frameCount;
            lookTime.Waited();
        }
    };
    // A try's next frame in the time left before `until`, if it fits
    auto lagSpare = [&](std::chrono::steady_clock::time_point until) {
        const auto from = std::chrono::steady_clock::now();
        const double frameNs = static_cast<double>(kFrameNanoseconds);
        if (!lag.due || from + std::chrono::nanoseconds(static_cast<int64_t>(lookTime.Need(frameNs * 0.3))) >= until) {
            return;
        }
        const bool frame = lag.step >= 0;
        lagTurn();
        const auto done = std::chrono::steady_clock::now();
        if (frame) {
            const double ns = static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(done - from).count());
            lookTime.Ran(ns);
            lagInSpare++;
        }
        lagRan = done > until;
    };
    auto lagLine = [&]() -> std::string {
        if (lagAt >= features.size() || !features[lagAt] || net) {
            return {};
        }
        const int ahead = lagAhead;
        const double frameMs = static_cast<double>(kFrameNanoseconds) / 1e6;
        const double portMs = lag.presses ? lag.portMs : frameMs;
        const bool fighting = ThisGame().session && ThisGame().session->fighting;
        char text[128];
        std::string run;
        if (ahead) {
            run = (lagAuto ? "  RUN-AHEAD AUTO -" : "  RUN-AHEAD -") + std::to_string(ahead);
        }
        if (ahead < lagChosen) {
            run += ahead ? " OF " + std::to_string(lagChosen) : "  RUN-AHEAD 0 OF " + std::to_string(lagChosen);
        }
        if (!lag.game) {
            snprintf(text, sizeof(text), "  PORT %.0f MS", portMs);
            return (fighting ? "INPUT LAG  GAME ? (IN A FIGHT)" : "INPUT LAG") + run + text;
        }
        // (the frame the press is first in is the port's time; the game's other frames after it, less run-ahead's)
        const int after = std::max(0, lag.game - 1 - ahead);
        const std::string line = "INPUT LAG  GAME " + std::to_string(lag.game) + "F" + run;
        snprintf(text, sizeof(text), "  PORT %.0f MS  = %.0f MS", portMs, after * frameMs + portMs);
        return line + text;
    };
    auto fpsBeside = [&]() { return gadgets.ReadoutShown(port::GadgetPanels::kFpsCounter) || gadgets.ReadoutShown("FPS"); };
    auto programHud = [&]() {
        std::vector<HudLine> lines;
        if (const std::string line = lagLine(); !line.empty() && !gadgets.ReadoutShown(port::GadgetPanels::kInputLag)) { // (beside the picture where there is room)
            lines.push_back({0.5f, net ? 0.94f : 0.97f, 0, line, 255, 255, 255, true});
        }
        if (features[fpsAt]) {
            const uint64_t now = SDL_GetTicksNS();
            while (!shownAt.empty() && shownAt.front() + 1000000000ull <= now) {
                shownAt.pop_front();
            }
            if (!fpsBeside()) {
                lines.push_back({0.995f, 0.005f, 1, std::to_string(shownAt.size()) + " FPS", 255, 255, 255, true});
            }
        }
        if (net) {
            if (hideNamesAt >= features.size() || !features[hideNamesAt]) {
                lines.push_back({0.01f, 0.97f, -1, net->Name(0).empty() ? "PLAYER 1" : net->Name(0), 255, 255, 255, true});
                lines.push_back({0.99f, 0.97f, 1, net->Name(1).empty() ? "PLAYER 2" : net->Name(1), 255, 255, 255, true});
            }
            std::string words = pingAt < features.size() && features[pingAt] ? "PING " + std::to_string(net->Ping()) + " MS" : "";
            if (delayAt < features.size() && features[delayAt]) {
                const int one = net->Local() == 0 ? net->Delay() : net->TheirDelay(), two = net->Local() == 0 ? net->TheirDelay() : net->Delay();
                words += (words.empty() ? "DELAY " : "  DELAY ") + (one == two ? std::to_string(one) : "P1 " + std::to_string(one) + " P2 " + std::to_string(two));
            }
            if (statsAt < features.size() && features[statsAt]) {
                char stats[64];
                snprintf(stats, sizeof stats, "JITTER %.1f  ROLLBACK %d", net->Jitter(), net->RecentRollback());
                words += (words.empty() ? "" : "  ") + std::string(stats);
            }
            if (delayAt < features.size() && features[delayAt]) {
                // (each player's Early frame, as said as the match began: ? until known)
                const auto early = [&](int player) { return net->EarlyOf(player) < 0 ? "?" : net->EarlyOf(player) ? "ON" : "OFF"; };
                words += std::string(words.empty() ? "" : "  ") + "EARLY P1 " + early(0) + " P2 " + early(1);
            }
            if (net->Relayed()) {
                words += words.empty() ? "RELAY" : "  RELAY"; // (the match goes through a relay: a little slower than directly)
            }
            if (!words.empty()) {
                lines.push_back({0.5f, 0.97f, 0, words, 255, 255, 255, true});
            }
            if (net->Watching()) {
                lines.push_back({0.01f, 0.005f, -1, "SPECTATING", 255, 255, 255, true});
            }
            if (net->Set().Counting()) {
                // (the set's score at the top: a first to N's, or in Casual the games each side has won)
                const std::string format = net->Set().Target() ? net->Set().Format() : "-";
                lines.push_back({0.5f, 0.005f, 0, std::to_string(net->Set().Score(0)) + "  " + format + "  " + std::to_string(net->Set().Score(1)),
                                 255, 210, 80, true});
            }
            if (net->Set().Winner() >= 0) {
                // (the set won: its winner in the middle, and once both sides agree, the seconds until the match closes)
                const std::string who = net->Name(net->Set().Winner());
                lines.push_back({0.5f, 0.40f, 0, (who.empty() ? "PLAYER " + std::to_string(net->Set().Winner() + 1) : who) +
                                 " WINS THE " + net->Set().Format() + " SET", 255, 210, 80});
                if (const int closing = net->SetClosingIn()) {
                    lines.push_back({0.5f, 0.47f, 0, "CLOSING IN " + std::to_string(closing) + "..."});
                }
            }
        }
        SetProgramHud(std::move(lines));
    };
    port::SoundFilter soundFilter;
    const size_t monoAt = FeatureIndex("mono_sound"); // (port/mono_sound.h)
    std::vector<float> musicHeard;
    // Run-ahead: after the game's own frame the board is kept (rollback::Keep), run so many frames further with the same
    // controls, its picture shown, and put back, so the game never knows. The port's own per-frame features (training, its
    // readouts) are run for the game's frames alone, so they count the same with it. Online it is each player's own: the frames
    // after the match's run with the controls already known for them, so it can hide the input delay too. Not with hit boxes
    // on: they are placed over the picture of the game's own frame
    AutoAhead autoAhead(static_cast<double>(kFrameNanoseconds) / 1e6);
    // What this machine's time a frame goes to with the options in use, for game.log (../../frontend/perf_log.h)
    port::PerfLog perf(static_cast<double>(kFrameNanoseconds) / 1e6, [](const std::string &line) { port::LogLater(stdout, line); });
    rollback::State aheadState; // (a page at a time: rollback.h)
    // (run-ahead's frames kept, port/ahead_kept.h; what they were run with that is no part of the board's state)
    port::AheadKept aheadKept;
    std::vector<int> aheadKeptWith;
    bool aheadKeeps = false; // (this frame)
    int aheadChoice = 0;
    // Of the frames run for one shown, the only picture needed is the one the display comes to at the last: in a game that
    // shows what it drew a frame before, the last but one's. Which it is (`shownBack`, frames before the last) is seen as
    // pictures are shown, and once it has stood for a second the others are not drawn; while it changes, all are
    uint64_t shownBack = 0;
    int shownSteady = 0;
    uint64_t runNumber = 0; // (each frame run, the ones put back again too)
    const auto startRun = [&](int left) { // (`left`: the frames still to run after it before one is shown)
        gpu.run = ++runNumber;
        // (frames kept: this one's picture may be the one shown at the next frame, or the one after)
        gpu.skipDrawing = shownSteady >= 60 && (aheadKeeps ? shownBack < static_cast<uint64_t>(left) : shownBack != static_cast<uint64_t>(left));
    };
    double replayBoardMs = 0; // (a tick's, of a replay watched)
    matchReplays.run = [&](const port::MatchReplays::Pads &players, bool drawn) {
        JvsInputs &in = naomi->mie.inputs;
        for (int k = 0; k < 2; k++) {
            in.coins[0] = static_cast<uint16_t>(in.coins[0] + (players[k] & 1));
            in.player[k] = static_cast<uint16_t>(players[k] & ~(1u | port::kResetBit));
        }
        matchReplays.Give(in); // (the pad's axes, the guns, the keyboards)
        in.system = 0;
        in.testSwitch = in.serviceSwitch = false;
        const int wide = wideWanted();
        naomi->nativeVideo.SetWide({wide != 0, wide == 1});
        const size_t stageAt = FeatureIndex(session::kStage);
        session::BeforeFrame(*naomi, in, stageAt < features.size() ? features[stageAt] : 0);
        std::vector<int> values = features;
        matchReplays.ViewerValues(values); // (the Replay viewer page's readouts)
        SetFrame(*naomi, values);
        gpu.run = ++runNumber;
        gpu.skipDrawing = !drawn;
        const uint64_t boardFrom = SDL_GetTicksNS();
        naomi->RunFrame();
        replayBoardMs += static_cast<double>(SDL_GetTicksNS() - boardFrom) / 1e6;
        gpu.skipDrawing = false;
        if (ThisGame().afterFrame) {
            ThisGame().afterFrame(*naomi, values);
        }
        session::AfterFrame(*naomi);
        frameCount++;
    };
    // The Frame time graph (recomp-common/frame_time.h): each frame's work, told below where the frame has been shown
    recomp::FrameTimeGraph frameTimeGraph;
    uint64_t frameTimeAt = 0; // (when the last frame counted was shown)
    const size_t frameTimeFeature = FeatureIndex(port::kFrameTimeGadget.name);
    // (a gadget beside the picture where the window has room, ../frontend/gadget_panels.h; over it, top right, where not)
    gadgets.frameTime.title = "FRAME TIME";
    gadgets.frameTime.high = recomp::FrameTimeGraph::kPanelHeight;
    gadgets.frameTime.paint = [&frameTimeGraph](uint32_t *pixels, int width, int height, int x, int y, int w, const port::GadgetPanels &panels) {
        const recomp::FrameTimeGraph::Letters letters{[&panels](const std::string &s) { return panels.Wide(s); },
                                                      [&panels](float at, float top, const std::string &s, uint32_t colour) { panels.Words(at, top, s, colour); }};
        frameTimeGraph.DrawPanel(pixels, width, height, x, y, w, "FRAME TIME", &letters);
    };
    // (the model viewer's panel, drawn again when what it says changes: its words are on it for many frames)
    struct {
        std::string key;
        std::shared_ptr<const std::vector<uint32_t>> pixels;
    } viewerPanel;
    SetHudExtra([&] { return matchReplays.Playing() || features[frameTimeFeature] != 0 || (session::Viewer() && model::ShownPanel().Any()); },
                [&](std::vector<HudPanel> &panels, int w, int h) {
                    if (features[frameTimeFeature] && !gadgets.FrameTimeShown()) {
                        panels.push_back(FrameTimePanel(frameTimeGraph, w, h, features[fpsAt] != 0 && !fpsBeside()));
                    }
                    if (matchReplays.Playing()) {
                        matchReplays.Panels(panels, w, h, {HudCapital(h), HudRetro()});
                    }
                    if (const model::Panel &panel = model::ShownPanel(); session::Viewer() && panel.Any()) {
                        const bool crt = menu.Compact();
                        const std::string key = std::to_string(w) + "x" + std::to_string(h) + (crt ? "c" : "") + panel.Key();
                        if (key != viewerPanel.key) {
                            auto pixels = std::make_shared<std::vector<uint32_t>>(static_cast<size_t>(w) * h, 0);
                            panel.Draw(pixels->data(), w, h, crt, port::TheMenuLetters());
                            viewerPanel = {key, std::move(pixels)};
                        }
                        panels.push_back({0, 0, w, h, 0, viewerPanel.pixels});
                    }
                });
    if (!matchReplayPath.empty() && !online) {
        std::string why;
        if (!matchReplays.Play(matchReplayPath, why)) {
            fprintf(stderr, "--match-replay: %s\n", why.c_str());
            SetNotice(why);
        }
    }
    double keepMs = 0;    // (what keeping the board and putting it back takes, the last frames' on average)
    double keptMs = 0, putMs = 0; // (the two, this frame's)
    auto msSince = [](uint64_t from) { return static_cast<double>(SDL_GetTicksNS() - from) / 1e6; };
    bool aheadMayRun = false; // (nothing on that turns it off)
    uint64_t aheadRan[4] = {}; // (NAOMICOMP_AHEAD_LOG: the frames shown so many ahead)
    // The most frames run-ahead can hide (-1: not known yet): the game's own after the one a press first shows in, found by
    // lagMeasure; online, where that would stop the match for its frames, what the game says of itself, and the input delay
    // (one where it says nothing)
    auto hideable = [&]() {
        if (!net) {
            return lag.game > 0 ? lag.game - 1 : -1;
        }
        if (!ThisGame().lagFrames) {
            return 1;
        }
        return std::max(0, ThisGame().lagFrames - (drawAhead() ? 2 : lessNow() ? 1 : 0) - (naomi->freshControls ? ThisGame().controlsWait : 0) - 1) + net->Delay();
    };
    // (the row's words, made anew when they change; the log's line with them, 200 at most)
    int aheadLogged = 0;
    std::array<int, 4> aheadSaid = {-1, -1, -1, -1};
    auto aheadSay = [&](int ran) {
        const int chosen = aheadChoice == kRunAheadAuto ? 0 : RunAheadFrames(aheadChoice), hides = hideable();
        enum { kAsChosen, kAuto, kHides, kBoxes, kNotNow };
        const int why = !aheadChoice || (chosen && ran >= chosen) ? kAsChosen : boxesOn() ? kBoxes : !aheadMayRun ? kNotNow : aheadChoice == kRunAheadAuto ? kAuto
                        : hides >= 0 && ran >= hides ? kHides : kAsChosen;
        const std::array<int, 4> now = {aheadChoice, ran, why, why == kHides ? hides : 0};
        if (now == aheadSaid || why == kNotNow) {
            return;
        }
        aheadSaid = now;
        const std::string of = std::to_string(ran), all = std::to_string(chosen);
        aheadWords = why == kAsChosen ? std::string()
                     : why == kAuto   ? recomp::i18n::TrFormat("Running {} now.", {of})
                     : why == kBoxes  ? std::string(recomp::i18n::Tr("Not running: hit boxes are shown."))
                                      : recomp::i18n::TrFormat("Running {} of {}: this game has no more lag to hide.", {of, all});
        shaderRowsStale = true;
        if (aheadChoice && aheadLogged < 200) {
            aheadLogged++;
            if (chosen) {
                port::LogLine(stdout, "run-ahead: %d of %d run from frame %llu%s\n", ran, chosen, static_cast<unsigned long long>(frameCount),
                              why == kHides ? ": the game's own lag has no more to hide" : why == kBoxes ? ": hit boxes are shown" : "");
            } else {
                port::LogLine(stdout, "run-ahead: Auto runs %d from frame %llu%s\n", ran, static_cast<unsigned long long>(frameCount), why == kBoxes ? ": hit boxes are shown" : "");
            }
        }
    };
    auto aheadNow = [&]() {
        aheadMayRun = false;
        if (aheadChoice != features[aheadAt]) {
            aheadChoice = features[aheadAt];
            autoAhead.Reset();
        }
        // (the model viewer keeps what it is doing outside the board, so frames run and put back would upset it;
        // a viewer of an online match runs only the frames that were played: it holds no controls to be shown sooner)
        if (!aheadChoice || (net && net->Watching()) || renderer || session::Driving() || session::Viewer() || paused || speed != recomp::layout::kFull || matchReplays.Playing() || boxesOn()) {
            return 0;
        }
        aheadMayRun = true;
        return AheadFrames(aheadChoice, autoAhead.Level(), hideable()); // (never past what it can hide)
    };
    // Rewind: a state every few frames (port/state_ring.h); while the button is held, the one before it every other
    // frame, and from it a few frames run for their picture (the GPU has none of that moment's: a game shows what it drew
    // a frame before), then the board put back to the state itself, where play goes on when the button is let go
    constexpr uint64_t kRewindEvery = 4;
    constexpr size_t kRewindMost = 450, kRewindMostBytes = size_t{512} << 20;
    constexpr int kRewindRun = 3;
    std::unique_ptr<port::StateRing> ring;
    uint64_t rewindTicks = 0, rewindKept = 0, rewindFrom = 0; // (rewindFrom: the board's frame as it began)
    bool rewindDue = false; // (this frame's state is still to be kept)
    const auto keepRewind = [&](const rollback::State *kept) { // (the board as it is, or as a state of this frame has it)
        rewindDue = false;
        {
            const auto part = perf.In(port::PerfLog::kRewind);
            if (kept) {
                ring->Keep(*kept);
            } else {
                ring->Keep(*naomi);
            }
        }
        if (getenv("NAOMICOMP_REWIND_LOG") && rewindKept % 600 == 1) {
            fprintf(stderr, "rewind: frame %llu: %zu states, %.1f s, %.0f MB\n", static_cast<unsigned long long>(frameCount), ring->Size(),
                    static_cast<double>(ring->Size() * kRewindEvery) / 60, static_cast<double>(ring->Bytes()) / 1e6);
        }
    };
    size_t rewoundStates = 0;
    auto rewindHeld = [&]() {
        if (frameCount >= rewindAt && rewindTicks < rewindFor) {
            return true; // (--rewind-at)
        }
        // (its key or button of the Controllers page's: R and the left trigger, unless the game uses that. A keyboard game's
        // keys are its own)
        return port::RewindHeld(table, bindings, naomi->mapleKeyboards ? nullptr : keysNow(), pads);
    };
    // Countdown after rewind (the feature's choice is an index into these seconds): once the button is let go the game
    // stands still, the rewound picture shown with the seconds left over it, and then goes on from there. Real time,
    // host-side only: no frame is kept for the game, a replay or a state from it
    constexpr int kRewindCountdownSeconds[] = {0, 1, 3, 5};
    uint64_t countdownEnds = 0; // (SDL_GetTicksNS; 0: none going)
    auto endCountdown = [&]() {
        if (countdownEnds) {
            countdownEnds = 0;
            programHud(); // (its words taken off the picture)
        }
    };
    auto dropRewind = [&]() {
        if (ring) {
            ring->Clear();
        }
        rewindKept = 0;
        endCountdown(); // (a state loaded, a reset, the practice point: nothing to be ready for)
    };
    Naomi *rewindBoard = naomi.get(); // (a reset puts another board in: its states are not this one's)
    const size_t pointFeature = FeatureIndex("practice_point");
    // (the gamepad's practice point buttons, the right stick's click and the left shoulder, unless given to the game's)
    auto pointPadFree = [&]() {
        return !recomp::PadInputBound(bindings, table.table, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, -1}) &&
               !recomp::PadInputBound(bindings, table.table, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, -1});
    };
    // Early frame (the Game page's, port/early_frame.h): in the wait for the board's next frame, a press or a release starts
    // it at once, at most a frame early, the frames after it on the board's clock; until the board would have read the
    // controls, the frame so started is run again with what has come since. VSync off (the GPU's picture shown at once)
    const size_t earlyAt = FeatureIndex("early_frame");
    const size_t vsyncAt = FeatureIndex("display_vsync");
    EarlyFrame early;
    LagProbe probe(getenv("NAOMICOMP_LAG_PROBE"));
    // (the controls as the keys and the gamepads hold them, unprocessed: player 1's in the low 16 bits, player 2's above;
    // online, this side's player's)
    auto controlsHeld = [&]() -> uint64_t {
        const bool *keys = naomi->mapleKeyboards ? nullptr : keysNow();
        const uint64_t one = (port::BoundBits(table, bindings, 0, keys, pads[0]) | probe.Held(SDL_GetTicksNS())) & 0xFFFFu;
        const uint64_t two = port::BoundBits(table, bindings, 1, keys, pads[1]) & 0xFFFFu;
        return net ? one | two : one | two << 16;
    };
    auto earlyMay = [&]() { // (where a frame may be run again; where not, none is started early)
        return earlyAt < features.size() && features[earlyAt] && !(net && net->Watching()) && !paused && speed == recomp::layout::kFull && !renderer && !booting &&
               !attract && !replaying && !session::On() && !session::Driving() && !matchReplays.Playing() &&
               !(ThisGame().runOn && ThisGame().runOn(*naomi));
    };
    auto earlySettle = [&]() { // (the board would have read the controls: the frame is what it is, and online is sent)
        early.pending = early.again = false;
        if (net) {
            net->SendHeld();
        }
    };
    // A frame's controls, read: whether it is kept to be run again (a press started it; --early-test: split, a part first)
    auto earlyBegin = [&](uint16_t *players) {
        early.heldBefore = early.heldRead;
        early.heldRead = controlsHeld();
        bool keep = early.started;
        early.started = early.pending = false;
        std::copy_n(early.read, 2, early.before);
        std::copy_n(players, 2, early.whole);
        for (int p = 0; p < 2 && earlyTest; p++) {
            // (what the frame's press had first: one of its buttons alone, its buttons without its direction, or the other way)
            const uint16_t changed = players[p] ^ early.before[p];
            const uint16_t buttons = changed & kEarlyButtons, directions = changed & kEarlyDirections;
            const uint16_t later = !buttons ? 0 : !directions ? buttons & (buttons - 1) : (frameCount + p) % 2 ? directions : buttons;
            players[p] ^= later;
            keep = keep || later;
        }
        keep = keep && earlyMay();
        if (!keep) {
            std::copy_n(early.whole, 2, players);
        }
        std::copy_n(players, 2, early.read);
        early.board = naomi.get();
        early.frame = naomi->frame;
        return keep;
    };
    // The last frame run again with what of `whole` (nullptr: the controls held now) has changed since (EarlyAmended): false
    // where there is nothing to do. What is kept of it (the attempt, the match, rewind's state) is put right with it; its
    // sound is the first run's
    auto earlyRedo = [&](const uint16_t *whole) {
        if (!early.pending || early.board != naomi.get() || early.frame + 1 != naomi->frame) {
            return false;
        }
        uint16_t held[2] = {};
        if (whole) {
            std::copy_n(whole, 2, held);
        } else {
            const bool *keys = naomi->mapleKeyboards ? nullptr : keysNow();
            const uint16_t probed = probe.Held(SDL_GetTicksNS());
            for (int k = 0; k < 2; k++) {
                held[k] = static_cast<uint16_t>(socdClean(k, port::BoundBits(table, bindings, k, keys, pads[k]) | (k ? 0 : probed)));
            }
            if (net) {
                held[0] = static_cast<uint16_t>((held[0] | held[1]) & 0xFFFEu);
            } else {
                held[0] &= static_cast<uint16_t>(~heldFromMenu[0]);
                held[1] &= static_cast<uint16_t>(~heldFromMenu[1]);
                if (controllingTwo) {
                    held[1] |= held[0];
                    held[0] = 0;
                }
            }
        }
        uint16_t amended[2];
        for (int p = 0; p < 2; p++) {
            amended[p] = EarlyAmended(early.before[p], early.read[p], held[p]);
        }
        if (net) {
            amended[1] = early.read[1];
        }
        if (!std::memcmp(amended, early.read, sizeof amended)) {
            return false;
        }
        std::copy_n(amended, 2, early.read);
        early.rerun++;
        const size_t sound = naomi->aica.audio.size();
        probe.Started(amended[0], SDL_GetTicksNS());
        if (net) {
            net->Amend(netGame, amended[0]);
        } else {
            rollback::PutBack(*naomi, early.state);
            JvsInputs &in = naomi->mie.inputs;
            in.player[0] = amended[0];
            in.player[1] = amended[1];
            if (!point.empty() && !attempt.empty()) {
                attempt.back()[0] = amended[0]; // (the buttons put right; the stick and triggers as they were)
                attempt.back()[1] = amended[1];
            }
            SetFrame(*naomi, features);
            startRun(aheadNow() + (drawAhead() ? 1 : 0));
            drawnAhead.again = drawnAhead.until && naomi->cpu.cycles == drawnAhead.from;
            {
                const auto part = perf.In(port::PerfLog::kBoard);
                naomi->RunFrame();
            }
            gpu.skipDrawing = drawnAhead.again = false;
            if (ThisGame().afterFrame) {
                ThisGame().afterFrame(*naomi, features);
            }
            session::AfterFrame(*naomi);
            matchReplays.Amend({amended[0], amended[1]});
            if (ring && features[rewindFeature] && (rewindKept - 1) % kRewindEvery == 0) {
                if (!ring->Back()) { // (rewind's newest state, the frame's: kept again)
                    ring->Clear();
                }
                {
                    const auto part = perf.In(port::PerfLog::kRewind);
                    ring->Keep(*naomi);
                }
            }
        }
        naomi->aica.audio.resize(std::min(sound, naomi->aica.audio.size()));
        return true;
    };
    std::map<uint64_t, std::string> frameLog; // (--hash-log offline: each frame's controls and hash, as last run)
    auto logFrame = [&]() {
        if (!hashLog.empty() && !net) {
            char line[64];
            snprintf(line, sizeof line, "%llu %04x %04x %08x", static_cast<unsigned long long>(frameCount), naomi->mie.inputs.player[0],
                     naomi->mie.inputs.player[1], rollback::Hash(*naomi));
            frameLog[frameCount] = line;
        }
    };
    recomp::QuitPress quitPress, menuPress;
    recomp::StatePresses statePresses; // (Save state, Load state, the slot before and after: the player's keys or buttons)
    if (notBackedUp) {
        mare::backup::AddWords();
        SetNotice(recomp::Tr("SETTINGS AND SAVES NOT BACKED UP: SEE THE LAUNCHER"), 10);
    }
    // (one of those, or F5, F9, F6 and F7: as the menu's rows, and a word on the slot)
    auto stateKey = [&](unsigned press) {
        const int slot = menu.Slot();
        if (press & recomp::kStateSave) {
            const bool saved = saveState(slot);
            menu.ForgetSlots();
            SetNotice(saved ? recomp::i18n::TrFormat("STATE SAVED  SLOT {}", {std::to_string(slot)}) : "STATE NOT SAVED");
        } else if (press & recomp::kStateLoad) {
            SetNotice(recomp::i18n::TrFormat(loadState(slot) ? "STATE LOADED  SLOT {}" : "NO STATE IN SLOT {}", {std::to_string(slot)}));
        } else if (press & (recomp::kStateSlotPrev | recomp::kStateSlotNext)) {
            menu.SetSlot(slot + (press & recomp::kStateSlotNext ? 1 : -1));
            std::string words = menu.SlotLine(menu.Slot());
            for (char &c : words) {
                c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
            }
            SetNotice(words);
        }
    };
    // The mouse pointer hidden while it is still (recomp-common's idle_cursor.h), online and in a replay too (a move brings
    // it back); no game here plays with the mouse
    recomp::sdl::IdleMouse idleMouse;
    // A light-gun game (The House of the Dead 2): the mouse (and touches) aim player 1's gun, and the pads' sticks and the
    // direction keys move each player's sight (port/light_gun.h); the pointer is hidden over the game, its sight drawn
    port::LightGuns lightGuns;
    // (a player's sight for a frame: moved by their pad's sticks, the direction keys (`bits`) and, with Aim with the gyro,
    // the pad's gyro)
    const auto gunFrame = [&](int p, SDL_Gamepad *pad, uint16_t bits) {
        int16_t sticks[4] = {};
        float gyro[3] = {};
        bool haveGyro = false;
        if (pad && !menu.IsOpen()) {
            static constexpr SDL_GamepadAxis kSticks[4] = {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX,
                                                           SDL_GAMEPAD_AXIS_RIGHTY};
            for (int a = 0; a < 4; a++) {
                sticks[a] = SDL_GetGamepadAxis(pad, kSticks[a]);
            }
            const bool gyroOn = FeatureIndex("gun_gyro") < features.size() && features[FeatureIndex("gun_gyro")] != 0;
            if (gyroOn && SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO)) {
                if (!SDL_GamepadSensorEnabled(pad, SDL_SENSOR_GYRO)) {
                    SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, true);
                }
                haveGyro = SDL_GetGamepadSensorData(pad, SDL_SENSOR_GYRO, gyro, 3);
            }
        }
        // (Aim sensitivity: its choices go from 10 down to 0)
        const size_t sensitivityAt = FeatureIndex("gun_sensitivity");
        lightGuns.Frame(p, bits, sticks, haveGyro ? gyro : nullptr, sensitivityAt < features.size() ? 10 - features[sensitivityAt] : 5);
    };
    // (online: where this side's gun is as the game has it, made of the moves sent: runtime/gun_aim.h)
    int16_t netAim[2] = {320, 240};
    const auto gunEvent = [&](const SDL_Event &e) {
        if (!naomi->lightGuns || menu.IsOpen() || matchReplays.Watching()) {
            return;
        }
        float x = 0, y = 0;
        if (e.type == SDL_EVENT_MOUSE_MOTION) {
            x = e.motion.x;
            y = e.motion.y;
        } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            x = e.button.x;
            y = e.button.y;
            lightGuns.MouseButton(e.button.button, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        } else {
            return;
        }
        const float density = SDL_GetWindowPixelDensity(window);
        const SDL_FRect r = placeOf(gpu.wideOutput, features[FeatureIndex("scaling")] == 1);
        const float part = gpu.wideOutput && !sideways ? 640.0f / static_cast<float>(video::kWideWidth) : 1.0f;
        const float left = r.x + r.w * (1 - part) / 2, across = r.w * part;
        if (across > 0 && r.h > 0) {
            lightGuns.Mouse((x * density - left) / across, (y * density - r.y) / r.h, part < 1 ? (1 - part) / 2 / part : 0);
        }
    };
    // Each frame's controls that are no JVS bits: the game's, or those of a side taken over in a replay
    const auto padsAndGuns = [&](JvsInputs &in) {
        // (player 1's pad's stick and triggers, for a game that reads analog controls: machine/mie.h)
        for (int a = 0; a < 4; a++) {
            static constexpr SDL_GamepadAxis kAxes[4] = {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY,
                                                         SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
            in.padAxes[a] = pads[0] && !menu.IsOpen() ? SDL_GetGamepadAxis(pads[0], kAxes[a]) : 0;
        }
        if (naomi->lightGuns) {
            // (each player's gun: the sight moved by the pad's sticks, the direction keys and the gyro, or player 1's
            // where the mouse points; the mouse's buttons are player 1's trigger and reload)
            if (menu.IsOpen()) {
                lightGuns.Release();
            }
            for (int p = 0; p < 2; p++) {
                gunFrame(p, pads[p], menu.IsOpen() ? 0 : in.player[p]);
                in.aim[p][0] = lightGuns.X(p);
                in.aim[p][1] = lightGuns.Y(p);
                GunsByGyro()[p] = lightGuns.ByGyro(p);
            }
            if (!menu.IsOpen()) {
                in.player[0] = static_cast<uint16_t>(in.player[0] | lightGuns.MouseBits());
            }
        }
    };
    port::MapleKeys mapleKeys;
    const auto keyboardOf = [&](JvsInputs &in) {
        const bool *keys = keysNow();
        // A game with keyboards on the maple bus (The Typing of the Dead): this computer's keyboard is player 1's
        // (or player 2's when Control player 2 is on), driven by real key-down/key-up events (port/maple_keys.h)
        std::memset(in.keys, 0, sizeof in.keys);
        std::memset(in.keyModifiers, 0, sizeof in.keyModifiers);
        if (naomi->mapleKeyboards && !menu.IsOpen()) {
            uint8_t rawMods = 0;
            for (int bit = 0; bit < 8; bit++) {
                if (keys[SDL_SCANCODE_LCTRL + bit]) { // (LCtrl, LShift, LAlt, LGUI, RCtrl, RShift, RAlt, RGUI: USB's order)
                    rawMods |= static_cast<uint8_t>(1u << bit);
                }
            }
            const int player = (!net && controllingTwo && naomi->mapleKeyboards > 1) ? 1 : 0;
            mapleKeys.Step(in.keyModifiers[player], in.keys[player], rawMods);
        } else {
            mapleKeys.Clear();
        }
    };
    const size_t overlayOpacityAt = FeatureIndex("overlay_opacity"), overlayTextAt = FeatureIndex("overlay_text"), overlayFontAt = FeatureIndex("overlay_font");
    padScript.look = [&]() { return menu.IsOpen() ? menu.Line() : std::string("menu closed"); };
    padScript.Attach();
    auto activeTotdWord = [&]() -> std::string {
        const std::vector<uint8_t> &ram = naomi->ram;
        for (size_t o = 0x00D00000; o + 72 < ram.size(); o += 4) {
            uint32_t p1, p2;
            std::memcpy(&p1, &ram[o], 4);
            std::memcpy(&p2, &ram[o + 4], 4);
            if ((p1 >> 24) != 0x0C || p2 <= p1 || p2 - p1 > 0x400 || !ram[p1 & (ram.size() - 1)]) {
                continue;
            }
            std::string text;
            size_t k = o + 8;
            for (; k < o + 72 && ram[k]; k++) {
                const char c = static_cast<char>(ram[k]);
                if (!(isupper(static_cast<unsigned char>(c)) || isdigit(static_cast<unsigned char>(c)) || strchr(" !\"#$%&'()*,-./:?@", c))) {
                    break;
                }
                text += c;
            }
            if (text.size() >= 2 && k < o + 72 && !ram[k]) {
                return text;
            }
        }
        return {};
    };
    keyScript.word = activeTotdWord;
    keyScript.look = [&]() {
        char buf[512];
        const JvsInputs &in = naomi->mie.inputs;
        const unsigned credits = naomi->ram.size() > 0x0040DB80u ? naomi->ram[0x0040DB80u] : 0;
        const std::string w = activeTotdWord();
        snprintf(buf, sizeof buf,
                 "frame=%llu menu=%d(%s) paused=%d speed=%d p2=%d credits=%u coins=%u p1jvs=%04x p2jvs=%04x "
                 "p1k=%02x:%02x,%02x,%02x p2k=%02x:%02x,%02x,%02x word=\"%s\"",
                 static_cast<unsigned long long>(frameCount), menu.IsOpen() ? 1 : 0,
                 menu.IsOpen() ? menu.Line().c_str() : "closed", paused ? 1 : 0, speed, controllingTwo ? 1 : 0,
                 credits, static_cast<unsigned>(in.coins[0]), in.player[0], in.player[1],
                 in.keyModifiers[0], in.keys[0][0], in.keys[0][1], in.keys[0][2],
                 in.keyModifiers[1], in.keys[1][0], in.keys[1][1], in.keys[1][2],
                 w.c_str());
        return std::string(buf);
    };
    while (running) {
        {
            std::string shot;
            bool quit = false;
            padScript.Turn(shot, quit, frameCount);
            keyScript.Turn(window, shot, quit, frameCount);
            shadeShot = shot.empty() ? shadeShot : shot;
            running = running && !quit;
        }
        gpu.flickerBlend = features[flickerBlendAt] == 1;
        // (how the readouts look, as the Display page has it: for any picture they are drawn on this frame)
        SetHudOpacity(features[overlayOpacityAt]);
        SetHudSize(OverlaySize(features[overlayTextAt]));
        SetHudFont(overlayFontAt >= features.size() || features[overlayFontAt] == 0);
        if (std::string note; capture.SceneOpened(note)) {
            menu.Note(note); // (a saved scene's page, made on a thread: in the browser now, or why not)
        }
        idleMouse.Frame(menu.IsOpen() || crtPictureAsked || crtPicture.IsOpen());
        if (naomi->lightGuns && !online && !menu.IsOpen() && !crtPicture.IsOpen() && !matchReplays.Watching() && SDL_CursorVisible()) {
            SDL_HideCursor(); // (the gun's sight is drawn where it points)
        }
        // (another preset chosen in the open menu: its Shader settings rows, now that the menu has done with the choice)
        if (shaderRowsStale && menu.IsOpen()) {
            configureMenu();
        }
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            idleMouse.Event(e);
            gunEvent(e);
            if (crtPicture.IsOpen() && crtEvent(e)) {
                continue;
            }
            padInUse.Event(e);
            if (controlsEvent(e)) {
                continue;
            }
            const bool keyDown = e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat;
            const bool typing = naomi->mapleKeyboards != 0;
            const bool playing = !menu.IsOpen() && !online;
            if (fullscreenWanted) {
                if ((SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) || SDL_GetTicksNS() > fullscreenUntil ||
                    (keyDown && e.key.scancode == SDL_SCANCODE_F11)) {
                    fullscreenWanted = false;
                } else if (e.type == SDL_EVENT_WINDOW_FOCUS_GAINED || e.type == SDL_EVENT_WINDOW_SHOWN) {
                    SDL_SetWindowFullscreen(window, true);
                }
            }
            if ((keyDown || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) && !menu.IsOpen() && !lag.pressedAt) {
                lag.pressedAt = e.common.timestamp; // (the input lag readout: LagSearch)
            }
            // Hotkeys: while the menu asks for one, the key or button pressed is the answer, any but those that play the
            // game; in the game (not online: the match decides its options), a hotkey steps its option
            if (kHotkeys && !online && menu.IsOpen()) {
                bool changed = false;
                const bool answered = recomp::sdl::HotkeyListen(
                    e, menu, hotkeys, hotkeyIds,
                    [&](recomp::Hotkey hotkey) -> std::string {
                        for (int p = 0; p < recomp::kBindMaxPlayers; p++) {
                            for (int a = 0; a < recomp::kBindMaxActions; a++) {
                                if (hotkey.key != SDL_SCANCODE_UNKNOWN && bindings.key[p][a] == hotkey.key) {
                                    return "That key plays the game.";
                                }
                                if (hotkey.button != SDL_GAMEPAD_BUTTON_INVALID && bindings.pad[p][a].button == static_cast<int>(hotkey.button)) {
                                    return "That button plays the game.";
                                }
                            }
                        }
                        return "";
                    },
                    changed);
                if (changed && !settingsPath.empty()) {
                    recomp::Ini ini(settingsPath);
                    ini.load();
                    ini.set("menu", "hotkeys", hotkeys.Save());
                    ini.save();
                }
                if (answered) {
                    continue;
                }
            } else if (kHotkeys && !online && !menu.IsOpen() && !(typing && e.type == SDL_EVENT_KEY_DOWN && TypedKey(e.key.scancode))) {
                if (std::string said = recomp::sdl::HotkeyPress(e, menu, hotkeys, hotkeyIds); !said.empty()) {
                    for (char &c : said) {
                        c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
                    }
                    SetNotice(said);
                    continue;
                }
            }
            if (typing && !menu.IsOpen() && !crtPicture.IsOpen() && !matchReplays.Watching()) {
                if (keyDown) {
                    mapleKeys.OnKeyDown(e.key.scancode, e.key.mod);
                } else if (e.type == SDL_EVENT_KEY_UP) {
                    mapleKeys.OnKeyUp(e.key.scancode);
                }
            } else if (typing && menu.IsOpen()) {
                mapleKeys.Clear();
            }
            if (e.type == SDL_EVENT_QUIT) {
                keepPicture();
                running = false;
            } else if (keyDown && recomp::sdl::MenuKey(e.key.scancode, false)) {
                toggleMenu(); // (Esc, F1: open and close, from any page; Tab is Control player 2's)
                if (typing) {
                    mapleKeys.Clear();
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && recomp::sdl::MenuButton(static_cast<SDL_GamepadButton>(e.gbutton.button))) {
                toggleMenu();
                if (typing) {
                    mapleKeys.Clear();
                }
            } else if (menu.IsOpen()) {
                recomp::Menu::Chosen chosen;
                if (recomp::sdl::MouseEvent(e, window, menuPlace(), menu, chosen)) {
                    handleChosen(chosen);
                }
            } else if (matchReplays.Playing() && replayEvent(e)) {
                // (watching a match replay: its own keys and the mouse, port/match_replay.h)
            } else if (typing && e.type == SDL_EVENT_KEY_DOWN && TypedKey(e.key.scancode)) {
                // (a keyboard game (The Typing of the Dead): the letter, number and editing keys are the game's; the
                // menu has Control player 2, pause, frame advance, speed and the practice point)
            } else if (keyDown && e.key.scancode == SDL_SCANCODE_TAB && !online) {
                controllingTwo = !controllingTwo;
            } else if (keyDown && e.key.scancode == SDL_SCANCODE_P && playing) {
                paused = !paused;
                steps = 0;
            } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_O && playing) {
                steps += paused ? 1 : 0; // (held: frame after frame)
                paused = true;
            } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                // (stopped: a gamepad's right trigger pulled goes on by one frame, as spelunkomp's Frame advance)
                const bool pulled = e.gaxis.value > 16000;
                if (pulled && !stepTrigger && paused && playing && !online) {
                    steps++;
                }
                stepTrigger = pulled;
            } else if (keyDown && (e.key.scancode == SDL_SCANCODE_MINUS || e.key.scancode == SDL_SCANCODE_EQUALS) && playing) {
                menu.SetSpeed(menu.Speed() + (e.key.scancode == SDL_SCANCODE_MINUS ? -1 : 1));
                speed = menu.Speed();
            } else if (keyDown && e.key.scancode == SDL_SCANCODE_BACKSPACE && session::On()) {
                startOverWanted = true;
            } else if (keyDown && playing && (e.key.scancode == SDL_SCANCODE_BACKSLASH || e.key.scancode == SDL_SCANCODE_BACKSPACE ||
                                              e.key.scancode == SDL_SCANCODE_RIGHTBRACKET)) {
                pointWanted = e.key.scancode == SDL_SCANCODE_BACKSLASH ? 0 : e.key.scancode == SDL_SCANCODE_BACKSPACE ? 1 : 2;
            } else if (keyDown && e.key.scancode == SDL_SCANCODE_F5 && !online) {
                stateKey(recomp::kStateSave);
            } else if (keyDown && e.key.scancode == SDL_SCANCODE_F9 && !online) {
                stateKey(recomp::kStateLoad);
            } else if (keyDown && (e.key.scancode == SDL_SCANCODE_F6 || e.key.scancode == SDL_SCANCODE_F7)) {
                stateKey(e.key.scancode == SDL_SCANCODE_F7 ? recomp::kStateSlotNext : recomp::kStateSlotPrev);
            } else if (capture.Key(e, features)) {
                // (Shift, Ctrl or Alt with F12: Save scene, Record clip, Record video)
            } else if (keyDown && e.key.scancode == SDL_SCANCODE_F12) {
                screenshot();
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER && session::On()) {
                startOverWanted = true;
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && playing && pointPadFree() &&
                       (e.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK || e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) {
                pointWanted = e.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK ? 0 : 1;
            }
            if (keyDown && (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
                goFullScreen(window, !isFullScreen(window));
            } else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                padAdded(e.gdevice.which);
            } else if (e.type == SDL_EVENT_JOYSTICK_ADDED) {
                if (recomp::MapUnknownJoystick(e.jdevice.which) || SDL_IsGamepad(e.jdevice.which)) {
                    padAdded(e.jdevice.which);
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                padRemoved(e.gdevice.which);
            }
        }
        if (buttonSetupAsked) {
            buttonSetupAsked = false;
            if (menu.IsOpen()) {
                startButtonSetup();
            }
        }
        // (Start and Select together; or Open the menu, a key or button of the Controllers page's, nothing until chosen. A
        // button being set up is neither)
        const bool chord = menuChord.Step(pads, 2);
        chordSince = chordSince || menuChord.held;
        const bool menuPressed = menuPress.Step(naomi->mapleKeyboards == 0 && !controlsBusy() &&
                                                recomp::MenuActionHeld(bindings, table.table, keysNow(), SDL_SCANCODE_COUNT, pads));
        if ((chord || menuPressed) && !controlsBusy() && !crtPicture.IsOpen()) {
            toggleMenu();
        }
        // Quit to launcher, a key or button of the Controllers page's (nothing until chosen): quits as the menu's Quit game does
        if (quitPress.Step(naomi->mapleKeyboards == 0 && !controlsBusy() &&
                           recomp::QuitHeld(bindings, table.table, keysNow(), SDL_SCANCODE_COUNT, pads))) {
            keepPicture();
            running = false;
        }
        // Save state, Load state, the slot before and after, a key or button of the Controllers page's: alone, not online, not
        // with the menu open, not in a replay
        {
            const unsigned statePress = statePresses.Step(bindings, table.table, keysNow(), SDL_SCANCODE_COUNT, pads);
            if (statePress && naomi->mapleKeyboards == 0 && !online && !menu.IsOpen() && !matchReplays.Playing()) {
                stateKey(statePress);
            }
        }
        if (menu.IsOpen()) {
            // (the arrows, the d-pad, the stick: held, again and again)
            const unsigned held = menuHeld();
            if (const auto heard = bindListening ? controls.Held(bindPlayer, bindAction) : port::Controls::Heard::Nothing; heard != port::Controls::Heard::Nothing) {
                bindListening = false; // (B or X held long enough, port/controls.h)
                configureMenu();
                menu.Note(heard == port::Controls::Heard::Cancelled ? std::string("Unchanged.") : controls.Row(bindPlayer, bindAction));
            }
            if (controlsBusy()) {
                // (what was pressed for an action is not also the menu's: let go of it first)
                menuRepeat.Step(held);
                answerHeld = answerHeld && (held != 0 || bindListening || buttonSetup.IsOpen());
            } else {
                handleChosen(menu.Buttons(menuRepeat.Step(held)));
            }
        }
        // The Shader changed otherwise than in the menu (Reset all options), or one that could not be drawn at the start
        followShader();
        followTurn();
        if (!shaderProblem.empty()) {
            SetNotice(shaderProblem);
            shaderProblem.clear();
        }
        // The Arcade monitor page's CRT output changed (the menu can put it back to off): the window to that
        // screen, full screen in that mode; and the picture and the menu as the window is now
        const recomp::sdl::ArcadeChoices choices = arcadeChoices();
        arcade.Follow(window, choices);
        // (the Display page's Full screen as changed while full screen: out of the one and into the other)
        static bool shownBorderless = borderlessChosen();
        if (borderlessChosen() != shownBorderless) {
            const bool full = isFullScreen(window);
            goFullScreen(window, false);
            goFullScreen(window, full);
            shownBorderless = borderlessChosen();
        }
        if (const bool arcadeNow = arcade.OnArcade(window); arcadeNow != onArcade) {
            onArcade = arcadeNow;
            gpu.fill = onArcade;
            if (renderer) {
                SDL_SetRenderLogicalPresentation(renderer, shownWidth, shownHeight, onArcade ? SDL_LOGICAL_PRESENTATION_STRETCH : SDL_LOGICAL_PRESENTATION_LETTERBOX);
            }
        }
        if (onArcade != menu.Compact()) {
            menu.SetCompact(onArcade);
        }
        if (early.pending && (menu.IsOpen() || crtPictureAsked || crtPicture.IsOpen() || resetWanted || attractWanted || attractEnds ||
                              stateLoaded || startOverWanted || pointWanted >= 0 || paused || (features[rewindFeature] && rewindHeld()))) {
            earlySettle(); // (something besides the game's frames comes first: the frame is what it is)
        }
        if (resetWanted) {
            resetWanted = false;
            if (attract) {
                attract = false; // (a reset ends the show: the player's board is let go, the fresh one is theirs)
                if (homeBoard && homeBoard->onReleaseScene) {
                    homeBoard->onReleaseScene();
                }
                homeBoard.reset();
            }
            freshBoard();
        }
        if (attractWanted && !net) {
            // Attract mode: the player's board (and their practice point) kept, the show on a fresh one
            attractWanted = false;
            if (!attract) {
                attractPoint.swap(point);
                attractAttempt.swap(attempt);
                freshBoard(true);
                attract = homeBoard != nullptr;
                SetNotice("ATTRACT MODE: START OR A COIN ENDS IT");
            }
        }
        if (attractEnds && attract) {
            attractEnds = false;
            attract = false;
            if (naomi->onReleaseScene) {
                naomi->onReleaseScene(); // (the show's board, which the GPU may be reading, is let go)
            }
            naomi = std::move(homeBoard);
            TheSoundtrack().state = homeSoundtrack;
            rewindBoard = naomi.get();
            dropRewind();
            point.swap(attractPoint);
            attempt.swap(attractAttempt);
            attractPoint.clear();
            attractAttempt.clear();
            replaying = false;
            booting = false;
            if (audio) {
                SDL_ClearAudioStream(audio);
            }
            menuWasOpen = true; // (the Start that ended it is not also the game's)
            SetNotice("BACK TO YOUR GAME");
            next = std::chrono::steady_clock::now();
        }
        if (startOverWanted) {
            startOverWanted = false;
            const size_t at = FeatureIndex(session::kStartOverAt);
            int place = at < features.size() ? features[at] : 0;
            const uint16_t stick = static_cast<uint16_t>(port::BoundBits(table, bindings, 0, naomi->mapleKeyboards ? nullptr : keysNow(), pads[0]));
            if (session::StartOver(*naomi, stick, place) && at < features.size() && place != features[at]) {
                features[at] = place;
                if (!settingsPath.empty()) {
                    recomp::Ini ini(settingsPath);
                    ini.load();
                    recomp::SetFeature(ini, AllFeatures(), at, place);
                    ini.save();
                }
            }
        }
        // The CRT picture asked for in the menu: the menu closed, the grid in place of the game (which doesn't run)
        if (crtPictureAsked) {
            crtPictureAsked = false;
            if (menu.IsOpen()) {
                menu.Close();
            }
            crtPicture.Start(arcade.Geometry());
        }
        if (crtPicture.IsOpen()) {
            endCountdown();
            recomp::sdl::CrtGeometry due;
            if (crtPicture.Due(SDL_GetTicksNS(), due)) {
                arcade.SetGeometry(due);
            }
            crtGrid.assign(640 * 480, 0);
            crtPicture.Draw(crtGrid.data(), 640, 480, port::TheMenuLetters());
            showPicture(crtGrid, 640, 480);
            if (net) {
                net->Ready(naomi->frame); // (as with the menu open, below)
            }
            SDL_Delay(8);
            next = std::chrono::steady_clock::now();
            arcade.Menu();
            continue;
        }
        if (menu.IsOpen()) {
            endCountdown(); // (the menu's own time comes first; nothing waits behind it)
            menuWasOpen = true; // (the game's controls let go of what is held as it closes)
            fitFrozen();
            drawMenu();
            showPicture(shown, frozenWidth, frozenHeight);
            if (net) {
                net->Ready(naomi->frame); // (the match kept: the other side waits meanwhile)
            }
            arcade.Menu(); // (its time is not the game's)
            SDL_Delay(16);
            continue;
        }
        if (paused) {
            endCountdown(); // (stopped: nothing to be ready for)
        }
        if (paused && !steps && !stopAfter && !online) {
            SetNotice(recomp::i18n::TrFormat("FRAME {}", {std::to_string(naomi->frame)})); // (kept up while stopped)
            frameNumbered = true;
        } else if (frameNumbered && !paused) {
            SetNotice("");
            frameNumbered = false;
        }
        if (paused && !steps && !stopAfter) {
            // Stopped: the last picture (and the readout) shown again
            if (!renderer) {
                showGame(gpu.HasRenderFor(naomi->Video()));
            }
            arcade.Menu(); // (stopped: not the game's time either)
            SDL_Delay(16);
            continue;
        }
        if (steps) {
            steps--;
        }
        if (stateLoaded || rewindBoard != naomi.get()) {
            matchReplays.Jumped(); // (the match kept up to here)
            afterJump.Jumped();
            stateLoaded = false;
            rewindBoard = naomi.get();
            dropRewind();
            point.clear(); // (a state loaded, or another board: the point is not of this game any more)
            attempt.clear();
            replaying = false;
        }
        for (const auto &[at, which] : pointAt) {
            if (at == frameCount) {
                pointWanted = which;
            }
        }
        const bool pointOn = pointFeature < features.size() && features[pointFeature] != 0;
        if (!pointOn && !point.empty()) {
            point.clear();
            point.shrink_to_fit();
            attempt.clear();
            replay.clear();
            replaying = false;
        }
        if (pointWanted >= 0) {
            const int which = pointWanted;
            pointWanted = -1;
            if (!pointOn || net || booting || attract || session::Driving() || session::Viewer() || renderer || matchReplays.Playing()) {
                // (not here: the feature off, online, or the game not yet the player's)
            } else if (which == 0) {
                rollback::Keep(*naomi, point);
                attempt.clear();
                replay.clear();
                replaying = false;
                SetNotice("PRACTICE POINT SET");
            } else if (point.empty()) {
                SetNotice("NO PRACTICE POINT SET YET");
            } else {
                // Back to it, keeping the attempt just made for Replay; or Replay: the last attempt from it again (or the
                // one being replayed, from its start)
                if (!replaying && !attempt.empty()) {
                    replay.swap(attempt);
                }
                attempt.clear();
                matchReplays.Jumped();
                afterJump.Jumped();
                rollback::PutBack(*naomi, point);
                dropRewind();
                replayAt = 0;
                replaying = which == 2 && !replay.empty();
                if (audio) {
                    SDL_ClearAudioStream(audio);
                }
                SetNotice(which == 2 ? (replaying ? "REPLAY" : "NO ATTEMPT TO REPLAY YET") : "BACK TO THE PRACTICE POINT");
                next = std::chrono::steady_clock::now();
            }
        }
        if (!features[rewindFeature] && ring) {
            ring.reset(); // (its memory given back)
        }
        if (features[rewindFeature] && !net && !booting && !attract && !session::Driving() && !session::Viewer() && !renderer && !matchReplays.Playing() && rewindHeld()) {
            rewindFrom = rewindTicks == 0 ? naomi->frame : rewindFrom;
            matchReplays.Rewound();
            afterJump.Jumped();
            countdownEnds = 0; // (held again: it rewinds further, and lets go to a new countdown; the HUD is set below)
            if (ring && ring->Newest() && rewindTicks++ % 2 == 0) {
                if (rewindTicks > 1 && ring->Back()) {
                    rewoundStates++;
                }
                const rollback::State *back = ring->Newest();
                if (rollback::PutBack(*naomi, *back)) {
                    for (int i = 0; i < kRewindRun; i++) {
                        naomi->RunFrame();
                        naomi->aica.audio.clear();
                    }
                    char words[48];
                    snprintf(words, sizeof words, "REWIND  -%.1f S", static_cast<double>(rewoundStates * kRewindEvery) / 60);
                    SetProgramHud({{0.5f, 0.06f, 0, words, 255, 255, 255, true}});
                    showGame(gpu.HasRenderFor(naomi->Video()));
                    rollback::PutBack(*naomi, *back);
                }
            }
            if (audio) {
                SDL_ClearAudioStream(audio);
            }
            SDL_Delay(8);
            next = std::chrono::steady_clock::now();
            arcade.Menu(); // (its time is not the game's)
            rewindTicks += rewindTicks == 0 ? 1 : 0;
            continue;
        }
        if (rewindTicks) {
            const bool counting = rewindCountdownFeature < features.size() && features[rewindCountdownFeature] > 0 &&
                                  features[rewindCountdownFeature] < static_cast<int>(std::size(kRewindCountdownSeconds)) && features[rewindFeature] &&
                                  !net && !booting && !attract && !session::Driving() && !session::Viewer() && !renderer && !matchReplays.Playing();
            fprintf(stderr, "rewind: %.1f s back, board frame %llu to %llu\n", static_cast<double>(rewoundStates * kRewindEvery) / 60,
                   static_cast<unsigned long long>(rewindFrom), static_cast<unsigned long long>(naomi->frame)); // (tools/check_menu_pad.py)
            fflush(stdout);
            rewindTicks = rewoundStates = 0;
            rewindKept = 0;
            rewindFor = 0;
            if (counting) {
                countdownEnds = SDL_GetTicksNS() + static_cast<uint64_t>(kRewindCountdownSeconds[features[rewindCountdownFeature]]) * 1000000000ull;
                // (what is held meanwhile is the game's from its first frame: not held back as after the menu)
            } else {
                menuWasOpen = true; // (what is held as it lets go is not a press)
            }
        }
        if (countdownEnds) {
            const uint64_t now = SDL_GetTicksNS();
            if (net || booting || attract || session::Driving() || session::Viewer() || renderer || matchReplays.Playing() || !features[rewindFeature]) {
                endCountdown();
            } else if (now < countdownEnds) {
                // The rewound moment stands, its picture made again as the rewinding does (the GPU has none of this moment's
                // until the frames before it run), the board put back to the state itself, and the seconds left over it
                const rollback::State *back = ring ? ring->Newest() : nullptr;
                if (back && rollback::PutBack(*naomi, *back)) {
                    for (int i = 0; i < kRewindRun; i++) {
                        naomi->RunFrame();
                        naomi->aica.audio.clear();
                    }
                }
                const uint64_t left = (countdownEnds - now + 999999999ull) / 1000000000ull;
                SetProgramHud({{0.5f, 0.45f, 0, "RESUMING IN " + std::to_string(left), 255, 255, 255}});
                showGame(gpu.HasRenderFor(naomi->Video()));
                if (back) {
                    rollback::PutBack(*naomi, *back);
                }
                if (audio) {
                    SDL_ClearAudioStream(audio);
                }
                arcade.Menu(); // (its time is not the game's)
                SDL_Delay(16);
                continue;
            } else {
                endCountdown();
                if (audio) {
                    SDL_ClearAudioStream(audio);
                }
                next = std::chrono::steady_clock::now(); // (the game goes on from now, not racing to catch up)
            }
        }
        programHud();
        const uint64_t workFrom = SDL_GetTicksNS(), displayFrom = port::waits::shownNs;
        port::waits::frameBegunNs = workFrom;
        perf.Begin();
        capture.Working(true);
        // (checks: a slow computer made of this one, FRAME:MS, so long more of work in every frame from that one on)
        static const char *const slowBy = getenv("NAOMICOMP_TEST_SLOW");
        static const uint64_t slowFrom = slowBy ? strtoull(slowBy, nullptr, 10) : 0;
        static const double slowMs = slowBy && strchr(slowBy, ':') ? atof(strchr(slowBy, ':') + 1) : 0;
        while (slowMs > 0 && frameCount >= slowFrom && !paused && msSince(workFrom) < slowMs) {
        }
        double boardMs = 0;
        int aheadFrames = 0;
        int boardRan = 1; // (the frames boardMs is the time of one of)
        bool aheadTook = false; // (the game's own frame was one kept)
        const bool redone = early.again; // (Early frame: the last frame run again, shown in its place; not the board's next)
        if (redone) {
            early.again = false;
            aheadFrames = lagAhead = aheadNow();
            const bool ran = earlyRedo(nullptr);
            if (ran) {
                early.heldRead = EarlyAmendedAll(early.heldBefore, early.heldRead, controlsHeld());
                logFrame();
            }
            if (!ran || early.settles) {
                earlySettle(); // (nothing to run again for after all; or the board has read the controls by now)
            }
        } else if (matchReplays.Playing()) {
            // A match replay (port/match_replay.h): the players' controls work the viewer, or play a side taken over
            const bool *keys = naomi->mapleKeyboards ? nullptr : keysNow();
            uint32_t own[2] = {socdClean(0, port::BoundBits(table, bindings, 0, keys, pads[0])), socdClean(1, port::BoundBits(table, bindings, 1, keys, pads[1]))};
            for (int k = 0; k < 2; k++) {
                if (menuWasOpen) {
                    replayControls.Begin();
                }
                replayHeldFromMenu[k] = menuWasOpen ? own[k] : replayHeldFromMenu[k] & own[k]; // (what closed the menu)
                own[k] &= ~replayHeldFromMenu[k];
            }
            menuWasOpen = false;
            followScale();
            const bool wideNow = wideWanted() != 0;
            if (wideNow != gpu.wideOutput) {
                gpu.wideOutput = wideNow;
                int ww = 0, wh = 0;
                if (!isFullScreen(window) && SDL_GetWindowSize(window, &ww, &wh) && wh > 0) {
                    SDL_SetWindowSize(window, windowAcross(wh, gpu.wideOutput), wh);
                }
            }
            if (!matchReplays.Watching()) { // (a side taken over: all of the player's controls)
                JvsInputs live;
                live.player[0] = static_cast<uint16_t>(own[0]);
                live.player[1] = static_cast<uint16_t>(own[1]);
                padsAndGuns(live);
                own[0] |= live.player[0]; // (the mouse's trigger and reload)
                keyboardOf(live);
                matchReplays.ownExtra = port::MatchReplays::ExtraOf(live);
            }
            port::ReplayControls::Bound bound[2];
            for (int k = 0; k < 2; k++) {
                bound[k] = {(own[k] & 0x2000) != 0, (own[k] & 0x1000) != 0, (own[k] & 0x0800) != 0, (own[k] & 0x0400) != 0, (own[k] & 0x8000) != 0,
                            (own[k] & port::kCoinBit) != 0};
            }
            uint32_t held = replayControls.Held(matchReplays.viewer, pads, bound);
            for (const ViewerAct &act : viewerActs) {
                held |= frameCount >= act.from && frameCount < act.from + act.count ? act.act : 0u;
            }
            matchReplays.viewer.names = replayControls.Names(pads[0]);
            const uint32_t replayAtFrame = matchReplays.viewer.At();
            replayBoardMs = 0;
            matchReplays.Tick(held, own);
            boardMs = replayBoardMs;
            if (matchReplays.viewer.At() != replayAtFrame + 1) {
                afterJump.Jumped(); // (jumped, rewound, fast, slow or stopped: not a frame at the board's speed)
            }
        } else if (net) {
            // Online: the frame as the match has it (both players' controls; a rollback first when a guess was wrong)
            if (!net->ended.empty()) {
                port::LogLine(stderr, "online: %s\n", net->ended.c_str());
                showEnded(net->ended);
                running = false;
                continue;
            }
            // (this side's player: player 1's keys and gamepad, and player 2's gamepad. Looked at while the match waits for the
            // other player too, so that a tap made meanwhile is not lost: online_taps.h)
            const bool keepTaps = !net->Watching() && !menu.IsOpen() && !naomi->lightGuns; // (always: online_taps.h)
            const auto onlineHeld = [&]() {
                const bool *keys = naomi->mapleKeyboards ? nullptr : keysNow();
                uint32_t held = socdClean(0, port::BoundBits(table, bindings, 0, keys, pads[0]) | port::BoundBits(table, bindings, 1, keys, pads[1]) |
                                                 probe.Held(SDL_GetTicksNS()));
                if (tapInWait && netStalledSince && naomi->frame > tapHad + 3 && SDL_GetTicks() - netStalledSince >= 5 && SDL_GetTicks() - netStalledSince < 20) {
                    held |= tapInWait; // (checks)
                    tapState = 1;
                } else if (tapState == 1) {
                    // (let go: still waiting, the whole tap was inside the wait)
                    tapState = 0;
                    if (netStalledSince && !net->Ready(naomi->frame)) {
                        fprintf(stderr, "taps: a whole tap in the wait at frame %llu\n", static_cast<unsigned long long>(naomi->frame));
                    }
                }
                if (!keepTaps) {
                    onlineTaps.Clear();
                    return held;
                }
                return (held & ~0xFFFCu) | onlineTaps.Look(static_cast<uint16_t>(held & 0xFFFCu), SDL_GetTicks());
            };
            if (!net->Ready(naomi->frame)) {
                if (net->SetClosingIn() && !renderer) {
                    // (a set won, the game standing still on it: the last picture shown again, for the countdown)
                    showGame(gpu.HasRenderFor(naomi->Video()));
                    SDL_Delay(16);
                    continue;
                }
                // (waiting for the other player's controls, or for their side to catch up; for more than a second, as
                // while their game is made ready or their menu is open: said, not a picture standing still)
                const uint64_t nowMs = SDL_GetTicks();
                onlineHeld();
                if (!netStalledSince) {
                    netStalledSince = nowMs;
                } else if (nowMs - netStalledSince > 1000) {
                    showWaiting({"Waiting for the other player...", port::Capital(menuName()) + ": menu"}); // (its buttons are the match's here)
                    SDL_Delay(16);
                    continue;
                }
                SDL_Delay(1);
                continue;
            }
            if (tapInWait && netStalledSince && SDL_GetTicks() - netStalledSince >= 20) {
                fprintf(stderr, "taps: the wait at frame %llu was %llu ms\n", static_cast<unsigned long long>(naomi->frame),
                        static_cast<unsigned long long>(SDL_GetTicks() - netStalledSince));
            }
            netStalledSince = 0;
            const uint32_t mine = onlineHeld(); // (a coin as it is pressed)
            if (tapInWait && (mine & tapInWait) == tapInWait) {
                tapHad = naomi->frame; // (no tap again until it has been let go a few frames)
                fprintf(stderr, "taps: frame %llu has it\n", static_cast<unsigned long long>(naomi->frame));
            }
            const bool coin = netChordCoin.Step((mine & port::kCoinBit) != 0, selectHeld(), chordSince || menuChord.held);
            chordSince = false;
            uint16_t controls = static_cast<uint16_t>((mine & 0xFFFCu) | (coin ? 1u : 0u) | (netResetAsked ? port::kResetBit : 0u));
            netResetAsked = false;
            for (const Press &p : presses) {
                // (checks: --press for this side's player, and --coin-at)
                if (p.player == net->Local() && frameCount >= p.from && frameCount < p.from + p.count) {
                    controls = static_cast<uint16_t>(controls | (p.bits & 0xFFFCu));
                }
            }
            if (coinAt && frameCount == coinAt) {
                controls |= 1;
            }
            followScale();
            const bool wideNow = wideWanted() != 0;
            if (wideNow != gpu.wideOutput) {
                gpu.wideOutput = wideNow;
                int ww = 0, wh = 0;
                if (!isFullScreen(window) && SDL_GetWindowSize(window, &ww, &wh) && wh > 0) {
                    SDL_SetWindowSize(window, windowAcross(wh, gpu.wideOutput), wh);
                }
            }
            if (naomi->lightGuns) {
                // (this side's gun, as a move toward where it points; the trigger pulled off the screen a reload, at the
                // world past the board's picture no shot)
                if (menu.IsOpen()) {
                    lightGuns.Release();
                }
                gunFrame(0, pads[0] ? pads[0] : pads[1], menu.IsOpen() ? 0 : controls);
                if (!menu.IsOpen()) {
                    controls = static_cast<uint16_t>(controls | lightGuns.MouseBits());
                }
                const int x = lightGuns.X(0), y = lightGuns.Y(0);
                GunsByGyro()[net->Local()] = lightGuns.ByGyro(0);
                GunsByGyro()[1 - net->Local()] = true; // (not known: taken for one, or a pad in their hands kept theirs up here)
                if (x == JvsInputs::kAimNoShot) { // (the move below: none across)
                    controls = static_cast<uint16_t>(controls & ~(port::LightGuns::kTrigger | port::LightGuns::kReload));
                } else if ((x < 0 || x >= 640 || y < 0 || y >= 480) && (controls & port::LightGuns::kTrigger)) {
                    controls = static_cast<uint16_t>((controls & ~port::LightGuns::kTrigger) | port::LightGuns::kReload);
                }
                const bool noShot = x == JvsInputs::kAimNoShot;
                const uint16_t move = gun_aim::Move(netAim[0], netAim[1], noShot ? netAim[0] : std::clamp(x, 0, 639), std::clamp(y, 0, 479));
                gun_aim::Apply(move, netAim[0], netAim[1]);
                controls = static_cast<uint16_t>((controls & ~gun_aim::kBits) | move);
            }
            bool asking = false; // (this frame's controls say something else: again.h. Early frame leaves them as they are)
            if (netGame.asks) {
                controls = Again::Plain(controls);
                if (!netFrames.empty() && !(controls & port::kResetBit)) {
                    controls = netFrames.front();
                    netFrames.pop_front();
                    asking = true;
                }
            }
            uint16_t players[2] = {controls, 0};
            // (nor while a tap waits its turn: Early frame would put what is held now in its place)
            early.started = early.started && !onlineTaps.Late();
            const bool keepEarly = !asking && earlyBegin(players);
            if (keepTaps && !asking) {
                onlineTaps.Taken(); // (a frame that carries a request has no controls: the tap waits for the next)
            }
            probe.Started(players[0], SDL_GetTicksNS());
            gpu.run = ++runNumber; // (One frame less: how long ago the newest picture was drawn)
            const uint64_t boardFrom = SDL_GetTicksNS();
            aheadFrames = aheadNow();
            {
                const auto part = perf.In(port::PerfLog::kBoard);
                net->Frame(netGame, players[0], keepEarly);
            }
            boardMs = msSince(boardFrom); // (with a rollback's frames: what Auto must leave room for)
            early.pending = keepEarly;
            frameCount++;
            if (frameCount % 60 == 0) {
                // (the window's title: the two players, the ping and the delay)
                const std::string one = net->Name(0).empty() ? "Player 1" : net->Name(0), two = net->Name(1).empty() ? "Player 2" : net->Name(1);
                const std::string line = title + " - online: " + one + " vs " + two + ", ping " + std::to_string(net->Ping()) + " ms, delay " +
                                         std::to_string(net->Delay()) + (net->Relayed() ? ", relay" : "");
                SDL_SetWindowTitle(window, line.c_str());
            }
        } else {
            for (uint64_t at : controlTwoAt) {
                if (at == frameCount) {
                    controllingTwo = !controllingTwo;
                }
            }
            const bool *keys = keysNow();
            const bool *jvsKeys = naomi->mapleKeyboards ? nullptr : keys;
            JvsInputs &in = naomi->mie.inputs;
            const uint32_t p1 = socdClean(0, port::BoundBits(table, bindings, 0, jvsKeys, pads[0]) | probe.Held(SDL_GetTicksNS()));
            const uint32_t p2 = socdClean(1, port::BoundBits(table, bindings, 1, jvsKeys, pads[1]));
            in.player[0] = static_cast<uint16_t>(p1);
            in.player[1] = static_cast<uint16_t>(p2);
            padsAndGuns(in);
            if (menuWasOpen) {
                heldFromMenu[0] = in.player[0];
                heldFromMenu[1] = in.player[1];
                menuWasOpen = menu.IsOpen();
                if (!menuWasOpen && naomi->mapleKeyboards) {
                    mapleKeys.Clear();
                }
            }
            for (int k = 0; k < 2; k++) {
                heldFromMenu[k] &= in.player[k]; // (let go: the game has it again)
                in.player[k] = static_cast<uint16_t>(in.player[k] & ~heldFromMenu[k]);
            }
            in.system = (keys[SDL_SCANCODE_F2] || testHeld) ? 0x80 : 0;
            in.testSwitch = keys[SDL_SCANCODE_F2] || testHeld;
            if (testHeld) {
                testHeld--;
            }
            in.serviceSwitch = (keys[SDL_SCANCODE_9] && !naomi->mapleKeyboards) || keys[SDL_SCANCODE_F3];
            keyboardOf(in);
            const bool coinPressed = chordCoin.Step(((p1 | p2) & port::kCoinBit) != 0, selectHeld(), chordSince || menuChord.held);
            chordSince = false;
            if (coinPressed && !attract) {
                in.coins[0]++;
                replayCoin = true;
            }

            for (const Press &p : presses) {
                if (frameCount >= p.from && frameCount < p.from + p.count) {
                    in.player[p.player] |= p.bits;
                }
            }
            if (const auto it = inputPlay.find(frameCount + 1); it != inputPlay.end()) {
                in.player[0] = it->second[0]; // (--input-play: the frame's controls as a run logged them)
                in.player[1] = it->second[1];
                for (int a = 0; a < 4; a++) {
                    in.padAxes[a] = static_cast<int16_t>(it->second[2 + a]);
                }
            }
            if (attract) {
                // Attract mode: nothing the player presses reaches the show; Start or a coin ends it
                if (((in.player[0] | in.player[1]) & 0x8000) || coinPressed) {
                    attractEnds = true;
                }
                in.player[0] = in.player[1] = 0;
                std::memset(in.padAxes, 0, sizeof in.padAxes);
            }
            for (uint64_t at : attractAt) {
                if (at == frameCount) {
                    attractWanted = true;
                }
            }
            if (controllingTwo) {
                // (player 1's controls on player 2; player 2's own still work too)
                in.player[1] = static_cast<uint16_t>(in.player[1] | in.player[0]);
                in.player[0] = 0;
                std::memset(in.padAxes, 0, sizeof in.padAxes);
            }
            // The practice point's replay: the attempt's controls, frame by frame, until it ends (then the player's again);
            // and each frame's controls kept for the next replay
            if (replaying) {
                if (replayAt < replay.size()) {
                    in.player[0] = replay[replayAt][0];
                    in.player[1] = replay[replayAt][1];
                    for (int a = 0; a < 4; a++) {
                        in.padAxes[a] = static_cast<int16_t>(replay[replayAt][2 + a]);
                    }
                    replayAt++;
                    if (replayAt % 60 == 1) {
                        SetNotice("REPLAY");
                    }
                }
                if (replayAt >= replay.size()) {
                    replaying = false;
                    SetNotice("YOURS FROM HERE");
                }
            }
            if (!point.empty() && attempt.size() < size_t{60} * 60 * 30) {
                attempt.push_back({in.player[0], in.player[1], static_cast<uint16_t>(in.padAxes[0]), static_cast<uint16_t>(in.padAxes[1]),
                                   static_cast<uint16_t>(in.padAxes[2]), static_cast<uint16_t>(in.padAxes[3])});
            }
            if (coinAt && frameCount == coinAt) {
                in.coins[0]++;
                replayCoin = true;
            }
            for (const Poke &p : pokes) {
                if (frameCount >= p.from) {
                    *naomi->RamWrite(p.address, 1) = p.value;
                }
            }
            for (const FeatureChange &c : featureChanges) {
                if (c.frame == frameCount) {
                    for (size_t i = 0; i < AllFeatures().size(); i++) {
                        if (AllFeatures()[i].name == c.name) {
                            features[i] = c.value;
                        }
                    }
                }
            }
            followScale();
            {
                // Widescreen (video/wide.h): the game's world shown 16:9; the window takes that shape when it is switched
                const int wide = wideWanted();
                naomi->nativeVideo.SetWide({wide != 0, wide == 1});
                if ((wide != 0) != gpu.wideOutput) {
                    gpu.wideOutput = wide != 0;
                    int ww = 0, wh = 0;
                    if (!isFullScreen(window) && SDL_GetWindowSize(window, &ww, &wh) && wh > 0) {
                        SDL_SetWindowSize(window, windowAcross(wh, gpu.wideOutput), wh);
                    }
                }
            }
            // A training session: on the way, its coins and Starts; at the choices, player 1 choosing for both; in it,
            // the features it always has on
            // (a match kept: what the player plays, the coin as 0x0001; not run-ahead's frames, which are put back)
            matchReplays.Before({static_cast<uint16_t>(in.player[0] | (replayCoin ? 1 : 0)), in.player[1]},
                                !session::On() && !attract && !booting && !renderer && !in.testSwitch && !in.serviceSwitch);
            replayCoin = false;
            const bool wasDriving = session::Driving();
            const size_t stageAt = FeatureIndex(session::kStage);
            session::BeforeFrame(*naomi, in, stageAt < features.size() ? features[stageAt] : 0);
            if (wasDriving && !session::Driving()) {
                port::LogLine(stderr, "training: at the choices, frame %llu\n", static_cast<unsigned long long>(frameCount));
            }
            const std::vector<int> *values = &features;
            std::vector<int> sessionValues;
            if (session::On()) {
                sessionValues = features;
                session::Values(sessionValues, featureNames);
                values = &sessionValues;
            }
            // Run on unseen (Game::runOn, as Straight to the boss): frames with nothing pressed, not drawn, for as long
            // as a tick allows, the loading screen between; once there, the practice point set
            const bool runningOn = ThisGame().runOn && !attract && !session::On() && !renderer && ThisGame().runOn(*naomi);
            if (runningOn) {
                in.player[0] = in.player[1] = 0;
                const uint64_t runFrom = SDL_GetTicksNS();
                while (SDL_GetTicksNS() - runFrom < 40'000'000ull && ThisGame().runOn(*naomi)) {
                    SetFrame(*naomi, *values);
                    gpu.run = ++runNumber;
                    gpu.skipDrawing = true;
                    naomi->RunFrame();
                    gpu.skipDrawing = false;
                    if (ThisGame().afterFrame) {
                        ThisGame().afterFrame(*naomi, *values);
                    }
                    session::AfterFrame(*naomi);
                    frameCount++;
                    naomi->aica.audio.clear();
                }
                if (ThisGame().runOn(*naomi)) {
                    // (still on the way: the loading screen in the game's place)
                    if (stopAfter && frameCount >= stopAfter) {
                        running = false;
                    }
                    loading(false);
                    next = std::chrono::steady_clock::now();
                    continue;
                }
                SetNotice("AT THE BOSS");
                pointWanted = 0; // (the practice point set there, as the next frame begins)
            }
            if (attract) {
                // (the show as a cabinet's: free play and every training aid off, the game's credits emptied)
                attractValues = *values;
                for (size_t i = 0; i < attractValues.size() && i < AllFeatures().size(); i++) {
                    const recomp::FeatureInfo &f = AllFeatures()[i];
                    if (f.category == session::kPage || f.category == session::kDummyPage || f.category == session::kBoxPage || f.name == "free_play") {
                        attractValues[i] = 0;
                    }
                }
                values = &attractValues;
                if (ThisGame().attractFrame) {
                    ThisGame().attractFrame(*naomi);
                }
            }
            const bool keepEarly = earlyBegin(in.player); // (Early frame: the game before it kept, to run it again)
            if (keepEarly) {
                rollback::Keep(*naomi, early.state);
            }
            SetFrame(*naomi, *values);
            const uint64_t boardFrom = SDL_GetTicksNS();
            aheadFrames = aheadNow();
            lagAhead = aheadFrames;
            lagAuto = aheadChoice == kRunAheadAuto;
            lagChosen = aheadMayRun && !lagAuto ? AheadMost(aheadChoice, hideable()) : 0;
            probe.Started(in.player[0], boardFrom);
            drawnAhead.again = drawnAhead.until && naomi->cpu.cycles == drawnAhead.from;
            aheadKeeps = aheadFrames > 0 && port::AheadKept::Wanted() && !net && !naomi->readPicture && !capture.Wanted();
            if (!aheadKeeps || aheadKeptWith != *values) {
                aheadKept.Forget();
                aheadKeptWith = *values;
            }
            {
                const auto part = perf.In(port::PerfLog::kBoard);
                aheadTook = aheadKeeps && aheadKept.Take(*naomi);
                if (!aheadTook) {
                    startRun(aheadFrames + (drawAhead() ? 1 : 0));
                    naomi->RunFrame();
                }
            }
            gpu.skipDrawing = drawnAhead.again = false;
            boardMs = msSince(boardFrom);
            if (ThisGame().afterFrame) {
                ThisGame().afterFrame(*naomi, *values);
            }
            session::AfterFrame(*naomi);
            matchReplays.After();
            frameCount++;
            {
                const auto part = perf.In(port::PerfLog::kReadout);
                lagMeasure();
            }
            if (features[rewindFeature] && !booting && !session::Driving() && !session::Viewer() && !renderer && rewindKept++ % kRewindEvery == 0) {
                if (!ring) {
                    ring = std::make_unique<port::StateRing>(kRewindMost, kRewindMostBytes);
                }
                // (with Run-ahead or Draw at once the frame is kept for them too, below: from that, while the picture is being made)
                rewindDue = aheadKeeps || drawAhead();
                if (!rewindDue) {
                    keepRewind(nullptr);
                }
            }
            if (frameCount % 300 == 0) {
                saveKept();
            }
            early.pending = keepEarly;
            if (earlyTest && early.pending) {
                earlyRedo(early.whole);
                early.pending = false;
            }
            logFrame();
        }
        if (const auto it = shots.find(frameCount); it != shots.end()) {
            writeShot(it->second);
        }
        for (Watch &w : watches) {
            const uint8_t *at = &naomi->ram[w.address & (SH4::kRamSize - 1)];
            if (w.last.size() != w.length || std::memcmp(w.last.data(), at, w.length) != 0) {
                w.last.assign(at, at + w.length);
                printf("%llu %08X:", static_cast<unsigned long long>(frameCount), w.address);
                for (uint8_t b : w.last) {
                    printf(" %02X", b);
                }
                printf("\n");
            }
        }
        if (const auto it = stateOut.find(frameCount); it != stateOut.end()) {
            saveStateTo(it->second);
        }
        if (const auto it = dumps.find(frameCount); it != dumps.end()) {
            if (FILE *out = fopen(it->second.c_str(), "wb")) {
                fwrite(naomi->ram.data(), 1, naomi->ram.size(), out);
                fclose(out);
            }
        }
        for (const MenuTest &test : menuTests) {
            if (test.frame != frameCount) {
                continue;
            }
            {
                // (each test from the first page: a new menu, the speed and the slot kept)
                const int keptSpeed = menu.Speed(), keptSlot = menu.Slot();
                menu = recomp::Menu();
                configureMenu();
                menu.SetSpeed(keptSpeed);
                menu.SetSlot(keptSlot);
            }
            openMenu();
            // (the picture is the menu as the last key found it: a choice that closes the menu, such as Training mode's
            // Start, is shown with its row chosen)
            for (char k : test.keys) {
                SDL_Event f3{};
                f3.type = SDL_EVENT_KEY_DOWN;
                f3.key.scancode = SDL_SCANCODE_F3;
                if (k == 'k') { // (F3 given to the option asking for a hotkey, kept as the menu keeps it)
                    bool changed = false;
                    recomp::sdl::HotkeyListen(f3, menu, hotkeys, hotkeyIds, [](recomp::Hotkey) { return std::string(); }, changed);
                    if (changed && !settingsPath.empty()) {
                        recomp::Ini ini(settingsPath);
                        ini.load();
                        ini.set("menu", "hotkeys", hotkeys.Save());
                        ini.save();
                    }
                    continue;
                }
                if (k == 'c') { // (the menu closed, F3 pressed in the game: what it did, on stderr)
                    menu.Close();
                    port::LogLine(stderr, "hotkey: %s\n", recomp::sdl::HotkeyPress(f3, menu, hotkeys, hotkeyIds).c_str());
                    break;
                }
                const unsigned b = k == 'u' ? recomp::kMenuUp : k == 'd' ? recomp::kMenuDown : k == 'l' ? recomp::kMenuLeft
                                 : k == 'r' ? recomp::kMenuRight : k == 'a' ? recomp::kMenuConfirm
                                 : k == 'q' ? recomp::kMenuTabPrev : k == 'e' ? recomp::kMenuTabNext
                                 : k == 'x' ? recomp::kMenuDefault : k == 'h' ? recomp::kMenuHotkey : recomp::kMenuBack;
                drawMenu();
                handleChosen(menu.Buttons(b));
                if (!menu.IsOpen()) {
                    break;
                }
            }
            if (menu.IsOpen()) {
                if (buttonSetupAsked) {
                    startButtonSetup(); // (Set up buttons chosen: its panel is the picture)
                }
                drawMenu();
            }
            buttonSetupAsked = bindListening = false;
            buttonSetup = recomp::sdl::ButtonSetup();
            if (test.shot.compare(0, 7, "window:") == 0) {
                // (the window as it shows the menu, not only the menu's own picture)
                shadeShot = test.shot.substr(7);
                if (shading) {
                    shading->keepLast = true;
                }
                showPicture(shown, frozenWidth, frozenHeight);
                std::vector<uint32_t> pixels;
                int pw = 0, ph = 0;
                if (shading && shading->ReadBack(pixels, pw, ph)) {
                    WritePng(shadeShot.c_str(), pixels.data(), static_cast<uint32_t>(pw), static_cast<uint32_t>(ph));
                }
                shadeShot.clear();
            } else {
                WritePng(test.shot.c_str(), shown.data(), static_cast<uint32_t>(frozenWidth), static_cast<uint32_t>(frozenHeight));
            }
            menu.Close();
        }
        port::TestCrashAt(frameCount); // (only with SPELUNKOMP_TEST_CRASH_AT_FRAME set: frontend/crash_log.h)
        if (stopAfter && frameCount >= stopAfter) {
            running = false;
        }
        // (a viewer comes in the middle of a match: there is no title to wait for)
        // (not while a replay plays: the options are then the replay's)
        if (booting && !matchReplays.Playing() && ((net && net->Watching()) || frameCount - bootFrom >= kStartMost || (wholeStartAt < features.size() && !features[wholeStartAt]))) {
            booting = false;
        }
        if (booting && !matchReplays.Playing() && frameCount % 8 == 0) { // (not a watched replay's picture: the game's own)
            std::vector<uint32_t> pixels;
            uint32_t w = 0, h = 0;
            if (renderer || !gpu.HasRenderFor(naomi->Video()) || !gpu.Capture(naomi->Video(), pixels, w, h)) {
                int fw = 0, fh = 0;
                naomi->ReadFrameBuffer(pixels, fw, fh);
            }
            booting = !IsPicture(pixels);
        }
        if (static FILE *const sounds = getenv("NAOMICOMP_SOUND_LOG") ? fopen(getenv("NAOMICOMP_SOUND_LOG"), "w") : nullptr; sounds && !redone) {
            // (checks: a line for each of the game's frames, its samples' count and hash, as the board made them)
            uint64_t hash = 0xCBF29CE484222325ull;
            for (const auto sample : naomi->aica.audio) {
                hash = (hash ^ static_cast<uint64_t>(std::hash<std::decay_t<decltype(sample)>>{}(sample))) * 0x100000001B3ull;
            }
            fprintf(sounds, "%llu %zu %016llx\n", static_cast<unsigned long long>(frameCount), naomi->aica.audio.size(), static_cast<unsigned long long>(hash));
        }
        // (a replay's jump: the last picture stays up, and the loading screen only once it has been a while)
        if (const int jumping = matchReplays.viewer.Jumping()) {
            naomi->aica.audio.clear();
            if (jumping == 2) {
                loading(false);
            }
            next = std::chrono::steady_clock::now();
            continue;
        }
        if (booting && matchReplays.Playing()) {
            bootFrom = frameCount; // (a replay watched as the game starts: the boot waits, and is run unseen after it)
        }
        if ((booting && !matchReplays.Playing()) || session::Driving()) {
            // (not shown, not heard, not waited for: the loading screen in the game's place)
            naomi->aica.audio.clear();
            naomi->readPicture = false;
            next = std::chrono::steady_clock::now();
            const auto it = windowShots.find(frameCount);
            if (it != windowShots.end()) {
                shadeShot = it->second;
            }
            loading(it != windowShots.end());
            continue;
        }
        if (audio && !menuMuted && speed == recomp::layout::kFull) {
            sound.resize(naomi->aica.audio.size());
            for (size_t i = 0; i < sound.size(); i++) {
                const int ch = static_cast<int>(i & 1);
                const float x = naomi->aica.audio[i];
                const float y = x - dcIn[ch] + 0.995f * dcOut[ch];
                dcIn[ch] = x;
                dcOut[ch] = y;
                sound[i] = static_cast<int16_t>(std::clamp(y, -32768.0f, 32767.0f));
            }
            soundFilter.Apply(sound.data(), sound.size() / 2, features[filterAt], 44100);
            if (features[monoAt]) {
                port::MixToMono(sound.data(), sound.size() / 2);
            }
            // (kept short: more than a few frames queued would put the sound behind the picture)
            if (SDL_GetAudioStreamQueued(audio) < 44100 * 4 / 10) {
                SDL_PutAudioStreamData(audio, sound.data(), static_cast<int>(sound.size() * 2));
            }
        }
        capture.Sound(naomi->aica.audio, features[filterAt]);
        naomi->aica.audio.clear();
        // The custom soundtrack: the feature followed (the folder opened again, its songs.txt written, when it changes),
        // the music's voices left unheard while a file plays, and the file's samples for the game's time
        soundtrack.percent = soundtrackVolumeAt < features.size() ? 100 - 10 * std::clamp(features[soundtrackVolumeAt], 0, 10) : 100;
        if (const int value = soundtrackAt < features.size() ? features[soundtrackAt] : 0; value != soundtrackValue) {
            soundtrackValue = value;
            soundtrackOn = false;
            TheSoundtrack().Replace({});
            TheSoundtrack().state.song = -1; // (the board's music again, at once; a file from the next song asked for)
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
                                             port::SongList(TheSoundtrack());
                    std::ifstream had(std::filesystem::path(folder) / "songs.txt");
                    const std::string have((std::istreambuf_iterator<char>(had)), std::istreambuf_iterator<char>());
                    if (have != list) {
                        std::ofstream(std::filesystem::path(folder) / "songs.txt") << list;
                    }
                }
                const int found = soundtrack.Open(folder, TheSoundtrack(), value == 2);
                soundtrackOn = found > 0;
                port::LogLine(stderr, "soundtrack: %d %s in %s\n", found, soundtrack.IsPlaylist() ? "files (a playlist)" : "songs", folder.c_str());
            }
        }
        // (the effects processor's outputs too: its reverb is the music's as well as the effects', and the effects are
        // still most of what they were without it: Ikaruga's play 9363 against 9504 measured; the processor runs on, its
        // memory as it would be)
        const bool fileNow = soundtrackOn && TheSoundtrack().Playing();
        naomi->aica.Core().silenced = fileNow ? ThisGame().musicVoices : 0;
        naomi->aica.Core().silencedEffects = fileNow ? 0xFFFF : 0;
        if (soundtrackOn && soundtrack.Any() && !redone) {
            Soundtrack::State state = TheSoundtrack().state;
            state.frames = static_cast<uint32_t>(naomi->frame - state.startFrame);
            // (made, unheard, for a video being recorded too)
            const bool heard = audio && !menuMuted && speed == recomp::layout::kFull;
            soundtrack.Make(state, heard || capture.Recording(), musicMade);
            capture.Music(musicMade, soundtrack.Rate());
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
                    const bool mono = features[monoAt] != 0;
                    if (mono) {
                        musicHeard.assign(musicMade.begin(), musicMade.end());
                        port::MixToMono(musicHeard.data(), musicHeard.size() / 2);
                    }
                    const std::vector<float> &out = mono ? musicHeard : musicMade;
                    SDL_PutAudioStreamData(music, out.data(), static_cast<int>(out.size() * sizeof(float)));
                }
            }
        }
        if (const auto it = windowShots.find(frameCount); it != windowShots.end()) {
            shadeShot = it->second;
        }
        // Run-ahead's frames, the picture of the last shown below; then the board put back as it was
        const int ahead = std::min(aheadFrames, aheadNow()); // (as many as were counted on, or none if it was turned off since)
        aheadSay(ahead);
        if (aheadChoice == kRunAheadAuto && keepMs == 0 && !renderer) {
            rollback::Keep(*naomi, aheadState); // (its memory there first: the first copy into it takes far longer)
            const uint64_t from = SDL_GetTicksNS(); // (what it costs, for Auto's first step up)
            rollback::Keep(*naomi, aheadState);
            rollback::PutBack(*naomi, aheadState);
            keepMs = msSince(from);
        }
        const bool atOnce = drawAhead();
        if (const bool less = atOnce || lessNow(); less != gpu.oneFrameLess) {
            gpu.oneFrameLess = less;
            shownSteady = 0; // (run-ahead: which of its pictures is shown changes)
        }
        gpu.newestFor = atOnce ? 3 * static_cast<uint64_t>(ahead + 2) : 3;
        drawnAhead.until = 0;
        if (!ahead) {
            shownSteady = 0;
        }
        if (rewindDue && !ahead && !atOnce) {
            keepRewind(nullptr);
        }
        uint64_t aheadFrom = 0;
        int aheadNew = 0; // (of the frames ahead, those run now)
        double soonerKeptMs = 0, soonerRunMs = 0, aheadRunMs = 0; // (MARE_PART_LOG)
        if (atOnce && !ahead) {
            const auto part = perf.In(port::PerfLog::kSooner);
            const uint64_t keepFrom = SDL_GetTicksNS();
            rollback::Keep(*naomi, aheadState);
            soonerKeptMs = msSince(keepFrom);
        }
        if (ahead) {
            const auto part = perf.In(port::PerfLog::kAhead);
            const uint64_t keepFrom = SDL_GetTicksNS();
            const bool keeps = aheadKeeps;
            const int there = keeps ? aheadKept.Begin(*naomi, ahead) : 0;
            if (!keeps) {
                rollback::Keep(*naomi, aheadState);
            }
            keptMs = msSince(keepFrom);
            aheadFrom = SDL_GetTicksNS();
            aheadRan[std::min(ahead, 3)]++;
            aheadNew = ahead - there;
            for (int i = there; i < ahead; i++) {
                startRun(ahead - 1 - i + (atOnce ? 1 : 0));
                if (net) {
                    // (this side's controls already read and held back by the delay; the other side's as far as they have come)
                    uint16_t next[2];
                    net->ControlsAhead(i + 1, next);
                    for (int k = 0; k < 2; k++) {
                        // (a Rematch asked for, or a training option, is no stick held: again.h)
                        naomi->mie.inputs.player[k] = Again::IsAsk(next[k]) ? uint16_t{0} : static_cast<uint16_t>(next[k] & ~(1u | port::kResetBit));
                    }
                }
                naomi->RunFrame();
                if (keeps) {
                    aheadKept.Ran(*naomi);
                }
                naomi->aica.audio.clear();
            }
            gpu.skipDrawing = false;
            aheadRunMs = msSince(aheadFrom);
        }
        if (atOnce) {
            const auto part = perf.In(port::PerfLog::kSooner);
            gpu.run = ++runNumber;
            const uint64_t from = naomi->cpu.cycles, runFrom = SDL_GetTicksNS();
            drawnAhead.running = true;
            naomi->RunToRender(kDrawAheadMost);
            drawnAhead.running = false;
            soonerRunMs = msSince(runFrom);
            // (with run-ahead the game's own next frame is another; online it may be run again with other controls)
            drawnAhead.from = from;
            drawnAhead.until = ahead || net ? 0 : drawnAhead.until;
        }
        if (ahead) {
            if (const uint64_t shown = gpu.ShownRun(naomi->Video()); shown && shown <= runNumber && runNumber - shown == shownBack) {
                shownSteady++;
            } else {
                shownBack = shown && shown <= runNumber ? runNumber - shown : 0;
                shownSteady = 0;
            }
            // (a frame's own time: of those run)
            const int ran = (aheadTook ? 0 : 1) + aheadNew;
            boardMs = ran ? ((aheadTook ? 0 : boardMs) + msSince(aheadFrom)) / ran : 0;
            boardRan = ran;
        }
        if (rewindDue) { // (the frame's state is there, and the picture on its thread: the wait for it is this much shorter)
            keepRewind(ahead && aheadKeeps ? &aheadKept.Game() : &aheadState);
        }
        const double workMs = msSince(workFrom);
        double pictureMs = 0; // (and the wait for the picture, below)

        // (faster than the board: one frame in `frames` shown, as showing waits for the display)
        const recomp::layout::Speed rate = recomp::layout::SpeedOf(speed);
        // Synced to the screen (recomp-common/arcade_screen.h: full screen at an arcade mode, Keep the board's pace off,
        // not online, and at the board's speed): one frame for each of the screen's refreshes, shown as it refreshes,
        // with the frame delay; else the board's own clock below
        // (the Display page's VSync, off by default: each picture shown at the screen's refresh; on the board's clock with
        // the GPU's picture shown so, the frame delay: BoardStart below. Early frame shows the picture as soon as it is
        // made instead)
        const bool earlyOn = earlyAt < features.size() && features[earlyAt];
        const bool vsyncOn = vsyncAt < features.size() && features[vsyncAt] && !earlyOn;
        const bool paced = !unpaced && arcade.Paced(window, choices, online || speed != recomp::layout::kFull, vsyncOn && !renderer && !shading);
        gpu.SetVsync(!unpaced && (paced || vsyncOn));
        if (shading) {
            shading->SetVsync(!unpaced && (paced || vsyncOn));
        }
        if (renderer && (paced || vsyncOn) != rendererVSync) {
            rendererVSync = paced || vsyncOn;
            SDL_SetRenderVSync(renderer, rendererVSync ? 1 : 0);
        }
        arcade.WorkDone();
        if (rate.frames > 1 && frameCount % static_cast<uint64_t>(rate.frames) != 0) {
            // (not shown)
        } else if (renderer) {
            const std::vector<uint32_t> *picture = &naomi->picture;
            int pictureWidth = naomi->pictureWidth, pictureHeight = naomi->pictureHeight;
            if (features[flickerBlendAt] == 1 && !naomi->picture.empty()) {
                // (Flicker blend: what is drawn every other frame as the mean of the two)
                deflicker.Next(naomi->picture, pictureWidth, pictureHeight, deflicked);
                picture = &deflicked;
            } else {
                deflicker.Reset();
            }
            if ((turn || AnyHud()) && !picture->empty()) {
                shown = port::Turned(picture->data(), pictureWidth, pictureHeight, turn);
                DrawHud(shown.data(), pictureWidth, pictureHeight);
                picture = &shown;
            }
            renderPicture(*picture, pictureWidth, pictureHeight);
        } else {
            // What the display shows: the GPU's own render of it, or else the frame buffer as the CPU or the BIOS left
            // it, read now (deciding a frame ahead, as before, showed black on the frames the choice changed: the
            // NAOMI's boot screens flickered)
            const uint64_t waitFrom = SDL_GetTicksNS();
            const bool drawn = gpu.HasRenderFor(naomi->Video()); // (an exact picture still being made is waited for here)
            pictureMs = msSince(waitFrom);
            if (!drawn && !naomi->readPicture) {
                naomi->ReadFrameBuffer(naomi->picture, naomi->pictureWidth, naomi->pictureHeight);
            }
            port::waits::pressedNs = lag.pressedAt;
            const uint64_t shownFrom = SDL_GetTicksNS();
            showGame(drawn);
            if (!shading) {
                port::waits::Picture::Next().Taken(SDL_GetTicksNS());
            }
            if (static FILE *const pictures = getenv("NAOMICOMP_SHOWN_LOG") ? fopen(getenv("NAOMICOMP_SHOWN_LOG"), "w") : nullptr; pictures) {
                // (checks: each picture shown, a line: the game's frame it is of, the frames before that it was drawn, whether by
                // the renderer, where, its size and its hash)
                std::vector<uint32_t> pixels;
                uint32_t w = 0, h = 0;
                if (!drawn || !gpu.Capture(naomi->Video(), pixels, w, h)) {
                    pixels = naomi->picture;
                    w = static_cast<uint32_t>(naomi->pictureWidth), h = static_cast<uint32_t>(naomi->pictureHeight);
                }
                uint64_t hash = 0xCBF29CE484222325ull;
                for (const uint32_t c : pixels) {
                    hash = (hash ^ (c & 0xFFFFFF)) * 0x100000001B3ull;
                }
                fprintf(pictures, "%llu %lld %d %06x %ux%u %016llx\n", static_cast<unsigned long long>(frameCount) + static_cast<unsigned long long>(ahead),
                        static_cast<long long>(runNumber - gpu.ShownRun(naomi->Video())), drawn, naomi->Video().regs[0x50 >> 2] & (Pvr::kVramSize - 1), w, h,
                        static_cast<unsigned long long>(hash));
                fflush(pictures);
            }
            if (static const bool log = getenv("NAOMICOMP_PRESENT_LOG") != nullptr; log) {
                // (checks: the time showGame takes, the wait for the screen's refresh in it, a line a second)
                static double total = 0, most = 0;
                static int count = 0;
                const double ms = static_cast<double>(SDL_GetTicksNS() - shownFrom) / 1e6;
                total += ms;
                most = std::max(most, ms);
                if (++count == 60) {
                    fprintf(stderr, "present: frame %llu: %.2f ms a frame (most %.2f)\n", static_cast<unsigned long long>(frameCount), total / count, most);
                    total = most = 0;
                    count = 0;
                }
            }
            // (the frame buffer is read out during the frame only while the display shows something the GPU did not draw)
            naomi->readPicture = !drawn;
        }
        // (the picture shown, run-ahead's if it ran, before the board is put back: a scene of it, the video's picture)
        const uint64_t handed = paced ? 0 : arcade.Handed(); // (the refresh it goes up at, where the frame delay follows them)
        probe.Shown(early.read[0], handed ? handed : SDL_GetTicksNS());
        if (!redone) {
            capture.Frame(frameCount, naomi->Video(), features);
        }
        if (ahead || atOnce) {
            if (const auto it = shots.find(frameCount); it != shots.end()) {
                writeShot(it->second); // (the picture shown, run-ahead's, before the board is back)
                shots.erase(it);
            }
            const auto part = perf.In(ahead ? port::PerfLog::kAhead : port::PerfLog::kSooner);
            const uint64_t putFrom = SDL_GetTicksNS();
            if (ahead && aheadKeeps) {
                aheadKept.End(*naomi);
            } else {
                rollback::PutBack(*naomi, aheadState);
            }
            putMs = msSince(putFrom);
            if (ahead) {
                keepMs = keepMs > 0 ? keepMs + (keptMs + putMs - keepMs) / 16 : keptMs + putMs;
            }
            naomi->aica.audio.clear();
        }
        if (lag.pressedAt) {
            // (to the frame that has the press handed to the screen; a press while the game was stopped is not counted)
            const double ms = static_cast<double>((handed ? handed : SDL_GetTicksNS()) - lag.pressedAt) / 1e6;
            lag.pressedAt = 0;
            if (ms >= 0 && ms <= 250) {
                lag.portMs = lag.presses ? lag.portMs * 0.9 + ms * 0.1 : ms;
                lag.presses++;
                port::waits::Readout(ms);
            }
        }
        if (!redone) {
            shownAt.push_back(SDL_GetTicksNS());
        }
        while (shownAt.size() > 240) {
            shownAt.pop_front();
        }
        if (!redone) {
            // (not stopped, slowed or faster. Early frame starts a frame up to one before its turn, so the next comes late by
            // the clock and is not: no gaps told)
            const bool atPace = !paused && speed == recomp::layout::kFull;
            const uint64_t now = SDL_GetTicksNS();
            // (this frame's work, all of it but the waits for the display: for game.log, Automatic and what gives way)
            const uint64_t displayNs = port::waits::shownNs - displayFrom, allNs = now - workFrom;
            const uint64_t hostNs = allNs - std::min(allNs, displayNs);
            const bool counts = atPace && !booting && afterJump.Counts(); // (asked once a frame: it counts them down)
            if (counts) {
                static const char *const kCosts[] = {"resolution", "picture_by", "widescreen", "run_ahead", "early_frame", "one_frame_less", "draw_at_once", "newest_controls", "shader", "rewind",
                                                     "display_vsync", "input_lag", "slowdown_off"};
                static std::vector<int> key; // (its memory kept)
                key.assign({static_cast<int>(gpu.scale), gpu.boardPicture, renderer != nullptr, shading != nullptr, paced || vsyncOn, net != nullptr});
                static const std::vector<size_t> costs = [] {
                    std::vector<size_t> at;
                    for (const char *name : kCosts) {
                        if (const size_t i = FeatureIndex(name); i < AllFeatures().size()) {
                            at.push_back(i);
                        }
                    }
                    return at;
                }();
                for (const size_t at : costs) {
                    key.push_back(features[at]);
                }
                perf.Options(key, [&] {
                    return port::PerfWords(AllFeatures(), features, kCosts) + "; Renderer=" + (renderer ? "software" : shading ? "OpenGL" : "GPU") + "; Drawn now=" +
                           std::to_string(gpu.scale) + "x " + (gpu.boardPicture ? "Exact" : "Fast") + "; VSync now=" + (paced || vsyncOn ? "On" : "Off") + (net ? "; Online" : "");
                });
                // (MARE_PART_LOG=FILE, for checks/lag_play.py, as the front end's: a line a frame: its number, 1 if the controls are not the last
                // one's, 1 if it had been run ahead and was taken, the board's frames run for it, its work in ms without the waits for the
                // display, perf_log.h's parts, then of them: the state kept by Draw at once or Run-ahead, the frames ahead run, Draw at once's
                // run, the wait for the picture, the board put back)
                static FILE *const partLog = getenv("MARE_PART_LOG") ? fopen(getenv("MARE_PART_LOG"), "w") : nullptr;
                if (partLog) {
                    static JvsInputs was{};
                    const JvsInputs &is = naomi->mie.inputs;
                    const bool changed = is.player[0] != was.player[0] || is.player[1] != was.player[1];
                    fprintf(partLog, "%llu %d %d %d %.2f", static_cast<unsigned long long>(frameCount), changed, aheadTook, (aheadTook ? 0 : 1) + aheadNew,
                            static_cast<double>(hostNs) / 1e6);
                    for (int i = 0; i < port::PerfLog::kRest; i++) {
                        fprintf(partLog, " %.2f", perf.PartMs(static_cast<port::PerfLog::Part>(i)));
                    }
                    fprintf(partLog, " %.2f %.2f %.2f %.2f %.2f\n", ahead ? keptMs : soonerKeptMs, aheadRunMs, soonerRunMs, pictureMs, ahead || atOnce ? putMs : 0.0);
                    was = is;
                }
                perf.Frame(hostNs, displayNs);
                lookTime.Worked(static_cast<double>(hostNs), boardMs * 1.25e6 + 1e6); // (a look draws nothing: the board alone, kept and put back)
            } else {
                perf.Away();
            }
            static const bool kept = getenv("NAOMICOMP_KEEP_CHOICES") != nullptr; // (checks: nothing gives way, to time each choice)
            // (Automatic: port/auto_picture.h. Not an online match's frames, with the other side's waits and rollbacks in them,
            // nor those with run-ahead's own at its Auto, which gives them up first, nor the first after a jump)
            if (!kept && counts && !renderer && !net && gpu.scale == 1 && !naomi->naomi2 && port::PictureChoice(features) == 0 &&
                (!ahead || aheadChoice != kRunAheadAuto)) {
                // (without what a replay's viewer keeps to go back to: that is neither the game's nor the picture's)
                const double ms = static_cast<double>(hostNs) / 1e6 - (pictureWatched ? matchReplays.viewer.KeepMs() : 0);
                port::AutoPicture &picture = pictureNow();
                const auto keep = [&](const std::string &what, int late = -1) {
                    if (!pictureWatched) {
                        keepAutoPicture(what, late);
                    }
                };
                if (gpu.boardPicture && picture.ExactWorse(ms)) {
                    port::LogLine(stdout, "picture at 1x: Exact is slower yet at frame %llu: Fast for the rest of this run, not remembered\n", static_cast<unsigned long long>(frameCount));
                    fflush(stdout);
                    keep("");
                    shaderRowsStale = true;
                } else if (gpu.boardPicture ? picture.Frame(ms) : picture.Back(ms)) {
                    const bool fast = picture.Fast();
                    port::LogLine(stdout, "picture at 1x: Automatic changed from %s to %s at frame %llu: this computer %s (%d of 300 frames late with Exact)\n",
                                  fast ? "Exact" : "Fast", fast ? "Fast" : "Exact", static_cast<unsigned long long>(frameCount),
                                  fast ? "does not keep full speed with Exact" : "is slower with Fast", picture.ExactLate());
                    fflush(stdout);
                    keep(autoPictureKept(!fast), fast ? picture.ExactLate() : -1);
                    shaderRowsStale = true; // (the menu's line says which)
                }
            }
            // (Automatic again, by all a frame takes. NAOMICOMP_TEST_GIVES_ONLINE: checks)
            static const bool givesOnline = getenv("NAOMICOMP_TEST_GIVES_ONLINE") != nullptr;
            if (!kept && counts && !lagRan && !renderer && (!net || givesOnline) && !pictureWatched && !session::Viewer() && (!ahead || aheadChoice != kRunAheadAuto)) {
                const double ms = static_cast<double>(hostNs) / 1e6, frameMs = static_cast<double>(kFrameNanoseconds) / 1e6;
                static const uint64_t lateFrom = getenv("NAOMICOMP_TEST_LATE") ? strtoull(getenv("NAOMICOMP_TEST_LATE"), nullptr, 0) : UINT64_MAX;
                const bool forced = frameCount >= lateFrom; // (checks: every frame from that one on taken as late)
                const int level = atOnce ? 2 : gpu.oneFrameLess ? 1 : 0;
                const bool automatic = port::PictureChoice(features) == 0, exact = gpu.boardPicture && !port::ExactPicture(features, exactOnDeck, true);
                if (exact && automatic && !autoPicture.Settled()) {
                    // (every late frame counts against it: it takes four processors from the rest of the work, not its own wait alone)
                    if (exactKeepsUp.Frame(forced || ms > frameMs, forced || ms > frameMs)) {
                        autoPicture.Remembered(exactKeepsUp.Late(port::AutoPicture::kBlock)); // (Back goes by it)
                        port::LogLine(stdout, "picture at 1x: Automatic changed from Exact to Fast at frame %llu: this computer does not keep up with Exact%s (%d of the last 300 frames late)\n",
                                      static_cast<unsigned long long>(frameCount), ahead ? " and the run-ahead chosen" : level == 2 ? " and Draw at once" : level ? " and One frame less" : "", autoPicture.ExactLate());
                        keepAutoPicture(autoPictureKept(), autoPicture.ExactLate());
                        exactKeepsUp.Forget();
                        shaderRowsStale = true;
                    }
                }
            }
            frameTimeGraph.Frame(atPace ? workMs + (ahead ? putMs : 0) + (shading ? shadeReadMs : 0) : 0, static_cast<double>(kFrameNanoseconds) / 1e6,
                                 atPace && frameTimeAt && !earlyOn ? static_cast<double>(now - frameTimeAt) / 1e6 : 0);
            // (the gadgets' items for the next picture's layout: the game's counters, then every game's panels. The game's
            // speed: the share of the last 60 frames shown that had a new picture from the board)
            const bool fresh = naomi->Video().renders != gadgetRenders;
            gadgetRenders = naomi->Video().renders;
            gadgetSpeed.Frame(fresh);
            if (static const bool speedLog = getenv("MARE_SPEED_LOG") != nullptr; speedLog && frameCount % 60 == 0) {
                fprintf(stderr, "speed: frame %llu %d%% (every frame with no new picture slow: %d%%)\n",
                        static_cast<unsigned long long>(frameCount), gadgetSpeed.Percent(), gadgetSpeed.RawPercent());
            }
            gadgets.HostFrame(atPace && gadgetShownAt ? static_cast<double>(now - gadgetShownAt) / 1e6 : 0.0, static_cast<double>(kFrameNanoseconds) / 1e6,
                              static_cast<double>(std::count_if(shownAt.begin(), shownAt.end(), [&](uint64_t at) { return at + 1000000000ull > now; })));
            gadgetShownAt = now;
            gadgetItems.clear();
            auto gadgetOn = [&](const char *name) { const size_t at = FeatureIndex(name); return at < features.size() && features[at] != 0; };
            const bool sampled = gadgets.Tick();
            if (ThisGame().counters && gadgetOn(port::kCountersGadget)) {
                if (std::string lines = ThisGame().counters(*naomi); !lines.empty()) {
                    port::GadgetPanels::Item item;
                    item.title = "COUNTERS";
                    item.words = std::move(lines);
                    gadgetItems.push_back(std::move(item));
                }
            }
            // (player 1's controls as the board has them, made the panel's: up 1, down 2, left 4, right 8, the buttons 0x10 on)
            const uint16_t jvs = naomi->mie.inputs.player[0];
            uint32_t held = 0;
            static constexpr uint16_t kJvs[] = {0x2000, 0x1000, 0x0800, 0x0400, 0x0200, 0x0100, 0x0080, 0x0040, 0x0020, 0x0010};
            for (size_t bit = 0; bit < std::size(kJvs); bit++) {
                held |= (jvs & kJvs[bit]) ? 1u << bit : 0;
            }
            gadgets.frameTime.version = frameTimeGraph.Made();
            gadgets.Common(gadgetItems, sampled, gadgetSpeed.Percent(), held, gadgetOn("gadget_speed"),
                           gadgetOn("gadget_fps"), gadgetOn("gadget_controls"),
                           gadgetOn(port::kFrameTimeGadget.name) ? &gadgets.frameTime : nullptr);
            // (the Display page's readouts under them; the FPS gadget has the counter's number already)
            if (features[fpsAt] && !gadgetOn("gadget_fps")) {
                gadgets.Readout(gadgetItems, port::GadgetPanels::kFpsCounter, std::to_string(shownAt.size()) + " FPS");
            }
            if (const std::string line = lagLine(); !line.empty()) {
                gadgets.Readout(gadgetItems, port::GadgetPanels::kInputLag, line);
            }
            if (gadgetItems.empty() && gadgetsShown) {
                gadgets.Clear(); // (all off: the graphs begun again, the layer gone at the next picture)
                gadgetsStale = true;
            }
            frameTimeAt = atPace ? now : 0;
        }
        if (aheadChoice && !renderer && !paused && speed == recomp::layout::kFull && !redone) {
            // (a step up costs the state kept and put back as well, the first time)
            const double host = workMs + (ahead ? putMs : 0) + (shading ? shadeReadMs : 0);
            if (getenv("NAOMICOMP_AHEAD_LOG") && frameCount % 300 == 0) {
                fprintf(stderr, "run-ahead: frame %llu: host %.1f ms, board %.1f, keep %.1f, read %.1f, level %d\n",
                        static_cast<unsigned long long>(frameCount), host, boardMs, keepMs, shadeReadMs, ahead);
            }
            if (aheadChoice == kRunAheadAuto) {
                autoAhead.Cap(AheadMost(aheadChoice, hideable()));
            }
            // (a frame with one of the lag search's in it is no measure)
            if (aheadChoice == kRunAheadAuto && !lagRan && autoAhead.Frame(host, std::max(0.0, host - boardMs * boardRan) + (ahead ? 0 : keepMs), boardRan ? boardMs : -1.0) && getenv("NAOMICOMP_AHEAD_LOG")) {
                fprintf(stderr, "run-ahead: %s\n", autoAhead.Why());
            }
        }

        if (static const bool told = getenv("NAOMICOMP_FRAME_TIMES") != nullptr; told && !redone) {
            // (checks: how long the port is at work on each frame, run, drawn, shown and recorded, before it waits for the next
            // one's time; and the frames shown a second. A line for each 300)
            static std::vector<double> times;
            static double board = 0; // (of it, the board run: its processors, sound and the lists sent)
            static uint64_t from = SDL_GetTicksNS();
            board += boardMs;
            times.push_back(msSince(workFrom));
            if (times.back() > 40) {
                fprintf(stderr, "long frame %llu: %.1f ms: the board %.1f, the rest up to the picture %.1f, waiting for it %.1f, showing it %.1f\n",
                        static_cast<unsigned long long>(frameCount), times.back(), boardMs, workMs - boardMs, pictureMs, times.back() - workMs - pictureMs);
            }
            if (times.size() == 300) {
                std::sort(times.begin(), times.end());
                const double seconds = static_cast<double>(SDL_GetTicksNS() - from) / 1e9;
                fprintf(stderr, "frame times: to frame %llu: %.1f ms at the median, %.1f for 1 in 20, %.1f at most; %.1f a second; the board %.1f at the mean\n",
                        static_cast<unsigned long long>(frameCount), times[150], times[285], times[299], 300 / seconds, board / 300);
                times.clear();
                board = 0;
                from = SDL_GetTicksNS();
            }
        }
        capture.Working(false);
        if (paced) {
            lagRan = false;
            lagSpare(std::chrono::steady_clock::now() + std::chrono::nanoseconds(static_cast<int64_t>(lookTime.LeftBeforeRefresh(static_cast<double>(kFrameNanoseconds)))));
            arcade.Shown(); // (the frame delay's wait, then straight on to the next frame)
            next = std::chrono::steady_clock::now();
        } else {
            arcade.BoardPace(onArcade);
            // (the speed: `frames` of the board's in `ticks` of its frame time; a frame run again is not the board's next)
            if (!redone) {
                next += frameTime * rate.ticks * (session::Viewer() ? model::SlowedBy() : 1) / rate.frames; // (its Speed, playing as the character)
            }
            lagRan = false;
            if (!unpaced) {
                lagSpare(next); // (into the next frame's time only where it went on past its turn)
            }
            const auto now = std::chrono::steady_clock::now();
            if (unpaced) {
                next = now;
            } else if (next > now) {
                // (the board's frame due at `next`; with the frame delay, started later, the frames still the board's)
                const uint64_t nowNs = SDL_GetTicksNS();
                const uint64_t dueNs = nowNs + static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(next - now).count());
                const uint64_t startNs = arcade.BoardStart(dueNs, nowNs);
                const uint64_t frameNs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(frameTime).count());
                if (earlyOn) {
                    // (Early frame: started as soon as the controls change, but never before the frame before was due, so it
                    // is at most a frame early, and the frames after it keep the board's clock. Until then a frame so started
                    // is run again with what comes after it: early_frame.h)
                    for (uint64_t at = nowNs; at < startNs; at = SDL_GetTicksNS()) {
                        const bool due = at + frameNs >= dueNs;
                        if (due || early.pending) {
                            SDL_PumpEvents(); // (the keys' and the gamepads' state brought up to now; their events wait for the loop)
                            const EarlyStep step = EarlyLook(early.heldBefore, early.heldRead, controlsHeld(), early.pending, due, earlyMay());
                            if (step == EarlyStep::Again) {
                                early.again = true;
                                early.settles = due;
                                break;
                            }
                            if (due && early.pending) {
                                earlySettle();
                            }
                            if (step == EarlyStep::Start) {
                                early.starts++;
                                early.started = true;
                                break;
                            }
                        }
                        const uint64_t left = startNs - at;
                        if (left > 1500000) {
                            SDL_DelayNS(500000); // (looked again every half millisecond)
                        } else {
                            SDL_DelayPrecise(std::min<uint64_t>(left, 250000));
                        }
                    }
                } else if (startNs > dueNs) {
                    SDL_DelayPrecise(startNs - nowNs);
                } else {
                    std::this_thread::sleep_until(next);
                }
            } else if (now - next > frameTime * 4) {
                next = now; // (fell behind: start again from now)
            }
        }
    }
    if (net) {
        net->Report(true);
        net->Leave();
        if (netGame.hashFile) {
            fclose(netGame.hashFile);
        }
    }
    if (early.starts || early.rerun) {
        fprintf(stderr, "early frame: %llu frames started early by a press, %llu run again for what was pressed together\n",
                static_cast<unsigned long long>(early.starts), static_cast<unsigned long long>(early.rerun));
    }
    perf.Report(true);
    if (lagInSpare + lagInFrame) {
        port::LogLine(stdout, "input lag: %llu frames of the search in spare time, %llu in a frame's own\n", static_cast<unsigned long long>(lagInSpare), static_cast<unsigned long long>(lagInFrame));
    }
    port::LogFlush();
    if (getenv("NAOMICOMP_AHEAD_LOG")) {
        fprintf(stderr, "run-ahead: %llu frames kept, %llu run again%s\n", static_cast<unsigned long long>(aheadKept.kept),
                static_cast<unsigned long long>(aheadKept.again), aheadKept.differed ? ", SOME NOT THE SAME" : "");
        fprintf(stderr, "run-ahead: frames shown 1 ahead %llu, 2 ahead %llu, 3 ahead %llu\n", static_cast<unsigned long long>(aheadRan[1]),
                static_cast<unsigned long long>(aheadRan[2]), static_cast<unsigned long long>(aheadRan[3]));
    }
    probe.Report();
    if (!frameLog.empty()) {
        if (FILE *out = fopen(hashLog.c_str(), "w")) {
            for (const auto &[frame, line] : frameLog) {
                fprintf(out, "%s\n", line.c_str());
            }
            fclose(out);
        }
    }
    capture.End(); // (the video's file finished, a clip's frames written)
    matchReplays.Stop(); // (the player's own game back, for its saves)
    matchReplays.End();
    saveKept();
    saveWriter.Flush();
    arcade.Close(); // (the desktop's mode as it was, where Switchres changed it)
    return 0;
}
