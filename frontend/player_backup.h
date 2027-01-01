// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The player's settings and saves copied before a build that has not run on them yet touches them, and put back when asked.
// Released ports have lost players' settings to a new version's first start (recomp-common #211, #214: folders moved); with
// this, whatever a new version does to them, the ones from before are in Backups/, whole.
//
//   Backups/<date time> from <version> <build>/   one backup
//     player/...                the player's folder (launcher.ini, Games/<game>/...), as it was
//     beside/<game>/...         the games' folders beside it, where the launchers of before kept them (folders.h)
//     shared/<name>/...         a file kept with other apps (the CRT's crt.ini): put back only when asked for by itself
//     manifest.txt              what is in it, each file's size, time and SHA-256
//     finished.txt              the manifest's SHA-256, written last: without it, it is no backup
//   Backups/last-build.txt      the last build that ran, whose files these are
//   Backups/restore.txt         a restore asked for (the launcher), done at its next start before anything is read
//   Backups/restored.txt        how that went, for the launcher to say
//
// When: BeforeStart, at every start before anything else reads or moves the player's files, copies when the build is not the
// last one that ran (a new one, or an older one gone back to); BeforeUpdate, before the updater puts a new build in place.
// A backup that would have in it just what the newest has is not made again.
// How: files are copied, never moved, and nothing outside Backups/ is written. One not changed since the newest backup, and
// big, is a hard link to that backup's copy (never to the player's file) when that copy is still what its manifest says. One
// program at a time (a lock the system lets go of when a program ends); a half-made one is named .unfinished and is cleared.
// Kept: the last 5, and each build's newest for 30 days, 15 at most; never less than one.
// What: everything but what is named in LeftOut: a kind of file this does not know is copied.
// Nothing here knows of SDL, a window or a language: the texts are English patterns, translated where they are shown.
#pragma once

#include "kept_name.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/clonefile.h>
#endif
#endif

namespace mare::backup {

namespace fs = std::filesystem;

constexpr const char *kFolder = "Backups";
constexpr const char *kUnfinished = ".unfinished";
constexpr size_t kKeepLast = 5, kKeepMost = 15;
constexpr int64_t kKeepFor = 30ll * 24 * 3600 * 1000;
inline int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
constexpr uint64_t kLinkFrom = 256 * 1024;  // (smaller ones are always copied)
constexpr uint64_t kSpare = 20 * 1024 * 1024; // (room left on the disk for the player's own next save)

// ---- paths and small files ----------------------------------------------------------------------

inline std::string Text(const fs::path &path) { // (UTF-8, with / between folders)
    const auto text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}
inline fs::path Path(const std::string &text) {
#ifdef __cpp_char8_t
    return fs::path(std::u8string(text.begin(), text.end()));
#else
    return fs::u8path(text);
#endif
}
// Windows takes paths of over 260 characters only when they begin so (a game's long name in a deep folder)
inline fs::path Long(const fs::path &path) {
#ifdef _WIN32
    std::error_code error;
    std::wstring whole = fs::absolute(path, error).lexically_normal().make_preferred().wstring();
    if (path.native().rfind(L"\\\\?\\", 0) == 0) {
        return fs::path(path).make_preferred();
    }
    if (error) {
        return path;
    }
    while (whole.size() > 3 && whole.back() == L'\\') {
        whole.pop_back();
    }
    return whole.rfind(L"\\\\", 0) == 0 ? L"\\\\?\\UNC" + whole.substr(1) : L"\\\\?\\" + whole;
#else
    return !path.has_filename() && path.has_relative_path() ? path.parent_path() : path;
#endif
}
inline FILE *Open(const fs::path &path, const char *mode) {
#ifdef _WIN32
    return _wfopen(path.c_str(), std::wstring(mode, mode + std::strlen(mode)).c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}
inline std::string ReadAll(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    return in ? std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) : std::string();
}
// (whole, and on the disk, before it has its name)
inline bool WriteAll(const fs::path &path, const std::string &text) {
    fs::path part = path;
    part += ".part";
    FILE *out = Open(part, "wb");
    if (!out) {
        return false;
    }
    bool ok = std::fwrite(text.data(), 1, text.size(), out) == text.size() && std::fflush(out) == 0;
#ifdef _WIN32
    ok = ok && FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(out))));
#else
    ok = ok && fsync(fileno(out)) == 0;
#endif
    ok = std::fclose(out) == 0 && ok;
    std::error_code error;
    if (ok) {
        fs::rename(part, path, error);
    }
    if (!ok || error) {
        std::error_code ignored;
        fs::remove(part, ignored);
        return false;
    }
    return true;
}
inline std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// ---- SHA-256 --------------------------------------------------------------------------------------

