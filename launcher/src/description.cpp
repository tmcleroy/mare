// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
//
// What MARE tells the launcher the recomp ports share (recomp-common/launcher/src/launcher.h): for each game,
// the words for its ROM set, the check of the player's (read and checked by checksum, as the game does), and what the
// game is started with; and, built as the collection (LAUNCHER_COLLECTION), every game in games/ under one launcher.
#include "covers.h"
#include "launcher.h"
#include "set_words.h"
#include "../../assets/icon/icon_png.h"

#include "../../frontend/bindings.h"
#include "../../frontend/i18n.h"
#include "../../frontend/netplay.h"
#include "../../frontend/kept_name.h"
#include "../../frontend/replay_file.h"
#include "../../runtime/own_shader.h"
#include "../../runtime/romset.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

#ifdef LAUNCHER_COLLECTION
// The replays a game recorded (Capture > Replays: replay1.bin to replay99.bin in its saves folder, and those kept with
// Keep replay in its exports/replays), for the Tools tab
std::vector<launcher::SavedReplay> RecordedReplays(const std::filesystem::path &saves) {
    std::vector<launcher::SavedReplay> list;
    auto add = [&](const std::filesystem::path &path, const std::string &where) {
        port::ReplayFileHead head;
        if (!port::ReadReplayFileHead(path.string(), head)) {
            return;
        }
        launcher::SavedReplay one;
        one.path = path;
        one.when = head.when;
        std::error_code error;
        const auto written = std::filesystem::last_write_time(path, error);
        if (!one.when && !error) {
            // (C++17 has no other way from the file system's clock to the calendar's: recomp-common/scene_page.h)
            one.when = static_cast<long long>(std::time(nullptr)) -
                       std::chrono::duration_cast<std::chrono::seconds>(std::filesystem::file_time_type::clock::now() - written).count();
        }
        // ("Dec 28 05:16  1:07  Online  2 rounds", as naomi/port/replay_head.h's)
        const int seconds = static_cast<int>(head.seconds + 0.5);
        char length[16], when[32] = "";
        std::snprintf(length, sizeof length, "%d:%02d", seconds / 60, seconds % 60);
        const std::time_t at = static_cast<std::time_t>(one.when);
        if (const std::tm *local = one.when ? std::localtime(&at) : nullptr) {
            std::strftime(when, sizeof when, "%b %d %H:%M", local);
        }
        const auto text = path.stem().u8string();
        const std::string stem(text.begin(), text.end());
        one.detail = std::string(when) + (*when ? "  " : "") + length;
        if (!where.empty()) {
            one.detail += "  " + where;
        } else if (stem.find("-online") != std::string::npos) {
            one.detail += std::string("  ") + recomp::i18n::Tr("Online");
        }
        if (head.rounds) {
            one.detail += "  " + (head.rounds == 1 ? std::string(recomp::i18n::Tr("1 round")) : recomp::i18n::TrFormat("{} rounds", {std::to_string(head.rounds)}));
        }
        // (Save all replays' own can be kept; the player's stay as they are)
        if (const std::string other = where.empty() ? port::KeptOther(stem) : std::string(); !other.empty()) {
            one.other = path.parent_path() / std::filesystem::u8path(other + ".bin");
        }
        one.kept = where.empty() && !port::KeptName(stem);
        one.removable = true;
        list.push_back(std::move(one));
    };
    std::error_code error;
    for (int slot = 1; slot <= 99; slot++) {
        const std::filesystem::path path = saves / ("replay" + std::to_string(slot) + ".bin");
        if (std::filesystem::is_regular_file(path, error)) {
            add(path, recomp::i18n::TrFormat("Slot {}", {std::to_string(slot)}));
        }
    }
    // (Save all replays' own, frontend/play_keeper.h; and those the player kept)
    for (const auto &folder : {saves / "replays", saves / "exports" / "replays"}) {
        if (!std::filesystem::is_directory(folder, error)) {
            continue;
        }
        for (const auto &entry : std::filesystem::directory_iterator(folder, error)) {
            if (entry.is_regular_file(error) && entry.path().extension() == ".bin") {
                add(entry.path(), "");
            }
        }
    }
    return list;
}
#endif

