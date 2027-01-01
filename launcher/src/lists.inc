// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Collections and saved views (kept_lists.h) in the window: a part of FrontView (front.cpp includes this inside it).
//
//   the page      all of them, as cards; a new collection
//   one open      Place::List, drawn by games(): a view's search, filters and order are the ones the page has while it is open
//   game menu     a game into its collections: from a card (its dots, right click, Y), the details and the game's page
//   list menu     a list's name, places (the left menu, Home), and Delete
//
// Big Picture's part is in lists_big.inc.

using List = mare::lists::List;
mare::lists::Store kept;
std::string list_id; // (the one open)

const List *open_list() const { return const_cast<FrontView *>(this)->kept.find(list_id); }

// ---- the orders' and the groups' names in the files (make_list's and games()' numbers)
static constexpr const char *kSortKeys[] = {"title", "released", "played", "maker", "board", "genre", "own", "added"};
static constexpr const char *kGroupNames[] = {"", "series", "system", "genre", "maker", "decade"};
static constexpr int kOwnOrder = 6, kAddedOrder = 7; // (6: a collection's own; 7: date added, newest first)
template <size_t N> static int number_of(const char *const (&keys)[N], const std::string &key) {
    const std::string want = key == "developer" ? "maker" : key;
    const auto one = std::find_if(std::begin(keys), std::end(keys), [&](const char *it) { return want == it; });
    return one == std::end(keys) ? 0 : static_cast<int>(one - std::begin(keys));
}

static bool any_of(const Chosen &chosen) {
    return std::any_of(chosen.begin(), chosen.end(), [](const auto &one) { return !one.second.empty(); });
}
static Chosen without_empty(const Chosen &chosen) {
    Chosen some;
    for (const auto &one : chosen) {
        if (!one.second.empty()) {
            some.insert(one);
        }
    }
    return some;
}
static Shown shown_of(const List &one) {
    Shown by;
    if (one.view) {
        by.in = one.in;
        by.out = one.out;
    }
    by.sort = number_of(kSortKeys, one.sort);
    by.group = number_of(kGroupNames, one.group);
    by.back = one.back;
    return by;
}
// (its search, filters and order as the page has them now)
void take_shown(List &one, const Shown &by) const {
    if (one.view) {
        one.in = without_empty(by.in);
        one.out = without_empty(by.out);
        one.search = search;
    }
    if (number_of(kSortKeys, one.sort) != by.sort) { // (a later version's order stays, unless another is chosen)
        one.sort = kSortKeys[by.sort];
    }
    if (number_of(kGroupNames, one.group) != by.group) {
        one.group = kGroupNames[by.group];
    }
    one.back = by.back;
}
// A view open, with something of it changed
bool view_changed() const {
    const List *one = open_list();
    if (!one || !one->view) {
        return false;
    }
    List now = *one;
    take_shown(now, shown.at(Place::List));
    return now.in != without_empty(one->in) || now.out != without_empty(one->out) || now.search != one->search || now.sort != one->sort || now.group != one->group || now.back != one->back;
}
void set_search(const std::string &words) { SDL_strlcpy(search, words.c_str(), sizeof search); }
void load_list(const std::string &id) {
    list_id = id;
    const List *one = open_list();
    shown[Place::List] = one ? shown_of(*one) : Shown();
    set_search(one && one->view ? one->search : "");
}
void show_list(const std::string &id) {
    if (kept.find(id)) {
        go(Place::List);
        load_list(id);
    }
}
bool save_kept(const List &one) {
    lists_at = -10;
    if (!kept.save(one)) {
        say(Tr("Couldn't save. Is the disk full?"));
        return false;
    }
    return true;
}
void save_view() { // (the open one, as it is now)
    if (List *one = kept.find(list_id)) {
        take_shown(*one, shown[Place::List]);
        if (save_kept(*one)) {
            say(Tr("Saved"));
        }
    }
}

// ---- their games

