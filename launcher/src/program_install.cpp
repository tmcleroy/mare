// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "program_install.h"

#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <thread>

#include "i18n.h"
#include "json.h"
#include "programs.h"
#include "run_program.h"

using recomp::Tr;
using recomp::i18n::TrFormat;

namespace mare::programs {
namespace {

#ifdef _WIN32
constexpr const char *kExe = ".exe";
#else
constexpr const char *kExe = "";
#endif
constexpr const char *kPrograms = "Programs", *kNext = ".next";

struct Place {
    fs::path beside, folder, home;
    std::string version, repo;
    std::vector<std::string> exes;
    bool app = false; // (a Mac app)
    // What the last look found for Programs/ in the newer version
    std::mutex lock;
    std::string next;
    List list;
    std::vector<std::string> changed;
};
Place &the() {
    static Place place;
    return place;
}

bool here(const fs::path &file) {
    std::error_code error;
    return fs::is_regular_file(file, error);
}
uint64_t size_of(const fs::path &file) {
    std::error_code error;
    const auto size = fs::file_size(file, error);
    return error ? 0 : static_cast<uint64_t>(size);
}
bool same(const fs::path &file, const Entry &entry) {
    return here(file) && size_of(file) == entry.size && launcher::Updater::sha256_of_file(file) == entry.sha256;
}

bool url_allowed(const std::string &url) {
    return url.find_first_of("\"' \n\r\t") == std::string::npos &&
           (url.rfind("https://", 0) == 0 || (std::getenv("RECOMP_UPDATE_RELEASES") && (url.rfind("file://", 0) == 0 || url.rfind("http://127.0.0.1:", 0) == 0))); // (tests)
}

// curl's exit code, for the player
std::string said(int code) {
    switch (code) {
    case -1: return Tr("The program couldn't be downloaded: curl didn't start.");
    case 6:
    case 7:
    case 28:
    case 35:
    case 52:
    case 56: return Tr("The program couldn't be downloaded. Check your internet connection and try again.");
    case 22:
    case 37: return Tr("There is no program to install for this version of MARE.");
    case 23: return Tr("There isn't enough disk space for the program.");
    case 33:
    case 63: return Tr("The server can't send one program by itself right now. Try again later.");
    default: return TrFormat("The program couldn't be downloaded (error {}).", {std::to_string(code)});
    }
}

int fetch_text(const std::string &url, std::string &text) {
    return url_allowed(url) ? launcher::run_program(launcher::curl_program(), {"-fsSL", "--connect-timeout", "15", "--max-time", "60", "-A", "recomp-launcher", url}, &text) : 22;
}

// Bytes from..from+size-1 of `url` into `to`. (--max-filesize: a server that answers with the whole archive is stopped there)
int fetch_range(const std::string &url, uint64_t from, uint64_t size, const fs::path &to) {
    if (!url_allowed(url)) {
        return 22;
    }
    return launcher::run_program(launcher::curl_program(),
                                 {"-fsSL", "--connect-timeout", "15", "--speed-limit", "1024", "--speed-time", "30", "--max-filesize", std::to_string(size), "-A", "recomp-launcher",
                                  "-r", std::to_string(from) + "-" + std::to_string(from + size - 1), "-o", to.u8string(), url},
                                 nullptr);
}

bool append(const fs::path &from, const fs::path &to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary | std::ios::app);
    out << in.rdbuf();
    out.close();
    return in.good() && out.good();
}

enum class Unpacked { Good, Damaged, NotWritten };
// A raw deflate stream, whole
Unpacked unpack(const fs::path &packed, const fs::path &to, uint64_t size) {
    std::ifstream in(packed, std::ios::binary);
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    z_stream z{};
    if (!out) {
        return Unpacked::NotWritten;
    }
    if (!in || inflateInit2(&z, -MAX_WBITS) != Z_OK) {
        return Unpacked::Damaged;
    }
    std::vector<char> from(1 << 16), into(1 << 18);
    int state = Z_OK;
    uint64_t written = 0;
    while (state == Z_OK) {
        in.read(from.data(), static_cast<std::streamsize>(from.size()));
        if (in.gcount() <= 0) {
            break;
        }
        z.next_in = reinterpret_cast<Bytef *>(from.data());
        z.avail_in = static_cast<uInt>(in.gcount());
        do {
            z.next_out = reinterpret_cast<Bytef *>(into.data());
            z.avail_out = static_cast<uInt>(into.size());
            state = inflate(&z, Z_NO_FLUSH);
            const size_t got = into.size() - z.avail_out;
            written += got;
            if ((state != Z_OK && state != Z_STREAM_END && state != Z_BUF_ERROR) || written > size) {
                inflateEnd(&z);
                return Unpacked::Damaged;
            }
            out.write(into.data(), static_cast<std::streamsize>(got));
        } while (z.avail_out == 0 && state != Z_STREAM_END);
        state = state == Z_BUF_ERROR ? Z_OK : state; // (it wants more)
    }
    inflateEnd(&z);
    out.close();
    return !out.good() ? Unpacked::NotWritten : state == Z_STREAM_END && written == size ? Unpacked::Good : Unpacked::Damaged;
}

// The list of this system's files in a release: the address of it, or "" and why
std::string list_url(const std::string &repo, const std::string &version, std::string &why) {
    const std::string name = std::string("update-") + launcher::Updater::platform() + ".txt";
    const char *other = std::getenv("RECOMP_UPDATE_RELEASES");
    if (!other || !*other) {
        return "https://github.com/" + repo + "/releases/download/v" + version + "/" + name;
    }
    std::string text;
    if (const int code = fetch_text(other, text)) {
        why = said(code);
        return "";
    }
    launcher::Json releases;
    if (launcher::JsonReader(text).read(releases)) {
        for (const launcher::Json &release : releases.items) {
            for (const launcher::Json &asset : release["assets"].items) {
                if (release["tag_name"].text == "v" + version && asset["name"].text == name) {
                    return asset["browser_download_url"].text;
                }
            }
        }
    }
    why = said(22);
    return "";
}

void executable(const fs::path &file) {
    std::error_code error;
    fs::permissions(file, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec, error);
}

// The programs in Programs/ that are used: not those the app has too
std::vector<std::string> outside() {
    std::vector<std::string> found;
    if (const Place &place = the(); place.app) {
        for (const std::string &exe : place.exes) {
            if (here(place.folder / exe) && !here(place.beside / exe)) {
                found.push_back(exe);
            }
        }
    }
    return found;
}

} // namespace

