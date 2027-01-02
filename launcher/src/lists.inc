// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Groups in the window: the two built in (Favorites, Recently played), and the player's own, whose games they choose (a collection in
// kept_lists.h) or a search and filters do (a view there): a part of FrontView (front.cpp includes this inside it).
//
//   the page      all of them, as cards; a new collection
//   one open      Place::List, drawn by games(): a view's search, filters and order are the ones the page has while it is open
//   game menu     a game into its collections: from a card (its dots, right click, Y), the details and the game's page
//   list menu     a group's name, the left menu, and Delete
//   dragged       a group to another place, on the page or in the left menu: the one order is both's
//
// Big Picture's part is in lists_big.inc.

using List = mare::lists::List;
mare::lists::Store kept;
std::string list_id; // (the one open)

// ---- the groups that are always there
struct Built {
    Place place;
    const char *key, *id, *name; // (launcher.ini's pin_<key>; in place of a list's id, which never has a *)
};
static constexpr Built kBuilt[] = {{Place::Recent, "recent", "*recent", "Recently played"}, {Place::Favorites, "favorites", "*favorites", "Favorites"}};
bool built_pinned(const Built &one) const { return pref((std::string("pin_") + one.key).c_str()) == "1"; }
std::vector<size_t> built_games(Place where) const {
    if (where == Place::Recent) {
        return recent_games();
    }
    std::vector<size_t> games;
    for (size_t which = 0; which < a->slots_.size(); which++) {
        if (own_card(which) && a->favorite(which)) {
            games.push_back(which);
        }
    }
    by_name(games);
    return games;
}

// ---- the order of them all, those built in among the player's own

struct Group {
    std::string id;
    double order;
    const Built *built; // (or)
    const List *list;
};
std::vector<Group> groups() const {
    std::vector<Group> all;
    double first = -static_cast<double>(std::size(kBuilt)); // (before the player's own, until one is moved)
    for (const Built &one : kBuilt) {
        const std::string placed = pref((std::string("order_") + one.key).c_str());
        all.push_back({one.id, placed.empty() ? first : std::atof(placed.c_str()), &one, nullptr});
        first++;
    }
    for (const List &one : kept.all) {
        all.push_back({one.id, one.order, nullptr, &one});
    }
    std::stable_sort(all.begin(), all.end(), [](const Group &x, const Group &y) { return x.order < y.order; });
    return all;
}
// `id` put right before `other`, or right after it
void place_group(const std::string &id, const std::string &other, bool after) {
    std::vector<std::string> ids;
    for (const Group &one : groups()) {
        if (one.id != id) {
            ids.push_back(one.id);
        }
    }
    const auto to = std::find(ids.begin(), ids.end(), other);
    if (to == ids.end()) {
        return; // (itself, or one deleted meanwhile)
    }
    ids.insert(to + (after ? 1 : 0), id);
    std::map<std::string, double> places;
    for (const std::string &one : ids) {
        const double place_now = static_cast<double>(places.size() + 1);
        places[one] = place_now;
    }
    for (const Built &one : kBuilt) {
        a->prefs_.set("mare", (std::string("order_") + one.key).c_str(), std::to_string(static_cast<int>(places[one.id])));
    }
    a->prefs_.save();
    if (!kept.arrange(places)) {
        say(Tr("Couldn't save. Is the disk full?"));
    }
}

// ---- one dragged by the mouse