size_t slot_of(const std::string &id) const {
    for (size_t which = 0; which < a->slots_.size(); which++) {
        if (a->slots_[which]->id == id) {
            const size_t base = a->mod_base(which);
            return base == std::string::npos ? which : base;
        }
    }
    return SIZE_MAX;
}
const std::string &game_id(size_t base) const { return a->slots_[base]->id; }
// (what the open one draws from, before its filters)
std::vector<size_t> list_pool() const {
    const List *one = open_list();
    std::vector<size_t> games;
    if (!one) {
        return games;
    }
    if (!one->view) {
        for (const std::string &id : one->games) {
            const size_t which = slot_of(id);
            if (which != SIZE_MAX && a->mod_base(which) == std::string::npos && std::find(games.begin(), games.end(), which) == games.end()) {
                games.push_back(which);
            }
        }
        return games;
    }
    for (size_t which = 0; which < a->slots_.size(); which++) {
        if (a->mod_base(which) != std::string::npos) {
            continue;
        }
        if (one->from == "missing") {
            if (!a->slots_[which]->has_program()) {
                games.push_back(which);
            }
        } else if (one->from == "my_games") {
            if (top(which)) {
                games.push_back(which);
            }
        } else if (one->from == "favorites") {
            if (a->favorite(which)) {
                games.push_back(which);
            }
        } else { // ("all", or an earlier file's value: every game)
            games.push_back(which);
        }
    }
    return games;
}
// Any list's games as it shows them, for its cards, the left menu and Home: looked for again every second
struct Found {
    std::vector<size_t> games;
};
std::map<std::string, Found> lists_found;
double lists_at = -10;
const std::vector<size_t> &games_of(const std::string &id) {
    if (ImGui::GetTime() > lists_at + 1) {
        lists_at = ImGui::GetTime();
        lists_found.clear();
    }
    const auto it = lists_found.find(id);
    if (it != lists_found.end()) {
        return it->second.games;
    }
    const std::vector<size_t> listed_was = listed;
    const Place place_was = place;
    const std::string id_was = list_id, search_was = search;
    const Shown shown_was = shown[Place::List];
    place = Place::List;
    load_list(id);
    make_list();
    Found &one = lists_found[id];
    one.games = listed;
    listed = listed_was;
    place = place_was;
    list_id = id_was;
    shown[Place::List] = shown_was;
    set_search(search_was);
    return one.games;
}
static std::string how_many(size_t games) { return games == 1 ? std::string(Tr("1 game")) : TrFormat("{} games", {std::to_string(games)}); }

// ---- what is done to them (Big Picture's too)

// (every one of `games` in it)
static bool has_all(const List &one, const std::vector<std::string> &games) {
    return !games.empty() && std::all_of(games.begin(), games.end(), [&](const std::string &game) { return one.has(game); });
}
void put_games(const std::string &id, const std::vector<std::string> &games, bool on) {
    if (List *one = kept.find(id)) {
        for (const std::string &game : games) {
            one->put(game, on);
        }
        save_kept(*one);
    }
}
std::string free_name() { // ("Collection 2": a name to begin with, so that none has to be typed)
    for (int n = 1;; n++) {
        const std::string name = TrFormat("Collection {}", {std::to_string(n)});
        if (std::none_of(kept.all.begin(), kept.all.end(), [&](const List &one) { return one.name == name; })) {
            return name;
        }
    }
}
// (a view's name to begin with: what it is narrowed to)
std::string view_name(const Shown &by) const {
    std::string name = search;
    const auto add = [&](const std::string &words) {
        if (name.size() + words.size() + 2 <= mare::lists::kLongest) {
            name += (name.empty() ? "" : ", ") + words;
        }
    };
    for (const auto &[key, values_in] : by.in) {
        for (const std::string &value : values_in) {
            add(Tr(value));
        }
    }
    for (const auto &[key, values_out] : by.out) {
        for (const std::string &value : values_out) {
            add(TrFormat("Not {}", {Tr(value)}));
        }
    }
    return name.empty() ? std::string(Tr("My view")) : name;
}
std::string from_of(Place where) const {
    const List *one = where == Place::List ? open_list() : nullptr;
    return one && one->view ? one->from : where == Place::Mine ? "my_games" : where == Place::Favorites ? "favorites" : where == Place::Catalog && !search[0] ? "missing" : "all";
}

