// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; its shape is cps2recomp's.
//
// What naomicomp tells the launcher the recomp ports share (recomp-common/launcher/src/launcher.h): for each game,
// the words for its ROM set, the check of the player's (read and checked by checksum, the M1 board's mask worked
// out, the GD-ROM image read, as the game does), and what the game is started with; and, built as the collection
// (LAUNCHER_COLLECTION), every game in games/ under one launcher.
#include "launcher.h"
#include "../../../recomp-common/launcher/src/set_words.h"

#include "../../port/bindings.h"
#include "../../assets/icon/icon_png.h"
#include "../../port/netplay.h"
#include "../../port/replay_head.h"
#include "../../recomp-common/i18n.h"
#include "../../../frontend/kept_name.h"
#include "../../runtime/own_shader.h"
#include "../../runtime/set_check.h"
#include "archive.h"

#include <cctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

#ifdef LAUNCHER_COLLECTION
// The matches a game kept (port/match_replay.h), for the Tools tab
std::vector<launcher::SavedReplay> KeptReplays(const std::filesystem::path &saves) {
    std::vector<launcher::SavedReplay> list;
    std::error_code error;
    for (std::filesystem::directory_iterator it(saves / "replays", error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() != port::kReplayExtension) {
            continue;
        }
        std::ifstream in(it->path(), std::ios::binary);
        std::vector<uint8_t> bytes(port::kReplayHeadMost);
        in.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        bytes.resize(static_cast<size_t>(in.gcount()));
        port::ReplayIn from(bytes);
        port::ReplayHead head;
        std::string why;
        if (!port::ReadReplayHead(from, head, why)) {
            continue;
        }
        launcher::SavedReplay one;
        one.path = it->path();
        one.when = head.when;
        const std::string not_played = port::WhyNotPlayed(head), note = port::PlayedNote(head);
        one.playable = not_played.empty();
        one.detail = port::ReplayTitle(head);
        if (const std::string &words = one.playable ? note : not_played; !words.empty()) {
            one.detail += "\n" + std::string(recomp::i18n::Tr(words.c_str()));
        }
        // (Save all replays' own can be kept: frontend/kept_name.h)
        const auto text = it->path().stem().u8string();
        const std::string stem(text.begin(), text.end());
        if (const std::string other = port::KeptOther(stem); !other.empty()) {
            one.other = it->path().parent_path() / std::filesystem::u8path(other + port::kReplayExtension);
        }
        one.kept = !port::KeptName(stem);
        one.removable = true;
        list.push_back(std::move(one));
    }
    return list;
}
#endif