// A game's description, from its game.cfg
launcher::Description describe_game(const char *config) {
    port::AddTranslations(); // (the port's words in the player's language, beside recomp-common's)
    auto get = [config](const char *key) { return mare::GameConfigValueIn(config, key); };
    // (the words are kept for as long as the launcher runs)
    static std::deque<std::string> words;
    auto keep = [](std::string s) { return words.emplace_back(std::move(s)).c_str(); };
    const std::string set = get("rom_set"), name = get("rom_name"), parents = get("rom_parent");
    // (a split set: its parents' zips beside it, which the game reads too)
    std::string beside;
    {
        std::istringstream names(parents);
        std::string one, list;
        while (names >> one) {
            const std::string either = port::Compose("{}.zip or .7z", {one});
            list = list.empty() ? either : port::Compose("{} and {}", {list, either});
        }
        if (!list.empty()) {
            beside = port::Compose(", with {} beside it if it is a split set", {list});
        }
    }
    // (a set the player makes, as a hack's from its patcher: how, game.cfg's rom_how)
    const std::string how = get("rom_how").empty() ? std::string() : port::Compose(" {}", {get("rom_how")});
    // (a G-Net's: the game is on a card, whose .chd need not have the set's name)
    std::string card;
    if (const std::string all = config; all.find(".chd:") != std::string::npos) {
        const size_t end = all.find(".chd:") + 4, start = all.find_last_of(" \n", end) + 1;
        card = all.substr(start, end - start);
    }
    launcher::Description d;
    d.original = "in the arcade";
    d.icon_png = kIconPng; // (assets/icon: the window's, and beside the name in the top bar)
    d.icon_png_size = kIconPngSize;
    // (the launcher shows only what is set before a game starts: port/main.cpp's --list-features marks them; the board's
    // own settings are a card on each game's page, the rest is the in-game menu's)
    d.launcher_features_only = true;
    d.board_category = "Board";
    d.features_name = "Settings";
    d.layout = launcher::Description::Layout::Tabs;
    // (the autofire, set once: the Controllers page's, not the in-game menu's)
    d.controller_features = {"autofire_1", "autofire_2", "autofire_3", "autofire_4", "autofire_5", "autofire_6",
                             "autofire_rapid_pressed", "autofire_rapid_let_go"};
    d.file_heading = "ROM SET";
#ifdef __ANDROID__
    // (Android: the set is copied into the app's folder; the screen's controls have a Menu button, and Back opens it)
    d.file_intro = keep(port::Compose("Choose your own copy of the game: the arcade ROM set {}.zip or .7z ({}){}. Only this version works.{} "
                                      "It is copied into the app's folder.\n\nWhile playing, Back, the Menu button, or Guide on a gamepad "
                                      "opens the in-game menu.",
                                      {set, name, beside, how}));
    d.file_empty = keep(port::Compose("None chosen. Choose {}.zip or {}.7z.", {set, set}));
#else
    d.file_intro = keep(port::Compose("Choose your own copy of the game: the arcade ROM set {}.zip or .7z ({}){}. Only this version works.{} "
                                      "The launcher only reads it.",
                                      {set, name, beside, how}));
    d.file_empty = keep(port::Compose("None chosen. Drop {}.zip or .7z here, or choose it.", {set}));
#endif
    if (!card.empty()) {
        d.file_intro = keep(port::Compose("Choose your own copy of the game: its card, {} ({}), or its folder, with the board's set {}.zip or "
                                          ".7z beside it. Only this version works. The launcher only reads them.", {card, name, parents}));
        d.file_empty = keep(port::Compose("None chosen. Drop {} here, or choose it.", {card}));
    }
    d.file_not_set_up = "No ROM set yet. Choose it in MARE.";
    d.file_filter = !card.empty() ? decltype(d.file_filter){"Card (chd)", "chd"} : decltype(d.file_filter){"ROM set (zip, 7z)", "zip;7z"};
    d.file_key = "rom";
    // The set's zip (or a folder holding its files). Only ever read.
    d.check = [config, set, name, beside](const std::string &path) {
        launcher::FileCheck check;
        std::error_code error;
        if (path.empty() || !std::filesystem::exists(path, error)) {
            check.message = "It isn't there any more.";
            return check;
        }
        std::string message;
        if (mare::CheckSetFor(config, path, message)) {
            check.result = launcher::FileCheck::Result::Good;
            check.message = name;
        } else {
            check.message = port::Compose("Not usable: {}. This port needs the set {} ({}){}. Other versions of the game will not work.",
                                          {launcher::refusal_words(path, message), set, name, beside});
        }
        return check;
    };
    d.check_on_thread = true; // (reading and checking the set takes a moment)
    // (the set's zip or folder; a merged set: the clone's files in its parent's zip)
    d.candidates = [set, parents, card](const std::filesystem::path &folder) {
        std::vector<std::filesystem::path> places = {folder / (set + ".zip"), folder / (set + ".7z"), folder / set};
        if (!card.empty()) {
            return std::vector<std::filesystem::path>{folder / set / card, folder / card};
        }
        std::istringstream names(parents);
        std::string one;
        while (names >> one) {
            places.push_back(folder / (one + ".zip"));
            places.push_back(folder / (one + ".7z"));
        }
        return places;
    };
    d.arguments = [](const launcher::Launch &launch) {
        std::vector<std::string> args = {"--roms", launch.file, "--settings", (launch.folder / "settings.ini").string(),
                                         "--saves", (launch.folder / "saves").string()};
        if (launch.on("fullscreen")) {
            args.push_back("--fullscreen");
        }
        return args;
    };
    d.saves_folder = true;
    // (the custom soundtrack's files, for a game.cfg that says it has one: naomi/port/soundtrack.h, as the NAOMI games have it)
    if (get("soundtrack") == "yes") {
        d.folders = {{"soundtrack", "Custom soundtrack",
                      "Your own music for this game. None chosen: the game's soundtrack folder is used.",
                      "--soundtrack"}};
    }
    // (online play: frontend/netplay.h; its introduction service, lobby and waiting room are MARE's own, online/)
    if (get("players") != "1") { // (a game for one player has nobody to play it with)
        d.online = {"--host", "--join", port::Netplay::kDefaultPort, true,
                    "Host a match and share the code, or join with a friend's code. Uses the host's settings."};
        d.online.lobby = keep(std::string(port::Netplay::kService) + "/v1/lobby/" + get("id") + "?protocol=" +
                              std::to_string(port::Netplay::kLobbyProtocol));
        d.online.list_argument = "--net-list";
        d.online.name_argument = "--net-name";
        d.online.invite_argument = "--net-invite"; // (a player in the waiting room invited: Collection::room)
        d.online.invite_name_argument = "--net-invite-name";
        d.online.room = keep(std::string(port::Netplay::kService) + "/v1/room");
        d.online.room_protocol = port::Netplay::kLobbyProtocol;
        d.online.game = keep(get("id"));
        d.online.watch_argument = "--watch";
        d.online.spectators_argument = "--net-spectators";
        d.online.spectators_default = true;
        d.online.delay_argument = "--net-delay"; // (the host's choice, told to the one joining in the welcome: frontend/netplay.cpp)
        d.online.delay_default = 0;              // (Netplay::kDefaultDelay; a player's own choice is kept)
    }
#ifndef __ANDROID__ // (a phone: its one screen, full)
#ifdef LAUNCHER_COLLECTION
    constexpr bool kOneForAll = true;  // (a collection's Full screen is one for every game: Toggle::global)
#else
    constexpr bool kOneForAll = false;  // (a one-game app keeps it where it always had it)
#endif
    d.display = {{"fullscreen", "Full screen", "F11 switches while you play.", false, nullptr, kOneForAll}};  // (a window unless asked)
    // (the Shader's Your own: the player's presets, in the shaders folder every game shares, beside launcher.ini)
    d.own_shaders = {"shader", mare::kYourOwnShader};
#endif
    const int rapidButtons = get("rapid_buttons") == "2" ? 2 : 1;
    d.bindings = port::MakeBoundTable(2, get("buttons"), rapidButtons).table;
    d.controls_heading = "SHORTCUTS";
#ifdef __ANDROID__
    d.controls = {{"Touch", "The game's buttons on the screen, with Coin, Start and Menu; a finger anywhere else moves the ship "
                            "(or an on-screen stick: Touch movement). A gamepad hides them. Back, Guide, or Start and Select "
                            "together: the in-game menu. Gamepads: the Controllers page assigns players; the rest go to players 1 "
                            "and 2 in the order connected."}};
#else
    d.controls = {{"Esc or F1", "Menu"}, {"F5", "Save"}, {"F9", "Load"}, {"P", "Pause"}, {"O", "Next frame"}, {"F2", "Test menu"}, {"F3", "Service"}, {"F11", "Full screen"}};
#endif
    return d;
}

} // namespace

