// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The launcher's part of the backups of the player's settings and saves (frontend/player_backup.h): made before it reads
// anything and before an update, said when one can't be, and put back from the Tools page. A restore is only asked for here:
// the launcher starts again, and does it before it has read what is put back.
#include "backups.h"

#include "../../frontend/backup_start.h"
#include "../../recomp-common/folders.h"
#include "app.h"
#include "front.h"
#include "game_mode.h"
#include "layout.h"
#include "player_import.h"
#include "launcher.h"
#ifdef LAUNCHER_UPDATE_REPO
#include "program_install.h"
#endif
#include "ui.h"

#include <cstdlib>
#include <mutex>
#include <set>

using recomp::Tr;
using recomp::i18n::TrFormat;
using ui::Kind;
using ui::px;
namespace backup = mare::backup;

namespace {

struct State {
    backup::Where where;
    backup::Result made;
    backup::Restored restored;
    std::string waiting; // (a game whose earlier folder is left for later)
    bool dismissed = false;
    // The Tools page's
    std::vector<backup::Kept> list;
    bool known = false, open = false, armed = false;
    std::string chosen, problem;
    uint64_t listed = 0; // (when the list was read)
    uint64_t looked = 0; // (when for a game run by another program)
    bool played = false;
    int what = 0;
    // The import's (player_import.h)
    mare::import::Done imported;
    std::vector<mare::import::Game> games;
    std::vector<std::filesystem::path> places; // (where the apps' folders are looked for)
    std::vector<mare::import::Source> apps;
    bool apps_known = false;
    std::filesystem::path apps_in;    // (a folder the player chose, in place of those)
    std::string armed_app, app_problem;
    std::mutex picking;
    std::string picked; // (by the system's dialog, on a thread of its own)
};
State &the() {
    static State state;
    return state;
}

std::string url_of(const std::filesystem::path &folder) {
    std::string url = "file://", path = folder.generic_u8string();
    url += path.empty() || path[0] != '/' ? "/" : "";
    for (const unsigned char c : path) {
        char escaped[4];
        std::snprintf(escaped, sizeof escaped, "%%%02X", c);
        url += std::isalnum(c) || std::strchr("/-_.~:", c) ? std::string(1, static_cast<char>(c)) : escaped;
    }
    return url;
}

std::string when_of(const backup::Kept &one) { // ("2026-12-27 18:20")
    std::string text = one.when.substr(0, 16);
    std::replace(text.begin(), text.end(), '.', ':');
    return text;
}

// The system's folder for apps' things, in which each app has its own (named without asking SDL, which would make one)
std::filesystem::path apps_folder() {
    const auto of = [](const char *name) {
        const char *value = std::getenv(name);
        return std::filesystem::u8path(value ? value : "");
    };
#if defined(_WIN32)
    const wchar_t *roaming = _wgetenv(L"APPDATA");
    return roaming ? std::filesystem::path(roaming) : std::filesystem::path();
#elif defined(__APPLE__)
    return of("HOME") / "Library" / "Application Support";
#else
    return of("XDG_DATA_HOME").empty() ? of("HOME") / ".local/share" : of("XDG_DATA_HOME");
#endif
}

// (MARE_TRY_RESTORE: tools/release/try_backup.sh presses Restore in the mode for pictures, where buttons that leave it do nothing)
// The launcher anew, and this one gone at once: nothing it holds is written over what the new one puts back
void start_again(const std::filesystem::path &program_folder) {
#ifdef _WIN32
    const char *name = LAUNCHER_GAME_EXE "-launcher.exe";
#else
    const char *name = LAUNCHER_GAME_EXE "-launcher";
#endif
    const std::string program = (program_folder / name).u8string();
    const char *args[] = {program.c_str(), nullptr};
    if (SDL_CreateProcess(args, false)) {
        std::_Exit(0);
    }
}

} // namespace

