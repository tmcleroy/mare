// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Captures: all that the games saved for the player to look at, in one place: a part of FrontView (front.cpp includes this
// inside it). Four tabs, each of every game's or of one's: Recordings (App's list), 3D scenes and clips, videos, and pictures
// (screenshots, GIFs, folders of exported ones).

enum class Saved { Recordings, Scenes, Videos, Pictures };
Saved saved_tab = Saved::Recordings;
bool saved_tab_chosen = false; // (until then, the first with anything in it)

struct Capture {
    size_t slot;
    mare::captures::Made made;
};
std::vector<Capture> captures; // (the newest first)
std::future<std::vector<Capture>> captures_looking;
bool captures_known = false;
Uint64 captures_looked = 0;
// Looked for again every few seconds while the page shows, on a thread of its own
void captures_look() {
    if (captures_looking.valid()) {
        if (captures_looking.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ui::request_frames(2);
            return;
        }
        captures = captures_looking.get();
        captures_known = true;
    }
    const Uint64 now = SDL_GetTicks();
    if (captures_looked && now - captures_looked < 5000) {
        return;
    }
    captures_looked = now ? now : 1;
    std::vector<std::pair<size_t, std::filesystem::path>> folders;
    std::set<std::filesystem::path> seen;
    for (size_t which = 0; which < a->slots_.size(); which++) { // (a game whose program was removed too: its files are still the player's)
        if (seen.insert(a->slots_[which]->folder).second) {
            folders.push_back({which, a->slots_[which]->folder / "saves"});
            folders.push_back({which, a->slots_[which]->folder});
        }
    }
    captures_looking = std::async(std::launch::async, [folders = std::move(folders)] {
        std::vector<Capture> found;
        for (const auto &[which, folder] : folders) {
            for (mare::captures::Made &one : mare::captures::List(folder)) {
                found.push_back({which, std::move(one)});
            }
        }
        std::stable_sort(found.begin(), found.end(), [](const Capture &x, const Capture &y) { return x.made.when > y.made.when; });
        return found;
    });
}

// ---- their pictures, made small on a thread, one at a time; those long out of sight forgotten

struct Small {
    SDL_Texture *texture = nullptr;
    int used = 0;
};
std::map<std::filesystem::path, Small> smalls;
std::future<SDL_Surface *> small_loading;
std::filesystem::path small_path;
SDL_Texture *small_picture(const std::filesystem::path &path) {
    if (path.empty()) {
        return nullptr;
    }
    const int frame = ImGui::GetFrameCount();
    if (small_loading.valid() && small_loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        SDL_Surface *made = small_loading.get();
        smalls[small_path] = {made ? SDL_CreateTextureFromSurface(SDL_GetRenderer(a->window_), made) : nullptr, frame};
        SDL_DestroySurface(made);
        for (auto it = smalls.begin(); smalls.size() > 200 && it != smalls.end();) {
            if (frame - it->second.used > 120) {
                SDL_DestroyTexture(it->second.texture);
                it = smalls.erase(it);
            } else {
                ++it;
            }
        }
    }
    if (const auto known = smalls.find(path); known != smalls.end()) {
        known->second.used = frame;
        return known->second.texture;
    }
    ui::request_frames(2);
    if (!small_loading.valid()) {
        small_path = path;
        small_loading = std::async(std::launch::async, [path]() -> SDL_Surface * {
            SDL_Surface *whole = SDL_LoadPNG(path.u8string().c_str());
            const float less = whole ? 480.0f / static_cast<float>(std::max(whole->w, whole->h)) : 1;
            if (less >= 1) {
                return whole;
            }
            SDL_Surface *made = SDL_ScaleSurface(whole, std::max(1, static_cast<int>(static_cast<float>(whole->w) * less)), std::max(1, static_cast<int>(static_cast<float>(whole->h) * less)), SDL_SCALEMODE_LINEAR);
            SDL_DestroySurface(whole);
            return made;
        });
    }
    return nullptr;
}

// ---- the page

