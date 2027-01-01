// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Installing and removing one game's program, for the cards, the panel and Big Picture: a part of FrontView (front.cpp includes
// this inside it). program_install.h does it; here is what the player sees of it. What is installed is MARE's own program for
// the game, never a ROM, and every word here says so: the button is "Install program", never "Download" alone.

struct ProgramInstall { // (shared with the thread that does it, which may outlive the window)
    std::mutex lock;
    std::string active, canceling;
    size_t done = SIZE_MAX;
    std::map<std::string, std::string> errors;
    std::map<std::string, uint64_t> sizes; // (each program's download, from the release's list)
    bool looking = false;
    double looked = -1000; // (when the list was last asked for)
#ifdef LAUNCHER_UPDATE_REPO
    std::shared_ptr<mare::programs::Progress> progress;
    mare::programs::List list;
#endif
};
std::shared_ptr<ProgramInstall> program_dl = std::make_shared<ProgramInstall>();

bool catalog_downloading(const std::string &id) const {
    std::lock_guard<std::mutex> hold(program_dl->lock);
    return program_dl->active == id;
}
bool catalog_any_downloading() const {
    std::lock_guard<std::mutex> hold(program_dl->lock);
    return !program_dl->active.empty();
}
std::string catalog_download_error(const std::string &id) const {
    std::lock_guard<std::mutex> hold(program_dl->lock);
    const auto it = program_dl->errors.find(id);
    return it == program_dl->errors.end() ? "" : it->second;
}
// How far the one being installed is: "3 MB of 8 MB"
std::string program_progress() const {
#ifdef LAUNCHER_UPDATE_REPO
    std::lock_guard<std::mutex> hold(program_dl->lock);
    if (program_dl->progress && program_dl->progress->size) {
        return !program_dl->canceling.empty() ? std::string(Tr("Canceling…"))
                                              : TrFormat("{} of {}", {std::to_string(program_dl->progress->got / 1000000) + " MB", mare::programs::megabytes(program_dl->progress->size)});
    }
#endif
    return Tr("Connecting…");
}
void cancel_program() {
#ifdef LAUNCHER_UPDATE_REPO
    std::lock_guard<std::mutex> hold(program_dl->lock);
    if (program_dl->progress) {
        program_dl->progress->cancel = true;
        program_dl->canceling = program_dl->active;
    }
#endif
}
// What the button installs, always beside it: with its size once the release's list has come
std::string program_note(const App::Slot &slot) {
    uint64_t size = 0;
    {
        std::lock_guard<std::mutex> hold(program_dl->lock);
        if (const auto it = program_dl->sizes.find(slot.exe); it != program_dl->sizes.end()) {
            size = it->second;
        }
    }
#ifdef LAUNCHER_UPDATE_REPO
    if (!size) {
        look_for_sizes();
    } else {
        return TrFormat("MARE's program for this game, {}. ROM not included.", {mare::programs::megabytes(size)});
    }
#endif
    return Tr("MARE's program for this game. ROM not included.");
}
#ifdef LAUNCHER_UPDATE_REPO
static void keep_list(ProgramInstall &state, const mare::programs::List &list) { // (with its lock held)
    state.list = list;
    for (const mare::programs::Entry &entry : list.manifest.files) {
        if (const std::string exe = mare::programs::program_of(entry); !exe.empty() && entry.packed) {
            state.sizes[exe] = entry.packed;
        }
    }
}
// The release's list, asked for when a game that isn't installed is first shown; after a failure again in a minute
void look_for_sizes() {
    if (!a->interactive_ && !std::getenv("RECOMP_UPDATE_RELEASES")) { // (a picture for a test asks the network nothing)
        return;
    }
    const double now = ImGui::GetTime();
    {
        std::lock_guard<std::mutex> hold(program_dl->lock);
        if (program_dl->looking || !program_dl->sizes.empty() || now - program_dl->looked < 60) {
            return;
        }
        program_dl->looking = true;
        program_dl->looked = now;
    }
    std::thread([state = program_dl] {
        mare::programs::List list;
        const std::string why = mare::programs::fetch_list(LAUNCHER_UPDATE_REPO, LAUNCHER_VERSION, list);
        std::lock_guard<std::mutex> hold(state->lock);
        state->looking = false;
        if (why.empty()) {
            keep_list(*state, list);
        }
        SDL_Event event{};
        event.type = SDL_EVENT_USER; // (drawn again, with the size)
        SDL_PushEvent(&event);
    }).detach();
}
#endif
bool updating_now() const {
#ifdef LAUNCHER_UPDATE_REPO
    const auto state = a->updater_->status().state;
    return state == launcher::Updater::State::Installing || state == launcher::Updater::State::Installed;
#else
    return false;
#endif
}
void catalog_download_poll() {
    size_t done = SIZE_MAX;
    {
        std::lock_guard<std::mutex> hold(program_dl->lock);
        if (!program_dl->active.empty()) {
            ui::request_frames(2);
        }
        std::swap(done, program_dl->done);
    }
    if (done < a->slots_.size()) {
        App::Slot &slot = *a->slots_[done];
        slot.program_looked = {};
        a->load_features(slot);
        a->find_shared();
        a->give_shared();
        say(TrFormat("Program installed: {}", {e(done).title}));
        ui::request_frames(2);
    }
}
void start_catalog_download(size_t which) {
    if (which >= a->slots_.size() || a->slots_[which]->has_program()) {
        return;
    }
    const App::Slot &slot = *a->slots_[which];
    const std::string id = slot.id, exe = slot.exe;
    std::lock_guard<std::mutex> hold(program_dl->lock);
    if (!program_dl->active.empty()) {
        return;
    }
    program_dl->errors.erase(id);
#ifdef LAUNCHER_UPDATE_REPO
    if (updating_now() || mare::programs::installing().exchange(true)) {
        program_dl->errors[id] = Tr("MARE is being updated. Install the program when it's done.");
        return;
    }
    program_dl->active = id;
    program_dl->canceling.clear();
    program_dl->progress = std::make_shared<mare::programs::Progress>();
#ifdef _WIN32
    const std::filesystem::path target = mare::programs::folder() / std::filesystem::u8path(exe + ".exe");
#else
    const std::filesystem::path target = mare::programs::folder() / std::filesystem::u8path(exe);
#endif
    std::thread([state = program_dl, progress = program_dl->progress, which, id, exe, target] {
        namespace programs = mare::programs;
        programs::List list;
        {
            std::lock_guard<std::mutex> held(state->lock);
            list = state->list;
        }
        programs::Result result;
        if (list.archive.empty()) {
            result.why = programs::fetch_list(LAUNCHER_UPDATE_REPO, LAUNCHER_VERSION, list);
        }
        if (result.why.empty()) {
            const programs::Entry *entry = list.find(exe);
            result = entry ? programs::install(list, *entry, target, programs::parts(), *progress) : programs::Result{programs::Came::Failed, Tr("There is no program to install for this version of MARE.")};
        }
        {
            std::lock_guard<std::mutex> held(state->lock);
            if (!list.archive.empty()) {
                keep_list(*state, list);
            }
            if (result.came == programs::Came::Installed) {
                state->done = which;
            } else if (result.came == programs::Came::Failed && !progress->cancel) {
                state->errors[id] = result.why;
            }
            state->active.clear();
            state->canceling.clear();
            state->progress.reset();
        }
        programs::installing() = false;
        SDL_Event event{};
        event.type = SDL_EVENT_USER;
        SDL_PushEvent(&event);
    }).detach();
#else
    program_dl->errors[id] = Tr("This build of MARE doesn't install programs.");
#endif
}