const launcher::Description &launcher::describe() {
    static const Description about = describe_game(mare::BuiltInGameConfigText());
    return about;
}

#ifdef LAUNCHER_COLLECTION
namespace launcher {
const Collection &naomi_collection(); // (naomi/launcher/src/description.cpp's, under this name: launcher/naomi.cmake)
}
const launcher::Collection &launcher::describe_collection() {
    static const Collection about = [] {
        port::AddTranslations();
        Collection c;
        c.subtitle = "Arcade games, native";
#ifdef __ANDROID__
        // (Android: the sets are chosen with the system's picker and copied into the app's folder: recomp-common's
        // launcher, App::choose_folder)
        c.intro = "Each game needs your own copy of its arcade ROM set. Add the sets from your phone or a drive; they "
                  "are copied into the app's folder.\n\nWhile playing, Back, the Menu button, or Guide on a gamepad "
                  "opens the in-game menu.";
        c.find_title = "Add your sets";
        c.find_detail = "Choose any number of ROM sets at once (sncwgltd.zip, say). Each goes to its game.";
#else
        c.intro = "Each game needs its ROM set. Choose the folder you keep them in, or drop a set on this window.\n\nIn a game, Esc, F1 or Guide opens the menu.";
        c.find_title = "ROM folder";
        c.find_detail = "MARE looks here for your games, and in the folders inside.";
#endif
        static std::deque<std::string> words;
        for (const mare::GameEntry &game : mare::AllGames()) {
            const char *name = words.emplace_back(mare::GameConfigValueIn(game.config, "name")).c_str();
            std::string env = std::string(game.id) + "_HOME";
            for (char &ch : env) {
                ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
            }
            const char *home = words.emplace_back(env).c_str();
            launcher::CollectionGame one{game.id, name, game.id, home, describe_game(game.config), nullptr};
            // (for the Games page's sort and its choice of hardware: when it came out, and the board it ran on)
            const std::string released = mare::GameConfigValueIn(game.config, "released");
            one.released = released.empty() ? nullptr : words.emplace_back(released).c_str();
            // (for the Date added sort: the day it went into MARE)
            const std::string added = mare::GameConfigValueIn(game.config, "added");
            one.added = added.empty() ? nullptr : words.emplace_back(added).c_str();
            const std::string board = mare::GameConfigValueIn(game.config, "board");
            // (a board missing here shows its own key rather than a wrong name)
            one.hardware = board == "zn1" ? "Sony ZN-1" : board == "zn2" ? "Sony ZN-2" : board == "system12" ? "Namco System 12" : board == "stv" ? "Sega ST-V" : board == "model2a" ? "Sega Model 2" : board == "system11" ? "Namco System 11" : board == "kaneko" ? "Kaneko Z80" : words.emplace_back(board).c_str();
            // (the Screen filter: Tate, the monitor stood on its side, or Yoko, as game.cfg's rotate says)
            const std::string rotate = mare::GameConfigValueIn(game.config, "rotate");
            one.orientation = rotate == "90" || rotate == "270" ? "Tate" : "Yoko";
            // (on a CRT its last screen is saved as the board sends it, on its side: stood up where the launcher shows it)
            one.upright_turn = rotate == "90" ? 90 : rotate == "270" ? 270 : 0;
            // (the Library's grouping: the series it is of (a pill), the game it is another version or a mod of (folded
            // into that game's tile), a mod's maker and the page its patch is had from)
            const auto value = [&](const char *key) -> const char * {
                const std::string text = mare::GameConfigValueIn(game.config, key);
                return text.empty() ? nullptr : words.emplace_back(text).c_str();
            };
            one.series = value("series");
            one.version_of = value("version_of");
            one.mod_of = value("mod_of");
            one.mod_author = value("mod_author");
            one.mod_url = value("mod_url");
            one.homebrew = mare::GameConfigValueIn(game.config, "homebrew") == "1"; // (made by players: the Category filter)
            one.cover_name = value("cover"); // (its flyers at covers_url, below: Pictures > Cover)
            c.games.push_back(std::move(one));
            // (with_N: the game with some of its features always on, as a mod of its own in its Version list: the same
            // program and set, and a folder of its own)
            for (int n = 1;; n++) {
                const std::string line = mare::GameConfigValueIn(game.config, ("with_" + std::to_string(n)).c_str());
                if (line.empty()) {
                    break;
                }
                std::vector<const char *> part;
                std::istringstream parts(line);
                for (std::string text; std::getline(parts, text, '|');) {
                    const size_t from = text.find_first_not_of(' ');
                    part.push_back(words.emplace_back(from == std::string::npos ? "" : text.substr(from, text.find_last_not_of(' ') - from + 1)).c_str());
                }
                if (part.size() != 5) {
                    continue;
                }
                std::string variable = std::string(part[0]) + "_HOME";
                for (char &ch : variable) {
                    ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
                }
                launcher::CollectionGame with = c.games.back();
                with.id = part[0];
                with.name = part[1];
                with.exe = game.id;
                with.home_env = words.emplace_back(variable).c_str();
                with.version_of = nullptr;
                with.mod_of = game.id;
                with.mod_author = part[3];
                with.mod_url = nullptr;
                with.cover_name = nullptr; // (its game's)
                with.released = nullptr;
                with.added = part[4];
                with.description.arguments = [plain = with.description.arguments, features = std::string(part[2])](const launcher::Launch &launch) {
                    std::vector<std::string> args = plain(launch);
                    args.insert(args.end(), {"--features", features});
                    return args;
                };
                c.games.push_back(std::move(with));
            }
        }
        c.bindings = port::MakeBoundTable(2, "Button 1|Button 2|Button 3|Button 4").table; // (every game's: no one game's names)
        c.file_name = "ROM set";
        // (covers, Filter & Sort > Pictures > Cover: each game's flyers, downloaded for the player from the libretro project's
        // thumbnails, by its game.cfg's cover; none is shipped)
        c.covers_url = "https://raw.githubusercontent.com/libretro-thumbnails/MAME/master/Named_Boxarts/";
        c.covers_from = "the libretro project's arcade flyers";
#ifndef __ANDROID__
        c.title_picture = "side-art/title.png"; // (made by Make side art, below: the Library's pictures may be the titles)
#endif
        // (the Tools tab's list of every game's replays, each watched in its game: --replay)
        c.replays = RecordedReplays;
        c.replay_argument = "--replay";
        c.preview_argument = "--preview"; // (Big Picture's live picture of the chosen game)
        // The NAOMI and Atomiswave games, of naomi/: as their own launcher has them. (Online play's
        // lobby, codes and waiting room are one for every board: naomi/port/netplay.h.)
        const launcher::Collection &naomi = launcher::naomi_collection();
#ifndef __ANDROID__
        std::vector<std::string> sideArt; // (the games that have any: the others are not started for it)
        for (const mare::GameEntry &game : mare::AllGames()) {
            if (!mare::GameConfigValueIn(game.config, "side_art_1").empty()) {
                sideArt.push_back(game.id);
            }
        }
        for (const launcher::Tool &tool : naomi.tools) {
            sideArt.insert(sideArt.end(), tool.games.begin(), tool.games.end());
        }
#endif
        for (launcher::CollectionGame one : naomi.games) {
            if (one.cover_name) { // (their flyers are in other places than covers_url: each by its whole address)
                std::string whole;
                for (const std::string &name : launcher::cover_names(one.cover_name)) {
                    whole += (whole.empty() ? "" : "||") + (name.rfind("https://", 0) == 0 ? name : naomi.covers_url + name);
                }
                one.cover_name = words.emplace_back(whole).c_str();
            }
            one.preview_end = "--list-features"; // (their programs from before --preview end there: naomi/port/preview_run.h)
            c.games.push_back(std::move(one));
        }
        c.replays = [theirs = naomi.replays, how = naomi.replay_argument](const std::filesystem::path &saves) {
            std::vector<launcher::SavedReplay> list = RecordedReplays(saves);
            for (launcher::SavedReplay one : theirs(saves)) {
                one.argument = how;
                list.push_back(std::move(one));
            }
            return list;
        };
#ifndef __ANDROID__
        // (the scene diorama, naomi/tools/diorama/diorama.html: the packages ship it beside the games; opened in the browser)
        c.tools = {{"Open the 3D viewer", "Opens in your browser.", "Open", "diorama.html"},
                   // (every game's at once, each run unseen: --make-side-art-here; 2: a game that has none)
                   {"Make side art", "Fills the sides of the screen. About a minute per game.",
                    "Make", nullptr, {"--make-side-art-here"}, 2, 2, sideArt}};
#endif
        c.scene_viewer = naomi.scene_viewer;
        c.scenes_hint = "Save one from a game's menu, under Capture.";
        c.replays_hint = "Turn on Save all recordings in a game's menu, under Recordings.";
        // (online play's lobby, every game's, and the waiting room: online/)
        static const std::string lobby = std::string(port::Netplay::kService) + "/v1/lobby?protocol=" + std::to_string(port::Netplay::kLobbyProtocol);
        c.lobby = lobby.c_str();
        static const std::string lookup = std::string(port::Netplay::kService) + "/v1/code/";
        c.code_lookup = lookup.c_str();
        static const std::string room = std::string(port::Netplay::kService) + "/v1/room";
        c.room = room.c_str();
        c.room_protocol = port::Netplay::kLobbyProtocol;
        c.online_host_features = "online_first_to"; // (the set's format, under Host: runtime/features.cpp)
        c.online_features = "Online"; // (the ping, the input delay and the names on the screen: frontend/online.h)
        c.online_intro = "Join a match, type a friend's code, or invite someone from the waiting room.";
        return c;
    }();
    return about;
}
#endif