void open_capture(const std::filesystem::path &path) {
    const std::string address = mare::captures::Address(path);
    if (!a->interactive_) { // (pictures for a test open nothing)
        std::fprintf(stderr, "opens: %s\n", address.c_str());
    } else if (!launcher::open_outside(address)) {
        say(SDL_GetError());
    }
}
struct Card {
    size_t slot = 0;
    std::string name, detail; // (name: the game's; detail: what, and when)
    std::filesystem::path shows, folder;
    const mare::Icon *mark = nullptr; // (over its picture: Play)
    std::function<void()> open;
    std::function<void()> big = nullptr; // (a 3D clip: into Big Picture, or out of it)
    bool in_big = false;
};
static std::string day_of(std::time_t when) {
    char text[32] = "";
    if (const std::tm *local = when ? std::localtime(&when) : nullptr) {
        std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", local);
    }
    return text;
}
// The recorded clip a game's Big Picture video was made from (its folder's name; "": none), and the games whose clip is gone
std::string big_from(size_t which) const {
    const auto found = a->saved_.custom.find(which);
    return found == a->saved_.custom.end() ? "" : found->second;
}
std::vector<size_t> lost_clips() const {
    std::vector<size_t> lost;
    for (const auto &known : a->saved_.custom) {
        const auto of = [&](const App::SavedScene &one) { return one.slot == known.first && recomp::scenes::detail::Utf8(one.scene.folder.filename()) == known.second; };
        if (a->saved_shown(known.first) && std::none_of(a->saved_.scenes.begin(), a->saved_.scenes.end(), of)) {
            lost.push_back(known.first);
        }
    }
    return lost;
}
std::vector<Card> cards_of(Saved tab) {
    std::vector<Card> cards;
    if (tab == Saved::Scenes) {
        for (const App::SavedScene &one : a->saved_.scenes) {
            if (!a->saved_shown(one.slot)) {
                continue;
            }
            std::string what = Tr("Scene");
            if (one.scene.kind == recomp::scenes::Saved::Clip) {
                char seconds[16];
                std::snprintf(seconds, sizeof seconds, "%.1f", one.scene.seconds);
                what = TrFormat("Clip, {} seconds", {seconds});
            } else if (one.scene.kind == recomp::scenes::Saved::Stage) {
                what = one.scene.stage.empty() ? std::string(Tr("Whole stage")) : TrFormat("Whole stage: {}", {one.scene.stage});
            }
            const bool clip = one.scene.kind == recomp::scenes::Saved::Clip, in_big = clip && big_from(one.slot) == recomp::scenes::detail::Utf8(one.scene.folder.filename());
            if (clip && a->clip_making_.valid() && a->clip_scene_ == one.scene.folder) {
                what = Tr("Making video…");
            }
            const bool opening = a->scene_opened_ == one.scene.folder;
            cards.push_back({one.slot, a->slots_[one.slot]->name, opening ? std::string(Tr("Opening…")) : what + ", " + day_of(one.scene.when), one.scene.picture, one.scene.folder,
                             one.scene.kind == recomp::scenes::Saved::Clip ? &mare::kPlay : nullptr, [this, scene = one.scene] { a->open_scene(scene); }});
            if (clip) {
                cards.back().in_big = in_big;
                cards.back().big = [this, one, in_big] { in_big ? a->remove_clip(one.slot) : a->use_clip(one); };
            }
        }
        for (const size_t which : lost_clips()) { // (still played in Big Picture: here to be taken out)
            cards.push_back({which, a->slots_[which]->name, Tr("Your Big Picture video (its clip was deleted)"), {}, a->slots_[which]->folder, &mare::kTv, [] {}});
            cards.back().in_big = true;
            cards.back().big = [this, which = which] { a->remove_clip(which); };
        }
        return cards;
    }
    for (const Capture &one : captures) {
        const mare::captures::Made &made = one.made;
        if (!a->saved_shown(one.slot) || (made.kind == mare::captures::Made::Video) != (tab == Saved::Videos)) {
            continue;
        }
        const bool folder = made.kind == mare::captures::Made::Folder;
        const std::string many = !folder ? "" : made.pictures == 1 ? std::string(Tr("1 picture")) : TrFormat("{} pictures", {std::to_string(made.pictures)});
        // (a folder has a name worth reading, "Mai A80"; a file's is its game and when)
        cards.push_back({one.slot, a->slots_[one.slot]->name, folder ? made.name + ", " + (made.gif ? "GIF, " : "") + many : (made.gif ? "GIF, " : "") + day_of(made.when), made.shows,
                         folder ? made.path : made.path.parent_path(), tab == Saved::Videos ? &mare::kPlay : nullptr, [this, opens = made.opens] { open_capture(opens); }});
    }
    return cards;
}
size_t captures_in(Saved tab) const {
    const auto ours = [this](const auto &one) { return a->saved_shown(one.slot); };
    switch (tab) {
    case Saved::Recordings: return static_cast<size_t>(std::count_if(a->saved_.replays.begin(), a->saved_.replays.end(), ours));
    case Saved::Scenes: return static_cast<size_t>(std::count_if(a->saved_.scenes.begin(), a->saved_.scenes.end(), ours)) + lost_clips().size();
    default:
        return static_cast<size_t>(std::count_if(captures.begin(), captures.end(), [&](const Capture &one) { return ours(one) && (one.made.kind == mare::captures::Made::Video) == (tab == Saved::Videos); }));
    }
}
void capture_cards(const std::vector<Card> &cards) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x, gap = px(14);
    const int columns = std::max(1, static_cast<int>((wide + gap) / (px(270) + gap)));
    const float card = std::floor((wide - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns)), tall = std::round(card * .6f), high = tall + px(66);
    for (size_t n = 0; n < cards.size(); n++) {
        const Card &one = cards[n];
        const ImVec2 where = p + ImVec2((card + gap) * static_cast<float>(n % static_cast<size_t>(columns)), (high + gap) * static_cast<float>(n / static_cast<size_t>(columns))), box(card, high);
        ImGui::PushID(static_cast<int>(n));
        const Hit h = hit("##capture", where, box, 16, true, true);
        if (ImGui::IsRectVisible(where, where + box)) {
            d->AddRectFilled(where, where + box, h.hovered ? c.btn : c.tile, px(16));
            d->AddRectFilled(where, where + ImVec2(card, tall), mare::rgb(0x0c0e13), px(16), ImDrawFlags_RoundCornersTop);
            float w = 0, t = 0;
            SDL_Texture *texture = small_picture(one.shows);
            if (texture && SDL_GetTextureSize(texture, &w, &t) && w > 0 && t > 0) { // (whole: a sprite, or an upright screen)
                const float scale = std::min((card - px(12)) / w, (tall - px(12)) / t);
                const ImVec2 size_now(w * scale, t * scale), from = where + (ImVec2(card, tall) - size_now) / 2;
                d->AddImage(ref(texture), from, from + size_now);
            } else if (one.shows.empty()) {
                const size_t base = a->mod_base(one.slot);
                art(base == std::string::npos ? one.slot : base, where + ImVec2((card - tall * .75f) / 2, 0), ImVec2(tall * .75f, tall), 0, ImDrawFlags_None, .6f);
            }
            if (one.mark) {
                const ImVec2 middle = where + ImVec2(card, tall) / 2;
                d->AddCircleFilled(middle, px(23), mare::rgb(0x0b0d12, .79f));
                icon(d, *one.mark, middle + ImVec2(px(1), 0), px(22), IM_COL32_WHITE);
            }
#ifdef __ANDROID__
            const float room = card - px(one.big ? 28 + 44 : 28);
#else
            const float room = card - px(one.big ? 28 + 88 : 28 + 44);
#endif
            text(d, Face::Medium, 14.5f, where + ImVec2(px(14), tall + px(12)), c.ink, fitted(Face::Medium, 14.5f, one.name, room));
            text(d, Face::Regular, 13, where + ImVec2(px(14), tall + px(35)), c.dim, fitted(Face::Regular, 13, one.detail, room));
        }
#ifdef __ANDROID__ // (no file manager to show it in)
        const bool folder = false;
        const float big_at = 48;
#else
        const float big_at = 92;
        const bool folder = icon_button("##folder", mare::kFolder, where + ImVec2(card - px(48), tall + px(14)), Tr("Show in its folder"), false, 38).pressed;
#endif
        const bool big_now = one.big && icon_button("##big", mare::kTv, where + ImVec2(card - px(big_at), tall + px(14)), one.in_big ? Tr("Remove from Big Picture") : Tr("Use in Big Picture"), one.in_big, 38).pressed;
        ImGui::PopID();
        if (big_now) {
            if (!a->clip_making_.valid()) {
                one.big();
            }
        } else if (folder) {
            open_capture(one.folder);
        } else if (h.pressed) {
            one.open();
        }
    }
    room_to(p.y + (high + gap) * std::ceil(static_cast<float>(cards.size()) / static_cast<float>(columns)));
}