const Entry *List::find(const std::string &exe) const {
    const auto it = std::find_if(manifest.files.begin(), manifest.files.end(), [&](const Entry &entry) { return program_of(entry) == exe; });
    return it == manifest.files.end() ? nullptr : &*it;
}

std::string program_of(const Entry &entry) {
    std::string name = entry.path;
    if (name.rfind("Contents/MacOS/", 0) == 0) {
        name = name.substr(15);
    }
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".exe") == 0) {
        name.resize(name.size() - 4);
    }
    return !entry.executable || name.find_first_of("/.") != std::string::npos || name == "mare-launcher" ? "" : name;
}

std::string megabytes(uint64_t bytes) {
    return std::to_string(std::max<uint64_t>(1, (bytes + 500000) / 1000000)) + " MB";
}

std::atomic<bool> &installing() {
    static std::atomic<bool> one{false};
    return one;
}

std::string fetch_list(const std::string &repo, const std::string &version, List &list) {
    std::string why, text;
    const std::string url = list_url(repo, version, why);
    if (url.empty()) {
        return why;
    }
    if (const int code = fetch_text(url, text)) {
        return said(code);
    }
    list = {};
    if (!launcher::Updater::parse_manifest(text, list.manifest) || list.manifest.archive.empty() || launcher::Updater::compare_versions(list.manifest.version, version) != 0) {
        list = {};
        return said(22);
    }
    list.archive = url.substr(0, url.rfind('/') + 1) + list.manifest.archive;
    return "";
}

