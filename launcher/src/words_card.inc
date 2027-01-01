// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// (inside FrontView, front.cpp)
//
// The Typing of the Dead's Words card, on its page: Japanese, English from the player's Dreamcast disc (or PC release), or a
// list of their own. Kept in words.ini in the game's folder, which the game reads as it starts, and the lists in its
// words folder: naomi/games/totd/src/words.h, whose reading of a list and of the disc this is too.

struct WordsCard {
    bool read = false;
    double looked = -10;
    naomicomp::totd::Choice choice;
    std::filesystem::path folder, set; // the game's own, and its ROM set's
    std::vector<std::filesystem::path> lists;
    naomicomp::totd::WordList list;  // the chosen one, as the game will read it
    std::string said;                // why the last thing asked for was not done
    // The disc, read on a thread (an image takes a moment): what was looked for, and what was found
    std::string asked;
    std::shared_ptr<std::future<std::pair<std::string, std::string>>> finding; // (the file used, or the error)
    std::string english, error;
};
WordsCard words_card;
// A file picked in the system's dialog, which answers on a thread of its own
struct PickedWords {
    std::mutex mutex;
    std::string disc, list;
    std::atomic<bool> open{false};
};
static PickedWords &picked_words() {
    static PickedWords one;
    return one;
}

static std::string path_text(const std::filesystem::path &path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}
void keep_words() {
    if (!naomicomp::totd::WriteChoice(words_card.folder / "words.ini", words_card.choice)) {
        words_card.said = Tr("The choice could not be saved.");
    }
    words_card.looked = -10;
}
void choose_list(const std::filesystem::path &file) {
    words_card.choice.words = "own";
    words_card.choice.list = file;
    keep_words();
}
// A name no list has yet
std::filesystem::path free_name(const std::string &stem) const {
    const std::filesystem::path in = words_card.folder / "words";
    std::error_code error;
    std::filesystem::path file = in / std::filesystem::u8path(stem + ".txt");
    for (int n = 2; std::filesystem::exists(file, error); n++) {
        file = in / std::filesystem::u8path(stem + " " + std::to_string(n) + ".txt");
    }
    return file;
}
void open_file(const std::filesystem::path &file) {
    std::string url = "file://";
    const auto path = file.generic_u8string();
    url += path.empty() || path[0] != '/' ? "/" : ""; // (file:///C:/..)
    for (const char c : path) {
        char code[4];
        std::snprintf(code, sizeof code, "%%%02X", static_cast<unsigned>(static_cast<unsigned char>(c)));
        url += isalnum(static_cast<unsigned char>(c)) || (c && std::strchr("/-_.~:", c)) ? std::string(1, c) : std::string(code);
    }
    if (!launcher::open_outside(url)) {
        words_card.said = Tr("No program to open it with.");
    }
}
void new_list() {
    const std::filesystem::path file = free_name(Tr("My words"));
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file);
    out << "# " << Tr("One word or phrase a line, up to 40 characters. Save, then start the game.") << "\n";
    if (!out.flush()) {
        words_card.said = Tr("The list could not be made.");
        return;
    }
    out.close();
    choose_list(file);
    open_file(file);
}
void ask_words_file(bool disc) {
    static const SDL_DialogFileFilter kDisc{"Dreamcast disc (chd, gdi)", "chd;gdi"}, kList{"Word list (txt)", "txt"};
    picked_words().open = true;
    const auto done = disc ? [](void *, const char *const *files, int) {
        std::lock_guard<std::mutex> lock(picked_words().mutex);
        picked_words().disc = files && files[0] ? files[0] : "";
        picked_words().open = false;
    } : [](void *, const char *const *files, int) {
        std::lock_guard<std::mutex> lock(picked_words().mutex);
        picked_words().list = files && files[0] ? files[0] : "";
        picked_words().open = false;
    };
    SDL_ShowOpenFileDialog(done, nullptr, a->window_, disc ? &kDisc : &kList, 1, nullptr, false);
}