struct Dragged {
    std::string id; // ("": none)
    bool rail = false;
    ImVec2 held{};             // (where on it the pointer took it)
    std::string other;         // (where it would go: beside this one)
    bool after = false;
    float nearest = 0;
} dragged;
// The last item, `id`'s: true while it is the one dragged (its press then opens nothing)
bool drag_group(const std::string &id, bool in_rail, ImVec2 at) {
    const ImGuiIO &io = ImGui::GetIO();
    if (dragged.id.empty() && io.MouseSource != ImGuiMouseSource_TouchScreen && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, px(6))) {
        dragged = {};
        dragged.id = id;
        dragged.rail = in_rail;
        dragged.held = io.MouseClickedPos[ImGuiMouseButton_Left] - at;
    }
    return dragged.rail == in_rail && dragged.id == id;
}
bool dragging(bool in_rail) const { return !dragged.id.empty() && dragged.rail == in_rail; }
// Each place it could go to, in turn: the nearest to the pointer is taken
void drag_past(const std::string &id, ImVec2 at, ImVec2 box) {
    const ImVec2 mouse = ImGui::GetIO().MousePos, from = at + box / 2 - mouse;
    const float far = from.x * from.x + from.y * from.y;
    if (dragged.other.empty() || far < dragged.nearest) {
        dragged.other = id;
        dragged.nearest = far;
        dragged.after = dragged.rail ? from.y < 0 : from.x < 0;
    }
}
// Near an end of what scrolls, it scrolls
void drag_scroll() {
    const ImVec2 at = ImGui::GetWindowPos(), box = ImGui::GetWindowSize();
    const float y = ImGui::GetIO().MousePos.y, edge = std::min(px(40), box.y / 4);
    const float over = y < at.y + edge ? y - at.y - edge : y > at.y + box.y - edge ? y - at.y - box.y + edge : 0;
    if (over != 0) {
        ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + std::clamp(over / edge, -1.0f, 1.0f) * px(700) * ImGui::GetIO().DeltaTime, 0.0f, ImGui::GetScrollMaxY()));
    }
    ui::request_frames(2);
}
// Let go: there. (Escape: not at all)
void drag_end(bool in_rail) {
    if (!dragging(in_rail)) {
        return;
    }
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && dragged.id != dragged.other) {
        place_group(dragged.id, dragged.other, dragged.after);
    }
    dragged.other.clear();
}
bool group_open() const { return place == Place::List || place == Place::Favorites || place == Place::Recent; }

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
std::string free_name() { // ("Group 2": a name to begin with, so that none has to be typed)
    for (int n = 1;; n++) {
        const std::string name = TrFormat("Group {}", {std::to_string(n)});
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
    return name.empty() ? std::string(Tr("My group")) : name;
}
std::string from_of(Place where) const {
    const List *one = where == Place::List ? open_list() : nullptr;
    return one && one->view ? one->from : where == Place::Favorites ? "favorites" : where == Place::Mine && !search[0] && !shown.at(where).in.count("have") && !shown.at(where).out.count("have") ? "my_games" : "all";
}

// A name asked for: whose, and what for
enum class Naming { None, Collection, View, Rename } naming = Naming::None;
char name_box[mare::lists::kLongest + 1] = {};
std::string naming_id;                 // (Rename's)
std::vector<std::string> naming_games; // (to go into the new collection)
Shown naming_shown;                    // (the new view's)
Place naming_from = Place::Mine;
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
    rows_now.push_back({MenuRow::Heading, menu_games.size() == 1 ? std::string(Tr("Groups")) : TrFormat("Add {} games to", {std::to_string(menu_games.size())}), false, false, false, {}});
    for (const List &one : kept.all) {
        if (!one.view) {
            const bool on = has_all(one, ids);
            rows_now.push_back({MenuRow::Tick, one.name, on, true, true, [this, id = one.id, ids, on] { put_games(id, ids, !on); }});
        }
    }
    rows_now.push_back({MenuRow::Press, Tr("New group…"), false, true, false, [this, ids] { ask_new_collection(ids); }});
    menu_rows("##game-menu", menu_at, rows_now);
}
void list_menu() {
    for (const Built &one : kBuilt) {
        if (menu_list == one.id) {
            const bool on = built_pinned(one);
            menu_rows("##list-menu", menu_at, {{MenuRow::Tick, Tr("Show in the left menu"), on, true, true, [this, on, key = std::string("pin_") + one.key] { keep(key.c_str(), on ? "0" : "1"); }}});
            return;
        }
    }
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
    const char *title = naming == Naming::Rename ? Tr("Rename") : naming == Naming::View ? Tr("Save as a group") : Tr("New group");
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
    if (!dragged.id.empty() && (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
        dragged = {};
        ImGui::ClearActiveID(); // (nothing is pressed by letting go after Escape)
        ui::request_frames(3);
    }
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
// What was drawn since, seen through
void faint(int first_drawn) {
    for (int n = first_drawn; n < d->VtxBuffer.Size; n++) {
        ImU32 &ink = d->VtxBuffer[n].col;
        ink = (ink & ~IM_COL32_A_MASK) | (((ink >> IM_COL32_A_SHIFT) * 3 / 10) << IM_COL32_A_SHIFT);
    }
}
ImGuiID card_ring = 0; // (the button of a card the ring was last on)
// Every group as a card, in the player's order
void collections(ImVec2 at, ImVec2 box) {
    // (beside the title, over the cards: Down from it goes to them)
    const float after = text(d, Face::Bold, 27, at + ImVec2(px(20), px(19)), c.ink, Tr("Groups"));
    if (button("##new", Tr("New group"), at + ImVec2(px(20) + after + px(20), px(15)), false, 42, &mare::kPlus).pressed) {
        ask_new_collection({});
    }
    bool first_card = true; // (Right, from the left menu: to it)
    d->AddLine(at + ImVec2(0, px(70)), at + ImVec2(box.x, px(70)), c.line);
    inside("##lists", at + ImVec2(0, px(71)), box - ImVec2(0, px(77)), ImVec2(px(20), px(18)));
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float wide = ImGui::GetContentRegionAvail().x, gap = px(14);
    const int columns = std::max(1, static_cast<int>((wide + gap) / (px(230) + gap)));
    const float card = std::floor((wide - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns)), high = px(252);
    int n = 0;
    std::string held_name; // (the card dragged)
    std::vector<size_t> held_games;
    ImVec2 mark{}; // (the card it would go beside)
    std::function<void()> then; // (what was pressed, done after the cards: it may change them)
    const auto one_card = [&](const std::string &id, const std::string &name, const std::vector<size_t> &games_now, bool by_itself, std::function<void()> open_it) {
        const ImVec2 where = p + ImVec2((card + gap) * static_cast<float>(n % columns), (high + gap) * static_cast<float>(n / columns));
        n++;
        ImGui::PushID(id.c_str());
        const Hit h = hit("##card", where, ImVec2(card, high), 16, false, true); // (the mouse's: the ring goes to its two buttons)
        const bool moved = drag_group(id, false, where);
        if (dragging(false)) {
            drag_past(id, where, ImVec2(card, high));
        }
        const int first_drawn = d->VtxBuffer.Size;
        const bool over = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(where, where + ImVec2(card, high));
        d->AddRectFilled(where, where + ImVec2(card, high), h.hovered ? c.btn : c.tile, px(16));
        pile(games_now, where + ImVec2(px(16), px(16)), ImVec2(std::min(card - px(32), px(190)), px(118)));
        text(d, Face::Medium, 15.5f, where + ImVec2(px(16), px(146)), c.ink, fitted(Face::Medium, 15.5f, name, card - px(32)));
        text(d, Face::Regular, 13.5f, where + ImVec2(px(16), px(170)), c.dim, fitted(Face::Regular, 13.5f, how_many(games_now.size()) + (by_itself ? std::string(", ") + Tr("updates by itself") : ""), card - px(32)));
        const ImVec2 row = where + ImVec2(px(16), px(198)), dots = row + ImVec2(card - px(32 + 40), 0);
        const Hit v = button("##view", Tr("View"), row, false, 40, nullptr, card - px(32 + 40 + 8));
        if (std::exchange(first_card, false)) {
            start_here();
        }
        const Hit m = icon_button("##more", mare::kDots, dots, Tr("This group"), false, 40);
        const ImGuiID ring = v.nav || m.nav ? ImGui::GetFocusID() : 0;
        if (ring && ring != card_ring) { // (all of the card in view, not only the button)
            ImGui::ScrollToRect(ImGui::GetCurrentWindow(), ImRect(where - ImVec2(0, px(8)), where + ImVec2(card, high + px(8))), ImGuiScrollFlags_KeepVisibleEdgeY);
            card_ring = ring;
        }
        const bool wanted_menu = menu_pressed(v) || menu_pressed(m);
        ImGui::PopID();
        if (moved) { // (faint where it was; the one the pointer has is drawn after them all)
            faint(first_drawn);
            held_name = name;
            held_games = games_now;
        } else if (m.pressed || wanted_menu) {
            ask_list_menu(id, dots + ImVec2(0, px(46)));
        } else if (right_click(over)) {
            ask_list_menu(id, ImGui::GetIO().MousePos);
        } else if (v.pressed || h.pressed) {
            then = std::move(open_it);
        }
    };
    for (const Group &one : groups()) {
        if (one.built) {
            one_card(one.id, Tr(one.built->name), built_games(one.built->place), false, [this, to = one.built->place] { go(to); });
        } else {
            one_card(one.id, one.list->name, games_of(one.id), one.list->view, [this, id = one.id] { show_list(id); });
        }
        if (dragging(false) && dragged.other == one.id) {
            mark = p + ImVec2((card + gap) * static_cast<float>((n - 1) % columns), (high + gap) * static_cast<float>((n - 1) / columns));
        }
    }
    if (dragging(false)) {
        if (dragged.other != dragged.id) {
            const float x = mark.x + (dragged.after ? card + gap / 2 : -gap / 2);
            d->AddRectFilled(ImVec2(x - px(2), mark.y), ImVec2(x + px(2), mark.y + high), c.hot, px(2));
        }
        ImDrawList *over = ImGui::GetForegroundDrawList(), *under = std::exchange(d, over);
        const ImVec2 held = ImGui::GetIO().MousePos - dragged.held, held_box(card, px(196));
        d->AddRectFilled(held, held + held_box, c.btn, px(16));
        d->AddRect(held, held + held_box, c.hot, px(16), px(2));
        pile(held_games, held + ImVec2(px(16), px(16)), ImVec2(std::min(card - px(32), px(190)), px(118)));
        text(d, Face::Medium, 15.5f, held + ImVec2(px(16), px(146)), c.ink, fitted(Face::Medium, 15.5f, held_name, card - px(32)));
        d = under;
        drag_scroll();
        drag_end(false);
    }
    p.y += (high + gap) * std::ceil(static_cast<float>(n) / static_cast<float>(columns)) + px(4);
    if (kept.all.empty()) {
        const char *how = Tr("Add a game to a group from its menu. Or filter or search your games, then press Save as a group: new games that match are added by themselves.");
        text(d, Face::Regular, 15, p, c.soft, how, std::min(wide, px(640)));
        p.y += measure(Face::Regular, 15, how, std::min(wide, px(640))).y + px(18);
    }
    room_to(p.y);
    outside();
    if (then) {
        then();
    }
}
