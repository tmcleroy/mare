// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// A player's things copied from one of the apps of before (launcher/src/player_import.h): all of it comes, nothing of theirs in
// MARE is lost, the app's folder stays as it was, and a backup puts MARE back.
#include "../launcher/src/player_import.h"

#include <iostream>

using namespace mare;
using import::Game;
namespace fs = std::filesystem;

static int faults = 0;
#define CHECK(what)                                                                                                                                                                                    \
    do {                                                                                                                                                                                               \
        if (!(what)) {                                                                                                                                                                                 \
            std::cerr << "player_import_test:" << __LINE__ << ": " #what "\n";                                                                                                                         \
            faults++;                                                                                                                                                                                  \
        }                                                                                                                                                                                              \
    } while (0)

static void put(const fs::path &path, const std::string &text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}
static std::string get(const fs::path &path) { return backup::ReadAll(path); }
static std::map<std::string, std::string> all(const fs::path &folder) {
    std::map<std::string, std::string> files;
    for (const auto &one : fs::recursive_directory_iterator(folder)) {
        if (one.is_regular_file() && one.path().string().find("Backups") == std::string::npos) {
            files[fs::relative(one.path(), folder).generic_string()] = get(one.path());
        }
    }
    return files;
}

int main(int argc, char **argv) {
    const fs::path work = fs::absolute(argc > 1 ? argv[1] : "player_import_work");
    fs::remove_all(work);
    const fs::path home = work / "MARE", app = work / "Spelunkomp", roms = work / "roms";
    const auto game = [&](const char *id, const char *name) { return Game{id, name, home / "Games" / name}; };
    const std::vector<Game> games = {game("ket", "Ketsui"), game("ddp2", "Bee Storm"), game("futari", "Futari"), game("tekken", "Tekken")};
    put(roms / "ket.zip", "k");
    put(roms / "ddp2.zip", "d");
    put(roms / "futari-here.zip", "f");
    put(roms / "futari.zip", "f");

    put(app / "launcher.ini", "[game.ket]\nrom=" + (roms / "ket.zip").string() + "\n\n[game.ddp2]\nrom=" + (roms / "ddp2.zip").string() + "\n[game.futari]\nrom=" + (roms / "futari.zip").string() +
                                  "\n[game.guwange]\nrom=/x/guwange.zip\n[video.ket]\nfullscreen=1\n[video]\nfullscreen=0\nvsync=1\n[covers]\nket=3\nguwange=2\n"
                                  "[launcher]\nlanguage=ko\nsort=released\npreset_chosen.ket=1\n[games]\nfavorites=guwange ket tekken\nversion.ket=ddp2\nversion.guwange=x\norder=ket\n"
                                  "[online]\nname=Player\nroom=secret\ncountry=US\n");
    put(app / "Games/Ketsui/settings.ini", "[features]\npreset=custom\nshader=3\n");
    put(app / "Games/Ketsui/saves/state1.bin", "state");
    put(app / "Games/Ketsui/saves/replays/a.rep", "replay");
    put(app / "Games/Ketsui/saves/exports/scenes/one/picture.png", "scene");
    put(app / "Games/Ketsui/logs/a.log", "log");
    put(app / "Games/Bee Storm/settings.ini", "theirs");
    put(app / "Games/Bee Storm/saves/state1.bin", "theirs");
    put(app / "Games/Bee Storm/saves/state2.bin", "theirs");
    put(app / "Games/Guwange/settings.ini", "not in MARE");
    put(app / "covers/ket.png", "my cover");
    put(app / "covers/ddp2.png", "theirs");
    put(app / "covers/guwange.png", "not in MARE");
    put(app / "covers/downloaded/ket.png", "downloaded");
    put(app / "shaders/mine/a.slangp", "shader");
    const auto old = fs::file_time_type::clock::now() - std::chrono::hours(1000);
    fs::last_write_time(app / "Games/Ketsui/saves/replays/a.rep", old);

    // MARE: Ketsui never played (only its settings.ini, as MARE writes one), Bee Storm played
    put(home / "launcher.ini", "[game.ddp2]\nrom=/gone/ddp2.zip\n[game.futari]\nrom=" + (roms / "futari-here.zip").string() +
                                   "\n[video]\nfullscreen=1\n[games]\nfavorites=futari\n[online]\nname=Nimble Walrus 67\nname_auto=1\nroom=mine\n[mare]\nlook=dark\n");
    put(home / "Games/Ketsui/settings.ini", "[features]\npreset=enhanced\n");
    put(home / "Games/Bee Storm/settings.ini", "ours");
    put(home / "Games/Bee Storm/saves/state1.bin", "ours");
    put(home / "covers/mine/ddp2.png", "ours");
    const auto theirs_before = all(app), ours_before = all(home);

    backup::Where where;
    where.home = home;
    where.build = where.version = "test";
    where.launcher = true;

    // What is offered
    auto found = import::Find({work, work}, games);
    CHECK(found.size() == 1 && found[0].name == "Spelunkomp" && found[0].here == 3 && found[0].not_yet == 1);
    CHECK(import::Chosen(app, games).size() == 1 && import::Chosen(work, games).size() == 1 && import::Chosen(roms, games).empty());
    CHECK(!import::Run(where, games).asked); // (none asked for)

    // One with no room, and one under a running game: nothing changes
    CHECK(import::Ask(home, app));
    backup::TestRoom() = 1000;
    import::Done done = import::Run(where, games);
    CHECK(done.asked && !done.ok && done.problem == backup::kNoRoom && all(home) == ours_before);
    backup::TestRoom() = 0;
    {
        backup::Playing playing;
        playing.Hold(home);
        CHECK(import::Ask(home, app));
        done = import::Run(where, games);
        CHECK(!done.ok && done.problem == backup::kPlayed && all(home) == ours_before);
    }
    import::Take(home);

    CHECK(import::Ask(home, app));
    done = import::Run(where, games);
    CHECK(done.ok && done.name == "Spelunkomp" && done.games == 3 && done.kept == 1);
    const import::Done said = import::Take(home);
    CHECK(said.ok && said.games == done.games && said.files == done.files && said.kept == 1 && said.name == done.name && !import::Take(home).asked);
    CHECK(all(app) == theirs_before);

    CHECK(get(home / "Games/Ketsui/settings.ini") == "[features]\npreset=custom\nshader=3\n");
    CHECK(get(home / "Games/Ketsui/saves/state1.bin") == "state" && get(home / "Games/Ketsui/saves/replays/a.rep") == "replay");
    CHECK(get(home / "Games/Ketsui/saves/exports/scenes/one/picture.png") == "scene" && !fs::exists(home / "Games/Ketsui/logs"));
    CHECK(fs::last_write_time(home / "Games/Ketsui/saves/replays/a.rep") - old < std::chrono::seconds(2));
    CHECK(get(home / "Games/Bee Storm/settings.ini") == "ours" && get(home / "Games/Bee Storm/saves/state1.bin") == "ours" && get(home / "Games/Bee Storm/saves/state2.bin") == "theirs");
    CHECK(get(home / "covers/ket.png") == "my cover" && !fs::exists(home / "covers/ddp2.png") && get(home / "covers/mine/ddp2.png") == "ours");
    CHECK(!fs::exists(home / "covers/guwange.png") && !fs::exists(home / "covers/downloaded") && !fs::exists(home / "Games/Guwange"));
    CHECK(get(home / "shaders/mine/a.slangp") == "shader");

    recomp::Ini ini(home / "launcher.ini");
    ini.load();
    CHECK(ini.get("game.ket", "rom") == (roms / "ket.zip").string() && ini.get("game.ddp2", "rom") == (roms / "ddp2.zip").string());
    CHECK(ini.get("game.futari", "rom") == (roms / "futari-here.zip").string() && !ini.has("game.guwange", "rom"));
    CHECK(ini.get("video.ket", "fullscreen") == "1" && ini.get("video", "fullscreen") == "1" && ini.get("video", "vsync") == "1");
    CHECK(ini.get("covers", "ket") == "3" && !ini.has("covers", "guwange"));
    CHECK(ini.get("launcher", "language") == "ko" && !ini.has("launcher", "sort") && ini.get("launcher", "preset_chosen.ket") == "1" && !ini.has("launcher", "preset_chosen.ddp2"));
    CHECK(ini.get("games", "favorites") == "futari ket tekken" && ini.get("games", "version.ket") == "ddp2" && !ini.has("games", "version.guwange") && !ini.has("games", "order"));
    CHECK(ini.get("online", "name") == "Player" && ini.get("online", "name_auto").empty() && ini.get("online", "room") == "mine" && ini.get("online", "country") == "US");
    CHECK(ini.get("mare", "look") == "dark");

    // Again: nothing more, and what was changed in MARE since stays
    put(home / "Games/Ketsui/settings.ini", "changed in MARE");
    CHECK(import::Ask(home, app));
    done = import::Run(where, games);
    CHECK(done.ok && done.files == 0 && done.kept == 2 && get(home / "Games/Ketsui/settings.ini") == "changed in MARE");
    import::Take(home);

    // The backup made before the first one: MARE's settings and saves as they were
    const auto kept = backup::List(home);
    CHECK(kept.size() == 2 && kept.back().kind == "import");
    CHECK(backup::AskRestore(home, kept.back().name, backup::kEverything));
    CHECK(backup::DoRestore(where, {}).ok);
    for (const auto &[path, text] : ours_before) {
        CHECK(path.rfind("covers/", 0) == 0 || get(home / path) == text);
    }
    CHECK(!fs::exists(home / "Games/Ketsui/saves/state1.bin"));

    // An app's folder gone by then
    CHECK(import::Ask(home, work / "Neogecomp"));
    done = import::Run(where, games);
    CHECK(!done.ok && done.problem == import::kNotThere);

    fs::remove_all(work);
    std::cout << (faults ? "player_import_test: FAILED\n" : "player_import_test: ok\n");
    return faults ? 1 : 0;
}