// A game's description, from its game.cfg
launcher::Description describe_game(const char *config, const char *id) {
    auto get = [config](const char *key) { return naomicomp::GameConfigValueIn(config, key); };
    // (the words are kept for as long as the launcher runs)
    static std::deque<std::string> words;
    auto keep = [](std::string s) { return words.emplace_back(std::move(s)).c_str(); };
    const std::string disc = get("gdrom");
    const std::string discWhere = disc.empty() ? std::string() : ", with the game's GD-ROM image at " + disc + " in the same folder";
    const std::string set = get("rom_set"), name = get("rom_name");

    launcher::Description d;
    d.original = "in the arcade";
    d.icon_png = kIconPng; // (assets/icon: the window's and the top bar's)
    d.icon_png_size = kIconPngSize;
    d.file_heading = "ROM SET";
    // (the launcher shows only what is set before a game starts: port/main.cpp's Arcade monitor features are marked
    // kFeatureLauncher; the board's own settings are a card on each game's page, everything else is the in-game
    // menu's; the in-game menu's look: tabs along the top, the games as a grid)
    d.launcher_features_only = true;
    d.board_category = "Board";
    d.features_name = "Settings";
    d.layout = launcher::Description::Layout::Tabs;
    d.file_intro = keep("Choose your own copy of the game: the arcade ROM set " + set + ".zip or .7z (" + name +
                        ")" + discWhere +
                        ". Only this version works. (No BIOS is needed.) The files stay where they are: the launcher only reads them.");
    d.file_empty = keep("None chosen. Drop " + set + ".zip or .7z here, or choose it." + (disc.empty() ? "" : " Its disc, " + disc + ", goes in the same folder."));
    d.file_not_set_up = "No ROM set yet. Choose it in MARE.";
    d.file_filter = {"ROM set (zip or 7z)", "zip;7z"};
    d.file_key = "rom";
    // The set's zip (a NAOMI or Atomiswave BIOS set beside it is read when there, never needed). Only ever read.
    d.check = [config, set, name, discWhere](const std::string &path) {
        launcher::FileCheck check;
        std::error_code error;
        if (path.empty() || !std::filesystem::exists(path, error)) {
            check.message = "It isn't there any more.";
            return check;
        }
        std::string message;
        if (naomicomp::CheckNaomiSetFor(config, path, message)) {
            check.result = launcher::FileCheck::Result::Good;
            check.message = name;
        } else {
            check.message = "Not usable: " + launcher::refusal_words(path, message) + ". This port needs the set " + set + " (" + name +
                            ")" + discWhere + ". Other versions of the game will not work.";
        }
        return check;
    };
    d.check_on_thread = true; // (reading the set, working out the M1 board's mask or deciphering the disc's game takes a moment)
    // (the set's, then its parent's: a merged set, or a split one whose every file is the parent's)
    d.candidates = [set, parents = get("rom_parent")](const std::filesystem::path &folder) {
        std::vector<std::filesystem::path> paths;
        std::istringstream names(set + " " + parents);
        std::string one;
        while (names >> one) {
            for (const std::string &ending : recomp::ArchiveEndings()) {
                paths.push_back(folder / (one + ending));
            }
        }
        return paths;
    };
    const bool ownWords = get("word_lists") == "yes"; // (its words are the player's to choose: words.ini in its folder)
    d.arguments = [ownWords](const launcher::Launch &launch) {
        std::vector<std::string> args = {"--roms", launch.file, "--settings", (launch.folder / "settings.ini").string(),
                                         "--saves", (launch.folder / "saves").string()};
        if (ownWords) {
            args.insert(args.end(), {"--player-files", launch.folder.string()});
        }
        if (launch.on("fullscreen")) {
            args.push_back("--fullscreen");
        }
        return args;
    };
    d.saves_folder = true;
    // (the custom soundtrack's files, for a game.cfg that says it has one: port/soundtrack.h)
    if (get("soundtrack") == "yes") {
        d.folders = {{"soundtrack", "Custom soundtrack",
                      "Your own music for this game. None chosen: the game's soundtrack folder is used.",
                      "--soundtrack"}};
    }
    d.display = {{"fullscreen", "Full screen", "F11 switches while playing.", false, nullptr, true}};
    // (the Shader's Your own: the player's presets, in the shaders folder every game shares, beside launcher.ini)
    d.own_shaders = {"shader", naomicomp::kYourOwnShader};
    d.bindings = port::MakeBoundTable(2, get("buttons"), get("pad_buttons"), get("pad_rewind")).table;
    d.controls_heading = "WHILE PLAYING";
    d.controls = {{"Keys", "Esc, F1, the left stick's click, or Start and Select together: the in-game menu (training mode, save "
                           "states, speed, features, coin, reset, quit)   Backspace or a gamepad's left shoulder: start over "
                           "(training)   F5 / F9: save and load a state   P: pause   O: a frame on   "
                           "Tab: your controls work player 2   F2: operator's test switch   F3: service   F11: full screen. "
                           "Gamepads: the Controllers page says which is which player's; the rest go to players 1 and 2 "
                           "in the order they were connected."}};
    // Online play (port/netplay.h): hosting and joining, by a code or an address, the lobby and the waiting room, on a
    // page of their own after Game (the service's lobby naomicomp's own: Netplay::kLobbyProtocol)
    if (get("maple_keyboards").empty() && get("players") != "1") { // (typed keys are not sent, and a game for one player has nobody to play it with)
        d.online = {"--host", "--join", naomicomp::Netplay::kDefaultPort, true,
                    "Two players, each on their own machine with the game, anywhere: one hosts and gives the other the code their game "
                    "shows; the other joins with it. The match has the host's settings (free play and widescreen) and starts from "
                    "the board's start-up. In a fighting game the host can turn training on for both. Rollback keeps it smooth."};
        d.online.lobby = keep(std::string(naomicomp::Netplay::kService) + "/v1/lobby/" + id + "?protocol=" +
                              std::to_string(naomicomp::Netplay::kLobbyProtocol));
        d.online.list_argument = "--net-list";
        d.online.delay_argument = "--net-delay"; // (0-8, each player's own)
        d.online.delay_own = true;
        d.online.delay_default = 0; // (port/netplay.h kDefaultDelay; a player's own choice is kept)
        d.online.name_argument = "--net-name";
        d.online.invite_argument = "--net-invite";
        d.online.invite_name_argument = "--net-invite-name";
        d.online.watch_argument = "--watch";               // (the lobby's Watch: a match going on, its host allowing it)
        d.online.spectators_argument = "--net-spectators"; // (Allow spectators, hosting: off unless the player turns it on)
        d.online.room = keep(std::string(naomicomp::Netplay::kService) + "/v1/room");
        d.online.room_protocol = naomicomp::Netplay::kLobbyProtocol;
        d.online.game = id;
        d.online_page = true;
    }
    return d;
}

} // namespace

