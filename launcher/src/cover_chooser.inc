// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Choosing a game's cover: a part of FrontView (front.cpp includes this inside it). A window over the launcher, from the "..." on
// a game's picture or a right click on its tile, and a screen of its own in Big Picture.
//
// The covers are those of cover_list.inc, downloaded when this opens into covers/downloaded, where the launcher keeps its
// own: <id>-<number>.png. The one chosen is launcher.ini's [covers] <id>, as it is for a game with several in its game.cfg.
// The player's own picture is covers/<id>.png, before any other; it waits in covers/mine while another is chosen.

struct CoverRow {
    const char *game;
    int number;
    const char *what, *region, *collection, *name;
};
inline static const CoverRow kCovers[] = {
#include "cover_list.inc"
};
static constexpr int kMine = 0, kDefault = 1;
struct Cover {
    int number;
    std::string what, source, url;
    std::filesystem::path file;
    SDL_Texture *texture = nullptr;
    int w = 0, h = 0;
    bool looked = false; // (its file was there and has been read)
};
struct CoverFetch { // (shared with the thread that downloads them, which may outlive the window)
    std::atomic<bool> stop{false};
    std::atomic<int> left{0}, failed{0};
};
std::vector<Cover> covers;
std::shared_ptr<CoverFetch> cover_fetch;
size_t cover_which = SIZE_MAX; // (the slot whose cover is chosen)
int cover_at = 0;              // (the one looked at)
int cover_ring = 0;            // (frames left in which the ring is put on it)
bool cover_waits = false;      // (a file is being chosen: the window again after it)
float cover_slide = 0;
std::string cover_own; // (the player's own picture as it was when the list was made)
std::vector<SDL_Texture *> covers_old; // (no longer shown, but the frame being drawn may still have them)
int covers_old_frame = 0;

