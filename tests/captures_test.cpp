// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The videos and pictures a game saved, as the Captures page lists them (launcher/src/captures.h).
#include "../launcher/src/captures.h"

#include <fstream>
#include <iostream>
#include <map>

using namespace mare::captures;

static int faults = 0;
#define CHECK(what)                                                                                                                                                                                    \
    do {                                                                                                                                                                                               \
        if (!(what)) {                                                                                                                                                                                 \
            std::cerr << "captures_test:" << __LINE__ << ": " #what "\n";                                                                                                                              \
            faults++;                                                                                                                                                                                  \
        }                                                                                                                                                                                              \
    } while (0)

int main(int argc, char **argv) {
    const fs::path saves = argc > 1 ? argv[1] : "captures_work";
    fs::remove_all(saves);
    CHECK(List(saves).empty()); // (no folder yet)
    for (const char *file : {"videos/one.mp4", "videos/two.MP4.part", "videos/notes.txt", "screenshots/shot.png", "screenshots/.DS_Store", "exports/scene-viewer.html",
                             "exports/Mai A80/frame 00.png", "exports/Mai A80/frame 01.png", "exports/Mai A80/Mai A80.png", "exports/Mai A80/Mai A80.gif", "exports/Mai A80/animation.json",
                             "exports/pictures/sub/a.png", "exports/pictures/b.png", "exports/empty/readme.txt", "exports/loose.GIF",
                             "exports/scenes/s/picture.png", "exports/stages/t/stage.png", "exports/replays/r.bin", "side-art/left.png"}) {
        fs::create_directories((saves / file).parent_path());
        std::ofstream(saves / file) << "x";
    }
    std::map<std::string, Made> by;
    for (const Made &one : List(saves)) {
        CHECK(by.emplace(one.name, one).second && one.when > 0);
    }
    CHECK(by.size() == 6);
    CHECK(by["one"].kind == Made::Video && by["one"].shows.empty());
    CHECK(by["shot"].kind == Made::Picture && by["shot"].shows == by["shot"].path && !by["shot"].gif);
    CHECK(by["loose"].gif && by["loose"].shows.empty());
    const Made &mai = by["Mai A80"];
    CHECK(mai.kind == Made::Folder && mai.pictures == 4 && mai.gif && mai.opens.filename() == "Mai A80.gif" && mai.shows.filename() == "Mai A80.png");
    CHECK(by["pictures"].pictures == 1 && by["pictures"].opens == by["pictures"].path && by["sub"].pictures == 1);
    CHECK(Address("/a b/\xc3\xa9#.png") == "file:///a%20b/%C3%A9%23.png" && Address("C:/x.png") == "file:///C:/x.png");
    if (!faults) {
        std::cout << "captures_test: passed\n";
    }
    return faults != 0;
}
