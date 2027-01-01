// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Installing one game's program (MARE's translation of it, never a ROM), and keeping the ones installed up to date: docs/UPDATES.md.
// A program is a range of the release's archive, where update-<platform>.txt says it is, so nothing is published for it alone.
// It comes from the release the launcher itself is of: the two are made together.
//
// Where programs are: beside the launcher, but for a Mac app, whose signature lists every file in it: one added or removed
// breaks it. There they go in Programs/ in the player's folder, and are told where the app is (frontend/app_version.h, AppBase).
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "update.h"

namespace mare::programs {

namespace fs = std::filesystem;
using Entry = launcher::Updater::Entry;

// A release's list, and where its archive is
struct List {
    launcher::Updater::Manifest manifest;
    std::string archive;
    // A program in it, by its name without .exe; or nullptr
    const Entry *find(const std::string &exe) const;
};

// A listed file's program ("tekken3"), or "" for anything else (the launcher, a library, a text)
std::string program_of(const Entry &entry);

struct Progress {
    std::atomic<uint64_t> got{0}, size{0};
    std::atomic<bool> cancel{false};
};
enum class Came { Installed, Canceled, Failed };
struct Result {
    Came came = Came::Failed;
    std::string why; // (Failed: for the player, in their language)
};

// What a download of `bytes` is called: "8 MB"
std::string megabytes(uint64_t bytes);

// The list of version `version`'s release (RECOMP_UPDATE_RELEASES: another list of releases, for tests). "" or why not
std::string fetch_list(const std::string &repo, const std::string &version, List &list);
// One program, put at `target` whole or not at all. What has come is kept in `parts` when it is stopped or fails, and the next
// try goes on from there
Result install(const List &list, const Entry &entry, const fs::path &target, const fs::path &parts, Progress &progress);

// At the launcher's start, before anything looks for a program: `home`, the player's folder; `beside`, the launcher's own. What
// an update brought for Programs/ is put in place
void begin(const fs::path &home, const fs::path &beside, const std::string &version);
fs::path folder(); // where programs are installed
fs::path parts();  // where unfinished ones are kept
// Whether this one may be removed (not one inside a Mac app)
bool removable(const fs::path &program);

// The launcher's updates: games that aren't installed are left out. `exes`: every game's program in this version
void set_updater(launcher::Updater &updater, const std::string &repo, std::vector<std::string> exes);
// Before an update's files are put in place: the programs in Programs/ that it changes, downloaded and kept for the new
// version's start. "" or why not
std::string before_update();
// One at a time: an update and a program being installed
std::atomic<bool> &installing();

} // namespace mare::programs