Result install(const List &list, const Entry &entry, const fs::path &target, const fs::path &parts, Progress &progress) {
    const auto fail = [](const std::string &why) { return Result{Came::Failed, why}; };
    std::error_code error;
    if (entry.packed == 0) {
        return fail(said(22)); // (a list that doesn't say where in the archive it is)
    }
    fs::create_directories(parts, error);
    fs::create_directories(target.parent_path(), error);
    const std::string name = program_of(entry);
    // (named by what it is to be: what is left of another version's is never added to)
    const fs::path part = parts / fs::u8path(name + "-" + entry.sha256.substr(0, 16) + ".part"), piece = parts / fs::u8path(name + ".piece");
    const fs::path made = target.parent_path() / fs::u8path("." + name + ".new");
    if (size_of(part) > entry.packed) {
        fs::remove(part, error);
    }
    uint64_t have = here(part) ? size_of(part) : 0;
    progress.size = entry.packed;
    progress.got = have;
    // (said before anything is downloaded; each folder may be on a disk of its own)
    constexpr uint64_t kSpare = 16 * 1000 * 1000;
    for (const auto &[at, needs] : {std::pair<fs::path, uint64_t>(parts, entry.packed - have + kSpare), std::pair<fs::path, uint64_t>(target.parent_path(), entry.packed - have + entry.size + kSpare)}) {
        const fs::space_info space = fs::space(at, error);
        if (!error && space.available < needs) {
            return fail(TrFormat("There isn't enough disk space for the program: {} needed.", {megabytes(needs)}));
        }
        error.clear();
    }
    // A piece at a time, of about two seconds each: Cancel is heard between them, and no more than one is lost
    uint64_t piece_size = 1 << 20;
    int tries = 0;
    while (have < entry.packed) {
        if (progress.cancel) {
            return {Came::Canceled, ""};
        }
        const uint64_t want = std::min(piece_size, entry.packed - have);
        fs::remove(piece, error);
        const auto before = std::chrono::steady_clock::now();
        std::atomic<bool> coming{true};
        std::thread look([&] { // (curl writes the file as it comes)
            while (coming) {
                progress.got = have + std::min(size_of(piece), want);
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        });
        const int code = fetch_range(list.archive, entry.offset + have, want, piece);
        coming = false;
        look.join();
        if (code == 0 && size_of(piece) != want) {
            fs::remove(piece, error);
            return fail(said(33));
        }
        if (code != 0) {
            fs::remove(piece, error);
            // (a connection that broke off is tried again twice; no connection at all is said at once)
            if ((code == 18 || code == 28 || code == 52 || code == 56 || code == 92) && ++tries < 3 && !progress.cancel) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                continue;
            }
            return progress.cancel ? Result{Came::Canceled, ""} : fail(said(code));
        }
        if (!append(piece, part) || size_of(part) != have + want) {
            fs::remove(part, error); // (half a piece at its end: of no use)
            fs::remove(piece, error);
            return fail(said(23));
        }
        fs::remove(piece, error);
        tries = 0;
        have += want;
        progress.got = have;
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
        piece_size = std::clamp<uint64_t>(static_cast<uint64_t>(static_cast<double>(want) * 2 / std::max(took, .05)), 1 << 18, 8 << 20);
    }
    if (progress.cancel) {
        return {Came::Canceled, ""};
    }
    const Unpacked unpacked = unpack(part, made, entry.size);
    if (unpacked != Unpacked::Good || !same(made, entry)) {
        fs::remove(made, error);
        if (unpacked == Unpacked::NotWritten) {
            return fail(Tr("The program couldn't be written to its folder."));
        }
        fs::remove(part, error); // (the next try is a whole one)
        return fail(Tr("The program arrived damaged, so it wasn't installed. Try again."));
    }
    executable(made);
    fs::rename(made, target, error);
    if (error) {
        fs::remove(made, error);
        return fail(Tr("The program couldn't be written to its folder."));
    }
    fs::remove(part, error);
    return {Came::Installed, ""};
}