// A name asked for: whose, and what for
enum class Naming { None, Collection, View, Rename } naming = Naming::None;
char name_box[mare::lists::kLongest + 1] = {};
std::string naming_id;                 // (Rename's)
std::vector<std::string> naming_games; // (to go into the new collection)
Shown naming_shown;                    // (the new view's)
Place naming_from = Place::Catalog;
void ask_name(Naming what, const std::string &now) {
    naming = what;
    SDL_utf8strlcpy(name_box, now.c_str(), sizeof name_box);
}
void ask_new_collection(const std::vector<std::string> &games) {
    naming_games = games;
    ask_name(Naming::Collection, free_name());
}
void ask_new_view(Place where) {
    naming_shown = shown[where];
    naming_from = where;
    ask_name(Naming::View, view_name(naming_shown));
}
void ask_rename(const std::string &id) {
    if (const List *one = kept.find(id)) {
        naming_id = id;
        ask_name(Naming::Rename, one->name);
    }
}
// The name taken; the list it is of ("": it wasn't)
std::string name_taken() {
    std::string name = name_box;
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    if (name.empty()) {
        return "";
    }
    const Naming what = std::exchange(naming, Naming::None);
    if (what == Naming::Rename) {
        if (List *one = kept.find(naming_id)) {
            one->name = name;
            save_kept(*one);
        }
        return naming_id;
    }
    List one;
    one.name = name;
    if (what == Naming::View) {
        one.view = true;
        one.from = from_of(naming_from);
        take_shown(one, naming_shown);
    } else {
        one.sort = kSortKeys[kOwnOrder];
        one.games = naming_games;
    }
    lists_at = -10;
    const std::string id = kept.add(one);
    say(id.empty() ? Tr("Couldn't save. Is the disk full?") : TrFormat("Saved: {}", {name}));
    return id;
}
void delete_list(const std::string &id) {
    lists_at = -10;
    if (!kept.remove(id)) {
        say(Tr("Couldn't delete it."));
    } else if (list_id == id) {
        list_id.clear();
        shown[Place::List] = Shown();
        if (place == Place::List) {
            place = Place::Collections;
        }
    }
}
// ---- menus