// ---- Removing one: the program alone. Saves, settings and the ROM set stay

size_t removing = SIZE_MAX;
bool remove_open = false;
bool can_remove_program(size_t which) const {
#ifdef LAUNCHER_UPDATE_REPO
    return a->slots_[which]->has_program() && mare::programs::removable(a->slots_[which]->program());
#else
    (void)which;
    return false;
#endif
}
void ask_remove_program(size_t which) {
    removing = which;
    remove_open = true;
    ui::request_frames(3);
}
void remove_window() {
    if (removing >= a->slots_.size()) {
        return;
    }
    if (remove_open && ImGui::GetCurrentContext()->OpenPopupStack.empty()) {
        remove_open = false;
        ImGui::OpenPopup("##remove-program");
        small_ring = 3;
    } else if (remove_open) {
        ui::request_frames(2); // (the menu it was asked from is still going)
    }
    if (!small_window("##remove-program", 212)) {
        return;
    }
    ImDrawList *outer = d;
    d = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x;
    App::Slot &slot = *a->slots_[removing];
    const bool busy = slot.game.running() || updating_now();
    text(d, Face::Bold, 20, p, c.ink, fitted(Face::Bold, 20, TrFormat("Remove the program for {}?", {e(removing).title}), wide));
    text(d, Face::Regular, 15, p + ImVec2(0, px(40)), c.soft,
         busy ? Tr("Quit the game first.") : Tr("Your saves, settings and ROM set stay. You can install the program again."), wide);
    const int done = small_buttons(Tr("Remove program"), !busy, true);
    if (done == 1) {
        a->stop_live_picture(); // (it may be this program's, and Windows can't delete one that runs)
        std::error_code error;
        const bool gone = std::filesystem::remove(slot.program(), error) && !error;
        slot.program_looked = {};
        say(gone ? TrFormat("Program removed: {}", {e(removing).title}) : std::string(Tr("The program couldn't be removed.")));
    }
    if (done) {
        removing = SIZE_MAX;
        ImGui::CloseCurrentPopup();
        ui::request_frames(3);
    }
    d = outer;
    ImGui::EndPopup();
}