void begin(const fs::path &home, const fs::path &beside, const std::string &version) {
    Place &place = the();
    fs::path at = beside;
    if (at.filename().empty()) {
        at = at.parent_path();
    }
    place.home = home;
    place.beside = at;
    place.version = version;
#ifdef __APPLE__
    place.app = at.filename() == "MacOS" && at.parent_path().filename() == "Contents";
#endif
    place.folder = place.app ? home / kPrograms : at;
    std::error_code error;
    // (unfinished ones of another version)
    for (fs::directory_iterator it(home / kPrograms, error), end; !error && it != end; it.increment(error)) {
        if (const std::string name = it->path().filename().u8string(); name.rfind("parts-", 0) == 0 && it->path() != parts()) {
            std::error_code ignored;
            fs::remove_all(it->path(), ignored);
        }
    }
    if (!place.app) {
        return;
    }
    // (what an update to this version brought: before_update, in the version before. Of another, the update did not happen)
    const fs::path next = place.folder / kNext;
    std::string was;
    std::ifstream(next / "version.txt") >> was;
    if (was == version) {
        for (fs::directory_iterator it(next, error), end; !error && it != end; it.increment(error)) {
            if (it->path().filename() != "version.txt" && it->is_regular_file()) {
                std::error_code ignored;
                fs::rename(it->path(), place.folder / it->path().filename(), ignored);
            }
        }
    }
    fs::remove_all(next, error);
    launcher::more_programs() = place.folder;
#ifndef _WIN32
    setenv("MARE_APP_BASE", ((at.parent_path() / "Resources").u8string() + "/").c_str(), 1);
#endif
}

fs::path folder() {
    return the().folder;
}
fs::path parts() {
    return the().home / kPrograms / fs::u8path("parts-" + the().version);
}
bool removable(const fs::path &program) {
    return here(program) && program.parent_path().lexically_normal() == the().folder.lexically_normal();
}

void set_updater(launcher::Updater &updater, const std::string &repo, std::vector<std::string> exes) {
    Place &place = the();
    place.repo = repo;
    place.exes = std::move(exes);
    if (place.app) {
        // (the app is all one: every file its signature lists, or the starter's, which has no game in it)
        const bool starter = std::none_of(place.exes.begin(), place.exes.end(), [&](const std::string &exe) { return here(place.beside / exe); });
        if (starter) {
            updater.manifest_name = std::string("update-") + launcher::Updater::platform() + "-starter.txt";
        }
        updater.leave_out = [](const Entry &) { return false; };
    } else {
        // A game of this version that isn't here isn't wanted. One that is new comes only to a player who has all the others
        updater.leave_out = [](const Entry &entry) {
            const Place &now = the();
            const std::string program = program_of(entry);
            const auto missing = [&](const std::string &exe) { return !here(now.beside / fs::u8path(exe + kExe)); };
            return !program.empty() && (std::find(now.exes.begin(), now.exes.end(), program) != now.exes.end() || std::any_of(now.exes.begin(), now.exes.end(), missing));
        };
    }
    updater.also = [](const std::string &version) {
        Place &now = the();
        launcher::Updater::Also also;
        const std::vector<std::string> mine = outside();
        List list;
        std::vector<std::string> changed;
        if (!mine.empty() && fetch_list(now.repo, version, list).empty()) {
            for (const std::string &exe : mine) {
                if (const Entry *entry = list.find(exe); entry && !same(now.folder / exe, *entry)) {
                    changed.push_back(exe);
                    also.files++;
                    also.bytes += entry->packed;
                }
            }
        }
        std::lock_guard<std::mutex> hold(now.lock);
        now.next = version;
        now.list = list;
        now.changed = changed;
        return also;
    };
}

std::string before_update() {
    Place &place = the();
    if (installing()) {
        return Tr("a game's program is being installed. Try again when it's done.");
    }
    if (!place.app) {
        return "";
    }
    std::lock_guard<std::mutex> hold(place.lock);
    const std::vector<std::string> mine = outside();
    if (mine.empty() || place.next.empty()) {
        return "";
    }
    if (place.list.archive.empty()) { // (the look for it had failed)
        if (const std::string why = fetch_list(place.repo, place.next, place.list); !why.empty()) {
            return why;
        }
    }
    const fs::path next = place.folder / kNext;
    std::error_code error;
    fs::remove_all(next, error);
    for (const std::string &exe : mine) { // (looked at again: some may have come or gone since)
        const Entry *entry = place.list.find(exe);
        if (!entry || same(place.folder / exe, *entry)) {
            continue;
        }
        Progress progress;
        if (const Result result = install(place.list, *entry, next / exe, parts(), progress); result.came != Came::Installed) {
            fs::remove_all(next, error);
            return result.why;
        }
    }
    if (fs::is_directory(next, error)) {
        std::ofstream out(next / "version.txt");
        out << place.next << "\n";
        out.close();
        if (!out.good()) {
            fs::remove_all(next, error);
            return said(23);
        }
    }
    return "";
}

} // namespace mare::programs