class Sha256 {
public:
    void Add(const void *data, size_t size) {
        const uint8_t *at = static_cast<const uint8_t *>(data);
        m_size += size;
        while (size) {
            if (!m_held && size >= 64) {
                Block(at);
                at += 64;
                size -= 64;
                continue;
            }
            const size_t some = std::min(size, sizeof m_block - m_held);
            std::memcpy(m_block + m_held, at, some);
            m_held += some;
            at += some;
            size -= some;
            if (m_held == 64) {
                Block(m_block);
                m_held = 0;
            }
        }
    }
    std::string End() {
        const uint64_t bits = m_size * 8;
        const uint8_t one = 0x80, zero = 0;
        Add(&one, 1);
        while (m_held != 56) {
            Add(&zero, 1);
        }
        uint8_t length[8];
        for (int i = 0; i < 8; i++) {
            length[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
        }
        Add(length, 8);
        std::string text;
        for (uint32_t word : m_state) {
            char hex[9];
            std::snprintf(hex, sizeof hex, "%08x", static_cast<unsigned>(word));
            text += hex;
        }
        return text;
    }

private:
    static uint32_t Turn(uint32_t x, int by) { return (x >> by) | (x << (32 - by)); }
    void Block(const uint8_t *at) {
        static constexpr uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
            0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
            0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; i++) {
            w[i] = uint32_t(at[i * 4]) << 24 | uint32_t(at[i * 4 + 1]) << 16 | uint32_t(at[i * 4 + 2]) << 8 | at[i * 4 + 3];
        }
        for (int i = 16; i < 64; i++) {
            const uint32_t s0 = Turn(w[i - 15], 7) ^ Turn(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = Turn(w[i - 2], 17) ^ Turn(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = m_state[0], b = m_state[1], c = m_state[2], d = m_state[3], e = m_state[4], f = m_state[5], g = m_state[6], h = m_state[7];
        for (int i = 0; i < 64; i++) {
            const uint32_t t1 = h + (Turn(e, 6) ^ Turn(e, 11) ^ Turn(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const uint32_t t2 = (Turn(a, 2) ^ Turn(a, 13) ^ Turn(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            h = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
        }
        const uint32_t add[8] = {a, b, c, d, e, f, g, h};
        for (int i = 0; i < 8; i++) {
            m_state[i] += add[i];
        }
    }
    uint32_t m_state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t m_block[64];
    size_t m_held = 0;
    uint64_t m_size = 0;
};

inline std::string HashOf(const std::string &text) {
    Sha256 sum;
    sum.Add(text.data(), text.size());
    return sum.End();
}

// How far it is: called now and then with the bytes done and in all
using Progress = std::function<void(uint64_t, uint64_t)>;

struct Meter {
    Progress tell;
    uint64_t done = 0, all = 0;
    void Add(uint64_t bytes) {
        done += bytes;
        if (tell) {
            tell(std::min(done, all), all);
        }
    }
};

// A file's bytes, hashed, and written to `to` unless that is empty. false: `why` is "read", "room" or "write"
inline bool Pass(const fs::path &from, const fs::path &to, std::string &sum, uint64_t &size, std::string &why, Meter *meter) {
    FILE *in = Open(from, "rb");
    if (!in) {
        why = "read";
        return false;
    }
    FILE *out = to.empty() ? nullptr : Open(to, "wb");
    if (!to.empty() && !out) {
        why = errno == ENOSPC ? "room" : "write";
        std::fclose(in);
        return false;
    }
    static thread_local std::vector<char> room(1 << 20);
    Sha256 hash;
    size = 0;
    why.clear();
    size_t got = 0;
    while (why.empty() && (got = std::fread(room.data(), 1, room.size(), in)) > 0) {
        hash.Add(room.data(), got);
        size += got;
        if (out && std::fwrite(room.data(), 1, got, out) != got) {
            why = errno == ENOSPC ? "room" : "write";
        }
        if (meter) {
            meter->Add(got);
        }
    }
    if (why.empty() && std::ferror(in)) {
        why = "read";
    }
    std::fclose(in);
    if (out && std::fclose(out) != 0 && why.empty()) {
        why = errno == ENOSPC ? "room" : "write";
    }
    sum = hash.End();
    return why.empty();
}

// ---- one program at a time ------------------------------------------------------------------------

inline constexpr const char *kPlaying = "playing"; // (in Backups)

class Lock {
public:
    explicit Lock(const fs::path &file, int seconds = 120) {
        for (int tries = 0;; tries++) {
#ifdef _WIN32
            m_file = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            m_held = m_file != INVALID_HANDLE_VALUE;
            const bool wait = !m_held && GetLastError() == ERROR_SHARING_VIOLATION;
#else
            if (m_file < 0) {
                m_file = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
            }
            m_held = m_file >= 0 && flock(m_file, LOCK_EX | LOCK_NB) == 0;
            bool wait = !m_held && m_file >= 0 && errno == EWOULDBLOCK;
            if (!m_held && !wait && m_file >= 0) {
                m_held = true; // (a file system with no locks: there a second program at the same time is not kept out)
            }
#endif
            if (m_held || !wait || tries >= seconds * 20) {
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    ~Lock() {
#ifdef _WIN32
        if (m_file != INVALID_HANDLE_VALUE) {
            CloseHandle(m_file);
        }
#else
        if (m_file >= 0) {
            close(m_file);
        }
#endif
    }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;
    bool Held() const { return m_held; }

private:
#ifdef _WIN32
    HANDLE m_file = INVALID_HANDLE_VALUE;
#else
    int m_file = -1;
#endif
    bool m_held = false;
};

// Held by a game for as long as it runs, however it was started (a Steam shortcut's is not the launcher's to see): nothing is put
// back under a game, that would write its own over it as it ends. Any number of games hold it at once
class Playing {
public:
    Playing() = default;
    ~Playing() { Close(); }
    Playing(const Playing &) = delete;
    Playing &operator=(const Playing &) = delete;
    // (waits while something is put back; no Backups folder, or one that can't be written to: nothing to hold)
    void Hold(const fs::path &home) {
        for (int tries = 0; tries < 200 && !Held(); tries++) {
            if (!Open(Long(home) / kFolder / kPlaying, false)) {
                return;
            }
            if (!Held()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
    }
    // Whether no game holds it; kept so, for a restore, until this is gone
    bool Alone(const fs::path &home) { return !Open(Long(home) / kFolder / kPlaying, true) || Held(); }

private:
#ifdef _WIN32
    bool Held() const { return m_file != INVALID_HANDLE_VALUE; }
    bool Open(const fs::path &file, bool alone) { // (false: there can be none)
        m_file = CreateFileW(file.c_str(), GENERIC_READ, alone ? 0 : FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        return Held() || GetLastError() == ERROR_SHARING_VIOLATION;
    }
    void Close() {
        if (Held()) {
            CloseHandle(m_file);
        }
    }
    HANDLE m_file = INVALID_HANDLE_VALUE;
#else
    bool Held() const { return m_held; }
    bool Open(const fs::path &file, bool alone) {
        if (m_file < 0) {
            m_file = open(file.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
        }
        m_held = m_file >= 0 && flock(m_file, (alone ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0;
        return m_held || (m_file >= 0 && errno == EWOULDBLOCK);
    }
    void Close() {
        if (m_file >= 0) {
            close(m_file);
        }
    }
    int m_file = -1;
    bool m_held = false;
#endif
};

// ---- what is copied -------------------------------------------------------------------------------

// Whose files: the player's folder and those the launchers of before had beside it, and the build that asks
struct Where {
    fs::path home;                 // (MARE's folder of the player's; a test's own)
    std::vector<fs::path> beside;  // (the launcher's to say: each game's folder as folders.h would find and join it, there or not)
    std::map<std::string, fs::path> shared; // (name: file)
    std::string build, version;    // (this program's)
    bool launcher = false;         // (it knows the folders beside, and does the restores asked for)
};

// Left out, by name: pictures, sounds and films made from the games, what is made again by itself, and the games' own files
inline bool LeftOutFolder(const std::string &name) {
    static const std::set<std::string> kNames = {"covers", "shaders", "logs", "videos", "clips", "screenshots", "exports", "side-art", "programs"};
    return kNames.count(Lower(name)) != 0;
}
inline bool LeftOut(const fs::path &file, bool in_soundtrack) {
    static const std::set<std::string> kNames = {"features-cache.txt", "rom-cache.txt", "picture.png", "problem log.txt", "frame_data.csv", ".ds_store", "thumbs.db", "desktop.ini", ".writable"};
    static const std::set<std::string> kKinds = {".log", ".mp4", ".mkv", ".webm", ".mov", ".part", ".tmp", ".zip", ".7z", ".rar", ".chd", ".cue", ".gdi", ".iso"};
    static const std::set<std::string> kSounds = {".wav", ".mp3", ".flac", ".ogg", ".opus", ".m4a", ".aac", ".aif", ".aiff", ".wma", ".bin", ".img"};
    const std::string kind = Lower(Text(file.extension()));
    if (Text(file.filename()).rfind("._", 0) == 0) {
        return true; // (macOS' own beside each file, on a disk that is not a Mac's)
    }
    if (Lower(Text(file.parent_path().filename())) == "replays" && (kind == ".bin" || kind == ".ncr") && port::KeptName(Text(file.stem()))) {
        return true; // (Save all replays' own, up to 300 MB a game; one the player named is copied)
    }
    return kNames.count(Lower(Text(file.filename()))) || kKinds.count(kind) || (in_soundtrack && kSounds.count(kind));
}

struct Item {
    std::string path; // (in the backup: player/Games/Ikaruga/settings.ini)
    fs::path file;    // (the player's)
    uint64_t size = 0;
    int64_t time = 0; // (the file system's own count, compared only with its like)
};

inline int64_t TimeOf(const fs::path &file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    return error ? 0 : static_cast<int64_t>(time.time_since_epoch().count());
}

inline void ScanInto(const fs::path &folder, const std::string &as, bool top, bool soundtrack, std::vector<Item> &found, std::vector<std::string> &missed) {
    std::error_code error;
    fs::directory_iterator each(folder, error), end;
    if (error) {
        missed.push_back(as);
        return;
    }
    for (; each != end; each.increment(error)) {
        const std::string name = Text(each->path().filename()), path = as + "/" + name;
        std::error_code e;
        const fs::file_status itself = each->symlink_status(e);
        if (fs::is_directory(itself)) { // (a link to a folder is not followed: a ROM folder, say)
            if (!(top && name == kFolder) && !LeftOutFolder(name)) {
                ScanInto(each->path(), path, false, soundtrack || Lower(name) == "soundtrack" || Lower(name) == "soundtracks", found, missed);
            }
        } else if (fs::is_regular_file(each->status(e)) && !LeftOut(each->path(), soundtrack)) {
            if (path.find('\n') != std::string::npos) {
                missed.push_back(as + "/?");
                continue;
            }
            Item one{path, each->path(), 0, 0};
            one.size = fs::file_size(one.file, e);
            one.time = TimeOf(one.file);
            found.push_back(one);
        }
    }
    if (error) {
        missed.push_back(as);
    }
}

inline std::vector<Item> Scan(const Where &where, std::vector<std::string> &missed) {
    std::vector<Item> found;
    std::error_code error;
    // (there, but not to be looked into: missed, never taken for nothing to copy)
    const auto folder = [&](const fs::path &one, const std::string &as) {
        const fs::file_status status = fs::status(one, error);
        if (status.type() == fs::file_type::none || status.type() == fs::file_type::unknown) {
            missed.push_back(as);
        }
        return fs::is_directory(status);
    };
    const fs::path home = Long(where.home);
    if (folder(home, "player")) {
        ScanInto(home, "player", true, false, found, missed);
    }
    for (const fs::path &beside : where.beside) {
        const fs::path one = Long(beside);
        const std::string as = "beside/" + Text(one.filename());
        if (folder(one, as) && !fs::equivalent(one, home, error)) {
            ScanInto(one, as, false, false, found, missed);
        }
    }
    for (const auto &[name, file] : where.shared) {
        const fs::path at = Long(file);
        if (fs::is_regular_file(at, error)) {
            found.push_back({"shared/" + name + "/" + Text(file.filename()), at, static_cast<uint64_t>(fs::file_size(at, error)), TimeOf(at)});
        }
    }
    std::sort(found.begin(), found.end(), [](const Item &a, const Item &b) { return a.path < b.path; });
    return found;
}

// ---- a backup ---------------------------------------------------------------------------------------

struct Entry {
    std::string sum;
    uint64_t size = 0;
    int64_t time = 0;
};

struct Kept {
    std::string name;    // (its folder's, in Backups)
    fs::path folder;
    int64_t made = 0;    // (milliseconds since 1970)
    std::string when, kind, build, version; // (kind: start, update, restore. build, version: whose files these are)
    std::map<std::string, Entry> files;
    std::vector<std::string> missed;
    uint64_t bytes = 0;
};

// Whose a file is: a game's folder's name ("Games/<name>/", "<id>/" in a test's home, beside/<name>/), "" the launcher's own (its
// collections and saved views too: kept_lists.h),
// "shared/<name>" one kept with other apps
inline std::string GroupOf(const std::string &path) {
    std::vector<std::string> parts;
    for (size_t at = 0; at <= path.size();) {
        const size_t slash = std::min(path.find('/', at), path.size());
        parts.push_back(path.substr(at, slash - at));
        at = slash + 1;
    }
    if (parts[0] == "shared") {
        return parts.size() > 1 ? "shared/" + parts[1] : "shared";
    }
    if (parts[0] == "beside") {
        return parts.size() > 1 ? parts[1] : "";
    }
    if (parts.size() > 3 && parts[1] == "Games") {
        return parts[2];
    }
    return parts.size() > 2 && parts[1] != "Games" && parts[1] != "collections" ? parts[1] : "";
}

inline bool ReadKept(const fs::path &folder, Kept &kept) {
    const std::string text = ReadAll(folder / "manifest.txt");
    std::string mark = ReadAll(folder / "finished.txt");
    while (!mark.empty() && (mark.back() == '\n' || mark.back() == '\r')) {
        mark.pop_back();
    }
    if (text.empty() || mark != HashOf(text)) {
        return false;
    }
    kept = {};
    kept.folder = folder;
    kept.name = Text(folder.filename());
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t space = line.find(' ');
        const std::string word = line.substr(0, space), rest = space == std::string::npos ? "" : line.substr(space + 1);
        if (word == "mare-backup" && rest != "1") {
            return false; // (a later MARE's)
        } else if (word == "made") {
            kept.made = std::strtoll(rest.c_str(), nullptr, 10);
        } else if (word == "when") {
            kept.when = rest;
        } else if (word == "kind") {
            kept.kind = rest;
        } else if (word == "build") {
            kept.build = rest;
        } else if (word == "version") {
            kept.version = rest;
        } else if (word == "missed") {
            kept.missed.push_back(rest);
        } else if (word == "file") {
            const size_t a = rest.find(' '), b = rest.find(' ', a + 1), c = rest.find(' ', b + 1);
            if (c == std::string::npos) {
                return false;
            }
            Entry entry{rest.substr(0, a), std::strtoull(rest.c_str() + a + 1, nullptr, 10), std::strtoll(rest.c_str() + b + 1, nullptr, 10)};
            kept.bytes += entry.size;
            kept.files[rest.substr(c + 1)] = entry;
        }
    }
    return true;
}

// The finished ones, the newest first
inline std::vector<Kept> List(const fs::path &home) {
    std::vector<Kept> list;
    std::error_code error;
    for (fs::directory_iterator each(Long(home) / kFolder, error), end; !error && each != end; each.increment(error)) {
        Kept one;
        if (each->path().extension() != kUnfinished && ReadKept(each->path(), one)) {
            list.push_back(std::move(one));
        }
    }
    std::sort(list.begin(), list.end(), [](const Kept &a, const Kept &b) { return a.made != b.made ? a.made > b.made : a.name > b.name; });
    return list;
}

// How it went. problem: "" or one of the kProblems patterns, `about` for its {}
struct Result {
    enum class State { Nothing, Made, Failed } state = State::Nothing;
    std::string problem, about;
    std::string name;                      // (Made: the backup's folder)
    size_t files = 0, linked = 0, missed = 0;
    uint64_t bytes = 0;
    bool Failed() const { return state == State::Failed; }
};
constexpr const char *kNoRoom = "there is not enough room on the disk ({} needed)";
constexpr const char *kNoWrite = "MARE can't write to {}";
constexpr const char *kNoRead = "{} can't be read";
constexpr const char *kBusy = "another MARE program is still making one";

inline std::string Size(uint64_t bytes) {
    char text[32];
    if (bytes >= 100 * 1024) {
        std::snprintf(text, sizeof text, "%.1f MB", bytes / 1048576.0);
    } else {
        std::snprintf(text, sizeof text, "%.0f KB", std::max(1.0, bytes / 1024.0));
    }
    return text;
}

// (tests: a disk with so much room; 0: ask the system)
inline uint64_t &TestRoom() {
    static uint64_t room = 0;
    return room;
}
inline uint64_t RoomAt(const fs::path &folder) {
    std::error_code error;
    const auto space = fs::space(folder, error);
    return TestRoom() ? TestRoom() : error ? UINT64_MAX : static_cast<uint64_t>(space.available);
}

struct LastBuild {
    std::string build, version;
    bool beside = false; // (the folders beside were looked at too)
};
inline LastBuild ReadLast(const fs::path &backups) {
    LastBuild last;
    std::ifstream in(backups / "last-build.txt");
    std::string beside;
    std::getline(in, last.build);
    std::getline(in, last.version);
    std::getline(in, beside);
    last.beside = beside == "all";
    return last;
}
inline bool WriteLast(const fs::path &backups, const Where &where) {
    return WriteAll(backups / "last-build.txt", where.build + "\n" + where.version + "\n" + (where.launcher ? "all" : "player") + "\n");
}

inline void Clear(const fs::path &backup) {
    // (first no longer a backup, then gone: stopped halfway it is never offered)
    fs::path aside = backup;
    std::error_code error;
    if (backup.extension() != kUnfinished) {
        aside += kUnfinished;
        fs::rename(backup, aside, error);
        if (error) {
            return;
        }
    }
    fs::remove_all(aside, error);
}

inline void Prune(const fs::path &home, const std::string &needed) {
    const std::vector<Kept> list = List(home);
    const int64_t now = Now();
    std::set<std::string> builds;
    size_t kept = 0;
    for (size_t n = 0; n < list.size(); n++) {
        const Kept &one = list[n];
        const bool newest = builds.insert(one.build + " " + one.kind).second;
        const bool keep = n < kKeepLast || one.name == needed || (newest && now - one.made < kKeepFor && kept < kKeepMost);
        if (keep) {
            kept++;
        } else {
            Clear(one.folder);
        }
    }
}

inline bool CloneFile(const fs::path &from, const fs::path &to) {
#ifdef __APPLE__
    return clonefile(from.c_str(), to.c_str(), CLONE_NOFOLLOW) == 0; // (APFS: no room taken until one of the two changes)
#else
    (void)from, (void)to;
    return false;
#endif
}

inline void Pattern(Result &result, const char *problem, const std::string &about) {
    result.state = Result::State::Failed;
    result.problem = problem;
    result.about = about;
}

// (the lock is held) Everything of the player's into a new backup, named as `last` build's files
inline Result Make(const Where &where, const LastBuild &last, const std::string &kind, const Progress &progress, bool always) {
    Result result;
    const fs::path home = Long(where.home), backups = home / kFolder;
    std::error_code error;
    for (fs::directory_iterator each(backups, error), end; !error && each != end; each.increment(error)) {
        if (each->path().extension() == kUnfinished) {
            fs::remove_all(each->path(), error); // (one stopped halfway)
        }
    }
    std::vector<std::string> missed;
    const std::vector<Item> items = Scan(where, missed);
    if (items.empty() && missed.empty() && !always) {
        return result;
    }
    const std::vector<Kept> before = List(where.home);
    const Kept *newest = before.empty() ? nullptr : &before.front();
    auto same = [&](const Item &item) -> const Entry * {
        if (!newest) {
            return nullptr;
        }
        const auto found = newest->files.find(item.path);
        return found != newest->files.end() && found->second.size == item.size && found->second.time == item.time && item.time ? &found->second : nullptr;
    };
    if (newest && !always && newest->files.size() == items.size() && missed == newest->missed && std::all_of(items.begin(), items.end(), same)) {
        result.name = newest->name; // (nothing changed since: that one is these files')
        return result;
    }
    Meter meter{progress, 0, 0};
    uint64_t fresh = 0;
    for (const Item &item : items) {
        meter.all += item.size;
        fresh += item.size < kLinkFrom || !same(item) ? item.size : 0;
    }
    if (const uint64_t needed = fresh + items.size() * 4096 + kSpare; RoomAt(home) < needed) {
        Pattern(result, kNoRoom, Size(needed));
        return result;
    }
    const std::time_t now = std::time(nullptr);
    char when[32] = "";
    if (const std::tm *local = std::localtime(&now)) {
        std::strftime(when, sizeof when, "%Y-%m-%d %H.%M.%S", local);
    }
    std::string name = std::string(when) + " from " + (last.version.empty() ? "an earlier build" : last.version + (last.build.empty() ? "" : " " + last.build));
    for (char &c : name) {
        c = std::strchr("<>:\"/\\|?*", c) || static_cast<unsigned char>(c) < 32 ? '-' : c;
    }
    std::string free_name = name;
    for (int n = 2; fs::exists(backups / Path(free_name), error); n++) {
        free_name = name + " (" + std::to_string(n) + ")";
    }
    const fs::path done = backups / Path(free_name), folder = backups / Path(free_name + kUnfinished);
    fs::create_directories(folder, error);
    auto fail = [&](const char *problem, const std::string &about) {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
        Pattern(result, problem, about);
        return result;
    };
    if (error) {
        return fail(kNoWrite, Text(where.home / kFolder));
    }
    std::string manifest = "mare-backup 1\nmade " + std::to_string(static_cast<long long>(std::max(Now(), newest ? newest->made + 1 : 0))) + "\nwhen " + when + "\nkind " + kind + "\nbuild " + last.build + "\nversion " +
                           last.version + "\n";
    std::set<fs::path> made;
    for (const Item &item : items) {
        const fs::path in = (folder / Path(item.path).make_preferred()).parent_path();
        if (made.insert(in).second) {
            fs::create_directories(in, error);
            if (error) {
                return fail(kNoWrite, Text(where.home / kFolder));
            }
        }
    }
    // Each file on whichever of a few threads is free; how far it is told from this one
    struct Copied {
        std::string sum, why;
        uint64_t size = 0;
        int64_t time = 0;
        bool ok = false, linked = false;
    };
    std::vector<Copied> copied(items.size());
    std::atomic<size_t> next{0}, finished{0};
    std::atomic<uint64_t> through{0};
    std::atomic<bool> stop{false};
    const auto copy = [&] {
        for (size_t n; !stop && (n = next++) < items.size(); finished++) {
            const Item &item = items[n];
            Copied &one = copied[n];
            const fs::path to = folder / Path(item.path).make_preferred();
            std::error_code e;
            one.time = item.time;
            if (const Entry *known = item.size >= kLinkFrom ? same(item) : nullptr) {
                // (a copy that is damaged is not handed on; a file system without links: copied)
                const fs::path theirs = newest->folder / Path(item.path).make_preferred();
                if (Pass(theirs, {}, one.sum, one.size, one.why, nullptr) && one.sum == known->sum && one.size == item.size) {
                    fs::create_hard_link(theirs, to, e);
                    one.ok = one.linked = !e;
                }
            }
            // (a file a running game writes to while it is read: read again; one always being written to, as it was last read)
            for (int tries = 0; tries < 3 && !one.linked; tries++) {
                one.time = TimeOf(item.file);
                fs::remove(to, e);
                const bool clone = item.size >= kLinkFrom && CloneFile(item.file, to);
                one.ok = Pass(clone ? to : item.file, clone ? fs::path() : to, one.sum, one.size, one.why, nullptr);
                if ((one.ok && one.time == TimeOf(item.file)) || (!one.ok && one.why != "read")) {
                    break;
                }
            }
            if (one.ok && !one.linked) {
                fs::last_write_time(to, fs::last_write_time(item.file, e), e); // (for the player who looks in the folder)
            } else if (!one.ok) {
                fs::remove(to, e);
                stop = stop || one.why != "read";
            }
            through += item.size;
        }
    };
    std::vector<std::thread> threads;
    const size_t many = std::min<size_t>(items.size(), std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
    for (size_t n = 0; n < many; n++) {
        threads.emplace_back(copy);
    }
    struct Join {
        std::vector<std::thread> &all;
        ~Join() {
            for (std::thread &one : all) {
                one.join();
            }
        }
    };
    {
        const Join join{threads};
        while (progress && !stop && finished < items.size()) {
            progress(through, meter.all);
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    }
    if (progress) {
        progress(through, meter.all);
    }
    for (size_t n = 0; n < items.size(); n++) {
        const Copied &one = copied[n];
        if (one.why == "room") {
            return fail(kNoRoom, Size(fresh + kSpare));
        }
        if (one.why == "write") {
            return fail(kNoWrite, Text(where.home / kFolder));
        }
        if (!one.ok) {
            if (fs::exists(items[n].file, error)) { // (else: gone since it was listed)
                missed.push_back(items[n].path);
            }
            continue;
        }
        manifest += "file " + one.sum + " " + std::to_string(one.size) + " " + std::to_string(static_cast<long long>(one.time)) + " " + items[n].path + "\n";
        result.files++;
        result.linked += one.linked;
        result.bytes += one.size;
    }
    for (const std::string &one : missed) {
        manifest += "missed " + one + "\n";
    }
    if (!WriteAll(folder / "manifest.txt", manifest) || !WriteAll(folder / "finished.txt", HashOf(manifest) + "\n")) {
        return fail(RoomAt(home) < kSpare ? kNoRoom : kNoWrite, RoomAt(home) < kSpare ? Size(fresh + kSpare) : Text(where.home / kFolder));
    }
    fs::rename(folder, done, error);
    if (error) {
        return fail(kNoWrite, Text(where.home / kFolder));
    }
    result.state = Result::State::Made;
    result.name = free_name;
    result.missed = missed.size();
    if (!missed.empty()) {
        result.problem = kNoRead;
        result.about = missed.front();
    }
    return result;
}

// ---- putting one back --------------------------------------------------------------------------------

constexpr const char *kEverything = "*"; // (all but what is shared with other apps)
inline bool InGroup(const std::string &path, const std::string &group) {
    const std::string own = GroupOf(path);
    return group == kEverything ? own.rfind("shared/", 0) != 0 : own == group;
}

// Asked for: done at the launcher's next start (BeforeStart), before anything has read what it puts back
inline bool AskRestore(const fs::path &home, const std::string &name, const std::string &group) {
    return WriteAll(Long(home) / kFolder / "restore.txt", name + "\n" + group + "\n");
}

struct Restored {
    bool asked = false, ok = false;
    std::string problem, about; // (as Result's; kDamaged)
    std::string from, undo, group; // (the backup put back, the one made of what was there)
    size_t files = 0, taken_away = 0;
};
constexpr const char *kDamaged = "{} in the backup is damaged";
constexpr const char *kPlayed = "a game is running";
constexpr const char *kGone = "the backup is no longer there";

inline fs::path PlaceOf(const Where &where, const std::string &path) {
    const size_t slash = path.find('/');
    const std::string root = path.substr(0, slash), rest = path.substr(slash + 1);
    if (root == "player") {
        return Long(where.home / Path(rest));
    }
    if (root == "beside") {
        return Long(Long(where.home).parent_path() / Path(rest));
    }
    const size_t name = rest.find('/');
    const auto shared = where.shared.find(rest.substr(0, name));
    return shared == where.shared.end() ? fs::path() : Long(shared->second);
}
inline bool SafePath(const std::string &path) {
    if (path.find('\\') != std::string::npos || path.find(':') != std::string::npos) {
#ifdef _WIN32
        return false;
#endif
    }
    for (const fs::path &part : Path(path)) {
        if (part == ".." || part == "." || part.is_absolute()) {
            return false;
        }
    }
    return path.rfind("player/", 0) == 0 || path.rfind("beside/", 0) == 0 || path.rfind("shared/", 0) == 0;
}

// (the lock is held) `journal`: restore.txt: the backup, what of it, and, once made, the backup of what was there; stopped after
// that, the next start goes on from there
inline Restored DoRestore(const Where &where, const Progress &progress) {
    Restored done;
    const fs::path backups = Long(where.home) / kFolder, journal = backups / "restore.txt";
    {
        std::ifstream in(journal);
        if (!in) {
            return done;
        }
        std::getline(in, done.from);
        std::getline(in, done.group);
        std::getline(in, done.undo);
    }
    std::error_code error;
    Playing alone;
    const bool played = !alone.Alone(where.home);
    if (played && !done.undo.empty()) {
        return {}; // (one stopped halfway: gone on with at the next start)
    }
    done.asked = true;
    auto finish = [&](const char *problem, const std::string &about) {
        done.ok = !problem;
        done.problem = problem ? problem : "";
        done.about = about;
        WriteAll(backups / "restored.txt", std::string(done.ok ? "ok" : "failed") + "\n" + done.from + "\n" + done.group + "\n" + done.undo + "\n" + done.problem + "\n" +
                                               done.about + "\n" + std::to_string(done.files) + "\n");
        fs::remove(journal, error);
        return done;
    };
    if (played) {
        return finish(kPlayed, "");
    }
    Kept kept;
    if (done.from.empty() || done.from.find_first_of("/\\") != std::string::npos || !ReadKept(backups / Path(done.from), kept)) {
        return finish(kGone, done.from);
    }
    std::map<std::string, Entry> files;
    uint64_t bytes = 0;
    for (const auto &[path, entry] : kept.files) {
        if (InGroup(path, done.group) && SafePath(path)) {
            files[path] = entry;
            bytes += entry.size;
        }
    }
    Meter meter{progress, 0, bytes * 2};
    // 1. Every file of it is what the manifest says, before anything is changed
    for (const auto &[path, entry] : files) {
        std::string sum, why;
        uint64_t size = 0;
        if (!Pass(kept.folder / Path(path).make_preferred(), {}, sum, size, why, &meter) || sum != entry.sum || size != entry.size) {
            return finish(kDamaged, path);
        }
    }
    // 2. What is there now, in a backup of its own
    if (done.undo.empty()) {
        if (RoomAt(where.home) < bytes + kSpare) {
            return finish(kNoRoom, Size(bytes + kSpare));
        }
        const Result undo = Make(where, {where.build, where.version, true}, "restore", {}, true);
        if (undo.Failed() || undo.missed) {
            return finish(undo.problem == kNoRoom ? kNoRoom : undo.problem == kNoRead ? kNoRead : kNoWrite, undo.about);
        }
        done.undo = undo.name.empty() ? "-" : undo.name;
        if (!WriteAll(journal, done.from + "\n" + done.group + "\n" + done.undo + "\n")) {
            return finish(kNoWrite, Text(where.home / kFolder));
        }
    }
    // 3. Each file put in place, whole, over what is there
    for (const auto &[path, entry] : files) {
        const fs::path to = PlaceOf(where, path);
        if (to.empty()) {
            continue;
        }
        for (fs::path in = to.parent_path(); in.has_relative_path(); in = in.parent_path()) {
            const fs::file_status itself = fs::symlink_status(in, error);
            if (fs::is_directory(fs::status(in, error))) {
                break;
            }
            if (fs::exists(itself)) { // (a file where a folder was: it is in the other backup)
                fs::remove(in, error);
            }
        }
        fs::create_directories(to.parent_path(), error);
        fs::path part = to;
        part += ".part";
        std::string sum, why;
        uint64_t size = 0;
        if (!Pass(kept.folder / Path(path).make_preferred(), part, sum, size, why, &meter) || sum != entry.sum) {
            fs::remove(part, error);
            return finish(why == "room" ? kNoRoom : why == "read" ? kNoRead : kNoWrite, why == "room" ? Size(bytes + kSpare) : Text(to));
        }
        if (fs::is_directory(fs::symlink_status(to, error))) { // (a folder where the file was: what is in it is in the other backup)
            fs::remove_all(to, error);
        }
        fs::rename(part, to, error);
#ifdef _WIN32
        if (error) { // (one marked read-only)
            std::error_code ignored;
            fs::permissions(to, fs::perms::owner_write, fs::perm_options::add, ignored);
            fs::rename(part, to, error);
        }
#endif
        if (error) {
            std::error_code ignored;
            fs::remove(part, ignored);
            return finish(kNoWrite, Text(to));
        }
        fs::last_write_time(to, fs::file_time_type(fs::file_time_type::duration(entry.time)), error);
        done.files++;
    }
    // 4. What came since, taken out of its way (it is in the backup made in 2); then the folders that leaves empty
    std::vector<std::string> missed;
    std::set<fs::path> emptied;
    Kept undo;
    const bool known = ReadKept(backups / Path(done.undo), undo);
    std::string left;
    for (const Item &item : Scan(where, missed)) {
        if (!InGroup(item.path, done.group) || files.count(item.path)) {
            continue;
        }
        // (one just put back, listed by another spelling of its name: a disk that takes Settings.ini and settings.ini for one
        // file, or é's two spellings, keeps the name that was there)
        const auto same = std::find_if(files.begin(), files.end(), [&](const auto &one) {
            std::error_code no;
            return one.second.size == item.size && fs::equivalent(item.file, PlaceOf(where, one.first), no) && !no;
        });
        if (same != files.end()) {
            std::error_code no;
            fs::rename(item.file, PlaceOf(where, same->first), no); // (the name as it was, where the disk can)
            continue;
        }
        const auto saved = undo.files.find(item.path);
        if (!known || saved == undo.files.end() || saved->second.size != item.size) {
            left = item.path; // (not in it: left where it is)
            continue;
        }
        // (macOS on exFAT lists é in a spelling it then won't remove: said to be left, not to be gone)
        if (fs::remove(item.file, error) && !error) {
            done.taken_away++;
            emptied.insert(item.file.parent_path());
        } else {
            left = item.path;
        }
    }
    const fs::path home = Long(where.home), around = home.parent_path();
    for (fs::path folder : emptied) {
        while (folder != home && folder != around && folder.has_relative_path() && fs::is_empty(folder, error) && !error && fs::remove(folder, error)) {
            folder = folder.parent_path();
        }
    }
    // (`earlier/`, which folders.h makes as it joins a game's two folders and then takes as the sign that it has: with only
    // pictures and logs left in it, it would keep a folder put back beside from being found)
    for (const auto &[path, entry] : files) {
        if (path.rfind("beside/", 0) == 0) {
            const fs::path game = home / "Games" / Path(GroupOf(path)), earlier = game / "earlier";
            std::vector<Item> in;
            if (fs::is_directory(earlier, error)) {
                ScanInto(earlier, "earlier", false, false, in, missed);
                if (in.empty()) {
                    fs::path aside = game / "logs" / Path("before " + done.undo);
                    fs::create_directories(aside.parent_path(), error);
                    fs::rename(earlier, aside, error);
                }
            }
        }
    }
    return left.empty() ? finish(nullptr, "") : finish(nullptr, left);
}

// How the last restore went, said once: read, and taken away
inline Restored TakeRestored(const fs::path &home) {
    Restored done;
    const fs::path file = Long(home) / kFolder / "restored.txt";
    {
        std::ifstream in(file);
        std::string state, count;
        if (!in || !std::getline(in, state)) {
            return done;
        }
        done.asked = true;
        done.ok = state == "ok";
        std::getline(in, done.from);
        std::getline(in, done.group);
        std::getline(in, done.undo);
        std::getline(in, done.problem);
        std::getline(in, done.about);
        std::getline(in, count);
        done.files = std::strtoul(count.c_str(), nullptr, 10);
    }
    std::error_code error;
    fs::remove(file, error);
    return done;
}

// ---- when ----------------------------------------------------------------------------------------------

// Before anything of the player's is read, moved or written. Failed: no backup could be made; the program goes on, says so, and
// moves nothing (recomp::FoldersStay). It is tried again at the next start
inline Result BeforeStart(const Where &where, const Progress &progress = {}) {
    std::error_code error;
    const fs::path home = Long(where.home), backups = home / kFolder;
    const auto wanted = [&] {
        const LastBuild last = ReadLast(backups);
        const bool beside = where.launcher && !last.beside && std::any_of(where.beside.begin(), where.beside.end(), [&](const fs::path &one) { return fs::is_directory(Long(one), error); });
        return last.build.empty() || last.build != where.build || beside || (where.launcher && fs::exists(backups / "restore.txt", error));
    };
    if (!wanted()) {
        return {}; // (every start but a new build's first: one small file read)
    }
    Result result;
    const bool there = fs::exists(home, error);
    fs::create_directories(backups, error);
    if (error) {
        std::vector<std::string> missed;
        if (!there && Scan(where, missed).empty()) {
            return result; // (nothing to lose)
        }
        Pattern(result, kNoWrite, Text(where.home));
        return result;
    }
    const Lock lock(backups / "lock");
    if (!lock.Held()) {
        std::ofstream probe(backups / ".writable");
        const bool writable = probe.good();
        probe.close();
        fs::remove(backups / ".writable", error);
        Pattern(result, writable ? kBusy : kNoWrite, Text(where.home / kFolder));
        return result;
    }
    if (!wanted()) {
        return result; // (made by the program that had the lock)
    }
    if (where.launcher) {
        DoRestore(where, progress);
    }
    const LastBuild last = ReadLast(backups);
    if (last.build == where.build && !last.build.empty() && last.beside == where.launcher) {
        return result;
    }
    result = Make(where, last, "start", progress, false);
    if (!result.Failed()) {
        if (!WriteLast(backups, where)) {
            Pattern(result, RoomAt(home) < kSpare ? kNoRoom : kNoWrite, RoomAt(home) < kSpare ? Size(kSpare) : Text(where.home / kFolder));
            return result;
        }
        Prune(where.home, result.name);
    }
    return result;
}

// Before the updater puts a new build in place: this build's files as they are now
inline Result BeforeUpdate(const Where &where, const Progress &progress = {}) {
    Result result;
    std::error_code error;
    const fs::path backups = Long(where.home) / kFolder;
    fs::create_directories(backups, error);
    const Lock lock(backups / "lock");
    if (error || !lock.Held()) {
        Pattern(result, error ? kNoWrite : kBusy, Text(where.home / kFolder));
        return result;
    }
    result = Make(where, {where.build, where.version, true}, "update", progress, false);
    if (!result.Failed()) {
        Prune(where.home, result.name);
    }
    return result;
}

// The build a program is of: build.txt, the commit it was made from, beside the program or in the app's Resources, as version.txt
// is (app_version.h) and for its reason: compiled in, every update would download every game
inline std::string Beside(const fs::path &program_folder, const char *name) {
    for (const fs::path &at : {program_folder / name, program_folder / ".." / "Resources" / name}) {
        std::ifstream in(at);
        std::string text;
        if (std::getline(in, text)) {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
                text.pop_back();
            }
            if (!text.empty()) {
                return text;
            }
        }
    }
    return "";
}
inline void Stamp(Where &where, const fs::path &program_folder) {
    where.version = Beside(program_folder, "version.txt");
    where.build = Beside(program_folder, "build.txt");
    if (where.build.empty()) {
        where.build = where.version.empty() ? "unknown" : where.version;
    }
}

// The player's folder a game's settings are in, or none: <home>/Games/<name>/settings.ini, or <home>/<id>/settings.ini in a home
// a variable names. (A test that gives a game a folder of its own has none: nothing is made there)
inline fs::path HomeOf(const fs::path &settings) {
    std::error_code error;
    const fs::path game = fs::absolute(settings, error).lexically_normal().parent_path(), around = game.parent_path();
    for (const fs::path &home : {around.filename() == "Games" ? around.parent_path() : around}) {
        if (!home.empty() && (fs::exists(home / "launcher.ini", error) || fs::exists(home / kFolder, error))) {
            return home;
        }
    }
    return {};
}

} // namespace mare::backup