std::filesystem::path covers_in() const { return launcher::covers_folder(a->folder_); }
std::string cover_id() const { return a->slots_[cover_which]->id; }
std::filesystem::path cover_mine() const {
    const std::string id = cover_id();
    return launcher::own_cover(covers_in(), id) ? covers_in() / (id + ".png") : covers_in() / "mine" / (id + ".png");
}
// The number of the one in use; -1 with none
int cover_used() const {
    const std::string id = cover_id();
    if (launcher::own_cover(covers_in(), id)) {
        return kMine;
    }
    if (a->cover_cleared(id)) {
        return -1;
    }
    const int number = a->cover_choice(id) + 1;
    std::error_code error;
    return std::filesystem::is_regular_file(launcher::downloaded_cover(covers_in(), id, number - 1), error) ? number : kDefault;
}
std::string cover_own_now() const {
    std::error_code error;
    const std::filesystem::path own = covers_in() / (cover_id() + ".png");
    const auto when = std::filesystem::last_write_time(own, error);
    return error ? "" : std::to_string(static_cast<long long>(when.time_since_epoch().count())) + "/" + std::to_string(std::filesystem::file_size(own, error));
}
void covers_free() {
    if (covers_old.empty() || ImGui::GetFrameCount() == covers_old_frame) {
        return;
    }
    for (SDL_Texture *one : covers_old) {
        SDL_DestroyTexture(one);
    }
    covers_old.clear();
}
void covers_drop() {
    for (Cover &one : covers) {
        if (one.texture) {
            covers_old.push_back(one.texture);
            covers_old_frame = ImGui::GetFrameCount();
            ui::request_frames(2);
        }
    }
    covers.clear();
    if (cover_fetch) {
        cover_fetch->stop = true;
        cover_fetch.reset();
    }
}
void covers_open(size_t which) {
    covers_drop();
    // (a version with no cover of its own has its game's)
    cover_which = a->mod_base(which) == std::string::npos || !a->slots_[which]->cover_name.empty() ? which : a->mod_base(which);
    cover_own = cover_own_now();
    const App::Slot &slot = *a->slots_[cover_which];
    const std::string id = cover_id();
    std::error_code error;
    if (std::filesystem::is_regular_file(cover_mine(), error)) {
        covers.push_back({kMine, Tr("My picture"), "", "", cover_mine()});
    }
    const std::vector<std::string> own = launcher::cover_names(slot.cover_name);
    for (const CoverRow &row : kCovers) {
        if (slot.id != row.game || (!row.name[0] && static_cast<size_t>(row.number) > own.size())) {
            continue;
        }
        Cover one{row.number, row.what, "libretro", "", launcher::downloaded_cover(covers_in(), id, row.number - 1)};
        one.what += row.region[0] ? std::string(", ") + row.region : "";
        if (row.name[0]) { // (the libretro project's thumbnail collections)
            one.url = launcher::cover_url(std::string("https://raw.githubusercontent.com/libretro-thumbnails/") + row.collection + "/Named_Boxarts/", row.name);
        } else {
            one.url = launcher::cover_url(a->collection_->covers_url, own[static_cast<size_t>(row.number) - 1]);
            one.source = one.url.find("launchbox") != std::string::npos ? "LaunchBox" : "libretro";
        }
        covers.push_back(std::move(one));
    }
    cover_at = 0;
    for (size_t n = 0; n < covers.size(); n++) {
        cover_at = covers[n].number == cover_used() ? static_cast<int>(n) : cover_at;
    }
    cover_slide = static_cast<float>(cover_at);
    std::vector<std::pair<std::string, std::filesystem::path>> wanted;
    for (const Cover &one : covers) {
        // (those of its game.cfg may be on their way already: App::start_covers)
        if (!one.url.empty() && !std::filesystem::is_regular_file(one.file, error) && (one.number > 10 || !a->covers_running_)) {
            wanted.emplace_back(one.url, one.file);
        }
    }
    cover_fetch = std::make_shared<CoverFetch>();
    if (wanted.empty() || !a->interactive_) { // (pictures for a test: nothing from the network)
        return;
    }
    cover_fetch->left = static_cast<int>(wanted.size());
    std::thread([state = cover_fetch, wanted] {
        for (const auto &[url, to] : wanted) {
            std::string why;
            if (state->stop) {
                return;
            }
            // (one that does not come hides no other)
            state->failed += launcher::download_cover(url, to, why, launcher::jpeg_to_png) != launcher::Downloaded::Got;
            state->left--;
        }
    }).detach();
}
// Each frame: a picture that has come is read, one a frame
void covers_look() {
    if (cover_own != cover_own_now()) { // (a file was chosen)
        covers_open(cover_which);
    }
    if (cover_fetch && cover_fetch->left > 0) {
        ui::request_frames(2);
    }
    std::error_code error;
    for (Cover &one : covers) {
        if (one.looked || !std::filesystem::is_regular_file(one.file, error)) {
            continue;
        }
        one.looked = true;
        ui::request_frames(2);
        const std::string path = one.file.u8string();
        if (SDL_Surface *picture = SDL_LoadPNG(path.c_str())) {
            one.w = picture->w;
            one.h = picture->h;
            one.texture = SDL_CreateTextureFromSurface(SDL_GetRenderer(a->window_), picture);
            SDL_DestroySurface(picture);
            if (one.texture) {
                SDL_SetTextureScaleMode(one.texture, SDL_SCALEMODE_LINEAR);
            }
        }
        if (one.number == cover_used()) {
            a->covers_changed();
        }
        break;
    }
}
std::string cover_state(const Cover &one) const {
    return one.texture ? std::to_string(one.w) + " × " + std::to_string(one.h) : cover_fetch && cover_fetch->left > 0 ? Tr("Loading…") : Tr("Not available");
}
std::string covers_note() const {
    return cover_fetch && cover_fetch->left == 0 && cover_fetch->failed > 0 ? Tr("Some covers didn't load. Check your connection.") : "";
}
void cover_use(int number) {
    const std::string id = cover_id();
    const std::filesystem::path in = covers_in(), own = in / (id + ".png"), waiting = in / "mine" / (id + ".png");
    std::error_code error;
    if (number == kMine) {
        if (!launcher::own_cover(in, id)) {
            std::filesystem::rename(waiting, own, error);
        }
    } else {
        if (launcher::own_cover(in, id)) {
            std::filesystem::create_directories(in / "mine", error);
            if (std::filesystem::exists(waiting, error)) { // (an older one of the player's: kept too)
                std::filesystem::create_directories(in / "removed", error);
                std::filesystem::rename(waiting, in / "removed" / (id + ".png"), error);
            }
            std::filesystem::rename(own, waiting, error);
        }
        if (!error) {
            a->prefs_.set("covers", id, std::to_string(number));
            a->prefs_.save();
        }
    }
    if (error) {
        say(TrFormat("The cover could not be changed: {}", {error.message()}));
        return;
    }
    a->set_cover_cleared(id, false);
    cover_own = cover_own_now();
    for (Cover &one : covers) {
        one.file = one.number == kMine ? cover_mine() : one.file;
    }
    a->covers_changed();
}
void cover_file() {
    a->choose_cover(cover_which);
}
void cover_picture(const Cover &one, ImVec2 at, ImVec2 box, float rounding) {
    d->AddRectFilled(at, at + box, mare::rgb(0x0b0d12), rounding);
    if (one.texture && one.w > 0 && one.h > 0) {
        const float by = std::min(box.x / static_cast<float>(one.w), box.y / static_cast<float>(one.h));
        const ImVec2 size_now(std::round(static_cast<float>(one.w) * by), std::round(static_cast<float>(one.h) * by)), from = at + (box - size_now) / 2;
        d->AddImageRounded(ref(one.texture), from, from + size_now, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, rounding);
    } else {
        icon(d, mare::kPicture, at + box / 2, std::min(box.x, box.y) * .28f, c.dim, 1.6f);
    }
}