struct MenuRow {
    enum Kind { Press, Tick, Heading } kind = Press;
    std::string words;
    bool on = false, enabled = true, stays = false; // (stays: the menu is not closed by it)
    std::function<void()> press;
};
// The popup's rows, if it is open; its frame is the caller's
void menu_rows(const char *id, ImVec2 at, const std::vector<MenuRow> &rows_now) {
    if (!ImGui::IsPopupOpen(id)) {
        return;
    }
    float wide = px(210);
    for (const MenuRow &one : rows_now) {
        wide = std::max(wide, std::min(px(360), measure(Face::Medium, 14, one.words).x + px(58)));
    }
    float high = px(26);
    for (const MenuRow &one : rows_now) {
        high += one.kind == MenuRow::Heading ? px(32) : px(36);
    }
    const ImGuiViewport *view = ImGui::GetMainViewport();
    const float most = std::min(high, view->Size.y - px(32)), whole = wide + px(16) + (high > most ? px(14) : 0);
    // (inside the window, whole)
    at.x = std::clamp(at.x, view->Pos.x + px(8), std::max(view->Pos.x + px(8), view->Pos.x + view->Size.x - whole - px(8)));
    at.y = std::clamp(at.y, view->Pos.y + px(8), std::max(view->Pos.y + px(8), view->Pos.y + view->Size.y - most - px(8)));
    ImGui::SetNextWindowPos(at);
    ImGui::SetNextWindowSize(ImVec2(whole, most));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(8), px(8)));
    if (ImGui::BeginPopup(id)) {
        ImDrawList *outer = d;
        d = ImGui::GetWindowDrawList();
        const ImVec2 from = ImGui::GetCursorScreenPos();
        float y = from.y;
        for (size_t n = 0; n < rows_now.size(); n++) {
            const MenuRow &one = rows_now[n];
            const ImVec2 row(from.x, y);
            if (one.kind == MenuRow::Heading) {
                text(d, Face::Bold, 12.5f, row + ImVec2(px(12), px(12)), c.dim, one.words);
                y += px(32);
                continue;
            }
            ImGui::PushID(static_cast<int>(n));
            const ImVec2 box(wide, px(34));
            const Hit h = hit("##row", row, box, 9, one.enabled);
            if (h.hovered && one.enabled) {
                d->AddRectFilled(row, row + box, c.tile, px(9));
            }
            const ImU32 ink = ui::fade(c.ink, one.enabled ? 1 : .4f);
            float x = row.x + px(12);
            if (one.kind == MenuRow::Tick) {
                const ImVec2 tick(x, row.y + px(8));
                if (one.on) {
                    d->AddRectFilled(tick, tick + ImVec2(px(18), px(18)), c.hot, px(5));
                    icon(d, mare::kTick, tick + ImVec2(px(9), px(9)), px(14), c.onhot, 3);
                } else {
                    d->AddRect(tick, tick + ImVec2(px(18), px(18)), c.dim, px(5), px(1.6f));
                }
                x += px(28);
            }
            text(d, Face::Medium, 14, ImVec2(x, row.y + px(9)), ink, fitted(Face::Medium, 14, one.words, row.x + wide - x - px(8)));
            ImGui::PopID();
            y += px(36);
            if (h.pressed && one.enabled) {
                if (one.press) {
                    one.press();
                }
                if (!one.stays) {
                    ImGui::CloseCurrentPopup();
                }
                ui::request_frames(3);
            }
        }
        room_to(y);
        if (ImGui::IsKeyPressed(ImGui::GetIO().ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight, false)) {
            ImGui::CloseCurrentPopup();
        }
        d = outer;
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

std::vector<size_t> menu_games; // (whose menu it is; many: the list's, all of them)
std::string menu_list, delete_id;
ImVec2 menu_at{};
bool game_menu_open = false, list_menu_open = false, delete_open = false;
void ask_game_menu(const std::vector<size_t> &games, ImVec2 at) {
    menu_games = games;
    menu_at = at;
    game_menu_open = true;
    ui::request_frames(3);
}
void ask_list_menu(const std::string &id, ImVec2 at) {
    menu_list = id;
    menu_at = at;
    list_menu_open = true;
    ui::request_frames(3);
}
// The menu's button on a gamepad (Y) and on a keyboard, with the ring here
static bool menu_pressed(const Hit &h) {
    return h.nav && ImGui::GetCurrentContext()->OpenPopupStack.empty() && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false) || ImGui::IsKeyPressed(ImGuiKey_Menu, false));
}
std::vector<std::string> ids_of(const std::vector<size_t> &games) const {
    std::vector<std::string> ids;
    for (const size_t which : games) {
        ids.push_back(game_id(which));
    }
    return ids;
}
void game_menu() {
    std::vector<MenuRow> rows_now;
    const std::vector<std::string> ids = ids_of(menu_games);
    if (menu_games.size() == 1) {
        const size_t base = menu_games.front();
        const bool faved = a->favorite(base);
        rows_now.push_back({MenuRow::Tick, Tr("Favorite"), faved, true, true, [this, base, faved] { a->set_favorite(base, !faved); }});
        if (a->cover_pictures()) {
            rows_now.push_back({MenuRow::Press, Tr("Change cover"), false, true, false, [this, base] { ask_picture(base, menu_at); }});
        }
        if (can_remove_program(version(base))) { // (catalog_download.inc)
            rows_now.push_back({MenuRow::Press, Tr("Remove program…"), false, true, false, [this, which = version(base)] { ask_remove_program(which); }});
        }
    }
    rows_now.push_back({MenuRow::Heading, menu_games.size() == 1 ? std::string(Tr("Collections")) : TrFormat("Add {} games to", {std::to_string(menu_games.size())}), false, false, false, {}});
    for (const List &one : kept.all) {
        if (!one.view) {
            const bool on = has_all(one, ids);
            rows_now.push_back({MenuRow::Tick, one.name, on, true, true, [this, id = one.id, ids, on] { put_games(id, ids, !on); }});
        }
    }
    rows_now.push_back({MenuRow::Press, Tr("New collection…"), false, true, false, [this, ids] { ask_new_collection(ids); }});
    menu_rows("##game-menu", menu_at, rows_now);
}
void list_menu() {
    const List *one = kept.find(menu_list);
    if (!one) {
        return;
    }
    const std::string id = one->id;
    const auto pin = [&](const char *words, bool List::*what) {
        return MenuRow{MenuRow::Tick, words, one->*what, true, true, [this, id, what] {
                           if (List *it = kept.find(id)) {
                               it->*what = !(it->*what);
                               save_kept(*it);
                           }
                       }};
    };
    menu_rows("##list-menu", menu_at,
              {pin(Tr("Show in the left menu"), &List::rail),
               pin(Tr("Show on Home"), &List::home),
               {MenuRow::Press, Tr("Rename…"), false, true, false, [this, id] { ask_rename(id); }},
               {MenuRow::Press, Tr("Delete…"), false, true, false, [this, id] {
                    delete_id = id;
                    delete_open = true;
                }}});
}