namespace mare {

float backup_strip(App &, float width, const std::function<float(const std::string &, const std::string &, const std::function<void()> &)> &strip) {
    State &s = the();
    (void)width;
    if (s.dismissed) {
        return 0;
    }
    backup::AddWords();
    std::string title, detail;
    if (s.restored.asked) {
        const std::string why = backup::Said(s.restored.problem, s.restored.about);
        title = Tr(s.restored.ok ? "Your settings and saves were put back" : "Your settings and saves could not all be put back");
        detail = s.restored.ok            ? TrFormat("As they were on {}. What was there before is a backup too: Settings, Backups.", {s.restored.from.substr(0, 10)})
                 : s.restored.undo.empty() ? TrFormat("The reason: {}. Nothing was changed.", {why})
                                           : TrFormat("The reason: {}. What was there before is a backup too: Settings, Backups.", {why});
    } else if (s.imported.asked) {
        title = TrFormat(s.imported.ok ? "Imported from {}" : "{} could not be imported", {s.imported.name});
        detail = !s.imported.ok ? TrFormat("The reason: {}.", {backup::Said(s.imported.problem, s.imported.about)})
                                : TrFormat("Games: {}. Files copied: {}.", {std::to_string(s.imported.games), std::to_string(s.imported.files)});
        if (s.imported.ok && s.imported.kept) {
            detail += " " + TrFormat("Games you have played in MARE kept their settings: {}.", {std::to_string(s.imported.kept)});
        }
    } else if (s.made.Failed()) {
        title = Tr("Your settings and saves could not be backed up");
        detail = TrFormat("The reason: {}. You can play as always; it is tried again at the next start.", {backup::Said(s.made.problem, s.made.about)});
        if (!s.waiting.empty()) {
            detail += " " + TrFormat("Your earlier settings of {} are still in their old folder, and will be brought in once a backup can be made.", {s.waiting});
        }
    } else if (s.made.missed) {
        title = Tr("Not everything could be backed up");
        detail = TrFormat("The rest was backed up, but {}.", {backup::Said(s.made.problem, s.made.about)});
    } else {
        return 0;
    }
    return strip(title, detail, [&s] { s.dismissed = true; });
}

} // namespace mare