// ---- the window

void ask_picture(size_t base, ImVec2) {
    choose(base);
    covers_open(version(base));
    picture_open = true;
}
void picture_menu() {
    covers_free();
    if (cover_waits && !a->browse_open_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        cover_waits = false;
        covers_open(cover_which);
        picture_open = true;
    }
    if (picture_open) {
        ImGui::OpenPopup("##covers");
        picture_open = false;
        cover_ring = 3;
    }
    if (!ImGui::IsPopupOpen("##covers")) {
        return;
    }
    const ImGuiViewport *view = ImGui::GetMainViewport();
    const ImVec2 box(std::min(px(1140), view->Size.x - px(32)), std::min(px(820), view->Size.y - px(32)));
    ImGui::SetNextWindowPos(view->Pos + (view->Size - box) / 2);
    ImGui::SetNextWindowSize(box);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(20));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(c.card));
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0, 0, 0, .62f));
    if (ImGui::BeginPopupModal("##covers", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        ImDrawList *outer = d;
        d = ImGui::GetWindowDrawList();
        covers_look();
        bool close = false;
        cover_window(ImGui::GetWindowPos(), box, close);
        const bool swapped = ImGui::GetIO().ConfigNavSwapGamepadButtons;
        if (cover_ring == 0) { // (not the press that opened it)
            close = close || ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(swapped ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight, false);
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false)) {
                cover_use(kDefault);
            } else if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) {
                cover_file();
                close = close || a->browse_open_;
            }
        }
        if (close) {
            cover_waits = a->browse_open_;
            covers_drop();
            ImGui::CloseCurrentPopup();
        }
        d = outer;
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}
// A button with words, `wide` 0: as they need
bool cover_button(const char *id, ImVec2 &at, float wide, const std::string &words, const mare::Icon *picture, bool primary, bool enabled) {
    const float high = px(42), words_wide = measure(Face::Bold, 15, words).x + (picture ? px(26) : 0);
    const ImVec2 size_now(wide > 0 ? wide : words_wide + px(36), high);
    const Hit h = hit(id, at, size_now, 21, enabled);
    d->AddRectFilled(at, at + size_now, ui::fade(primary ? c.hot : h.hovered && enabled ? c.btn : c.tile, enabled ? 1 : .45f), high / 2);
    const ImU32 ink = ui::fade(primary ? c.onhot : c.ink, enabled ? 1 : .5f);
    float x = at.x + (size_now.x - words_wide) / 2;
    if (picture) {
        icon(d, *picture, ImVec2(x + px(9), at.y + high / 2), px(18), ink);
        x += px(26);
    }
    text(d, Face::Bold, 15, ImVec2(x, at.y + (high - measure(Face::Bold, 15, words).y) / 2), ink, words);
    at.x += size_now.x + px(10);
    return h.pressed && enabled;
}
void cover_window(ImVec2 at, ImVec2 box, bool &close) {
    const float side = px(22), foot = px(42 + 20), top = px(74);
    const float title = text(d, Face::Bold, 24, at + ImVec2(side, px(22)), c.ink, Tr("Choose a cover"));
    const std::string game = e(pick).title;
    text(d, Face::Regular, 15, at + ImVec2(side + title + px(14), px(30)), c.soft, fitted(Face::Regular, 15, game, box.x - title - side * 2 - px(80)));
    if (icon_button("##close", mare::kCross, at + ImVec2(box.x - side - px(42), px(18)), Tr("Close")).pressed) {
        close = true;
    }
    const int used = cover_used();
    cover_at = std::clamp(cover_at, 0, std::max(0, static_cast<int>(covers.size()) - 1));
    const bool preview = box.x >= px(820) && !covers.empty();
    float x = at.x + side;
    if (preview) {
        const float wide = std::round(box.x * .36f), high = box.y - top - px(58) - foot;
        const Cover &one = covers[static_cast<size_t>(cover_at)];
        cover_picture(one, ImVec2(x, at.y + top), ImVec2(wide, high), px(14));
        const float y = at.y + top + high + px(12);
        text(d, Face::Bold, 16, ImVec2(x, y), c.ink, fitted(Face::Bold, 16, one.what, wide));
        text(d, Face::Regular, 14, ImVec2(x, y + px(22)), c.soft, (one.source.empty() ? "" : one.source + ", ") + cover_state(one));
        ImVec2 where(x, at.y + box.y - foot);
        if (cover_button("##use", where, wide, one.number == used ? Tr("In use") : Tr("Use this cover"), nullptr, one.number != used, one.texture && one.number != used)) {
            cover_use(one.number);
        }
        x += wide + px(24);
    }
    const ImVec2 from(x - px(6), at.y + top - px(6)), room(at.x + box.x - side - x + px(12), box.y - top - foot - px(8));
    inside("##grid", from, room, ImVec2(px(6), px(6)));
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float grid = ImGui::GetContentRegionAvail().x, gap = px(14);
    const int columns = std::max(2, static_cast<int>((grid + gap) / (px(178) + gap)));
    const float wide = std::floor((grid - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns)), art_high = std::round(wide * 1.3f), high = art_high + px(56);
    for (size_t n = 0; n < covers.size(); n++) {
        const Cover &one = covers[n];
        const ImVec2 p = start + ImVec2((wide + gap) * static_cast<float>(n % static_cast<size_t>(columns)), (high + gap) * static_cast<float>(n / static_cast<size_t>(columns)));
        ImGui::PushID(one.number);
        const Hit h = hit("##cover", p, ImVec2(wide, high), 14);
        if (cover_ring > 0 && static_cast<int>(n) == cover_at) {
            ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
            ImGui::ScrollToItem();
        }
        const bool moused = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        if (h.nav || h.pressed) {
            cover_at = static_cast<int>(n);
        }
        // (a gamepad or the keyboard uses it; the mouse looks at it first, where there is room to)
        if (one.texture && one.number != used && ((h.pressed && (!moused || !preview)) || (h.hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)))) {
            cover_use(one.number);
        }
        d->AddRectFilled(p, p + ImVec2(wide, high), h.hovered ? c.btn : c.tile, px(14));
        cover_picture(one, p, ImVec2(wide, art_high), px(12));
        if (preview && !h.nav && static_cast<int>(n) == cover_at) {
            d->AddRect(p, p + ImVec2(wide, high), c.soft, px(14), px(2));
        }
        const char *badge = one.number == used ? Tr("In use") : one.number == kDefault ? Tr("Default") : nullptr;
        if (badge) {
            const ImVec2 b = measure(Face::Bold, 12, badge) + ImVec2(px(16), px(8)), corner = p + ImVec2(px(8), px(8));
            d->AddRectFilled(corner, corner + b, one.number == used ? c.good : mare::rgb(0x14171e, .9f), px(8));
            text(d, Face::Bold, 12, corner + ImVec2(px(8), px(4)), one.number == used && dark ? mare::rgb(0x0b0d12) : IM_COL32_WHITE, badge);
        }
        text(d, Face::Medium, 13, p + ImVec2(px(10), art_high + px(9)), c.ink, fitted(Face::Medium, 13, one.what, wide - px(20)));
        const std::string state = cover_state(one);
        const float state_wide = measure(Face::Regular, 12, state).x, source_wide = measure(Face::Regular, 12, one.source).x;
        if (source_wide + state_wide + px(28) < wide) {
            text(d, Face::Regular, 12, p + ImVec2(px(10), art_high + px(30)), c.soft, one.source);
            text(d, Face::Regular, 12, p + ImVec2(wide - px(10) - state_wide, art_high + px(30)), c.soft, state);
        } else {
            text(d, Face::Regular, 12, p + ImVec2(px(10), art_high + px(30)), c.soft, state);
        }
        ImGui::PopID();
    }
    if (covers.empty()) {
        text(d, Face::Regular, 15, start + ImVec2(px(4), px(8)), c.soft, Tr("No covers for this game."));
    }
    const float rows = std::ceil(static_cast<float>(covers.size()) / static_cast<float>(columns));
    room_to(start.y + rows * (high + gap));
    outside();
    cover_ring = std::max(0, cover_ring - 1);
    if (cover_ring > 0) {
        ui::request_frames(2);
    }
    const std::string file_label = Tr("Choose a file"), default_label = Tr("Use default");
    const float files = measure(Face::Bold, 15, file_label).x + px(26 + 36), defaults = measure(Face::Bold, 15, default_label).x + px(36);
    ImVec2 where(at.x + box.x - side - files - defaults - px(10), at.y + box.y - foot);
    const std::string note = covers_note();
    if (!note.empty()) {
        text(d, Face::Regular, 13, ImVec2(x, where.y + px(13)), c.warn, fitted(Face::Regular, 13, note, where.x - x - px(12)));
    }
    if (cover_button("##default", where, 0, default_label, nullptr, false, used != kDefault && std::any_of(covers.begin(), covers.end(), [](const Cover &one) { return one.number == kDefault; }))) {
        cover_use(kDefault);
    }
    if (cover_button("##file", where, 0, file_label, &mare::kFolder, false, true)) {
        cover_file();
        close = close || a->browse_open_;
    }
}