void look_at_words(size_t which) {
    WordsCard &w = words_card;
    const auto &slot = *a->slots_[which];
    w.folder = slot.folder;
    w.set = std::filesystem::u8path(slot.file_path);
    if (w.set.has_extension()) {
        w.set = w.set.parent_path();
    }
    if (!w.read) {
        w.read = true;
        w.choice = naomicomp::totd::ReadChoice(w.folder / "words.ini");
    }
    std::string disc, list;
    {
        std::lock_guard<std::mutex> lock(picked_words().mutex);
        disc.swap(picked_words().disc);
        list.swap(picked_words().list);
    }
    if (picked_words().open) {
        ui::request_frames(2); // (the answer comes on another thread)
    }
    if (!disc.empty()) {
        w.choice.english = std::filesystem::u8path(disc);
        w.choice.words = "english";
        w.said.clear();
        keep_words();
    }
    if (!list.empty()) { // (a copy: the player's file stays where it is)
        const std::filesystem::path from = std::filesystem::u8path(list), to = free_name(path_text(from.stem()));
        std::error_code error;
        std::filesystem::create_directories(to.parent_path(), error);
        w.said.clear();
        if (std::filesystem::copy_file(from, to, error)) {
            choose_list(to);
        } else {
            w.said = Tr("The list could not be copied.");
        }
    }
    // (the lists and the chosen one's count, again every second: it may be open in an editor)
    if (ImGui::GetTime() > w.looked + 1) {
        w.looked = ImGui::GetTime();
        w.lists.clear();
        if (const std::filesystem::path beside = naomicomp::totd::ListBeside(w.set); !beside.empty()) {
            w.lists.push_back(beside);
        }
        std::error_code error;
        std::vector<std::filesystem::path> own;
        for (const auto &e : std::filesystem::directory_iterator(w.folder / "words", error)) {
            if (e.path().extension() == ".txt" && path_text(e.path().filename())[0] != '.') {
                own.push_back(e.path());
            }
        }
        std::sort(own.begin(), own.end());
        w.lists.insert(w.lists.end(), own.begin(), own.end());
        w.list = {};
        if (const std::filesystem::path now = list_now(); !now.empty()) {
            w.list = naomicomp::totd::ReadWords(now);
        }
    }
    const std::string wanted = path_text(w.set) + "\n" + path_text(w.choice.english);
    if (w.asked != wanted && !w.finding) {
        w.asked = wanted;
        w.english.clear();
        w.error.clear();
        w.finding = std::make_shared<std::future<std::pair<std::string, std::string>>>(std::async(std::launch::async, [set = w.set, chosen = w.choice.english] {
            const naomicomp::totd::English found = naomicomp::totd::FindEnglish(set, chosen);
            return std::make_pair(path_text(found.from), found.error);
        }));
    }
    if (w.finding) {
        ui::request_frames(2);
        if (w.finding->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            std::tie(w.english, w.error) = w.finding->get();
            w.finding.reset();
        }
    }
}
// The list in use: the one chosen, or with nothing chosen yet the one beside the set
std::filesystem::path list_now() const {
    const WordsCard &w = words_card;
    return w.choice.words == "own" ? w.choice.list : w.choice.words.empty() && !w.lists.empty() && w.lists.front().filename() == "totd-words.txt" ? w.lists.front() : std::filesystem::path();
}

void words_page(size_t which, float width) {
    if (a->slots_[which]->id != "totd" || a->slots_[which]->file_path.empty()) {
        return;
    }
    look_at_words(which);
    WordsCard &w = words_card;
    ui::gap(36);
    layout::section(Tr("Words"));
    ui::gap(10);
    layout::Card card(width);

    const std::filesystem::path own = list_now();
    std::vector<std::string> names = {Tr("Japanese"), Tr("English")};
    int now = !own.empty() ? -1 : w.choice.words == "japanese" || (w.choice.words.empty() && w.english.empty()) ? 0 : 1;
    for (size_t n = 0; n < w.lists.size(); n++) {
        names.push_back(path_text(w.lists[n].stem()));
        now = w.lists[n] == own ? static_cast<int>(n) + 2 : now;
    }
    if (now < 0) { // (chosen, and since deleted)
        now = 1;
        w.choice.words = "english";
        w.choice.list.clear();
        keep_words();
    }
    const int was = now;
    layout::row(width, Tr("Words to type"), Tr("Used from the next time the game starts."), 220, 36, [&] { ui::dropdown("##words", names, now, 220); });
    if (now != was) {
        w.said.clear();
        if (now >= 2) {
            choose_list(w.lists[static_cast<size_t>(now) - 2]);
        } else {
            w.choice.words = now ? "english" : "japanese";
            keep_words();
        }
    }

    layout::inset_separator(width);
    const std::string disc = w.finding              ? std::string(Tr("Checking…"))
                             : !w.error.empty()     ? TrFormat("Can't be used: {}.", {std::string(Tr(w.error.c_str()))})
                             : w.english.empty()    ? std::string(Tr("Needs your US Dreamcast disc of the game, as a .chd or .gdi."))
                                                    : TrFormat("Found: {}", {path_text(std::filesystem::u8path(w.english).filename())});
    const bool chosen = !w.choice.english.empty();
    layout::row(width, Tr("English words"), disc.c_str(), chosen ? 230.0f : 130.0f, 36, [&] {
        if (ui::button(Tr("Choose…"), ui::Kind::Secondary, 130, !picked_words().open)) {
            ask_words_file(true);
        }
        if (chosen) {
            ImGui::SameLine(0, px(10));
            if (ui::button(Tr("Clear"), ui::Kind::Secondary, 90)) {
                w.choice.english.clear();
                keep_words();
            }
        }
    });

    layout::inset_separator(width);
    std::string detail = Tr("A text file with one word or phrase a line.");
    if (!own.empty()) {
        detail = w.list.words.size() == 1 ? std::string(Tr("1 word.")) : TrFormat("{} words.", {std::to_string(w.list.words.size())});
        if (!w.list.skipped.empty()) {
            std::string lines;
            for (size_t n = 0; n < w.list.skipped.size() && n < 8; n++) {
                lines += (n ? ", " : "") + std::to_string(w.list.skipped[n]);
            }
            detail += " " + TrFormat("Lines skipped, too long or with a character the game lacks: {}", {lines + (w.list.skipped.size() > 8 ? "…" : ".")});
        }
    }
    if (!w.said.empty()) {
        detail += "\n" + w.said;
    }
    layout::row(width, Tr("Your own words"), detail.c_str(), own.empty() ? 210.0f : 320.0f, 36, [&] {
        if (!own.empty()) {
            if (ui::button(Tr("Edit"), ui::Kind::Secondary, 100)) {
                w.said.clear();
                open_file(own);
            }
            ImGui::SameLine(0, px(10));
        }
        if (ui::button(Tr("New"), ui::Kind::Secondary, 100)) {
            w.said.clear();
            new_list();
        }
        ImGui::SameLine(0, px(10));
        if (ui::button(Tr("Add…"), ui::Kind::Secondary, 100, !picked_words().open)) {
            ask_words_file(false);
        }
    });
    card.end();
}