namespace launcher {

void Front::before_folders(const std::filesystem::path &home, const std::vector<std::filesystem::path> &beside, const std::filesystem::path &program, bool shown) {
    State &s = the();
    s.where.home = home;
    s.where.beside = beside;
    s.where.launcher = true;
    if (const char *test = std::getenv(LAUNCHER_HOME_ENV); !test || !*test) {
        s.where.shared["CRT"] = backup::CrtFile();
    }
    backup::Stamp(s.where, program);
#ifdef LAUNCHER_UPDATE_REPO
    mare::programs::begin(home, program, LAUNCHER_VERSION);
#endif
    {
        backup::Window window(home, shown);
        s.made = backup::BeforeStart(s.where, [&](uint64_t done, uint64_t all) { window(done, all); });
    }
    s.restored = backup::TakeRestored(home);
    const char *test_home = std::getenv(LAUNCHER_HOME_ENV);
    const bool test = test_home && *test_home;
    for (const CollectionGame &game : describe_collection().games) {
        const std::string folder = recomp::FolderName(game.folder && *game.folder ? game.folder : game.name);
        s.games.push_back({game.id, folder, test ? home / game.id : home / "Games" / std::filesystem::u8path(folder)});
    }
    s.places = {recomp::NoEndSlash(home).parent_path()};
    if (!test) {
        s.places.push_back(apps_folder());
    }
    if (s.made.Failed()) { // (nothing is changed without one; it is for the player to ask again)
        std::error_code error;
        std::filesystem::remove(home / backup::kFolder / "import.txt", error);
    } else {
        backup::Window window(home, shown);
        mare::import::Run(s.where, s.games, [&](uint64_t done, uint64_t all) { window(done, all); });
        s.imported = mare::import::Take(home);
    }
    if (s.made.Failed()) {
        recomp::FoldersStay() = true;
        std::fprintf(stderr, "backup: none could be made: %s\n", recomp::i18n::Format(s.made.problem, {s.made.about}).c_str());
        std::error_code error;
        for (const std::filesystem::path &one : beside) {
            if (std::filesystem::is_directory(one, error) && std::filesystem::is_directory(home / "Games" / one.filename(), error)) {
                s.waiting += (s.waiting.empty() ? "" : ", ") + one.filename().u8string();
            }
        }
    }
}

void Front::updates(Updater &updater) {
#ifdef LAUNCHER_UPDATE_REPO
    std::vector<std::string> exes;
    for (const CollectionGame &game : describe_collection().games) {
        exes.push_back(game.exe);
    }
    mare::programs::set_updater(updater, LAUNCHER_UPDATE_REPO, std::move(exes));
#else
    (void)updater;
#endif
}

std::string Front::before_update() {
    const backup::Result result = backup::BeforeUpdate(the().where);
    if (result.Failed()) {
        return TrFormat("your settings and saves could not be backed up first: {}.", {backup::Said(result.problem, result.about)});
    }
#ifdef LAUNCHER_UPDATE_REPO
    return mare::programs::before_update();
#else
    return "";
#endif
}

// A card for the apps MARE's games come from
// (`busy`: why none can be made now, or nullptr. `may`: not in pictures for a test)
static void import_card(float width, const char *busy, bool may, SDL_Window *window, const std::filesystem::path &program_folder) {
#ifndef __ANDROID__ // (there an app can't read another's files)
    State &s = the();
    {
        const std::lock_guard<std::mutex> lock(s.picking);
        if (!s.picked.empty()) {
            s.apps_in = std::filesystem::u8path(std::exchange(s.picked, ""));
            s.apps_known = false;
            s.armed_app.clear();
            s.app_problem.clear();
        }
    }
    if (!s.apps_known) {
        s.apps_known = true;
        s.apps = s.apps_in.empty() ? mare::import::Find(s.places, s.games) : mare::import::Chosen(s.apps_in, s.games);
    }
    layout::section("IMPORT");
    ui::gap(10);
    layout::Card card(width);
    for (const mare::import::Source &one : s.apps) {
        const std::string key = one.folder.u8string();
        const bool armed = s.armed_app == key;
        ImGui::PushID(key.c_str());
        std::string detail = !one.here ? Tr("None of its games are in MARE yet.")
                             : one.not_yet ? TrFormat("Games: {}. Not in MARE yet: {}.", {std::to_string(one.here), std::to_string(one.not_yet)})
                                           : TrFormat("Games: {}.", {std::to_string(one.here)});
        if (armed) {
            detail = !s.app_problem.empty() ? s.app_problem
                     : busy                 ? Tr(busy)
                                            : Tr("Your current settings and saves are backed up first. MARE restarts.");
        }
        layout::row(width, one.name.c_str(), detail.c_str(), one.here ? 140.0f : 0.0f, 36.0f, [&] {
            if (one.here && ui::button(armed ? "Press again###import" : "Import###import", armed ? Kind::Primary : Kind::Secondary, 140.0f, !armed || !busy)) {
                if (!armed) {
                    s.armed_app = key;
                    s.app_problem.clear();
                } else if (may || std::getenv("MARE_TRY_RESTORE")) {
                    if (mare::import::Ask(s.where.home, one.folder)) {
                        start_again(program_folder);
                        s.app_problem = Tr("The launcher could not be started again. Nothing was changed.");
                    } else {
                        s.app_problem = TrFormat("MARE can't write to {}", {(s.where.home / backup::kFolder).u8string()});
                    }
                    std::error_code error; // (nothing is asked for)
                    std::filesystem::remove(s.where.home / backup::kFolder / "import.txt", error);
                }
            }
        });
        layout::inset_separator(width);
        ImGui::PopID();
    }
    const bool none = !s.apps_in.empty() && s.apps.empty();
    layout::row(width, s.apps.empty() && !none ? "Import from another app" : "Another folder",
                Tr(none ? "No app to import from there." : "Settings, saves, replays, scenes, covers and ROM locations from CPS-2 Recomp, SF3comp, Neogecomp or Spelunkomp."), 130.0f, 36.0f, [&] {
                    if (ui::button("Choose…##import", Kind::Secondary, 130.0f) && may) {
                        SDL_ShowOpenFolderDialog(
                            [](void *, const char *const *files, int) {
                                if (files && files[0]) {
                                    State &state = the();
                                    {
                                        const std::lock_guard<std::mutex> lock(state.picking);
                                        state.picked = files[0];
                                    }
                                    SDL_Event event{};
                                    event.type = SDL_EVENT_USER;
                                    SDL_PushEvent(&event);
                                }
                            },
                            nullptr, window, nullptr, false);
                    }
                });
    card.end();
#else
    (void)width, (void)busy, (void)may, (void)window, (void)program_folder;
#endif
}

void Front::tools_cards(App &app, float width) {
    State &s = the();
    backup::AddWords();
    if (const uint64_t now = SDL_GetTicks(); !s.looked || now - s.looked > 1000) {
        s.looked = now;
        s.played = !backup::Playing().Alone(s.where.home);
    }
    const bool playing = s.played || std::any_of(app.slots_.begin(), app.slots_.end(), [](const auto &one) { return one->game.running(); });
    bool updating = false; // (its files are being replaced, by a thread that must not be ended halfway)
#ifdef LAUNCHER_UPDATE_REPO
    const auto update = app.updater_->status().state;
    updating = update == Updater::State::Installing || update == Updater::State::Installed;
#endif
    // (with none, looked for again each second: one put in the folder by hand shows up)
    if (const uint64_t now = SDL_GetTicks(); !s.known || (s.list.empty() && now - s.listed > 1000)) {
        s.list = backup::List(s.where.home);
        s.known = true;
        s.listed = now;
    }
    const std::filesystem::path folder = s.where.home / backup::kFolder;
    layout::section("BACKUPS");
    ui::gap(10);
    layout::Card card(width);
    if (s.list.empty()) { // (no button: a greyed one looked broken)
        s.open = false;
        layout::row(width, "Restore a backup", Tr("No backups yet. MARE makes one when it is updated."), 0.0f, 36.0f, [] {});
    } else {
        layout::row(width, "Restore a backup", TrFormat("Settings and saves. Last backup: {}.", {when_of(s.list.front())}).c_str(), 120.0f, 36.0f, [&] {
            if (ui::button(s.open ? "Close###backups" : "Choose…###backups", Kind::Secondary, 120.0f)) {
                s.open = !s.open;
                s.known = s.armed = false; // (looked for again)
                s.chosen.clear();
            }
        });
    }
    if (s.open) {
        for (const backup::Kept &one : s.list) {
            layout::inset_separator(width);
            ImGui::PushID(one.name.c_str());
            std::set<std::string> groups;
            for (const auto &[path, entry] : one.files) {
                groups.insert(backup::GroupOf(path));
            }
            const size_t games = static_cast<size_t>(std::count_if(groups.begin(), groups.end(), [](const std::string &g) { return !g.empty() && g.rfind("shared/", 0) != 0; }));
            const std::string version = one.version.empty() ? "" : one.version + (one.build.empty() || one.build == one.version ? "" : " (" + one.build + ")");
            const std::string detail = version.empty() ? TrFormat("Games: {}. Size: {}.", {std::to_string(games), backup::Size(one.bytes)})
                                                       : TrFormat("Version {}. Games: {}. Size: {}.", {version, std::to_string(games), backup::Size(one.bytes)});
            const bool chosen = s.chosen == one.name;
            layout::row(width, when_of(one).c_str(), detail.c_str(), 120.0f, 36.0f, [&] {
                if (ui::button(chosen ? "Close###one" : "Choose…###one", Kind::Secondary, 120.0f)) {
                    s.chosen = chosen ? "" : one.name;
                    s.what = 0;
                    s.problem.clear();
                    s.armed = false;
                }
            });
            if (chosen) {
                std::vector<std::string> names = {Tr("Everything")}, ids = {backup::kEverything};
                for (const std::string &group : groups) {
                    // (a game's folder is named by the game, or by its id in a test's home)
                    std::string name = group.empty() ? Tr("MARE's settings") : group == "shared/CRT" ? Tr("CRT picture") : group;
                    for (const auto &slot : app.slots_) {
                        if (slot->id == group) {
                            name = slot->name;
                        }
                    }
                    names.push_back(name);
                    ids.push_back(group);
                }
                s.what = std::min(s.what, static_cast<int>(names.size()) - 1);
                const float list_width = std::clamp((width / ui::scale() - 36.0f) * 0.55f, 200.0f, 340.0f);
                layout::row(width, "What to restore", "", list_width, 36.0f, [&] {
                    if (ui::dropdown("##what", names, s.what, list_width)) {
                        s.armed = false;
                    }
                });
                const char *words = playing    ? "Quit the game that is running first."
                                    : updating ? "Wait until the update is done."
                                            : "Your current settings and saves are backed up first. MARE restarts.";
                layout::row(width, "Restore", playing || updating || s.problem.empty() ? Tr(words) : s.problem.c_str(), 140.0f, 36.0f, [&] {
                    if (ui::button(s.armed ? "Press again###restore" : "Restore###restore", s.armed ? Kind::Primary : Kind::Secondary, 140.0f, !playing && !updating)) {
                        if (!s.armed) {
                            s.armed = true;
                        } else if (app.interactive_ || std::getenv("MARE_TRY_RESTORE")) {
                            s.armed = false;
                            if (backup::AskRestore(s.where.home, one.name, ids[static_cast<size_t>(s.what)])) {
                                start_again(app.program_folder_);
                                s.problem = Tr("The launcher could not be started again. Nothing was changed.");
                            } else {
                                s.problem = TrFormat("The restore could not be started: MARE can't write to {}. Nothing was changed.", {folder.u8string()});
                            }
                            std::error_code error; // (nothing is asked for)
                            std::filesystem::remove(folder / "restore.txt", error);
                        }
                    }
                });
            }
            ImGui::PopID();
        }
    }
    layout::inset_separator(width);
    layout::row(width, "Backup folder", "", 130.0f, 36.0f, [&] {
        if (ui::button("Open folder##backups", Kind::Secondary, 130.0f) && (app.interactive_ || launcher::game_mode())) { // (pictures for a test open nothing)
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            launcher::open_outside(url_of(folder));
        }
    });
    card.end();
    ui::gap(28);
    import_card(width, playing ? "Quit the game that is running first." : updating ? "Wait until the update is done." : nullptr, app.interactive_, app.window_, app.program_folder_);
}

} // namespace launcher

std::string mare::sum_of_file(const std::filesystem::path &file) {
    std::string sum, why;
    uint64_t size = 0;
    return backup::Pass(file, {}, sum, size, why, nullptr) ? sum : "";
}