// ---- in Big Picture

void flow_cover_open() {
    covers_open(version(pick));
    zone = Zone::Cover;
    a->stop_live_picture();
}
void flow_cover_do(Do what) {
    const int last = std::max(0, static_cast<int>(covers.size()) - 1);
    switch (what) {
    case Do::Left: cover_at = std::max(0, cover_at - 1); break;
    case Do::Right: cover_at = std::min(last, cover_at + 1); break;
    case Do::First: cover_at = 0; break;
    case Do::Last: cover_at = last; break;
    case Do::Accept:
        if (!covers.empty() && covers[static_cast<size_t>(cover_at)].texture) {
            cover_use(covers[static_cast<size_t>(cover_at)].number);
        }
        break;
    case Do::Filter:
    case Do::West: cover_use(kDefault); break;
    case Do::Search:
    case Do::North:
        if (a->own_browser()) {
            cover_file();
        } else { // (never the system's dialog over a full screen)
            const char *pictures = SDL_GetUserFolder(SDL_FOLDER_PICTURES);
            a->open_browser(cover_which, false);
            a->browse_cover_ = true;
            if (pictures) {
                a->list_folder(std::filesystem::u8path(pictures));
            }
        }
        flow_page(Zone::Browser);
        break;
    case Do::Back:
        covers_drop();
        zone = Zone::Foot;
        break;
    default: break;
    }
}
void flow_covers_page(ImVec2 at, ImVec2 whole, float u, float dt) {
    covers_free();
    covers_look();
    const float side = 56 * u;
    const float title = big(Face::Bold, 48, at + ImVec2(side, 40 * u), c.ink, Tr("Choose a cover"), u);
    big(Face::Regular, 30, at + ImVec2(side + title + 22 * u, 57 * u), c.soft, fitted(Face::Regular, 30 * u / ui::scale(), e(pick).title, whole.x - title - side * 3), u);
    if (covers.empty()) {
        big(Face::Regular, 34, at + ImVec2(side, 200 * u), c.soft, Tr("No covers for this game."), u);
        return;
    }
    cover_at = std::clamp(cover_at, 0, static_cast<int>(covers.size()) - 1);
    cover_slide += (static_cast<float>(cover_at) - cover_slide) * (still ? 1.0f : 1 - std::exp(-14 * dt));
    if (std::abs(cover_slide - static_cast<float>(cover_at)) > .002f) {
        ui::request_frames(2);
    }
    const int used = cover_used();
    const ImVec2 large(424 * u, 600 * u), small(268 * u, 380 * u);
    const float gap = 30 * u, base_y = at.y + 740 * u;
    // (the one looked at is large and at the left; those before it have gone past the edge)
    const auto grown = [&](size_t n) { return std::clamp(1 - std::abs(static_cast<float>(n) - cover_slide), 0.0f, 1.0f); };
    float x = at.x + side;
    for (size_t n = 0; n < covers.size() && static_cast<float>(n) < cover_slide; n++) {
        x -= (ImLerp(small.x, large.x, grown(n)) + gap) * std::min(1.0f, cover_slide - static_cast<float>(n));
    }
    for (size_t n = 0; n < covers.size(); n++) {
        const Cover &one = covers[n];
        const float by = grown(n);
        const ImVec2 box = ImLerp(small, large, by), p(x, base_y - box.y - (1 - by) * 110 * u);
        x += box.x + gap;
        if (p.x > at.x + whole.x || p.x + box.x < at.x) {
            continue;
        }
        ImGui::PushID(one.number);
        const bool pressed = hit("##cover", p, box, 0, false).pressed;
        ImGui::PopID();
        cover_picture(one, p, box, 16 * u);
        if (static_cast<int>(n) == cover_at) {
            ring(p, box, 16 * u, u);
        } else {
            big(Face::Medium, 24, ImVec2(p.x, p.y + box.y + 14 * u), c.ink, fitted(Face::Medium, 24 * u / ui::scale(), one.what, box.x), u);
            big(Face::Regular, 22, ImVec2(p.x, p.y + box.y + 46 * u), c.soft, cover_state(one), u);
        }
        const char *badge = one.number == used ? Tr("In use") : one.number == kDefault ? Tr("Default") : nullptr;
        if (badge) {
            const ImVec2 b(big_wide(Face::Bold, 22, badge, u) + 24 * u, 40 * u), corner = p + ImVec2(14, 14) * u;
            d->AddRectFilled(corner, corner + b, one.number == used ? c.good : mare::rgb(0x14171e, .9f), 12 * u);
            big(Face::Bold, 22, corner + ImVec2(12, 7) * u, one.number == used && dark ? mare::rgb(0x0b0d12) : IM_COL32_WHITE, badge, u);
        }
        if (pressed) {
            cover_at = static_cast<int>(n);
        }
    }
    const Cover &one = covers[static_cast<size_t>(cover_at)];
    big(Face::Bold, 42, ImVec2(at.x + side, base_y + 26 * u), c.ink, one.what, u);
    big(Face::Regular, 28, ImVec2(at.x + side, base_y + 80 * u), c.soft, (one.source.empty() ? "" : TrFormat("From {}, ", {one.source})) + cover_state(one), u);
    const float high = 72 * u, y = base_y + 140 * u;
    x = at.x + side;
    const auto button = [&](const char *id, const std::string &words, const mare::Icon *picture, bool primary, bool enabled) {
        const float wide = big_wide(Face::Bold, 28, words, u) + (picture ? 124 : 80) * u;
        const bool pressed = big_button(id, ImVec2(x, y), ImVec2(wide, high), words, picture, false, primary, enabled, u).pressed;
        x += wide + 18 * u;
        return pressed;
    };
    if (button("##use", one.number == used ? Tr("In use") : Tr("Use this cover"), nullptr, true, one.texture && one.number != used)) {
        flow_cover_do(Do::Accept);
    }
    if (button("##default", Tr("Use default"), nullptr, false, used != kDefault)) {
        flow_cover_do(Do::West);
    }
    const std::string note = covers_note(), many = TrFormat("{} of {}", {std::to_string(cover_at + 1), std::to_string(covers.size())});
    const std::string file_label = Tr("Choose a file");
    if (!note.empty()) {
        const float files = big_wide(Face::Bold, 28, file_label, u) + (124 + 18 + 16) * u;
        big(Face::Regular, 24, ImVec2(x + files, y + 22 * u), c.warn, note, u);
    }
    big(Face::Medium, 24, at + ImVec2(whole.x - side - big_wide(Face::Medium, 24, many, u), whole.y - 55 * u), c.dim, many, u);
    if (button("##file", file_label, &mare::kFolder, false, true)) { // (last: it may leave this page)
        flow_cover_do(Do::North);
    }
}