// ---- small windows: a name, and Delete

bool small_window(const char *id, float high) {
    const ImGuiViewport *view = ImGui::GetMainViewport();
    const ImVec2 box(std::min(px(460), view->Size.x - px(32)), px(high));
    ImGui::SetNextWindowPos(view->Pos + (view->Size - box) / 2);
    ImGui::SetNextWindowSize(box);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(24), px(22)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(20));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(c.card));
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0, 0, 0, .62f));
    const bool open_now = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    return open_now;
}
static bool back_pressed() {
    return ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGui::GetIO().ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight, false);
}
int small_ring = 0; // (frames until the ring is on its first thing)
// Two buttons at the foot, the main one last: 1 the main one pressed, -1 Cancel
int small_buttons(const char *words, bool enabled, bool on_cancel) {
    const ImVec2 end = ImGui::GetWindowPos() + ImGui::GetWindowSize() - ImVec2(px(24), px(22) + px(42));
    const char *cancel_label = Tr("Cancel");
    const float main_w = std::max(px(110), button_width(words)), cancel_w = std::max(px(110), button_width(cancel_label));
    const Hit cancel = button("##cancel", cancel_label, ImVec2(end.x - main_w - px(10) - cancel_w, end.y), false, 42, nullptr, cancel_w);
    if (small_ring && on_cancel && --small_ring == 0) {
        ui::focus_item();
    }
    const Hit good = button("##good", words, ImVec2(end.x - main_w, end.y), true, 42, nullptr, main_w, enabled);
    if (small_ring && !on_cancel && ui::gamepad_in_use() && --small_ring == 0) { // (a name is there already: a press takes it)
        ui::focus_item();
    }
    return good.pressed && enabled ? 1 : cancel.pressed || (!small_ring && back_pressed()) ? -1 : 0;
}
void name_window() {
    if (naming != Naming::None && !ImGui::IsPopupOpen("##name")) {
        if (!ImGui::GetCurrentContext()->OpenPopupStack.empty()) {
            ui::request_frames(2);
            return; // (the menu it was asked from is still going)
        }
        ImGui::OpenPopup("##name");
        small_ring = 3;
    }
    if (!small_window("##name", 212)) {
        return;
    }
    ImDrawList *outer = d;
    d = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x;
    const char *title = naming == Naming::Rename ? Tr("Rename") : naming == Naming::View ? Tr("Save as a view") : Tr("New collection");
    text(d, Face::Bold, 20, p, c.ink, title);
    const ImVec2 f = p + ImVec2(0, px(46));
    d->AddRectFilled(f, f + ImVec2(wide, px(44)), c.tile, px(13));
    ImGui::SetCursorScreenPos(f + ImVec2(px(14), px(13)));
    ImGui::PushFont(mare::face(Face::Regular), 15.5f * mare::kEm);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32(0, 0, 0, 0));
    ImGui::SetNextItemWidth(wide - px(28));
    if (small_ring && !ui::gamepad_in_use()) {
        ImGui::SetKeyboardFocusHere();
        small_ring--;
    }
    const bool entered = ImGui::InputText("##name", name_box, sizeof name_box, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    const bool on = ImGui::IsItemActive() || (ImGui::IsItemFocused() && ui::focus_shown());
    const bool was_typing = ImGui::IsItemActive();
    ImGui::PopStyleColor(2);
    ImGui::PopFont();
    if (on) {
        d->AddRect(f, f + ImVec2(wide, px(44)), c.hot, px(13), px(2));
    }
    const bool good = std::string(name_box).find_first_not_of(' ') != std::string::npos;
    int done = small_buttons(naming == Naming::Rename ? Tr("Rename") : naming == Naming::View ? Tr("Save") : Tr("Create"), good, false);
    done = entered && good ? 1 : was_typing && done == -1 && !ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left) ? 0 : done;
    if (done) {
        const bool view = naming == Naming::View;
        const std::string id = done == 1 ? name_taken() : "";
        naming = Naming::None;
        ImGui::CloseCurrentPopup();
        if (view && !id.empty()) {
            show_list(id);
        }
    }
    d = outer;
    ImGui::EndPopup();
}
void delete_window() {
    if (delete_open && ImGui::GetCurrentContext()->OpenPopupStack.empty()) {
        delete_open = false;
        ImGui::OpenPopup("##delete");
        small_ring = 3;
    }
    if (!small_window("##delete", 176)) {
        return;
    }
    ImDrawList *outer = d;
    d = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x;
    const List *one = kept.find(delete_id);
    text(d, Face::Bold, 20, p, c.ink, fitted(Face::Bold, 20, TrFormat("Delete {}?", {one ? one->name : ""}), wide));
    text(d, Face::Regular, 15, p + ImVec2(0, px(38)), c.soft, Tr("This doesn't delete any games."), wide);
    const int done = small_buttons(Tr("Delete"), one != nullptr, true);
    if (done || !one) {
        if (done == 1) {
            delete_list(delete_id);
        }
        ImGui::CloseCurrentPopup();
    }
    d = outer;
    ImGui::EndPopup();
}
// (all of them, once a frame, after the rest)
void list_windows() {
    if (game_menu_open) {
        ImGui::OpenPopup("##game-menu");
        game_menu_open = false;
    }
    if (list_menu_open) {
        ImGui::OpenPopup("##list-menu");
        list_menu_open = false;
    }
    game_menu();
    list_menu();
    name_window();
    delete_window();
    remove_window();
}

