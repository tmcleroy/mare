// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Downloading a single game's program (never a ROM) from the Catalog page: a part of FrontView (front.cpp includes this
// inside it). Reads per-game files from a local folder (MARE_CATALOG_DIR or a file:// RECOMP_UPDATE_RELEASES folder),
// verifying against update-<platform>.txt's SHA-256 when that is there (then only what it lists), and installs atomically beside the
// launcher.

struct CatalogDownload {
    std::mutex lock;
    std::string active_id;
    std::string done_title;
    size_t done_slot = SIZE_MAX;
    std::map<std::string, std::string> errors;
};
std::shared_ptr<CatalogDownload> catalog_dl = std::make_shared<CatalogDownload>();

bool catalog_downloading(const std::string &id) const {
    std::lock_guard<std::mutex> hold(catalog_dl->lock);
    return catalog_dl->active_id == id;
}
bool catalog_any_downloading() const {
    std::lock_guard<std::mutex> hold(catalog_dl->lock);
    return !catalog_dl->active_id.empty();
}
std::string catalog_download_error(const std::string &id) const {
    std::lock_guard<std::mutex> hold(catalog_dl->lock);
    const auto it = catalog_dl->errors.find(id);
    return it == catalog_dl->errors.end() ? "" : it->second;
}
void catalog_download_poll() {
    std::string title;
    size_t done = SIZE_MAX;
    {
        std::lock_guard<std::mutex> hold(catalog_dl->lock);
        if (!catalog_dl->active_id.empty()) {
            ui::request_frames(2);
        }
        if (catalog_dl->done_slot != SIZE_MAX) {
            done = catalog_dl->done_slot;
            title = catalog_dl->done_title;
            catalog_dl->done_slot = SIZE_MAX;
            catalog_dl->done_title.clear();
        }
    }
    if (done < a->slots_.size()) {
        a->slots_[done]->program_looked = {};
        a->slots_[done]->has_program();
        say(TrFormat("Downloaded {}", {title}));
        ui::request_frames(2);
    }
}
static std::filesystem::path catalog_source_dir() {
    for (const char *env : {"MARE_CATALOG_DIR", "RECOMP_UPDATE_RELEASES"}) {
        const char *val = std::getenv(env);
        if (!val || !*val) {
            continue;
        }
        std::string s(val);
        if (s.rfind("file://", 0) == 0) {
            s = s.substr(7);
        }
        std::error_code ec;
        std::filesystem::path p = std::filesystem::u8path(s);
        if (std::filesystem::is_regular_file(p, ec)) {
            p = p.parent_path();
        }
        if (std::filesystem::is_directory(p, ec)) {
            return p;
        }
    }
    return {};
}
void start_catalog_download(size_t which) {
    if (which >= a->slots_.size()) {
        return;
    }
    const App::Slot &slot = *a->slots_[which];
    if (slot.has_program()) {
        return;
    }
    const std::string id = slot.id, title = e(which).title, exe = slot.exe;
    const std::filesystem::path target = slot.program();
    {
        std::lock_guard<std::mutex> hold(catalog_dl->lock);
        if (!catalog_dl->active_id.empty()) {
            return;
        }
        catalog_dl->active_id = id;
        catalog_dl->errors.erase(id);
    }
    const std::filesystem::path source_dir = catalog_source_dir();
    auto state = catalog_dl;
    std::thread([state, which, id, title, exe, target, source_dir] {
        auto fail = [&](const std::string &why) {
            std::lock_guard<std::mutex> hold(state->lock);
            state->errors[id] = why;
            state->active_id.clear();
        };
        if (source_dir.empty()) {
            fail(Tr("Downloads aren't published yet."));
            return;
        }
        std::error_code ec;
        // Check update-<platform>.txt manifest if present, to match the updater's per-game files & SHA-256/size
        const char *plat =
#ifdef __APPLE__
            "macos";
#elif defined(_WIN32)
            "windows-x64";
#elif defined(__aarch64__)
            "linux-arm64";
#else
            "linux-x86_64";
#endif
        std::string expected_sha;
        uint64_t expected_size = 0;
        std::filesystem::path src;
        const std::filesystem::path manifest_path = source_dir / (std::string("update-") + plat + ".txt");
        const bool listed = std::filesystem::is_regular_file(manifest_path, ec);
        if (listed) {
            std::ifstream in(manifest_path);
            for (std::string line; std::getline(in, line);) {
                if (line.rfind("file ", 0) != 0) {
                    continue;
                }
                std::istringstream ls(line);
                std::string tag, sha, mode, rest;
                uint64_t sz = 0;
                if (!(ls >> tag >> sha >> sz >> mode)) {
                    continue;
                }
                // (recomp-update 2: "file <sha> <size> <mode> <path>"; recomp-update 3: "... <offset> <packed> <path>")
                std::getline(ls >> std::ws, rest);
                if (!rest.empty() && rest.back() == '\r') {
                    rest.pop_back();
                }
                std::string entry_path = rest;
                {
                    std::istringstream rs(rest);
                    uint64_t off = 0, packed = 0;
                    if (rs >> off >> packed) {
                        std::string tail;
                        std::getline(rs >> std::ws, tail);
                        if (!tail.empty()) {
                            entry_path = tail;
                        }
                    }
                }
                const std::filesystem::path rel = std::filesystem::u8path(entry_path);
                if (rel.filename().u8string() == exe) {
                    expected_sha = sha;
                    expected_size = sz;
                    if (std::filesystem::is_regular_file(source_dir / rel, ec)) {
                        src = source_dir / rel;
                    } else if (std::filesystem::is_regular_file(source_dir / exe, ec)) {
                        src = source_dir / exe;
                    }
                    break;
                }
            }
        }
        // (with a list there, only what it has: nothing else can be checked)
        if (src.empty() && !listed) {
            for (const std::filesystem::path &cand : {source_dir / exe, source_dir / "games" / exe, source_dir / "Contents" / "MacOS" / exe}) {
                if (std::filesystem::is_regular_file(cand, ec)) {
                    src = cand;
                    break;
                }
            }
        }
        if (src.empty()) {
            fail(Tr("Not available to download."));
            return;
        }
        std::filesystem::create_directories(target.parent_path(), ec);
        const std::filesystem::path part = target.parent_path() / (target.filename().u8string() + ".part");
        std::filesystem::remove(part, ec);
        ec.clear();
        std::filesystem::copy_file(src, part, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            std::filesystem::remove(part, ec);
            fail(Tr("Download failed."));
            return;
        }
        if (expected_size > 0 && std::filesystem::file_size(part, ec) != expected_size) {
            std::filesystem::remove(part, ec);
            fail(Tr("The download is damaged."));
            return;
        }
        // (in every build: a launcher without the updater has no Updater::sha256_of_file)
        if (!expected_sha.empty() && mare::sum_of_file(part) != expected_sha) {
            std::filesystem::remove(part, ec);
            fail(Tr("The download is damaged."));
            return;
        }
        std::filesystem::permissions(part,
                                     std::filesystem::perms::owner_read | std::filesystem::perms::owner_write | std::filesystem::perms::owner_exec |
                                         std::filesystem::perms::group_read | std::filesystem::perms::group_exec | std::filesystem::perms::others_read | std::filesystem::perms::others_exec,
                                     std::filesystem::perm_options::replace, ec);
        ec.clear();
        std::filesystem::rename(part, target, ec);
        if (ec) {
            std::filesystem::remove(part, ec);
            fail(Tr("Couldn't install the game."));
            return;
        }
        std::lock_guard<std::mutex> hold(state->lock);
        state->done_slot = which;
        state->done_title = title;
        state->active_id.clear();
    }).detach();
}
