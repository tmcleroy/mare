// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// frontend/player_backup.h and folders.h's joining, on real folders made here and broken on purpose, then put back and compared byte
// for byte. player_backup_test FOLDER [FULL]: FOLDER is made and removed; FULL, a folder on a small disk of its own, is filled up.
#include "../frontend/player_backup.h"
#include "../recomp-common/folders.h"

#include <csignal>
#include <cstdio>
#include <random>

namespace b = mare::backup;
namespace fs = std::filesystem;
using Files = std::map<std::string, std::string>;

static int failed = 0, checks = 0;
static std::string program;
static void Check(bool good, const std::string &what) {
    checks++;
    if (!good) {
        failed++;
        printf("FAILED: %s\n", what.c_str());
    }
}
static void Put(const fs::path &file, const std::string &text) {
    fs::create_directories(b::Long(file).parent_path());
    std::ofstream(b::Long(file), std::ios::binary) << text;
}
static std::string Noise(size_t size, unsigned seed) {
    std::mt19937 any(seed);
    std::string text(size, 0);
    for (char &c : text) {
        c = static_cast<char>(any());
    }
    return text;
}
// Every file under a folder but the backups, by its bytes' hash
static Files All(const fs::path &folder) {
    Files files;
    std::error_code error;
    if (fs::exists(b::Long(folder), error)) {
        for (auto &one : fs::recursive_directory_iterator(b::Long(folder))) {
            const std::string name = b::Text(one.path().lexically_relative(b::Long(folder)));
            if (one.is_regular_file() && name.find("Backups/") == std::string::npos && b::Text(one.path().filename()).rfind("._", 0) != 0) {
                files[name] = b::HashOf(b::ReadAll(one.path()));
            }
        }
    }
    return files;
}
static Files Only(const Files &all, const std::string &within, bool in) {
    Files some;
    for (const auto &[name, sum] : all) {
        if ((name.find(within) != std::string::npos) == in) {
            some[name] = sum;
        }
    }
    return some;
}

static const std::vector<std::string> kNames = {"Ikaruga", "Tekken 3", "Pokémon Café 斑鳩", "Street Fighter Zero 3 Upper"};

// A player's folder as MARE's is: `user`/MARE and, where asked, two games' folders beside it from the launchers of before
static b::Where Player(const fs::path &user, const std::string &build, bool beside = false) {
    b::Where where;
    where.home = user / "MARE";
    where.build = build;
    where.version = "0.1.0-dev";
    where.launcher = true;
    for (const std::string &name : kNames) {
        where.beside.push_back(b::Long(user).parent_path() / b::Long(user).filename() / b::Path(name));
    }
    Put(where.home / "launcher.ini", "[game.ikaruga]\nrom=/somewhere/ikaruga.zip\n[mare]\nlook=dark\n");
    unsigned seed = 1;
    for (const std::string &name : kNames) {
        const bool old = beside && seed <= 2;
        const fs::path game = old ? user / b::Path(name) : where.home / "Games" / b::Path(name);
        Put(game / "settings.ini", "[video]\nscale=" + std::to_string(seed) + "\n[keys]\np1_a=Z\n");
        Put(game / "saves" / "sram.bin", Noise(32768, seed));
        Put(game / "saves" / "card.bin", Noise(207, seed + 50));
        Put(game / "saves" / "state1.bin", Noise(3000000 + seed, seed + 100));
        Put(game / "saves" / "replays" / b::Path("2026-12-27 combat é.rep"), Noise(9000, seed + 150));
        Put(game / "dodge" / "a new kind.xyz", Noise(500, seed + 200));
        Put(game / "saves" / "empty.nv", "");
        seed++;
    }
    return where;
}
// (exFAT has no hard links; and there macOS puts files of its own beside, as a folder is being removed)
static bool Links(const fs::path &in) {
    std::error_code error;
    Put(in / "link" / "a", "a");
    fs::create_hard_link(b::Long(in / "link" / "a"), b::Long(in / "link" / "b"), error);
    return !error;
}
static void Remove(const fs::path &folder) {
    std::error_code error;
    for (int tries = 0; tries < 20 && fs::exists(b::Long(folder), error); tries++) {
        fs::remove_all(b::Long(folder), error);
    }
}
// (and what is not, said)
static bool Same(const Files &a, const Files &b) {
    for (const auto &[name, sum] : a) {
        if (!b.count(name) || b.at(name) != sum) {
            printf("  %s: %s\n", b.count(name) ? "other bytes" : "not expected", name.c_str());
        }
    }
    for (const auto &[name, sum] : b) {
        if (!a.count(name)) {
            printf("  missing: %s\n", name.c_str());
        }
    }
    return a == b;
}

