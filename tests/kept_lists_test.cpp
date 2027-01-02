// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The player's collections and saved views as files (launcher/src/kept_lists.h): read back as written, nothing unknown lost.
#include "../launcher/src/kept_lists.h"

#include <iostream>

using namespace mare::lists;

static int faults = 0;
#define CHECK(what)                                                                                                                                                                                    \
    do {                                                                                                                                                                                               \
        if (!(what)) {                                                                                                                                                                                 \
            std::cerr << "kept_lists_test:" << __LINE__ << ": " #what "\n";                                                                                                                            \
            faults++;                                                                                                                                                                                  \
        }                                                                                                                                                                                              \
    } while (0)

static void put(const fs::path &path, const std::string &text) { std::ofstream(path, std::ios::binary) << text; }
static std::string get(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

int main(int argc, char **argv) {
    const fs::path home = argc > 1 ? argv[1] : "kept_lists_work", folder = home / kFolder;
    fs::remove_all(home);
    Store store;
    store.load(home); // (no folder yet)
    CHECK(store.all.empty() && !fs::exists(folder));

    List friday;
    friday.name = "Friday \"night\" \xea\xb2\xa9\xed\x88\xac \\ 1";
    friday.sort = "own";
    friday.games = {"tekken3", "garou"};
    const std::string a = store.add(friday);
    List again = friday;
    const std::string b = store.add(again);
    List view;
    view.view = true;
    view.name = "\xec\x8a\x88\xed\x8c\x85"; // (no letter a file's name takes)
    view.search = "cave";
    view.in["g"] = {"Fighting", "Shoot 'em up"};
    view.in["s"] = {};
    view.out["y"] = {"1990s"};
    view.sort = "released";
    view.back = view.home = true;
    const std::string v = store.add(view);
    CHECK(!a.empty() && !b.empty() && !v.empty() && a != b);

    Store other;
    other.load(home);
    CHECK(other.all.size() == 3 && other.all[0].id == a && other.all[1].id == b && other.all[2].id == v);
    CHECK(other.find(a)->name == friday.name && other.find(a)->games == friday.games && !other.find(a)->view && other.find(a)->sort == "own");
    const List &read = *other.find(v);
    CHECK(read.view && read.name == view.name && read.search == "cave" && read.in.size() == 1 && read.in.at("g") == view.in["g"] && read.out == view.out && read.sort == "released" && read.back && read.home && !read.rail);

    // The order: among its own kind only
    CHECK(other.beside(a, -1).empty() && other.beside(a, 1) == b && other.beside(b, 1).empty() && other.beside(v, -1).empty());
    CHECK(other.move(a, 1) && !other.move(a, 1));
    store.load(home);
    CHECK(store.all[0].id == b && store.all[1].id == a && store.all[2].id == v);

    // Put where the player dragged them, both kinds together; one that isn't named keeps its place
    CHECK(store.arrange({{v, 1}, {a, 2}, {b, 3}}));
    other.load(home);
    CHECK(other.all[0].id == v && other.all[1].id == a && other.all[2].id == b && other.find(v)->in.at("g") == view.in["g"]);
    CHECK(store.arrange({{b, 0}}) && store.all[0].id == b && store.all[1].id == v);

    // Games in and out; one this build doesn't have stays
    store.find(a)->put("later-game", true);
    store.find(a)->put("later-game", true);
    store.find(a)->put("garou", false);
    CHECK(store.save(*store.find(a)));
    other.load(home);
    CHECK((other.find(a)->games == std::vector<std::string>{"tekken3", "later-game"}));

    // What a later version put there is written back; what can't be read is left alone and its name not used
    put(folder / "collection-later.json", R"({"name": "Later", "kind": "collection", "games": ["x"], "picture": {"file": "a.png", "at": [1, -2.5e3, null, true]}, "sort": "colour"})");
    put(folder / "collection-broken.json", "{\"name\": \"Bro");
    put(folder / "smart.json", R"({"name": "Smart", "kind": "smart"})");
    store.load(home);
    CHECK(store.all.size() == 4);
    List *later = store.find("collection-later");
    CHECK(later && later->sort == "colour");
    if (later) {
        later->name = "Renamed";
        CHECK(store.save(*later));
        const std::string text = get(folder / "collection-later.json");
        CHECK(text.find("-2.5e3, null, true") != std::string::npos && text.find("a.png") != std::string::npos && text.find("colour") != std::string::npos && text.find("Renamed") != std::string::npos);
    }
    List broken;
    broken.name = "Broken";
    CHECK(store.add(broken) == "collection-broken-2" && get(folder / "collection-broken.json") == "{\"name\": \"Bro" && fs::exists(folder / "smart.json"));

    CHECK(store.remove(b) && !fs::exists(folder / (b + ".json")) && !store.find(b) && store.find(a));
    for (const auto &one : fs::directory_iterator(folder)) {
        CHECK(one.path().extension() == ".json"); // (nothing half-written left)
    }
    // A folder that can't be written: said, and nothing half added
    put(home / "file", "");
    Store shut;
    shut.load(home / "file");
    CHECK(shut.add(friday).empty() && shut.all.empty());
    if (!faults) {
        std::cout << "kept_lists_test: passed\n";
    }
    return faults != 0;
}