const launcher::Description &launcher::describe() {
    static const std::string id = naomicomp::GameConfigValueIn(naomicomp::BuiltInGameConfigText(), "id");
    static const Description about = describe_game(naomicomp::BuiltInGameConfigText(), id.c_str());
    return about;
}

#ifdef LAUNCHER_COLLECTION
const launcher::Collection &launcher::describe_collection() {
    static const Collection about = [] {
        Collection c;
        c.subtitle = "NAOMI and Atomiswave arcade games, native";
        c.intro = "Each game needs your own copy of it: its arcade ROM set (and, for a GD-ROM game, its disc image beside it); the "
                  "board's BIOS is not needed. Show the launcher the folder you keep them in, or drop a set (or the folder) on this "
                  "window. The sets stay where they are: the launcher only reads them.\n\n"
                  "While playing, Esc or F1 on the keyboard, or the left stick's click (or Start and Select together) on a gamepad, "
                  "opens the in-game menu; its Training tab starts a training session.";
        c.find_title = "Look in a folder";
        c.find_detail = "Finds each game's ROM set in a folder of them, and in the folders inside it, by the set's name (mvsc2.zip or mvsc2.7z, say).";
        static std::deque<std::string> words;
        std::vector<std::string> sideArt; // (the games whose game.cfg names a picture to make)
        for (const naomicomp::GameEntry &game : naomicomp::AllGames()) {
            if (!naomicomp::GameConfigValueIn(game.config, "side_art_1").empty()) {
                sideArt.push_back(game.id);
            }
            const char *name = words.emplace_back(naomicomp::GameConfigValueIn(game.config, "name")).c_str();
            std::string env = std::string(game.id) + "_HOME";
            for (char &ch : env) {
                ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
            }
            const char *home = words.emplace_back(env).c_str();
            c.games.push_back({game.id, name, game.id, home, describe_game(game.config, game.id), nullptr});
            // (the Library's Genre filter: game.cfg's `genre` where it has one; Dolphin Blue, Ikaruga and Senko no Ronde are
            // shooters, the rest fighting games)
            const std::string id = game.id;
            const std::string genre = naomicomp::GameConfigValueIn(game.config, "genre");
            c.games.back().genre = !genre.empty() ? words.emplace_back(genre).c_str()
                                 : id == "dolphin" || id == "ikaruga" || id == "senko" ? "Shoot-'em-up" : "Fighting";
            // (its sort and its filters: when it came out, the board it ran on, its series; another region's disc is
            // folded into the game's tile, chosen in its Version list)
            const auto value = [&](const char *key) -> const char * {
                const std::string text = naomicomp::GameConfigValueIn(game.config, key);
                return text.empty() ? nullptr : words.emplace_back(text).c_str();
            };
            c.games.back().released = value("released");
            c.games.back().series = value("series");
            c.games.back().version_of = value("version_of");
            c.games.back().homebrew = naomicomp::GameConfigValueIn(game.config, "homebrew") == "1"; // (made by players: the Category filter)
            c.games.back().cover_name = value("cover"); // (its flyers, at covers_url below or a whole address: Pictures > Cover)
            c.games.back().hardware = naomicomp::GameConfigValueIn(game.config, "system") == "atomiswave" ? "Atomiswave" : "NAOMI";
            // (on a CRT its last screen is saved as the board sends it, on its side: stood up where the launcher shows it)
            const std::string rotate = naomicomp::GameConfigValueIn(game.config, "rotate");
            c.games.back().upright_turn = rotate == "90" ? 90 : rotate == "270" ? 270 : 0;
        }
        c.bindings = c.games.front().description.bindings;
        // (the Library's covers, Pictures > Cover: each game's flyer, downloaded by the player's launcher from the libretro
        // project's thumbnails the first time; none is in this repository or its releases. The Atomiswave games' are in
        // another of its repositories, named in their game.cfg by the whole address)
        c.covers_url = "https://raw.githubusercontent.com/libretro-thumbnails/Sega_-_Naomi/main/Named_Boxarts/";
        c.covers_from = "the libretro project's arcade flyers";
        c.file_name = "ROM set";
#ifndef __ANDROID__
        c.title_picture = "side-art/title.png"; // (made by Make side art, below: the Library's pictures may be the titles)
        // (the scene diorama, tools/diorama: shipped beside the games, opened in the browser)
        c.tools = {{"Scene diorama",
                    "Opens the scene viewer by itself in your browser, for a scene's folder from elsewhere: choose it there, or drop it on the page.",
                    "Open diorama", "diorama.html"},
                   // (side art, every game's at once: port/side_art.h; each game run unseen, --make-side-art-here)
                   {"Side art",
                    "Makes every game's title picture from your ROM sets, two games at a time: each game is run unseen up to its "
                    "title screen, which takes a minute or so, and the picture kept. A game whose picture is made already, or that "
                    "has none, is passed over. The titles can be the Library's pictures: Filter & Sort > Pictures > Title screen.",
                    "Make side art", nullptr, {"--make-side-art-here"}, 2, 2, sideArt}};
#endif
        // (every game's saved scenes and clips, each opened in the diorama)
        c.scene_viewer = "diorama.html";
        c.scenes_hint = "Save one in a game: the in-game menu's Capture tab has Save scene and Record clip. They open in your browser as "
                        "3D cut-outs, to turn, pull apart and photograph.";
        // (the matches each game kept: port/match_replay.h)
        c.replays = KeptReplays;
        c.replay_argument = "--match-replay";
        c.replays_hint = "Turn on Save all recordings in a game's menu, under Recordings.";
        c.online_features = "Online"; // (the names, the ping and the input delay on the picture: port/main.cpp)
        c.online_host_features = "online_first_to"; // (the set's format, under Host: port/first_to.h)
        // (online play's lobby, every game's, the codes and the waiting room: naomicomp's own, Netplay::kLobbyProtocol)
        static const std::string lobby = std::string(naomicomp::Netplay::kService) + "/v1/lobby?protocol=" +
                                         std::to_string(naomicomp::Netplay::kLobbyProtocol);
        static const std::string lookup = std::string(naomicomp::Netplay::kService) + "/v1/code/";
        static const std::string room = std::string(naomicomp::Netplay::kService) + "/v1/room";
        c.lobby = lobby.c_str();
        c.code_lookup = lookup.c_str();
        c.room = room.c_str();
        c.room_protocol = naomicomp::Netplay::kLobbyProtocol;
        c.online_intro = "Play someone on another machine: join a match a player is hosting, or host one in any of your games for others to "
                         "join, or invite someone from the waiting room. A game's own page has its Online card too, for a match with a code "
                         "or an address.";
        // (where the players talk: the README's Discord link, at the top of the Online page)
        c.community_url = "https://discord.gg/cyVJBEgvbE";
        c.community_title = "Join us on Discord";
        c.community_detail = "Find players for a match, tell us what to fix or add, and hear about new versions first.";
        c.community_button = "Open Discord";
        return c;
    }();
    return about;
}
#endif
