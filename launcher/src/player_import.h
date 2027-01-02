// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// What a player has in one of the apps MARE's games come from (CPS-2 Recomp, SF3comp, Neogecomp, Spelunkomp), copied into
// MARE: where each game's ROM set is, its settings, saves, replays, scenes and pictures, their own covers, shaders and
// menu colors, and the launcher's choices. Only games MARE has are taken; with more of them in a later version, it can be done again.
//
// The app's own folder is only read. In MARE nothing of the player's is lost: a backup is made first (player_backup.h), a file
// MARE has stays, and so does a choice made in MARE's launcher. One exception, without which no settings would ever come over,
// as MARE writes a settings.ini for games never played: a game not played in MARE yet (no saves, no logs) takes the app's.
//
//   Backups/import.txt     an import asked for (the launcher), done at its next start before anything is read
//   Backups/imported.txt   how that went, for the launcher to say
//
// Stopped halfway, it is done again at the next start, and comes to the same. Nothing here knows of SDL or a window.
#pragma once

#include "../../frontend/player_backup.h"
#include "../../recomp-common/folders.h"
#include "../../recomp-common/settings.h"

#include <array>
#include <sstream>

namespace mare::import {

namespace fs = std::filesystem;
using backup::Long;
using backup::Lower;
using backup::Path;
using backup::Text;

// The released apps, by the name of their folders
inline constexpr std::array<const char *, 4> kApps = {"CPS-2 Recomp", "SF3comp", "Neogecomp", "Spelunkomp"};

struct Game {
    std::string id, folder; // (folder: its name in Games/, the same in the app and here)
    fs::path to;            // (its folder in MARE)
};

struct Line {
    std::string section, key, value;
};
inline std::vector<Line> ReadIni(const fs::path &file) {
    std::vector<Line> lines;
    std::istringstream in(backup::ReadAll(Long(file)));
    const auto trim = [](std::string text) {
        const size_t from = text.find_first_not_of(" \t\r"), to = text.find_last_not_of(" \t\r");
        return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
    };
    std::string section;
    for (std::string text; std::getline(in, text);) {
        text = trim(text);
        const size_t is = text.find('=');
        if (text.size() > 1 && text[0] == '[' && text.back() == ']') {
            section = text.substr(1, text.size() - 2);
        } else if (!text.empty() && text[0] != '#' && text[0] != ';' && is != std::string::npos) {
            lines.push_back({section, trim(text.substr(0, is)), trim(text.substr(is + 1))});
        }
    }
    return lines;
}

struct Source {
    std::string name;
    fs::path folder;
    size_t here = 0, not_yet = 0; // (its games MARE has, and those it has not)
};
inline bool IsApp(const fs::path &folder) {
    std::error_code error;
    return fs::is_regular_file(Long(folder / "launcher.ini"), error) && !fs::exists(Long(folder / backup::kFolder), error); // (MARE's own has Backups)
}
inline Source Look(const fs::path &folder, const std::vector<Game> &games) {
    Source source{Text(recomp::NoEndSlash(folder).filename()), folder};
    std::set<std::string> theirs, ours;
    for (const Line &line : ReadIni(folder / "launcher.ini")) {
        if (line.section.rfind("game.", 0) == 0 && !line.value.empty()) {
            theirs.insert(line.section.substr(5));
        }
    }
    for (const Game &game : games) {
        std::error_code error;
        ours.insert(game.id);
        source.here += theirs.count(game.id) || fs::is_directory(Long(folder / "Games" / Path(game.folder)), error) ? 1 : 0;
    }
    source.not_yet = static_cast<size_t>(std::count_if(theirs.begin(), theirs.end(), [&](const std::string &id) { return !ours.count(id); }));
    return source;
}
// The apps with a folder in one of `places` (the system's folder for such things; MARE's own one's, when it is portable)
inline std::vector<Source> Find(const std::vector<fs::path> &places, const std::vector<Game> &games) {
    std::vector<Source> found;
    for (const char *name : kApps) {
        for (const fs::path &place : places) {
            const fs::path folder = place / Path(name);
            std::error_code error;
            if (IsApp(folder) && std::none_of(found.begin(), found.end(), [&](const Source &one) { return fs::equivalent(one.folder, folder, error); })) {
                found.push_back(Look(folder, games));
            }
        }
    }
    return found;
}
// The apps in a folder the player chose: an app's own, the one it is in, or a portable copy's (its user/)
inline std::vector<Source> Chosen(const fs::path &folder, const std::vector<Game> &games) {
    return IsApp(folder) ? std::vector<Source>{Look(folder, games)} : Find({folder, folder / recomp::kPortableFolder}, games);
}

inline bool Ask(const fs::path &home, const fs::path &from) {
    std::error_code error;
    fs::create_directories(Long(home) / backup::kFolder, error);
    return backup::WriteAll(Long(home) / backup::kFolder / "import.txt", Text(from) + "\n");
}

struct Done {
    bool asked = false, ok = false;
    std::string problem, about; // (as backup::Result's)
    std::string name;           // (the app)
    size_t games = 0, files = 0, kept = 0; // (kept: games played in MARE, whose settings stayed)
};
constexpr const char *kNotThere = "{} is no longer there";

// ---- what is copied --------------------------------------------------------------------------------

struct Copy {
    fs::path from, to;
    uint64_t size = 0;
    bool over = false; // (in place of MARE's, which is in the backup)
};

// (made again by itself, or of no use here)
inline bool Junk(const std::string &name) {
    static const std::set<std::string> kNames = {"logs", "earlier", "features-cache.txt", "rom-cache.txt", "problem log.txt", ".ds_store", "thumbs.db", "desktop.ini"};
    const std::string low = Lower(name), kind = Lower(Text(Path(name).extension()));
    return kNames.count(low) || low.rfind("._", 0) == 0 || kind == ".part" || kind == ".tmp";
}
// A folder's files, those in it first and its folders after (so that saves, which say a game was played, come last)
inline bool Gather(const fs::path &from, const fs::path &to, bool over, std::vector<Copy> &copies) {
    std::error_code error;
    if (!fs::exists(from, error)) {
        return !error;
    }
    std::vector<fs::path> folders;
    fs::directory_iterator each(from, error), end;
    for (; !error && each != end; each.increment(error)) {
        const fs::path name = each->path().filename();
        std::error_code e;
        if (Junk(Text(name))) {
            continue;
        }
        if (fs::is_directory(each->symlink_status(e))) { // (a link to a folder is not followed: a ROM folder, say)
            folders.push_back(name);
        } else if (fs::is_regular_file(each->status(e))) {
            const bool there = fs::exists(fs::symlink_status(to / name, e));
            if (!there || (over && !backup::LeftOut(each->path(), false))) { // (never over what the backup has not got)
                copies.push_back({each->path(), to / name, static_cast<uint64_t>(fs::file_size(each->path(), e)), there});
            }
        }
    }
    bool ok = !error;
    std::sort(folders.begin(), folders.end());
    for (const fs::path &name : folders) {
        ok = Gather(from / name, to / name, false, copies) && ok;
    }
    return ok;
}

inline bool Played(const fs::path &game) {
    std::error_code error;
    return fs::exists(game / "saves", error) || fs::exists(game / "logs", error);
}

// The app's launcher.ini into MARE's: what MARE's says stays
inline void MergeIni(const std::vector<Line> &lines, const std::vector<Game> &games, const std::set<std::string> &settled, recomp::Ini &ini) {
    std::set<std::string> ours;
    for (const Game &game : games) {
        ours.insert(game.id);
    }
    const auto add = [&](const std::string &section, const std::string &key, const std::string &value) {
        if (!ini.has(section, key)) {
            ini.set(section, key, value);
        }
    };
    const auto join = [&](const std::string &key, const std::string &value) { // (ids, a space between)
        std::string all = ini.get("games", key);
        std::istringstream ids(value);
        for (std::string id; ids >> id;) {
            if (ours.count(id) && (" " + all + " ").find(" " + id + " ") == std::string::npos) {
                all += (all.empty() ? "" : " ") + id;
            }
        }
        if (!all.empty()) {
            ini.set("games", key, all);
        }
    };
    for (const auto &[section, key, value] : lines) {
        const size_t dot = section.find('.');
        const std::string kind = section.substr(0, dot), id = dot == std::string::npos ? "" : section.substr(dot + 1);
        std::error_code error;
        if (value.empty()) {
            continue;
        }
        if (kind == "game" && ours.count(id)) {
            // (a ROM set MARE no longer finds where it was: the app's, if that is there)
            const std::string now = ini.get(section, key);
            if (now.empty() || (now != value && !fs::exists(Long(Path(now)), error) && fs::exists(Long(Path(value)), error))) {
                ini.set(section, key, value);
            }
        } else if (kind == "video" && (id.empty() || ours.count(id))) {
            add(section, key, value);
        } else if ((section == "covers" || section == "controls") && ours.count(key)) {
            add(section, key, value);
        } else if (section == "audio" || section == "crt") {
            add(section, key, value);
        } else if (section == "launcher") {
            static const std::set<std::string> kTaken = {"language", "ui_scale", "menu_button", "menu_tabs", "menu_confirm", "hide_pointer", "power_menu", "fullscreen"};
            if (kTaken.count(key)) {
                add(section, key, value);
            }
        } else if (section == "games") {
            if (key == "favorites" || key == "own_controls") {
                join(key, value);
            } else if (key.rfind("version.", 0) == 0 && ours.count(key.substr(8)) && ours.count(value)) {
                add(section, key, value);
            }
        } else if (section == "online") {
            static const std::set<std::string> kTaken = {"country", "delay", "spectators", "show_addresses", "invitable"};
            if (key == "name" && (ini.get(section, key).empty() || ini.get(section, "name_auto") == "1")) { // (one MARE made up)
                ini.set(section, key, value);
                ini.set(section, "name_auto", "");
            } else if (kTaken.count(key)) {
                add(section, key, value);
            }
        }
    }
    for (const std::string &id : settled) { // (else the launcher gives it its first preset)
        ini.set("launcher", "preset_chosen." + id, "1");
    }
}

// One asked for, before anything of the player's is read
inline Done Run(const backup::Where &where, const std::vector<Game> &games, const backup::Progress &progress = {}) {
    Done done;
    std::error_code error;
    const fs::path home = Long(where.home), backups = home / backup::kFolder, journal = backups / "import.txt";
    std::string asked;
    {
        std::ifstream in(journal);
        if (!in || !std::getline(in, asked) || asked.empty()) {
            return done;
        }
    }
    done.asked = true;
    const fs::path from = Long(Path(asked));
    done.name = Text(recomp::NoEndSlash(Path(asked)).filename());
    const auto finish = [&](const char *problem, const std::string &about) {
        done.ok = !problem;
        done.problem = problem ? problem : "";
        done.about = about;
        backup::WriteAll(backups / "imported.txt", std::string(done.ok ? "ok" : "failed") + "\n" + done.name + "\n" + done.problem + "\n" + done.about + "\n" +
                                                       std::to_string(done.games) + "\n" + std::to_string(done.files) + "\n" + std::to_string(done.kept) + "\n");
        fs::remove(journal, error);
        return done;
    };
    const backup::Lock lock(backups / "lock");
    if (!lock.Held()) {
        return finish(backup::kBusy, "");
    }
    backup::Playing alone;
    if (!alone.Alone(where.home)) {
        return finish(backup::kPlayed, "");
    }
    if (!IsApp(from) || fs::equivalent(from, home, error)) {
        return finish(kNotThere, asked);
    }

    // 1. What there is to copy
    std::vector<Copy> copies;
    std::set<std::string> settled;
    bool read = true;
    for (const Game &game : games) {
        const fs::path theirs = from / "Games" / Path(game.folder), ours = Long(game.to);
        const bool there = fs::is_directory(theirs, error), fresh = !Played(ours);
        if (there) {
            read = Gather(theirs, ours, fresh, copies) && read;
            if (fs::is_regular_file(theirs / "settings.ini", error)) {
                (fresh || !fs::exists(ours / "settings.ini", error)) ? void(settled.insert(game.id)) : void(done.kept++);
            }
        }
        // (the player's own covers; those the launcher downloads, MARE downloads too)
        for (const char *in : {"", "mine"}) {
            const fs::path name = Path(game.id + ".png"), cover = from / "covers" / in / name, to = home / "covers";
            if (fs::is_regular_file(cover, error) && !fs::exists(to / name, error) && !fs::exists(to / "mine" / name, error)) {
                copies.push_back({cover, to / in / name, static_cast<uint64_t>(fs::file_size(cover, error)), false});
            }
        }
    }
    for (const char *name : {"shaders", "soundtracks", "cheats", "menu_themes"}) {
        read = Gather(from / name, home / name, false, copies) && read;
    }
    for (const char *name : {"gamecontrollerdb.txt", "menu_theme.ini"}) {
        if (fs::is_regular_file(from / name, error) && !fs::exists(home / name, error)) {
            copies.push_back({from / name, home / name, static_cast<uint64_t>(fs::file_size(from / name, error)), false});
        }
    }
    if (!read) {
        return finish(backup::kNoRead, asked);
    }
    backup::Meter meter{progress};
    for (const Copy &one : copies) {
        meter.all += one.size;
    }
    if (backup::RoomAt(home) < meter.all + backup::kSpare) {
        return finish(backup::kNoRoom, backup::Size(meter.all + backup::kSpare));
    }

    // 2. What MARE has now, in a backup
    const backup::Result undo = backup::Make(where, {where.build, where.version, true}, "import", {}, false);
    if (undo.Failed() || undo.missed) {
        return finish(undo.problem.empty() ? backup::kNoWrite : undo.problem == backup::kNoRoom ? backup::kNoRoom : undo.problem == backup::kNoRead ? backup::kNoRead : backup::kNoWrite, undo.about);
    }
    backup::Prune(where.home, undo.name);

    // 3. Each file, whole before it has its name
    for (const Copy &one : copies) {
        fs::create_directories(one.to.parent_path(), error);
        fs::path part = one.to;
        part += ".part";
        fs::remove(part, error);
        if (backup::CloneFile(one.from, part)) {
            meter.Add(one.size);
        } else {
            std::string sum, why;
            uint64_t size = 0;
            if (!backup::Pass(one.from, part, sum, size, why, &meter)) {
                fs::remove(part, error);
                return finish(why == "room" ? backup::kNoRoom : why == "read" ? backup::kNoRead : backup::kNoWrite, why == "room" ? backup::Size(meter.all + backup::kSpare) : Text(why == "read" ? one.from : one.to));
            }
        }
        const auto when = fs::last_write_time(one.from, error);
        if (!error) {
            fs::last_write_time(part, when, error); // (replays and scenes are listed by it)
        }
        fs::rename(part, one.to, error);
        if (error) {
            std::error_code ignored;
            fs::remove(part, ignored);
            return finish(backup::kNoWrite, Text(one.to));
        }
        done.files++;
    }

    // 4. The launcher's choices
    recomp::Ini ini(home / "launcher.ini");
    ini.load();
    MergeIni(ReadIni(from / "launcher.ini"), games, settled, ini);
    if (!ini.save()) {
        return finish(backup::kNoWrite, Text(home / "launcher.ini"));
    }
    done.games = Look(from, games).here;
    return finish(nullptr, "");
}

// How the last one went, said once: read, and taken away
inline Done Take(const fs::path &home) {
    Done done;
    const fs::path file = Long(home) / backup::kFolder / "imported.txt";
    {
        std::ifstream in(file);
        std::string state, games, files, kept;
        if (!in || !std::getline(in, state)) {
            return done;
        }
        done.asked = true;
        done.ok = state == "ok";
        std::getline(in, done.name);
        std::getline(in, done.problem);
        std::getline(in, done.about);
        std::getline(in, games);
        std::getline(in, files);
        std::getline(in, kept);
        done.games = std::strtoul(games.c_str(), nullptr, 10);
        done.files = std::strtoul(files.c_str(), nullptr, 10);
        done.kept = std::strtoul(kept.c_str(), nullptr, 10);
    }
    std::error_code error;
    fs::remove(file, error);
    return done;
}

} // namespace mare::import