float replays_wide = 0; // (Recordings' list's, as last drawn: less where it has a scroll bar)
void captures_page(ImVec2 at, ImVec2 box) {
    a->saved_look();
    captures_look();
    static constexpr std::pair<Saved, const char *> kTabs[] = {{Saved::Recordings, "Recordings"}, {Saved::Scenes, "3D scenes"}, {Saved::Videos, "Videos"}, {Saved::Pictures, "Pictures and GIFs"}};
    if (!saved_tab_chosen && a->saved_known_ && captures_known) {
        const auto some = std::find_if(std::begin(kTabs), std::end(kTabs), [&](const auto &one) { return captures_in(one.first) > 0; });
        saved_tab = some == std::end(kTabs) ? Saved::Recordings : some->first;
        saved_tab_chosen = true;
    }
    // The title, and whose: every game's, or one's of those that have any
    text(d, Face::Bold, 27, at + ImVec2(px(20), px(19)), c.ink, Tr("Captures"));
    if (focus_replays) { // (Right, from the rail)
        ui::focus_next_item();
        focus_replays = false;
    }
    float x = at.x + px(20), y = at.y + px(66);
    for (const auto &[tab, name] : kTabs) {
        const std::string words = Tr(name), many = std::to_string(captures_in(tab));
        const float first = measure(Face::Bold, 14, words).x, w = first + measure(Face::Regular, 14, many).x + px(40);
        if (x + w > at.x + box.x - px(20) && x > at.x + px(20)) {
            x = at.x + px(20);
            y += px(46);
        }
        const bool on = tab == saved_tab;
        const Hit h = hit((std::string("##tab-") + name).c_str(), ImVec2(x, y), ImVec2(w, px(38)), 19);
        d->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + px(38)), on ? c.hot : h.hovered ? c.btn : c.tile, px(19));
        text(d, Face::Bold, 14, ImVec2(x + px(16), y + px(11)), on ? c.onhot : c.ink, words);
        text(d, Face::Regular, 14, ImVec2(x + px(24) + first, y + px(11)), on ? c.onhot : c.dim, many);
        if (h.pressed) {
            saved_tab = tab;
            saved_tab_chosen = true;
        }
        x += w + px(8);
    }
    {
        std::set<size_t> have;
        for (const auto &one : a->saved_.replays) {
            have.insert(one.slot);
        }
        for (const auto &one : a->saved_.scenes) {
            have.insert(one.slot);
        }
        for (const Capture &one : captures) {
            have.insert(one.slot);
        }
        std::vector<std::string> names = {Tr("All games")}, ids = {""};
        for (const size_t which : a->order_) {
            if (have.count(which) || a->slots_[which]->id == a->saved_game_) {
                names.push_back(a->slots_[which]->name);
                ids.push_back(a->slots_[which]->id);
            }
        }
        int now = static_cast<int>(std::find(ids.begin(), ids.end(), a->saved_game_) - ids.begin());
        if (now == static_cast<int>(ids.size())) {
            now = 0;
        }
        if (ids.size() > 2 || now) {
            const float w = std::min(px(300), box.x * .5f);
            ImGui::SetCursorScreenPos(at + ImVec2(box.x - px(20) - w, px(16)));
            if (ui::dropdown("##captures-game", names, now, w / ui::scale())) {
                a->saved_game_ = ids[static_cast<size_t>(now)];
            }
        }
    }
    const float top = y + px(52) - at.y;
    d->AddLine(at + ImVec2(0, top), at + ImVec2(box.x, top), c.line);
    const ImVec2 under = at + ImVec2(0, top + px(1)), room = box - ImVec2(0, top + px(7));
    const bool known = saved_tab == Saved::Recordings || saved_tab == Saved::Scenes ? a->saved_known_ : captures_known;
    if (!known || !captures_in(saved_tab)) {
        a->replays_total_ = 0;
        if (known) {
            nothing_saved(under, room);
        }
        return;
    }
    if (saved_tab == Saved::Recordings) {
        recordings(under, room);
        return;
    }
    inside(saved_tab == Saved::Scenes ? "##scenes" : saved_tab == Saved::Videos ? "##videos" : "##pictures", under, room, ImVec2(px(20), px(18)));
    if (saved_tab == Saved::Scenes && !a->scene_error_.empty()) {
        ui::text(a->scene_error_.c_str(), ui::Font::Regular, ui::size::kDetail, c.warn, ImGui::GetContentRegionAvail().x);
        ui::gap(14);
    }
    capture_cards(cards_of(saved_tab));
    outside();
}
void nothing_saved(ImVec2 at, ImVec2 box) {
    struct None {
        const mare::Icon *what;
        const char *head, *how;
    };
    const None none = saved_tab == Saved::Recordings ? None{&mare::kReplay, Tr("No recordings yet"), Tr("Turn on Save all recordings in a game's menu, under Recordings.")}
                      : saved_tab == Saved::Scenes   ? None{&mare::kStack, Tr("No scenes yet"), Tr("Save one from a game's menu, under Capture.")}
                      : saved_tab == Saved::Videos   ? None{&mare::kPlay, Tr("No videos yet"), Tr("Record one from a NAOMI or Atomiswave game's menu, under Capture.")}
                                                     : None{&mare::kPicture, Tr("No pictures yet"), Tr("Press F12 while you play.")};
    const ImVec2 middle = at + box / 2 - ImVec2(0, px(40));
    icon(d, *none.what, middle, px(56), c.dim, 1.6f);
    const float room = box.x - px(56);
    text(d, Face::Bold, 20, middle + ImVec2(-measure(Face::Bold, 20, none.head).x / 2, px(46)), c.ink, none.head);
    const ImVec2 line = measure(Face::Regular, 15, none.how, room);
    text(d, Face::Regular, 15, middle + ImVec2(-line.x / 2, px(78)), c.soft, none.how, room);
}
// App's list of them (watched, exported, kept, deleted)
void recordings(ImVec2 at, ImVec2 box) {
    // (the row that turns the pages stays at the foot, the list scrolls over it)
    const float room = replays_wide > 0 ? std::min(replays_wide, box.x - px(40)) : std::min(box.x - px(40), px(900)), row = ui::pages_height(a->replays_total_, room);
    const float foot = row > 0 ? row + px(26) : 0;
    const ImVec2 below = at + ImVec2(0, box.y - foot);
    inside("##replays", at, box - ImVec2(0, foot), ImVec2(px(20), px(18)));
    const float wide = std::min(ImGui::GetContentRegionAvail().x, px(900));
    layout::sections().untitled = Tr("Recordings"); // (App's own heading, left out: the tab says it)
    replays_wide = wide;
    a->replays_card(wide, false);
    layout::sections().untitled.clear();
    layout::sections().all.clear();
    outside();
    if (foot > 0) {
        d->AddLine(below + ImVec2(px(20), 0), below + ImVec2(px(20) + room, 0), ui::palette().separator, px(1));
        inside("##replays-foot", below, ImVec2(box.x, foot), ImVec2(px(20), px(13)), ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        a->replays_pages(room);
        outside();
    }
}