static bool Restore(const b::Where &where, const std::string &name, const std::string &group = b::kEverything) {
    Check(b::AskRestore(where.home, name, group), "a restore asked for");
    b::BeforeStart(where);
    const b::Restored how = b::TakeRestored(where.home);
    if (!how.ok) {
        printf("  (restore: %s | %s)\n", how.problem.c_str(), how.about.c_str());
    }
    Check(how.asked && !b::TakeRestored(where.home).asked, "a restore's outcome said once");
    return how.ok;
}
static std::string Newest(const b::Where &where, const char *kind = nullptr) {
    for (const b::Kept &one : b::List(where.home)) {
        if (!kind || one.kind == kind) {
            return one.name;
        }
    }
    return "";
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    program = argv[0];
    if (argc > 3 && !strcmp(argv[1], "--hold")) { // (as a game that runs: --hold HOME SECONDS)
        b::Playing playing;
        playing.Hold(b::Path(argv[2]));
        std::this_thread::sleep_for(std::chrono::seconds(atoi(argv[3])));
        return 0;
    }
    if (argc > 3 && !strcmp(argv[1], "--kill")) { // (a program ended halfway: --kill USER BYTES BUILD)
        b::Where where;
        where.home = b::Path(argv[2]) / "MARE";
        where.build = argv[4];
        where.version = "0.1.0-dev";
        where.launcher = true;
        for (const std::string &name : kNames) {
            where.beside.push_back(where.home.parent_path() / b::Path(name));
        }
        const uint64_t at = strtoull(argv[3], nullptr, 10);
        b::BeforeStart(where, [&](uint64_t done, uint64_t) {
            if (done >= at) {
#ifdef _WIN32
                TerminateProcess(GetCurrentProcess(), 9);
#else
                kill(getpid(), SIGKILL);
#endif
            }
        });
        return 0;
    }
    if (argc < 2) {
        return 2;
    }
    const fs::path work = fs::absolute(b::Path(argv[1]));
    std::error_code error;
    fs::remove_all(b::Long(work), error);
    int turn = 0;
    const bool links = Links(work);
    printf("%s\n", links ? "hard links: yes" : "hard links: none on this disk, so plain copies");
    auto fresh = [&] { // (the one before removed: the disk may be small)
        Remove(work / ("t" + std::to_string(turn)));
        return work / ("t" + std::to_string(++turn));
    };

    // (SHA-256's own published examples, in groups: tools/audit.sh takes one long run of digits for a key)
    Check(b::HashOf("abc") == "ba7816bf8f01cfea" "414140de5dae2223" "b00361a396177a9c" "b410ff61f20015ad", "SHA-256 of abc");
    Check(b::HashOf(std::string(1000000, 'a')) == "cdc76e5c9914fb92" "81a1c7e284d73e67" "f1809a48a497200e" "046d39ccc7112cd0", "SHA-256 of a million a");

    { // the first start, the same build again, a new one, one gone back to
        const fs::path user = fresh();
        b::Where where = Player(user, "aaa");
        Put(where.home / "covers" / "x.png", "x"), Put(where.home / "Games/Ikaruga/logs/game.log", "x"), Put(where.home / "Games/Ikaruga/saves/videos/a.bin", "x");
        Put(where.home / "Games/Ikaruga/soundtrack/1.flac", "x"), Put(where.home / "Games/Ikaruga/soundtrack/songs.txt", "songs"), Put(where.home / "roms.zip", "x");
        for (const char *name : {"20261228-005543.bin", "20261228-005543-online.bin", "20261228-005543-2.ncr"}) { // (Save all replays' own)
            Put(where.home / "Games/Ikaruga/saves/replays" / name, "x");
        }
        Put(where.home / "Games/Ikaruga/saves/replays/20261228-005543 final.bin", "x"), Put(where.home / "Games/Ikaruga/saves/replays/My best.ncr", "x"); // (the player's)
        Put(where.home / "Games/Ikaruga/saves/replays/20261228-005543-kept.ncr", "x"), Put(where.home / "Games/Ikaruga/saves/replays/20261228-005543-online-kept.bin", "x"); // (kept: kept_name.h)
        const Files before = All(user);
        b::Result one = b::BeforeStart(where);
        Check(one.state == b::Result::State::Made, "the first start makes one");
        Check(All(user) == before, "nothing outside Backups is touched");
        const b::Kept kept = b::List(where.home).at(0);
        Check(kept.files.size() == before.size() - 8 && kept.files.count("player/Games/Ikaruga/saves/replays/My best.ncr") &&
                  kept.files.count("player/Games/Ikaruga/saves/replays/20261228-005543-kept.ncr") && kept.files.count("player/Games/Ikaruga/saves/replays/20261228-005543-online-kept.bin") &&
                  kept.files.count("player/Games/Ikaruga/saves/replays/20261228-005543 final.bin") && kept.files.count("player/Games/Ikaruga/soundtrack/songs.txt") && kept.files.count("player/Games/Ikaruga/dodge/a new kind.xyz"),
              "what is left out is, an unknown kind is not");
        Check(b::BeforeStart(where).state == b::Result::State::Nothing && b::List(where.home).size() == 1, "the same build again: none");
        where.build = "bbb";
        Check(b::BeforeStart(where).state == b::Result::State::Nothing && b::List(where.home).size() == 1, "a new build, nothing changed: that one does");
        Put(where.home / "Games/Ikaruga/settings.ini", "changed");
        where.build = "aaa";
        one = b::BeforeStart(where);
        Check(one.state == b::Result::State::Made && b::List(where.home).at(0).build == "bbb", "an older build gone back to: one made, of the newer's files");
        Check(one.linked == (links ? 4u : 0u), "the big ones not changed are links to the backup before");
        const fs::path was = b::Long(b::List(where.home).at(0).folder / "player/Games/Ikaruga/saves/state1.bin");
        Check(!links || (fs::hard_link_count(was) == 2 && fs::hard_link_count(b::Long(where.home / "Games/Ikaruga/saves/state1.bin")) == 1), "linked between backups, never to the player's");
        // a damaged copy is not handed on
        { std::fstream spoil(was, std::ios::in | std::ios::out | std::ios::binary); spoil.seekp(1000); spoil << "spoilt"; }
        Put(where.home / "Games/Ikaruga/settings.ini", "changed again");
        where.build = "ccc";
        one = b::BeforeStart(where);
        Check(one.linked == (links ? 3u : 0u), "a damaged copy is not linked to");
        const auto files = b::List(where.home).at(0).files;
        Check(files.at("player/Games/Ikaruga/saves/state1.bin").sum == before.at("MARE/Games/Ikaruga/saves/state1.bin"), "it is copied anew");
    }
    // what a new version may do to a player's files, and each put back to the last byte
    struct Harm {
        const char *what;
        std::function<void(const fs::path &)> harm;
    };
    const std::vector<Harm> harms = {
        {"deletes everything", [](const fs::path &home) { for (auto &one : fs::directory_iterator(b::Long(home))) if (one.path().filename() != "Backups") Remove(one.path()); }},
        {"empties every file", [](const fs::path &home) { for (auto &[name, sum] : All(home)) Put(home / b::Path(name), ""); }},
        {"resets to defaults, with files of its own", [](const fs::path &home) { Remove(home / "Games"); for (auto &name : kNames) { Put(home / "Games" / b::Path(name) / "settings.ini", "[defaults]\n"); Put(home / "Games" / b::Path(name) / "saves" / "new.dat", "new"); } Put(home / "launcher.ini", ""); }},
        {"moves everything", [](const fs::path &home) { fs::rename(b::Long(home / "Games"), b::Long(home / "Spiele")); fs::rename(b::Long(home / "launcher.ini"), b::Long(home / "settings.toml")); }},
        {"puts folders where files were", [](const fs::path &home) { fs::remove(b::Long(home / "launcher.ini")); Put(home / "launcher.ini" / "a" / "b", "x"); }},
        {"changes a byte, keeping the size and the time", [](const fs::path &home) { const fs::path f = b::Long(home / "Games/Ikaruga/saves/sram.bin"); auto t = fs::last_write_time(f); { std::fstream s(f, std::ios::in | std::ios::out | std::ios::binary); s.seekp(9); s << "#"; } fs::last_write_time(f, t); }},
    };
    for (const Harm &one : harms) {
        const fs::path user = fresh();
        b::Where where = Player(user, "old");
        b::BeforeStart(where);
        const Files before = All(user);
        Put(where.home / "Games/Ikaruga/saves/sram.bin", b::ReadAll(b::Long(where.home / "Games/Ikaruga/saves/sram.bin"))); // (played a little)
        where.build = "new";
        b::BeforeStart(where);
        const std::string name = Newest(where);
        one.harm(where.home);
        const Files harmed = All(user);
        Check(Restore(where, name), std::string(one.what) + ": put back");
        Check(Same(All(user), before), std::string(one.what) + ": every byte as it was");
        const std::string undo = Newest(where, "restore");
        Check(!undo.empty() && Restore(where, undo), std::string(one.what) + ": undone");
        Check(Same(All(user), harmed), std::string(one.what) + ": the undoing, every byte");
    }
    { // the same names in capitals: on a Mac's and Windows' disks the same files, which must not be taken for newer ones
        const fs::path user = fresh();
        b::Where where = Player(user, "old");
        b::BeforeStart(where);
        const std::string name = Newest(where);
        const Files before = All(user);
        fs::rename(b::Long(where.home / "Games/Ikaruga/settings.ini"), b::Long(where.home / "Games/Ikaruga/SETTINGS.INI"));
        Put(where.home / "Games/Ikaruga/SETTINGS.INI", std::string(b::ReadAll(b::Long(where.home / "Games/Ikaruga/SETTINGS.INI")).size(), 'd')); // (of the same size)
        fs::rename(b::Long(where.home / "Games/Tekken 3/saves"), b::Long(where.home / "Games/Tekken 3/SAVES"));
        Check(Restore(where, name), "names in capitals: put back");
        const Files after = All(user);
        std::map<std::string, std::string> was, is;
        for (auto &[file, sum] : before) was[b::Lower(file)] = sum;
        for (auto &[file, sum] : after) is[b::Lower(file)] = sum;
        Check(was == is, "names in capitals: every byte as it was, nothing taken away");
        Check(after.count("MARE/Games/Ikaruga/settings.ini") == 1, "names in capitals: the file's own name again");
    }
    { // a game running, whoever started it
        const fs::path user = fresh();
        b::Where where = Player(user, "old");
        b::BeforeStart(where);
        const std::string name = Newest(where);
        Put(where.home / "Games/Ikaruga/settings.ini", "[defaults]\n");
        const Files harmed = All(user);
        {
            b::Playing one, two;
            one.Hold(where.home), two.Hold(where.home);
            Check(!b::Playing().Alone(where.home), "two games running: seen");
            b::AskRestore(where.home, name, b::kEverything);
            b::BeforeStart(where);
            const b::Restored how = b::TakeRestored(where.home);
            Check(how.asked && !how.ok && how.problem == b::kPlayed && how.undo.empty() && All(user) == harmed, "nothing is put back under a game that runs, and said");
        }
        Check(b::Playing().Alone(where.home), "the games ended: seen");
        Check(Restore(where, name) && All(user) != harmed, "the games ended: put back");
    }
    { // collections and saved views (launcher/src/kept_lists.h): the launcher's own, with its settings and not with a game's
        const fs::path user = fresh();
        b::Where where = Player(user, "old");
        const fs::path lists = where.home / "collections";
        const std::string one = "{\"kind\": \"collection\", \"name\": \"斑鳩\", \"games\": [\"ikaruga\"], \"later\": 1}\n", view = "{\"kind\": \"view\", \"name\": \"Shmups\"}\n";
        Put(lists / "one.json", one), Put(lists / "view.json", view), Put(lists / "one.json.tmp", "half");
        b::BeforeStart(where);
        const std::string name = Newest(where);
        std::set<std::string> groups;
        const b::Kept first = b::List(where.home).at(0);
        for (const auto &[path, entry] : first.files) {
            groups.insert(b::GroupOf(path));
        }
        Check(groups == std::set<std::string>{"", kNames[0], kNames[1], kNames[2], kNames[3]}, "collections aren't a game");
        const auto spoil = [&] {
            Put(lists / "one.json", "spoilt"), fs::remove(b::Long(lists / "view.json")), Put(lists / "since.json", "{}");
        };
        const auto back = [&] { return b::ReadAll(b::Long(lists / "one.json")) == one && b::ReadAll(b::Long(lists / "view.json")) == view && !fs::exists(b::Long(lists / "since.json")); };
        spoil();
        Check(Restore(where, name, kNames[0]) && b::ReadAll(b::Long(lists / "one.json")) == "spoilt" && fs::exists(b::Long(lists / "since.json")), "a game put back leaves the collections");
        Check(Restore(where, name, "") && back(), "MARE's settings put back: the collections with them");
        spoil();
        Check(Restore(where, name) && back(), "everything put back: the collections too");
        const std::string undo = Newest(where, "restore");
        Check(!undo.empty() && Restore(where, undo) && b::ReadAll(b::Long(lists / "one.json")) == "spoilt" && fs::exists(b::Long(lists / "since.json")), "and undone");
    }
    { // one game alone
        const fs::path user = fresh();
        b::Where where = Player(user, "old");
        b::BeforeStart(where);
        const std::string name = Newest(where);
        const Files before = All(user);
        for (auto &[file, sum] : before) {
            Put(user / b::Path(file), "spoilt");
        }
        Check(Restore(where, name, kNames[2]), "one game: put back");
        const Files after = All(user);
        Check(Only(after, kNames[2], true) == Only(before, kNames[2], true), "one game: its bytes");
        for (auto &[file, sum] : Only(after, kNames[2], false)) {
            Check(sum == b::HashOf("spoilt"), "one game: " + file + " left alone");
        }
    }
    { // 2026-12-15: a launcher that did not find the folders beside, and began anew; the next joined the two (recomp-common #211, #214)
        const fs::path user = fresh();
        b::Where where = Player(user, "dec-14", true);
        const Files before = All(user);
        b::BeforeStart(where);
        const std::string name = Newest(where);
        Check(b::List(where.home).at(0).files.size() == before.size(), "2026-12-15: the folders beside are in the backup");
        for (int n = 0; n < 2; n++) { // (fresh defaults over them, and played)
            Put(where.home / "Games" / b::Path(kNames[n]) / "settings.ini", "[defaults]\n");
            Put(where.home / "Games" / b::Path(kNames[n]) / "saves" / "sram.bin", "new");
            Put(where.home / "Games" / b::Path(kNames[n]) / "logs" / "game.log", "played");
        }
        for (const std::string &one : kNames) {
            recomp::CollectionGameFolder(where.home, one); // (joined)
        }
        Check(All(user) != before, "2026-12-15: harmed");
        Check(Restore(where, name), "2026-12-15: put back");
        Check(Same(Only(All(user), "/logs/", false), before), "2026-12-15: every byte as it was");
        for (int n = 0; n < 2; n++) { // (and this build's launcher then finds the old settings, not the defaults)
            const fs::path game = recomp::CollectionGameFolder(b::Long(where.home), kNames[n]);
            Check(b::HashOf(b::ReadAll(game / "settings.ini")) == before.at(kNames[n] + "/settings.ini") && b::HashOf(b::ReadAll(game / "saves" / "sram.bin")) == before.at(kNames[n] + "/saves/sram.bin"),
                  "2026-12-15: " + kNames[n] + " has its own settings and saves again");
        }
    }
    { // no backup: folders.h finds, and moves nothing
        const fs::path user = fresh();
        b::Where where = Player(user, "x", true);
        Put(where.home / "Games" / b::Path(kNames[1]) / "settings.ini", "[defaults]\n");
        const Files before = All(user);
        recomp::FoldersStay() = true;
        Check(recomp::CollectionGameFolder(b::Long(where.home), kNames[0]).parent_path() == b::Long(user), "staying: the old folder is used where it is");
        Check(recomp::CollectionGameFolder(b::Long(where.home), kNames[1]).parent_path().filename() == "Games", "staying: of two, the collection's");
        recomp::FoldersStay() = false;
        Check(All(user) == before, "staying: nothing moved");
    }
    { // a game started by itself, before the launcher: the launcher still copies what is beside
        const fs::path user = fresh();
        b::Where where = Player(user, "one", true), game = where;
        game.launcher = false;
        game.beside.clear();
        Check(b::BeforeStart(game).state == b::Result::State::Made, "a game by itself makes one");
        Check(b::BeforeStart(where).state == b::Result::State::Made && b::List(where.home).at(0).files.count("beside/Ikaruga/settings.ini"), "then the launcher, with the folders beside");
        Check(b::Text(b::HomeOf(where.home / "Games/Ikaruga/settings.ini")) == b::Text(where.home), "a game's settings tell the player's folder");
        Check(b::HomeOf(work / "alone" / "settings.ini").empty(), "a test's own folder has none");
    }
    { // ended halfway, at many places; then the next start
        const fs::path user = fresh();
        b::Where where = Player(user, "one");
        const Files before = All(user);
        auto kill = [&](uint64_t at, const std::string &build) {
#ifdef _WIN32
            const std::string line = "\"\"" + program + "\" --kill \"" + b::Text(user) + "\" " + std::to_string(at) + " " + build + "\"";
#else
            const std::string line = "'" + program + "' --kill '" + b::Text(user) + "' " + std::to_string(at) + " " + build;
#endif
            return std::system(line.c_str());
        };
        for (uint64_t at : {1ull, 40000ull, 3000000ull, 7000000ull, 12000000ull}) {
            Check(kill(at, "one") != 0 && b::List(where.home).empty(), "ended halfway: not offered");
        }
        Check(All(user) == before, "ended halfway: the player's files as they were");
        Check(b::BeforeStart(where).state == b::Result::State::Made && b::List(where.home).size() == 1, "and made at the next start");
        size_t inside = 0;
        for (auto &one : fs::directory_iterator(b::Long(where.home / "Backups"))) {
            inside += one.is_directory();
        }
        Check(inside == 1, "the half-made ones are cleared");
        const std::string name = Newest(where);
        for (uint64_t at : {1ull, 9000000ull, 13000000ull, 16000000ull, 20000000ull, 24000000ull}) { // (a restore, ended halfway)
            harms[2].harm(where.home);
            b::AskRestore(where.home, name, b::kEverything);
            Check(kill(at, "one") != 0, "a restore ended halfway at " + std::to_string(at));
            b::BeforeStart(where);
            Check(b::TakeRestored(where.home).ok && All(user) == before, "it goes on at the next start, every byte");
        }
    }
    { // two at once
        const fs::path user = fresh();
        b::Where where = Player(user, "one");
        std::vector<std::thread> all;
        std::vector<b::Result> how(6);
        for (int n = 0; n < 6; n++) {
            all.emplace_back([&, n] { how[n] = b::BeforeStart(where); });
        }
        for (auto &one : all) {
            one.join();
        }
        Check(b::List(where.home).size() == 1, "six starting at once make one");
        Check(std::none_of(how.begin(), how.end(), [](const b::Result &r) { return r.Failed(); }), "and none fails");
    }
    { // no room, by the system's word
        const fs::path user = fresh();
        b::Where where = Player(user, "one");
        const Files before = All(user);
        b::TestRoom() = 1000000;
        const b::Result how = b::BeforeStart(where);
        Check(how.Failed() && how.problem == b::kNoRoom && b::List(where.home).empty() && All(user) == before, "no room: said, nothing changed");
        b::TestRoom() = 0;
        Check(b::BeforeStart(where).state == b::Result::State::Made, "made once there is room");
        harms[0].harm(where.home);
        b::TestRoom() = 1000000;
        const Files harmed = All(user);
        Check(!Restore(where, Newest(where)) && All(user) == harmed, "a restore with no room changes nothing");
        b::TestRoom() = 0;
    }
#ifndef _WIN32
    const fs::path probe = work / "probe" / "a";
    Put(probe, "a");
    fs::permissions(probe, fs::perms::none, error);
    if (!std::ifstream(probe)) { // (root reads and writes anywhere; exFAT has no permissions)
        const fs::path user = fresh();
        b::Where where = Player(user, "one");
        const Files before = All(user);
        fs::permissions(where.home, fs::perms::owner_read | fs::perms::owner_exec);
        const b::Result how = b::BeforeStart(where);
        Check(how.Failed() && how.problem == b::kNoWrite && All(user) == before, "a folder that can't be written to: said");
        fs::permissions(where.home, fs::perms::owner_all);
        const fs::path file = where.home / "Games/Ikaruga/saves/sram.bin";
        fs::permissions(file, fs::perms::none);
        const b::Result some = b::BeforeStart(where);
        Check(some.state == b::Result::State::Made && some.missed == 1 && some.problem == b::kNoRead, "a file that can't be read: the rest copied, and said");
        fs::permissions(file, fs::perms::owner_all);
    } else {
        printf("(root, or a disk without permissions: the read-only folder not tried)\n");
    }
#endif
    { // a damaged backup is refused whole
        const fs::path user = fresh();
        b::Where where = Player(user, "one");
        b::BeforeStart(where);
        const b::Kept kept = b::List(where.home).at(0);
        Put(kept.folder / "player/launcher.ini", "spoilt");
        const Files before = All(user);
        Check(!Restore(where, kept.name) && All(user) == before, "a damaged backup: refused, nothing changed");
        Check(Restore(where, kept.name, "Ikaruga"), "a game of it that is whole can still be put back");
        Put(kept.folder / "manifest.txt", "mare-backup 1\nfile x 1 1 player/../../evil\n");
        Check(!Restore(where, kept.name), "a manifest that is not what was finished is no backup");
    }
    { // a file shared with other apps: only by itself
        const fs::path user = fresh();
        b::Where where = Player(user, "one");
        where.shared["CRT"] = user / "CRT" / "crt.ini";
        Put(where.shared["CRT"], "h=1");
        b::BeforeStart(where);
        const std::string name = Newest(where);
        Put(where.shared["CRT"], "h=9");
        Check(Restore(where, name) && b::ReadAll(b::Long(where.shared["CRT"])) == "h=9", "restoring all leaves the CRT's");
        Check(Restore(where, name, "shared/CRT") && b::ReadAll(b::Long(where.shared["CRT"])) == "h=1", "and by itself it is put back");
    }
    { // how many are kept
        const fs::path user = fresh();
        b::Where where = Player(user, "b0");
        for (int n = 0; n < 24; n++) {
            Put(where.home / "launcher.ini", std::to_string(n));
            where.build = "b" + std::to_string(n);
            b::BeforeStart(where);
        }
        Check(b::List(where.home).size() == b::kKeepMost, "15 at most");
        Check(b::ReadAll(b::List(where.home).at(0).folder / "player" / "launcher.ini") == "23", "the newest there");
        // (made long ago: only the last 5)
        for (const b::Kept &one : b::List(where.home)) {
            std::string text = b::ReadAll(one.folder / "manifest.txt");
            const size_t at = text.find("made ") + 5;
            text.replace(at, text.find('\n', at) - at, std::to_string(one.made - 40ll * 24 * 3600 * 1000));
            b::WriteAll(one.folder / "manifest.txt", text);
            b::WriteAll(one.folder / "finished.txt", b::HashOf(text));
        }
        b::Prune(where.home, "");
        Check(b::List(where.home).size() == b::kKeepLast, "old ones go, but the last 5");
    }
    { // before an update, then the new build's first start: one, and it says whose
        const fs::path user = fresh();
        b::Where where = Player(user, "one");
        b::BeforeStart(where);
        Put(where.home / "launcher.ini", "played");
        Check(b::BeforeUpdate(where).state == b::Result::State::Made, "before an update");
        where.build = "two";
        b::BeforeStart(where);
        Check(b::List(where.home).size() == 2 && b::List(where.home).at(0).build == "one" && b::List(where.home).at(0).kind == "update", "not made twice");
    }
    { // long paths
        fs::path user = fresh();
        for (int n = 0; n < 5; n++) {
            user /= std::string(50, static_cast<char>('a' + n));
        }
        b::Where where = Player(user, "one", true);
        const Files before = All(user);
        const b::Result made = b::BeforeStart(where);
        Check(made.state == b::Result::State::Made && made.files == before.size() && !made.missed, "paths of over 260 characters: every file copied");
        harms[0].harm(where.home);
        Remove(user / "Ikaruga");
        Check(Restore(where, Newest(where)) && Same(All(user), before), "and put back");
    }
    { // how long a start takes: 74 games
        const fs::path user = fresh();
        b::Where where = Player(user, "one");
        for (int n = 0; n < 74; n++) {
            const fs::path game = where.home / "Games" / ("Game " + std::to_string(n));
            Put(game / "settings.ini", Noise(900, n)), Put(game / "saves/sram.bin", Noise(32768, n)), Put(game / "saves/eeprom.bin", Noise(128, n));
            Put(game / "saves/a.rep", Noise(40000, n));
        }
        Put(where.home / "Games/Game 1/saves/state1.bin", Noise(75727389, 1)), Put(where.home / "Games/Game 2/saves/state1.bin", Noise(60071149, 2));
        auto time = [&](const char *what) {
            const auto from = std::chrono::steady_clock::now();
            const b::Result how = b::BeforeStart(where);
            printf("time: %s: %.0f ms (%zu files, %s, %zu linked)\n", what, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count(), how.files,
                   b::Size(how.bytes).c_str(), how.linked);
        };
        time("74 games and 130 MB of states, the first backup");
        time("the same build again");
        where.build = "two";
        Put(where.home / "launcher.ini", "played");
        time("the next build");
        fs::remove(b::Long(where.home / "Games/Game 1/saves/state1.bin")), fs::remove(b::Long(where.home / "Games/Game 2/saves/state1.bin"));
        fs::remove_all(b::Long(where.home / "Backups"));
        time("without the states, the first");
    }
    if (argc > 2) { // a small disk, filled up
        const fs::path user = b::Path(argv[2]) / "full";
        fs::remove_all(user, error);
        b::Where where = Player(user, "one");
        const Files before = All(user);
        const uint64_t room = fs::space(user).available;
        Put(user / "filler", std::string(room > 6000000 ? room - 6000000 : 0, 'x'));
        Check(b::BeforeStart(where).problem == b::kNoRoom, "a full disk, seen before");
        b::TestRoom() = UINT64_MAX / 2; // (and one that fills up under way)
        const b::Result how = b::BeforeStart(where);
        b::TestRoom() = 0;
#ifdef __APPLE__ // (APFS: a copy there takes no room until one of the two changes)
        Check(how.state == b::Result::State::Made || (how.problem == b::kNoRoom && b::List(where.home).empty()), "a disk that fills up under way");
#else
        Check(how.Failed() && how.problem == b::kNoRoom && b::List(where.home).empty(), "a disk that fills up under way: said (" + how.problem + ")");
#endif
        fs::remove(user / "filler");
        Check(All(user) == before, "the player's files as they were");
        fs::remove_all(user, error);
    }
    fs::remove_all(b::Long(work), error);
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