// ---- the page

// Three of its covers, one on another
void pile(const std::vector<size_t> &games, ImVec2 at, ImVec2 box) {
    if (games.empty()) {
        d->AddRectFilled(at, at + box, c.tile, box.y * .12f);
        icon(d, mare::kStack, at + box / 2, box.y * .42f, c.dim);
        return;
    }
    const size_t many = std::min<size_t>(3, games.size());
    const float high = box.y, wide = high * .75f, step = many > 1 ? (box.x - wide) / static_cast<float>(many - 1) : 0;
    for (size_t n = many; n-- > 0;) { // (the first on top)
        const float less = high * .07f * static_cast<float>(n);
        const ImVec2 from(at.x + (many > 1 ? step * static_cast<float>(n) : (box.x - wide) / 2), at.y + less);
        const ImVec2 size_now(wide, high - 2 * less);
        art(games[n], from, size_now, high * .09f);
        if (n) {
            d->AddRectFilled(from, from + size_now, IM_COL32(0, 0, 0, 40 * static_cast<int>(n)), high * .09f);
        }
        d->AddRect(from, from + size_now, ui::fade(c.ground, .7f), high * .09f, px(1.5f));
    }
}
// The games in the two pictures below, looked for again every few seconds: three from all over, and three of one genre (named), those
// with a cover first
std::vector<size_t> about_all, about_one;
std::string about_genre;
double about_at = -10;
void about_games() {
    if (ImGui::GetTime() < about_at + 5) {
        return;
    }
    about_at = ImGui::GetTime();
    const std::filesystem::path covers = launcher::covers_folder(a->folder_);
    std::vector<size_t> all;
    std::set<size_t> pictured;
    for (const bool mine : {true, false}) { // (the player's own; with none, any)
        for (size_t which = 0; which < a->slots_.size(); which++) {
            if (own_card(which) && installed(which) == mine) {
                all.push_back(which);
                const std::string &id = a->slots_[which]->id;
                if (a->cover_pictures() && !launcher::find_cover(covers, id, a->cover_choice(id)).empty()) {
                    pictured.insert(which);
                }
            }
        }
        if (all.size() >= 3) {
            break;
        }
    }
    std::stable_partition(all.begin(), all.end(), [&](size_t which) { return pictured.count(which); });
    std::map<std::string, std::vector<size_t>> genres;
    for (const size_t which : all) {
        genres[e(which).genre].push_back(which);
    }
    const auto most = std::max_element(genres.begin(), genres.end(), [](const auto &x, const auto &y) { return x.second.size() < y.second.size(); });
    about_one = most == genres.end() ? std::vector<size_t>() : most->second;
    about_genre = most == genres.end() ? "" : most->first;
    about_all = all;
    if (const size_t from = pictured.size() >= 3 ? pictured.size() : all.size(); from > 3) {
        about_all = {all[from / 5], all[from / 2], all[from * 4 / 5]};
    }
}
// One of the two things this page keeps, while there is none of either: a picture, what it is, how to make one. Its height;
// `draw` false: only that
float about_lists(bool view, ImVec2 at, float wide, float high, float art_high, bool draw) {
    const float edge = px(24), inner = wide - 2 * edge;
    const char *what = view ? Tr("A search or filters, kept under a name. New games that match are added by themselves.") : Tr("Games you choose, kept together under a name.");
    const char *how = view ? Tr("Filter or search your games, then press Save as a view.") : Tr("Add a game from its menu.");
    const float what_y = edge + art_high + px(24) + px(34), how_y = what_y + measure(Face::Regular, 16, what, inner).y + px(12), end = how_y + measure(Face::Regular, 15, how, inner).y;
    if (!draw) {
        return end + (view ? 0 : px(20 + 42)) + edge;
    }
    d->AddRectFilled(at, at + ImVec2(wide, high), c.tile, px(20));
    about_games();
    const ImVec2 from = at + ImVec2(edge, edge);
    pile(view ? about_one : about_all, from, ImVec2(std::min(inner, art_high * 1.7f), art_high));
    if (view && !about_genre.empty()) { // (the filter they answer to)
        const std::string words = fitted(Face::Bold, 14, Tr(about_genre), px(150));
        const ImVec2 pill(measure(Face::Bold, 14, words).x + px(52), px(34)), corner(from.x + px(12), from.y + art_high - pill.y - px(12));
        d->AddRectFilled(corner, corner + pill, mare::accent(), pill.y / 2);
        icon(d, mare::kFilter, corner + ImVec2(px(21), pill.y / 2), px(18), mare::accent_ink(), 2.4f);
        text(d, Face::Bold, 14, corner + ImVec2(px(36), px(9)), mare::accent_ink(), words);
    }
    text(d, Face::Bold, 22, at + ImVec2(edge, edge + art_high + px(22)), c.ink, view ? Tr("Saved views") : Tr("Collections"));
    text(d, Face::Regular, 16, at + ImVec2(edge, what_y), c.ink, what, inner);
    text(d, Face::Regular, 15, at + ImVec2(edge, how_y), c.soft, how, inner);
    return end;
}
static const char *view_or_not(const List &one) { return one.view ? Tr("This view") : Tr("This collection"); }
ImGuiID card_ring = 0; // (the button of a card the ring was last on)
void collections(ImVec2 at, ImVec2 box) {
    // (beside the title, over the cards: Down from it goes to them)
    const float after = text(d, Face::Bold, 27, at + ImVec2(px(20), px(19)), c.ink, Tr("Collections"));
    const bool none = kept.all.empty();
    if (!none && button("##new", Tr("New collection"), at + ImVec2(px(20) + after + px(20), px(15)), false, 42, &mare::kPlus).pressed) {
        ask_new_collection({});
    }
    bool first_card = true; // (Right, from the left menu: to it, or to the one button there is)
    d->AddLine(at + ImVec2(0, px(70)), at + ImVec2(box.x, px(70)), c.line);
    inside("##lists", at + ImVec2(0, px(71)), box - ImVec2(0, px(77)), ImVec2(px(20), px(18)));
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x, gap = px(14);
    if (none) {
        const bool beside_it = wide >= px(560); // (one under the other in a narrow window)
        const float half = beside_it ? std::floor((wide - gap) / 2) : wide;
        const float art_high = beside_it ? std::clamp(box.y * .42f, px(150), px(360)) : px(150);
        const float first = about_lists(false, p, half, 0, art_high, false), second = about_lists(true, p, half, 0, art_high, false), same = std::max(first, second);
        const float end = about_lists(false, p, half, beside_it ? same : first, art_high, true);
        if (button("##new", Tr("New collection"), p + ImVec2(px(24), end + px(20)), true, 42, &mare::kPlus).pressed) {
            ask_new_collection({});
        }
        start_here();
        about_lists(true, p + (beside_it ? ImVec2(half + gap, 0) : ImVec2(0, first + gap)), half, beside_it ? same : second, art_high, true);
        room_to(p.y + (beside_it ? same : first + gap + second) + px(18));
        outside();
        return;
    }
    const int columns = std::max(1, static_cast<int>((wide + gap) / (px(230) + gap)));
    const float card = std::floor((wide - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns)), high = px(252);
    for (const bool views : {false, true}) {
        const long many = std::count_if(kept.all.begin(), kept.all.end(), [&](const List &one) { return one.view == views; });
        text(d, Face::Bold, 18, p, c.ink, views ? Tr("Saved views") : Tr("Your collections"));
        p.y += px(36);
        if (!many) {
            const std::string words = views ? Tr("Filter or search your games, then press Save as a view.") : Tr("Add a game from its menu.");
            text(d, Face::Regular, 15, p, c.soft, words, wide);
            p.y += measure(Face::Regular, 15, words, wide).y + px(28);
            continue;
        }
        int n = 0;
        for (size_t i = 0; i < kept.all.size(); i++) {
            const List &one = kept.all[i];
            if (one.view != views) {
                continue;
            }
            const ImVec2 where = p + ImVec2((card + gap) * static_cast<float>(n % columns), (high + gap) * static_cast<float>(n / columns));
            n++;
            ImGui::PushID(one.id.c_str());
            const Hit h = hit("##card", where, ImVec2(card, high), 16, false, true); // (the mouse's: the ring goes to its two buttons)
            const bool over = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(where, where + ImVec2(card, high));
            const std::vector<size_t> &games_now = games_of(one.id);
            d->AddRectFilled(where, where + ImVec2(card, high), h.hovered ? c.btn : c.tile, px(16));
            pile(games_now, where + ImVec2(px(16), px(16)), ImVec2(std::min(card - px(32), px(190)), px(118)));
            text(d, Face::Medium, 15.5f, where + ImVec2(px(16), px(146)), c.ink, fitted(Face::Medium, 15.5f, one.name, card - px(32)));
            text(d, Face::Regular, 13.5f, where + ImVec2(px(16), px(170)), c.dim, how_many(games_now.size()));
            const ImVec2 row = where + ImVec2(px(16), px(198)), dots = row + ImVec2(card - px(32 + 40), 0);
            const Hit v = button("##view", Tr("View"), row, false, 40, nullptr, card - px(32 + 40 + 8));
            if (std::exchange(first_card, false)) {
                start_here();
            }
            const Hit m = icon_button("##more", mare::kDots, dots, view_or_not(one), false, 40);
            const ImGuiID ring = v.nav || m.nav ? ImGui::GetFocusID() : 0;
            if (ring && ring != card_ring) { // (all of the card in view, not only the button)
                ImGui::ScrollToRect(ImGui::GetCurrentWindow(), ImRect(where - ImVec2(0, px(8)), where + ImVec2(card, high + px(8))), ImGuiScrollFlags_KeepVisibleEdgeY);
                card_ring = ring;
            }
            const bool wanted_menu = menu_pressed(v) || menu_pressed(m);
            const std::string id = one.id;
            ImGui::PopID();
            if (m.pressed || wanted_menu) {
                ask_list_menu(id, dots + ImVec2(0, px(46)));
            } else if (right_click(over)) {
                ask_list_menu(id, ImGui::GetIO().MousePos);
            } else if (v.pressed || h.pressed) {
                show_list(id);
                break;
            }
        }
        p.y += (high + gap) * std::ceil(static_cast<float>(many) / static_cast<float>(columns)) + px(18);
    }
    room_to(p.y);
    outside();
}
