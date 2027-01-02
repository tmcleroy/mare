// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Big Picture, for a TV and a gamepad: a part of FrontView (front.cpp includes this inside it).
//
//   the top      Recent, Favorites, Games, Groups; Search, Filter, Sort, Settings (MARE's own), and what closes it;
//                under these a new version, when there is one
//   the covers   the chosen one in front (front_flow.h)
//   the foot     its name, and Play, Version, Favorite, Settings, Recordings, Online
//
// Up and Down go between the three. At the top, moving only moves the ring: a press opens the place it is on. Filter, Sort, Version and Recordings are lists at the right, Search a keyboard at the bottom; a
// game's settings, online play and the choice of a ROM set are App's own pages, larger. The filters and the order are the
// ones Games and Favorites have in the window. Its controls come from App (launcher::Front::big_picture_do), not
// from Dear ImGui's ring, but on App's pages.
//
// Sizes are those of a screen 1080 lines high (`u`), whatever the interface's scale. Kept in launcher.ini [mare]: big_tab.

using Do = launcher::Front::Do;
enum class Zone { Covers, Top, Foot, Filter, Sort, Version, Recordings, Search, Cover, Page, Browser, Lists, ListEdit, ListDelete, Collect, Name }; // (Cover: cover_chooser.inc; Lists to Name: lists_big.inc)
static constexpr Place kTabs[] = {Place::Recent, Place::Favorites, Place::Mine, Place::List};
static constexpr const char *kTabNames[] = {"Recent", "Favorites", "Games", "Groups"};
static constexpr int kTabCount = IM_ARRAYSIZE(kTabs), kTopCount = kTabCount + 5, kTopSettings = kTabCount + 3, kTopClose = kTopCount - 1; // (after the tabs: Search, Filter, Sort, Settings, and what closes MARE)
static constexpr int kTopUpdate = kTopCount;                    // (under the last two: a new version, while there is one)

struct Row { // (of a list at the right)
    enum Kind { Heading, Tick, Pick, Action } kind = Pick;
    std::string label, side;
    bool on = false, enabled = true;
    int arrow = 0; // (the order's way: -1 up, 1 down)
    std::function<void()> press;
    bool dim = false; // (greyed, but the ring goes on it)
    std::string id = {}; // (Lists: which one it is)
};
enum class Foot { Play, Version, Favorite, Collections, Cover, Settings, Recordings, Online };

bool flow_on = false; // (it was shown last frame)
Zone zone = Zone::Covers, zone_before = Zone::Covers;
Place flow_place = Place::Mine;
int top_at = 0, key_at = 0, key_row = 1;
Foot foot_at = Foot::Play;
std::vector<Row> lines;
std::vector<std::filesystem::path> recorded; // (each row's, in Recordings)
std::filesystem::path flow_asked;            // (the one Delete was pressed on: Cancel and Delete are the rows then)
int row_at = 0;
float rows_scroll = 0, rows_most = 0;
char desk_search[sizeof(search)] = {}; // (the window's, while this has its own)
std::string flow_letter;
double flow_letter_at = -10;
float live_shown = 0; // (how far the live picture has faded in)
float flow_at = 0, flow_from = 0; // (which cover is in the middle, on its way there; where a drag began)
bool flow_dragged = false, page_first = false;
ImGuiID typed_in = 0;                // (one of App's pages: the text field being typed in)
bool typing = false, shift = false;  // (with the keyboard below: a gamepad or a finger went to it, not a real keyboard)
double flow_mouse = -10; // (when the mouse last moved: it is hidden after a while)
ImVec4 flow_ground{};

// ---- its games

void flow_list() {
    const Place was = place;
    place = flow_place;
    make_list();
    place = was;
}
bool flow_none(Place where) {
    const Place was = place;
    place = where;
    const bool none = pool().empty();
    place = was;
    return none;
}
size_t flow_index() const { return static_cast<size_t>(std::find(listed.begin(), listed.end(), pick) - listed.begin()); }
void flow_choose(size_t base) {
    if (base != pick) {
        a->big_picture_.chosen_at = SDL_GetTicks();
        choose(base);
    }
}
// (the list anew, on the same game where it is still there; `first`: on the first)
void flow_again(bool first = false) {
    flow_list();
    if (!listed.empty() && (first || flow_index() == listed.size())) {
        flow_choose(listed.front());
        flow_at = 0;
    } else if (!listed.empty() && std::abs(flow_at - static_cast<float>(flow_index())) > 12) {
        flow_at = static_cast<float>(flow_index());
    }
}
void flow_tab(Place to) {
    if (flow_place == Place::List && to != Place::List) {
        if (const List *one = open_list(); one && one->view && one->search == search) {
            search[0] = 0; // (the view's own)
        }
    } else if (flow_place != Place::List && to == Place::List) {
        flow_lists_tab();
        load_list(list_id);
    }
    flow_place = to;
    keep("big_tab", list_key(to));
    flow_again();
}
void flow_enter() {
    flow_on = true;
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0"); // (its own, below: never Steam's over it)
    zone = Zone::Covers;
    std::copy(std::begin(search), std::end(search), std::begin(desk_search));
    search[0] = 0;
    desk_list = list_id;
    desk_shown = shown[Place::List];
    if (place == Place::List && !list_id.empty()) { // (the one open in the window)
        keep("big_tab", list_key(Place::List));
        keep("big_list", list_id);
    }
    list_id.clear();
    shown[Place::Recent].sort = 2;
    flow_place = Place::Recent;
    for (const Place one : kTabs) {
        flow_place = pref("big_tab") == list_key(one) ? one : flow_place;
    }
    if (flow_place == Place::List) {
        flow_lists_tab();
    }
    if (pref("big_tab") == "catalog" || flow_none(flow_place)) { // (catalog: an earlier version's)
        flow_place = Place::Mine;
    }
    flow_again();
    flow_at = static_cast<float>(flow_index() < listed.size() ? flow_index() : 0);
    flow_mouse = -10;
    flow_ground = ImGui::ColorConvertU32ToFloat4(pick == SIZE_MAX ? c.hot : mare::system_colour(e(pick).family));
}
// (back in the window: its search again, and no filter it has no switch for)
void flow_leave() {
    flow_on = typing = false;
    typed_in = 0;
    SDL_ResetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD);
    naming = Naming::None;
    list_id = kept.find(desk_list) ? desk_list : "";
    shown[Place::List] = list_id.empty() ? Shown() : desk_shown;
    std::copy(std::begin(desk_search), std::end(desk_search), std::begin(search));
    if (place == Place::List && list_id.empty()) {
        place = Place::Collections;
    }
    for (auto &[where, by] : shown) {
        if (where != Place::List) {
            by.in.erase("fav");
        }
    }
}
bool flow_lettered() const { return !search[0] && flow_place != Place::Recent && shown.at(flow_place).sort == 0; }
std::string letter_of(size_t base) const {
    const std::string name = sort_name(e(base).title);
    return name.empty() || !std::isalpha(static_cast<unsigned char>(name[0])) ? "#" : std::string(1, static_cast<char>(std::toupper(name[0])));
}
void flow_move(long by) {
    if (listed.empty()) {
        return;
    }
    const long last = static_cast<long>(listed.size()) - 1, now = std::min(static_cast<long>(flow_index()), last);
    flow_choose(listed[static_cast<size_t>(std::clamp(now + by, 0L, last))]);
    if (std::abs(by) > 1 && flow_lettered()) {
        flow_letter = letter_of(pick);
        flow_letter_at = ImGui::GetTime();
    }
}
void flow_letters(int way) {
    if (!flow_lettered() || listed.empty()) {
        flow_move(way * 10);
        return;
    }
    const long count = static_cast<long>(listed.size());
    const auto at = [&](long n) { return letter_of(listed[static_cast<size_t>(n)]); };
    long now = std::min(static_cast<long>(flow_index()), count - 1), to = now;
    if (way > 0) {
        while (to < count && at(to) == at(now)) {
            to++;
        }
        to = to == count ? now : to;
    } else {
        // (the start of this letter's games, or of the letter's before)
        const long from = now > 0 && at(now - 1) != at(now) ? now - 1 : now;
        for (to = from; to > 0 && at(to - 1) == at(from);) {
            to--;
        }
    }
    flow_move(to - now);
    flow_letter = letter_of(pick);
    flow_letter_at = ImGui::GetTime();
}

// ---- what its controls do

launcher::Front::Keys flow_keys() const {
    using Keys = launcher::Front::Keys;
    return !flow_on ? Keys::Controls : zone == Zone::Page || zone == Zone::Browser ? (typing ? Keys::Text : Keys::Page) : zone == Zone::Search || zone == Zone::Name ? Keys::Text : Keys::Controls;
}
bool listing() const { return zone == Zone::Filter || zone == Zone::Sort || zone == Zone::Version || zone == Zone::Recordings || list_zone(zone); }
void flow_open(Zone what) {
    if (what == Zone::Sort && flow_place == Place::Recent) {
        return;
    }
    if (what == Zone::Search && (flow_place == Place::Recent || flow_place == Place::Favorites)) { // (every game)
        flow_tab(Place::Mine);
    }
    zone_before = zone == Zone::Top || zone == Zone::Foot ? zone : Zone::Covers;
    if (what == Zone::Search) {
        zone_before = Zone::Covers;
        key_row = 1;
        key_at = 0;
    }
    zone = what;
    rows_scroll = 0;
    row_at = 0;
    recorded.clear();
    flow_asked.clear();
    make_rows();
    for (size_t n = 0; n < lines.size(); n++) { // (on what is chosen now, in a list of which one is)
        if (lines[n].kind == Row::Pick && lines[n].on) {
            row_at = static_cast<int>(n);
        }
    }
    while (row_at + 1 < static_cast<int>(lines.size()) && !row_goes(row_at)) {
        row_at++;
    }
}
void flow_close() {
    if (list_close()) {
        return;
    }
    if (zone == Zone::Recordings && !flow_asked.empty()) { // (not deleted: the list again, on it)
        const std::filesystem::path was = std::exchange(flow_asked, {});
        make_rows();
        row_at = static_cast<int>(std::find(recorded.begin(), recorded.end(), was) - recorded.begin());
        return;
    }
    zone = zone_before;
}
void flow_page(Zone what) {
    zone_before = zone == Zone::Page || zone == Zone::Browser ? zone_before : zone;
    zone = what;
    page_first = true;
    a->nav_hold_ = true; // (the button that opened it is not a press on it)
    a->stop_live_picture();
}
void flow_settings(Part part = kGeneral) { // (MARE's own)
    settings_search[0] = 0;
    flow_page(Zone::Page); // (first: with no page open yet)
    open_settings(part);
}
void flow_play() {
    if (listed.empty() && narrowed(shown[flow_place])) { // (the way out of a list that is empty)
        clear_filters();
        return;
    }
    if (listed.empty() || pick == SIZE_MAX) {
        return;
    }
    const size_t which = version(pick);
    if (!a->slots_[which]->has_program()) {
        if (catalog_downloading(a->slots_[which]->id)) {
            cancel_program();
        } else {
            start_catalog_download(which);
        }
        return;
    }
    if (a->can_play(which)) {
        a->stop_live_picture(); // (one copy of the game at a time)
        a->play(which, {}, true);
    } else if (!usable(which) && !checking(which)) {
        a->open_browser(which, false);
        flow_page(Zone::Browser);
    }
}
void flow_keep() { // (the filters and the order as they are now)
    const Place was = place;
    place = flow_place;
    if (place != Place::Recent) {
        save_list();
    }
    place = was;
    flow_again();
}
void clear_filters() {
    shown[flow_place].in.clear();
    shown[flow_place].out.clear();
    flow_keep();
}
// (a version's name: "Japan" of "(Japan)")
std::string version_name(size_t which) const {
    if (which == pick) {
        return Tr("Original");
    }
    const std::string name = a->short_name(which);
    return name.size() > 2 && name.front() == '(' && name.find(')') == name.size() - 1 ? name.substr(1, name.size() - 2) : name;
}
// (what it has recorded, the newest first: App::saved_look)
std::vector<const App::SavedReplay *> recordings(size_t which) const {
    std::vector<const App::SavedReplay *> all;
    for (const App::SavedReplay &one : a->saved_.replays) {
        if (one.slot == which) {
            all.push_back(&one);
        }
    }
    return all;
}
void flow_watch(size_t which, const std::filesystem::path &path) {
    const auto all = recordings(which);
    const auto one = std::find_if(all.begin(), all.end(), [&](const auto *it) { return it->replay.path == path; });
    if (one == all.end() || !(*one)->replay.playable || !a->can_play(which)) {
        return;
    }
    const char *how = (*one)->replay.argument ? (*one)->replay.argument : a->collection_->replay_argument;
    a->stop_live_picture();
    a->play(which, {how, path.u8string()}, true); // (the list stays, for the next one)
    if (!a->slots_[which]->play_error.empty()) {
        flow_close(); // (the foot says why)
    }
}
std::vector<Foot> feet() const {
    std::vector<Foot> all{Foot::Play};
    if (family(pick).size() > 1) {
        all.push_back(Foot::Version);
    }
    all.push_back(Foot::Favorite);
    all.push_back(Foot::Collections);
    if (a->cover_pictures()) {
        all.push_back(Foot::Cover);
    }
    const bool installed = a->slots_[version(pick)]->has_program();
    if (installed && usable(version(pick))) { // (without its ROM set a game has no page: Play is Find ROM then)
        all.push_back(Foot::Settings);
        if (!recordings(version(pick)).empty()) {
            all.push_back(Foot::Recordings);
        }
    }
    if (installed && a->slots_[version(pick)]->about->online.host_argument) {
        all.push_back(Foot::Online);
    }
    return all;
}
void flow_press(Foot what) {
    const size_t which = version(pick);
    if (what == Foot::Play) {
        flow_play();
    } else if (what == Foot::Version) {
        flow_open(Zone::Version);
    } else if (what == Foot::Recordings) {
        flow_open(Zone::Recordings);
    } else if (what == Foot::Favorite) {
        a->set_favorite(pick, !a->favorite(pick));
        flow_again();
        zone = listed.empty() ? Zone::Covers : zone;
    } else if (what == Foot::Collections) {
        flow_open(Zone::Collect);
    } else if (what == Foot::Cover) {
        flow_cover_open();
    } else if (what == Foot::Settings) {
        a->open_details(which);
        flow_page(Zone::Page);
    } else {
        a->prefs_.set("online", "game", a->slots_[which]->id); // (the game the page offers to host)
        a->prefs_.save();
        show_page(Page::Online);
        flow_page(Zone::Page);
    }
}
void flow_type(char what) {
    const size_t long_now = std::strlen(search);
    if (what == '\b') {
        search[long_now ? long_now - 1 : 0] = 0;
    } else if (what == 0) {
        search[0] = 0;
    } else if (long_now + 1 < sizeof(search) && (what != ' ' || long_now)) {
        search[long_now] = static_cast<char>(std::tolower(static_cast<unsigned char>(what)));
        search[long_now + 1] = 0;
    }
    flow_again(true);
}
static constexpr const char *kKeys[] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm'&."};
static constexpr const char *kWide[] = {"Erase", "Clear", "Space", "Done"}; // (at each row's end)
static constexpr int kKeyRows = IM_ARRAYSIZE(kKeys), kKeyColumns = 10;
// (a page's: names, and a match's code or address)
static constexpr const char *kFieldKeys[] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.:_"};
static constexpr const char *kFieldWide[] = {"Erase", "Shift", "Space", "Done"};
void field_key(int row, int column) {
    ImGuiIO &io = ImGui::GetIO();
    if (column < kKeyColumns) {
        const char key = kFieldKeys[row][column];
        io.AddInputCharacter(static_cast<unsigned>(shift ? std::toupper(key) : key));
        shift = false; // (one letter's)
    } else if (row == 0) {
        io.AddKeyEvent(ImGuiKey_Backspace, true);
        io.AddKeyEvent(ImGuiKey_Backspace, false);
    } else if (row == 1) {
        shift = !shift;
    } else if (row == 2) {
        io.AddInputCharacter(' ');
    } else {
        ImGui::ClearActiveID();
        typing = false;
        a->nav_hold_ = a->big_picture_.pad; // (the button pressed is not the page's too: nothing until it is let go, then the ring)
    }
}
void field_do(Do what, int n) {
    if (!a->big_picture_.pad || what == Do::Type) { // (a real keyboard, or Steam's: this one goes, and the field has the keys)
        typing = false;
        if (what == Do::Type) {
            ImGui::GetIO().AddInputCharacter(static_cast<unsigned>(n));
        } else if (what == Do::Erase) {
            field_key(0, kKeyColumns);
        } else if (what == Do::Back) {
            field_key(3, kKeyColumns);
        }
        return;
    }
    const int wide = kKeyColumns + 1;
    switch (what) {
    case Do::Left: key_at = (key_at + wide - 1) % wide; break;
    case Do::Right: key_at = (key_at + 1) % wide; break;
    case Do::Up: key_row = (key_row + kKeyRows - 1) % kKeyRows; break;
    case Do::Down: key_row = (key_row + 1) % kKeyRows; break;
    case Do::Accept: field_key(key_row, key_at); break;
    case Do::West: field_key(0, kKeyColumns); break;
    case Do::LettersBack:
    case Do::LettersOn: field_key(1, kKeyColumns); break;
    case Do::North: field_key(2, kKeyColumns); break;
    case Do::Start:
    case Do::Back: field_key(3, kKeyColumns); break;
    default: break;
    }
}
void key_press(int row, int column) {
    if (column < kKeyColumns) {
        flow_type(kKeys[row][column]);
    } else if (row == 3) {
        flow_close();
    } else {
        flow_type(row == 0 ? '\b' : row == 1 ? '\0' : ' ');
    }
}
bool row_goes(int n) const { return lines[static_cast<size_t>(n)].kind != Row::Heading && lines[static_cast<size_t>(n)].enabled; }
void row_move(int way) {
    for (int n = row_at + way; n >= 0 && n < static_cast<int>(lines.size()); n += way) {
        if (row_goes(n)) {
            row_at = n;
            return;
        }
    }
}
void row_press(int n) {
    if (n >= 0 && n < static_cast<int>(lines.size()) && row_goes(n) && lines[static_cast<size_t>(n)].press) {
        const std::function<void()> press = lines[static_cast<size_t>(n)].press; // (the rows are made anew by it)
        row_at = n;
        press();
        make_rows();
    }
}
void flow_do(Do what, int n) {
    if (flow_on && typing) {
        ui::request_frames(3);
        field_do(what, n);
        return;
    }
    if (!flow_on || zone == Zone::Page || zone == Zone::Browser) {
        return;
    }
    ui::request_frames(3);
    if (zone == Zone::Name) {
        name_do(what, n);
        return;
    }
    if (list_zone(zone) && (what == Do::West || what == Do::Filter)) {
        list_edit();
        return;
    }
    if (zone == Zone::Recordings && (what == Do::West || what == Do::Filter || what == Do::North || what == Do::Remove || what == Do::Search)) {
        const bool any = flow_asked.empty() && row_at < static_cast<int>(recorded.size()) && !a->slots_[version(pick)]->game.running();
        if (any && (what == Do::West || what == Do::Filter)) {
            const std::filesystem::path path = recorded[static_cast<size_t>(row_at)];
            const auto all = recordings(version(pick));
            const std::filesystem::path other = all[static_cast<size_t>(row_at)]->replay.other;
            if (a->keep_replay(path)) {
                recorded[static_cast<size_t>(row_at)] = other;
            }
        } else if (any && what != Do::Search) {
            flow_asked = recorded[static_cast<size_t>(row_at)];
            make_rows();
            row_at = 0;
            row_goes(0) ? (void)0 : row_move(1); // (Cancel)
        }
        make_rows();
        return;
    }
    if (zone == Zone::Cover) {
        flow_cover_do(what);
        return;
    }
    if (what == Do::Search || (what == Do::North && zone != Zone::Search)) {
        zone == Zone::Search ? flow_close() : flow_open(Zone::Search);
        return;
    }
    if (what == Do::Filter || (what == Do::West && zone != Zone::Search)) {
        zone == Zone::Filter ? flow_close() : flow_open(Zone::Filter);
        return;
    }
    const int across = what == Do::Left ? -1 : what == Do::Right ? 1 : 0;
    if (zone == Zone::Search) {
        const int wide = kKeyColumns + 1;
        switch (what) {
        case Do::Left:
        case Do::Right: key_at = (key_at + across + wide) % wide; break;
        case Do::Up: key_row = (key_row + kKeyRows - 1) % kKeyRows; break;
        case Do::Down: key_row = (key_row + 1) % kKeyRows; break;
        case Do::Accept: key_press(key_row, key_at); break;
        case Do::West:
        case Do::Erase: flow_type('\b'); break;
        case Do::North: flow_type(' '); break;
        case Do::Type: flow_type(static_cast<char>(n)); break;
        case Do::LettersBack: flow_move(-1); break;
        case Do::LettersOn: flow_move(1); break;
        case Do::FastBack: flow_move(-10); break;
        case Do::FastOn: flow_move(10); break;
        case Do::Along: flow_move(n); break;
        case Do::Start:
        case Do::Back: flow_close(); break;
        default: break;
        }
        return;
    }
    if (listing()) {
        switch (what) {
        case Do::Up: row_move(-1); break;
        case Do::Down: row_move(1); break;
        case Do::Along: row_move(n < 0 ? -1 : 1); break;
        case Do::LettersBack:
        case Do::LettersOn: { // (to the heading before, or after)
            const int way = what == Do::LettersOn ? 1 : -1;
            int to = row_at + (way < 0 ? -2 : 1);
            while (to > 0 && to < static_cast<int>(lines.size()) && lines[static_cast<size_t>(to)].kind != Row::Heading) {
                to += way;
            }
            if (to < static_cast<int>(lines.size())) {
                row_at = std::max(to, 0);
                if (!row_goes(row_at)) {
                    row_move(1);
                }
            }
            break;
        }
        case Do::First: row_at = 0; row_goes(0) ? (void)0 : row_move(1); break;
        case Do::Last: row_at = static_cast<int>(lines.size()) - 1; break;
        case Do::Accept: row_press(row_at); break;
        case Do::Start:
        case Do::Back: flow_close(); break;
        default: break;
        }
        return;
    }
    switch (what) { // (the same wherever the ring is)
    case Do::LettersBack: zone = Zone::Covers; flow_letters(-1); return;
    case Do::LettersOn: zone = Zone::Covers; flow_letters(1); return;
    case Do::FastBack: zone = Zone::Covers; flow_move(-10); return;
    case Do::FastOn: zone = Zone::Covers; flow_move(10); return;
    case Do::Along: flow_move(n); return;
    case Do::Start: flow_play(); return;
    default: break;
    }
    if (zone == Zone::Top) {
        if (top_at == kTopUpdate && (across || what == Do::Up)) {
            top_at = across < 0 ? kTopClose : across ? kTopUpdate : kTopSettings;
        } else if (what == Do::Down && (top_at == kTopSettings || top_at == kTopClose) && a->update_news()) {
            top_at = kTopUpdate;
        } else if (across) {
            top_at = std::clamp(top_at + across, 0, a->update_news() ? kTopUpdate : kTopClose);
            if (top_at == kTabCount + 2 && flow_place == Place::Recent) {
                top_at += across; // (its order is its own)
            }
        } else if (what == Do::Accept && top_at < kTabCount && kTabs[top_at] == Place::List) {
            flow_open(Zone::Lists); // (nothing changes until one is chosen there)
        } else if (what == Do::Accept && top_at < kTabCount && flow_place != kTabs[top_at]) {
            flow_tab(kTabs[top_at]); // (the ring stays, for Search, Filter and Sort beside it)
        } else if (what == Do::Accept && top_at == kTopClose) {
            a->close_launcher();
        } else if (what == Do::Accept && top_at == kTopSettings) {
            flow_settings();
        } else if (what == Do::Accept && top_at == kTopUpdate) {
            flow_settings(kHelp); // (its card is there, with what is new and Update)
        } else if (what == Do::Accept && top_at >= kTabCount) {
            flow_open(top_at == kTabCount ? Zone::Search : top_at == kTabCount + 1 ? Zone::Filter : Zone::Sort);
        } else if (what == Do::Down || what == Do::Back || what == Do::Accept) {
            zone = Zone::Covers;
        }
        return;
    }
    if (zone == Zone::Foot && !listed.empty()) {
        const std::vector<Foot> all = feet();
        const long now = std::max(0L, static_cast<long>(std::find(all.begin(), all.end(), foot_at) - all.begin()) % static_cast<long>(all.size()));
        if (across) {
            foot_at = all[static_cast<size_t>(std::clamp(now + across, 0L, static_cast<long>(all.size()) - 1))];
        } else if (what == Do::Accept) {
            flow_press(all[static_cast<size_t>(now)]);
        } else if (what == Do::Up || what == Do::Back) {
            zone = Zone::Covers;
        }
        return;
    }
    zone = Zone::Covers;
    switch (what) {
    case Do::Left:
    case Do::Right: flow_move(across); break;
    case Do::First: flow_move(-static_cast<long>(listed.size())); break;
    case Do::Last: flow_move(static_cast<long>(listed.size())); break;
    case Do::Up:
        zone = Zone::Top;
        top_at = static_cast<int>(std::find(std::begin(kTabs), std::end(kTabs), flow_place) - std::begin(kTabs));
        break;
    case Do::Down:
        zone = listed.empty() ? Zone::Covers : Zone::Foot;
        foot_at = Foot::Play;
        break;
    case Do::Accept: flow_play(); break;
    case Do::Back:
        if (search[0] && !(flow_place == Place::List && !view_changed() && open_list() && open_list()->view)) {
            flow_type(0);
        } else {
            a->close_big_picture();
        }
        break;
    default: break;
    }
}

// ---- the lists at the right

void make_rows() {
    lines.clear();
    if (list_zone(zone)) {
        list_rows();
        return;
    }
    if (zone == Zone::Version) {
        for (const size_t one : family(pick)) {
            lines.push_back({Row::Pick, version_name(one), usable(one) || checking(one) ? "" : Tr("No ROM set"), one == version(pick), true, 0, [this, one] {
                                set_version(pick, one);
                                a->big_picture_.chosen_at = SDL_GetTicks();
                                flow_close();
                            }});
        }
        return;
    }
    if (zone == Zone::Recordings) {
        const size_t which = version(pick);
        if (!flow_asked.empty()) {
            for (const App::SavedReplay *one : recordings(which)) {
                if (one->replay.path == flow_asked) {
                    lines.push_back({Row::Heading, one->replay.detail.substr(0, one->replay.detail.find('\n')), "", false, false, 0, {}});
                }
            }
            lines.push_back({Row::Pick, Tr("Cancel"), "", false, true, 0, [this] { flow_close(); }});
            lines.push_back({Row::Pick, Tr("Delete"), "", false, true, 0, [this] {
                                 const std::filesystem::path path = flow_asked;
                                 flow_close(); // (on it)
                                 a->remove_replay(path);
                                 recorded.clear();
                                 if (recordings(version(pick)).empty()) {
                                     flow_close();
                                 }
                             }});
            return;
        }
        const bool same = row_at >= 0 && row_at < static_cast<int>(recorded.size());
        const std::filesystem::path was = same ? recorded[static_cast<size_t>(row_at)] : std::filesystem::path();
        recorded.clear();
        for (const App::SavedReplay *one : recordings(which)) {
            const std::filesystem::path path = one->replay.path;
            if (same && path == was) { // (the ring stays on its row when a newer one comes over it)
                row_at = static_cast<int>(recorded.size());
            }
            recorded.push_back(path);
            const bool plays = one->replay.playable;
            const char *side = plays ? one->replay.kept ? Tr("Kept") : "" : one->replay.kept ? Tr("Kept, other version") : Tr("Other version");
            lines.push_back({Row::Pick, one->replay.detail.substr(0, one->replay.detail.find('\n')), side, false, true, 0,
                             [this, which, path] { flow_watch(which, path); }, !plays});
        }
        return;
    }
    Shown &by = shown[flow_place];
    if (zone == Zone::Sort) {
        static const char *kSorts[] = {"Title", "Release date", "Last played", "Developer", "Board", "Genre", "My order", "Date added"}; // (make_list's)
        const bool collection = flow_place == Place::List && open_list() && !open_list()->view;
        for (int n = 0; n < IM_ARRAYSIZE(kSorts); n++) {
            if (n == kOwnOrder && !collection) {
                continue;
            }
            lines.push_back({Row::Pick, Tr(kSorts[n]), "", by.sort == n, true, by.sort != n ? 0 : by.back ? -1 : 1, [this, n] {
                                Shown &now = shown[flow_place];
                                now.back = now.sort == n && !now.back; // (again: the other way round)
                                now.sort = n;
                                flow_keep();
                            }});
        }
        return;
    }
    if (zone != Zone::Filter) {
        return;
    }
    const Place was = place;
    place = flow_place;
    const std::vector<size_t> base = pool();
    place = was;
    lines.push_back({Row::Action, Tr("Clear"), "", false, narrowed(by) > 0, 0, [this] { clear_filters(); }});
    if (const List *one = flow_place == Place::List ? open_list() : nullptr; one && one->view) {
        lines.push_back({Row::Action, Tr("Save changes"), "", false, view_changed(), 0, [this] { save_view(); }});
    } else if (!one && flow_place != Place::Recent) {
        lines.push_back({Row::Action, Tr("Save as a group"), "", false, narrowed(by) > 0 || search[0], 0, [this] {
                             ask_new_view(flow_place);
                             flow_name(Zone::Filter);
                         }});
    }
    const auto add = [&](const char *key, const std::string &value) {
        const long many = std::count_if(base.begin(), base.end(), [&](size_t one) {
            if (!passes(one, by, key)) {
                return false;
            }
            const std::vector<std::string> has = values(e(one), key);
            return std::string(key) == "fav" ? a->favorite(one) : std::find(has.begin(), has.end(), value) != has.end();
        });
        const auto in = by.in.find(key);
        const bool on = in != by.in.end() && in->second.count(value);
        lines.push_back({Row::Tick, Tr(value), std::to_string(many), on, true, 0, [this, on, key = std::string(key), value] {
                            Shown &now = shown[flow_place];
                            on ? (void)now.in[key].erase(value) : (void)now.in[key].insert(value);
                            now.out[key].erase(value);
                            flow_keep();
                        }});
    };
    if (flow_place != Place::Favorites) {
        add("fav", "Favorites");
    }
    add("x", "Online play");
    for (const auto &[key, name] : {std::pair("have", "Status"), std::pair("cat", "Category"), std::pair("fam", "System"), std::pair("g", "Genre"), std::pair("pl", "Players")}) {
        std::set<std::string> all;
        for (const size_t one : base) {
            for (const std::string &value : values(e(one), key)) {
                all.insert(value);
            }
        }
        if (all.empty() || (std::string(key) == "have" && all.size() < 2) || (std::string(key) == "cat" && !any_homebrew())) {
            continue;
        }
        lines.push_back({Row::Heading, Tr(name), "", false, false, 0, {}});
        for (const std::string &value : all) {
            add(key, value);
        }
    }
}
static size_t narrowed(const Shown &by) {
    size_t many = 0;
    for (const Chosen *side : {&by.in, &by.out}) {
        for (const auto &[key, values_on] : *side) {
            many += values_on.size();
        }
    }
    return many;
}

// ---- drawing

float big(Face font, float size_now, ImVec2 where, ImU32 ink, const std::string &what, float u) { return text(d, font, size_now * u / ui::scale(), where, ink, what); }
static float big_wide(Face font, float size_now, const std::string &what, float u) { return measure(font, size_now * u / ui::scale(), what).x; }
void ring(ImVec2 at, ImVec2 box, float rounding, float u) {
    const ImVec2 out(7 * u, 7 * u);
    d->AddRect(at - out, at + box + out, c.hot, rounding + 7 * u, 5 * u);
}
// A button: `on`, the ring is there
Hit big_button(const char *id, ImVec2 at, ImVec2 box, const std::string &words, const mare::Icon *picture, bool on, bool primary, bool enabled, float u, float size_now = 28) {
    Hit h = hit(id, at, box, 0, false);
    h.pressed = h.pressed && enabled;
    const ImU32 ink = primary ? c.onhot : c.ink;
    d->AddRectFilled(at, at + box, ui::fade(primary ? (dark ? c.ink : c.hot) : on || h.hovered ? c.btn : c.tile, enabled ? 1 : .4f), box.y / 2);
    if (on) {
        ring(at, box, box.y / 2, u);
    }
    const float wide = big_wide(Face::Bold, size_now, words, u) + (picture ? 44 * u : 0);
    float x = at.x + (box.x - wide) / 2;
    if (picture) {
        icon(d, *picture, ImVec2(x + 15 * u, at.y + box.y / 2), 32 * u, ui::fade(ink, enabled ? 1 : .6f));
        x += 44 * u;
    }
    big(Face::Bold, size_now, ImVec2(x, at.y + (box.y - size_now * 1.18f * u) / 2), ui::fade(ink, enabled ? 1 : .6f), words, u);
    return h;
}

// The gamepad's buttons by the names on it (frontend/pad_names.h, the games' too)
using Key = port::PadKey;
SDL_GamepadType pad_type() const { // (MARE_PAD=ps5: another's names, for pictures)
    if (const char *other = getenv("MARE_PAD")) {
        return SDL_GetGamepadTypeFromString(other);
    }
    const SDL_GamepadType type = SDL_GetGamepadTypeForID(a->big_picture_.pad_id);
    return type == SDL_GAMEPAD_TYPE_UNKNOWN ? SDL_GAMEPAD_TYPE_STANDARD : type;
}
std::string key_name(Key key, SDL_GamepadType type, bool valve) const {
    return port::PadKeyName(key, type, valve);
}
// (a key's cap; its width)
float cap(const std::string &name, ImVec2 at, float high, bool draw, float u) {
    const bool sign = name == "cross" || name == "circle" || name == "square" || name == "triangle";
    const float w = sign ? high : std::max(high, big_wide(Face::Bold, 21, name, u) + 24 * u);
    if (!draw) {
        return w;
    }
    d->AddRectFilled(at, at + ImVec2(w, high), c.btn, high / 2);
    const ImVec2 m = at + ImVec2(w, high) / 2;
    const float r = high * .24f, thick = 2.6f * u;
    if (name == "cross") {
        d->AddLine(m - ImVec2(r, r), m + ImVec2(r, r), c.ink, thick);
        d->AddLine(m + ImVec2(-r, r), m + ImVec2(r, -r), c.ink, thick);
    } else if (name == "circle") {
        d->AddCircle(m, r * 1.1f, c.ink, 32, thick);
    } else if (name == "square") {
        d->AddRect(m - ImVec2(r, r), m + ImVec2(r, r), c.ink, 0, thick);
    } else if (name == "triangle") {
        d->AddTriangle(m + ImVec2(0, -r * 1.15f), m + ImVec2(r * 1.1f, r * .8f), m + ImVec2(-r * 1.1f, r * .8f), c.ink, thick);
    } else {
        big(Face::Bold, 21, ImVec2(at.x + (w - big_wide(Face::Bold, 21, name, u)) / 2, at.y + (high - 25 * u) / 2), c.ink, name, u);
    }
    return w;
}
struct Hint {
    std::vector<Key> keys;
    const char *keyboard; // (the same on a keyboard; "": not said)
    const char *words;
};
float rows_wide() const { return zone == Zone::Recordings ? 900.0f : 680.0f; } // (the list on the right)

void flow_hints(ImVec2 at, ImVec2 whole, float u) {
    std::vector<Hint> hints;
    const bool some = !listed.empty() && pick != SIZE_MAX;
    switch (zone) {
    case Zone::Covers:
        if (some) {
            const size_t w = version(pick);
            hints.push_back({{Key::A}, "Enter", !a->slots_[w]->has_program() ? (catalog_downloading(a->slots_[w]->id) ? "Cancel" : "Install program") : usable(w) || checking(w) ? "Play" : "Find ROM"});
        }
        if (listed.empty() && narrowed(shown[flow_place])) {
            hints.push_back({{Key::A}, "Enter", "Clear filters"});
        }
        hints.push_back({{Key::B}, "Esc", search[0] ? "Clear search" : "Exit"});
        hints.push_back({{Key::X}, "Tab", "Filter"});
#ifdef __APPLE__
        hints.push_back({{Key::Y}, "Cmd F", "Search"});
#else
        hints.push_back({{Key::Y}, "Ctrl F", "Search"});
#endif
        if (some && flow_lettered()) {
            hints.push_back({{Key::LB, Key::RB}, "", "Letter"});
        }
        if (some && listed.size() > 10) {
            hints.push_back({{Key::LT, Key::RT}, "", "Scroll fast"});
        }
        break;
    case Zone::Search:
        hints = {{{Key::X}, "", "Erase"}, {{Key::Y}, "", "Space"}, {{Key::LB, Key::RB}, "", "Results"}, {{Key::B}, "Esc", "Done"}};
        break;
    case Zone::Cover:
#ifdef __APPLE__
        hints = {{{Key::A}, "Enter", "Use"}, {{Key::B}, "Esc", "Back"}, {{Key::X}, "Tab", "Default"}, {{Key::Y}, "Cmd F", "Choose a file"}};
#else
        hints = {{{Key::A}, "Enter", "Use"}, {{Key::B}, "Esc", "Back"}, {{Key::X}, "Tab", "Default"}, {{Key::Y}, "Ctrl F", "Choose a file"}};
#endif
        break;
    case Zone::Recordings:
        if (flow_asked.empty() && row_at < static_cast<int>(recorded.size())) {
            const auto all = recordings(version(pick));
            const App::SavedReplay *one = row_at < static_cast<int>(all.size()) ? all[static_cast<size_t>(row_at)] : nullptr;
            hints = {{{Key::B}, "Esc", "Back"}};
            if (one && one->replay.playable) {
                hints.insert(hints.begin(), {{Key::A}, "Enter", "Watch"});
            }
            if (one && !one->replay.other.empty()) {
                hints.push_back({{Key::X}, "Tab", one->replay.kept ? "Don't keep" : "Keep"});
            }
            hints.push_back({{Key::Y}, "Delete", "Delete"});
        } else {
            hints = {{{Key::A}, "Enter", "Select"}, {{Key::B}, "Esc", "Back"}};
        }
        break;
    case Zone::Lists:
        hints = {{{Key::A}, "Enter", "Select"}, {{Key::B}, "Esc", "Back"}};
        if (row_at < static_cast<int>(lines.size()) && !lines[static_cast<size_t>(row_at)].id.empty()) {
            hints.push_back({{Key::X}, "Tab", "Edit"});
        }
        break;
    case Zone::Name:
        hints = {{{Key::X}, "", "Erase"}, {{Key::Y}, "", "Space"}, {{Key::LB, Key::RB}, "", "Shift"}, {{Key::Start}, "Enter", "Save"}, {{Key::B}, "Esc", "Cancel"}};
        break;
    case Zone::Page:
    case Zone::Browser:
        if (typing) {
            hints = {{{Key::X}, "", "Erase"}, {{Key::Y}, "", "Space"}, {{Key::LB, Key::RB}, "", "Shift"}, {{Key::B}, "Esc", "Done"}};
            break;
        }
        [[fallthrough]];
    default: hints = {{{Key::A}, "Enter", "Select"}, {{Key::B}, "Esc", "Back"}}; break;
    }
    const bool pad = a->big_picture_.pad;
    const SDL_GamepadType type = pad_type();
    const bool valve = SDL_GetGamepadVendorForID(a->big_picture_.pad_id) == 0x28de;
    const float high = 38 * u, y = at.y + whole.y - 60 * u;
    const float left = listing() ? whole.x - rows_wide() * u : 0; // (under the list, when one is open)
    float total = 0;
    for (const bool draw : {false, true}) { // (measured, then drawn in the middle)
        float x = draw ? at.x + left + (whole.x - left - total) / 2 : 0;
        const float start = x;
        for (const Hint &one : hints) {
            if (!pad && !one.keyboard[0]) {
                continue;
            }
            if (pad) {
                for (const Key key : one.keys) {
                    x += cap(key_name(key, type, valve), ImVec2(x, y), high, draw, u) + 7 * u;
                }
            } else {
                x += cap(one.keyboard, ImVec2(x, y), high, draw, u) + 7 * u;
            }
            x += 4 * u;
            if (draw) {
                big(Face::Regular, 24, ImVec2(x, y + 5 * u), c.soft, Tr(one.words), u);
            }
            x += big_wide(Face::Regular, 24, Tr(one.words), u) + 38 * u;
        }
        total = x - start - 38 * u;
    }
}

void flow_top(ImVec2 at, ImVec2 whole, float u, bool mouse) {
    const float side = 56 * u, high = 64 * u, y = at.y + 36 * u;
    mare::logo(d, ImVec2(at.x + side, at.y + 32 * u), 72 * u);
    float x = at.x + side + 108 * u;
    const List *one_list = flow_place == Place::List ? open_list() : nullptr;
    const float tabs_end = at.x + whole.x - side - 6 * (high + 12 * u); // (the six buttons, as pictures only)
    const auto tab_name = [&](int n) { return kTabs[n] == Place::List && one_list ? fitted(Face::Bold, 32 * u / ui::scale(), one_list->name, std::clamp(tabs_end - x - 52 * u, 120 * u, 300 * u)) : std::string(Tr(kTabNames[n])); };
    for (int n = 0; n < kTabCount; n++) {
        const bool on = flow_place == kTabs[n], here = zone == Zone::Top && top_at == n;
        const std::string tab_label = tab_name(n);
        const ImVec2 box(big_wide(Face::Bold, 32, tab_label, u) + 52 * u, high);
        const Hit h = hit(kTabNames[n], ImVec2(x, y), box, 0, false);
        if (on || h.hovered) {
            d->AddRectFilled(ImVec2(x, y), ImVec2(x, y) + box, on ? c.btn : c.tile, high / 2);
        }
        if (here) {
            ring(ImVec2(x, y), box, high / 2, u);
        }
        big(Face::Bold, 32, ImVec2(x + 26 * u, y + 13 * u), on ? c.ink : c.soft, tab_label, u);
        if (h.pressed && kTabs[n] == Place::List) {
            flow_open(Zone::Lists);
        } else if (h.pressed) {
            flow_tab(kTabs[n]);
            zone = Zone::Covers;
        }
        x += box.x + 8 * u;
    }
    float right = at.x + whole.x - side;
    {
        right -= high;
        const ImVec2 cross(right, y);
        const Hit close = hit("##close", cross, ImVec2(high, high), 0, false);
        close_mark(close, cross, high, 20 * u);
        if (zone == Zone::Top && top_at == kTopClose) {
            ring(cross, ImVec2(high, high), 20 * u, u);
        }
        if (close.pressed) {
            a->close_launcher();
        }
        right -= 12 * u;
    }
    {
        right -= high;
        const Hit cog = big_button("##settings", ImVec2(right, y), ImVec2(high, high), "", nullptr, zone == Zone::Top && top_at == kTopSettings, false, true, u);
        icon(d, mare::kCog, ImVec2(right + high / 2, y + high / 2), 32 * u, c.ink);
        hint(cog, Tr("Settings"));
        if (cog.pressed) {
            top_at = kTopSettings;
            zone = Zone::Top; // (back on it afterwards)
            flow_settings();
        }
        right -= 12 * u;
    }
    if (a->update_news()) {
#ifdef LAUNCHER_UPDATE_REPO
        const std::string words = TrFormat("Version {} is out", {a->updater_->status().version});
        const ImVec2 box(big_wide(Face::Bold, 26, words, u) + 48 * u, 52 * u), corner(at.x + whole.x - side - box.x, y + high + 16 * u);
        const Hit news = hit("##update", corner, box, 0, false);
        d->AddRectFilled(corner, corner + box, mare::accent(), box.y / 2);
        if (zone == Zone::Top && top_at == kTopUpdate) {
            ring(corner, box, box.y / 2, u);
        }
        big(Face::Bold, 26, corner + ImVec2(24 * u, 11 * u), mare::accent_ink(), words, u);
        if (news.pressed) {
            top_at = kTopUpdate;
            zone = Zone::Top;
            flow_settings(kHelp);
        }
#endif
    } else if (top_at == kTopUpdate) { // (gone while the ring was on it)
        top_at = kTopSettings;
    }
    if (mouse) { // (back to the window, by the mark that opens Big Picture there: a gamepad has B)
        right -= high;
        const Hit leave = big_button("##leave", ImVec2(right, y), ImVec2(high, high), "", nullptr, false, false, true, u);
        icon(d, mare::kTv, ImVec2(right + high / 2, y + high / 2), 32 * u, c.ink);
        hint(leave, Tr("Exit"));
        if (leave.pressed) {
            a->close_big_picture();
        }
        right -= 12 * u;
    }
    const Shown &by = shown[flow_place];
    const size_t filters_on = narrowed(by);
    const struct {
        const char *id, *words;
        const mare::Icon *picture;
        Zone opens;
    } kTools[] = {{"##search", "Search", &mare::kSearch, Zone::Search}, {"##filter", "Filter", &mare::kFilter, Zone::Filter}, {"##sort", "Sort", &mare::kSort, Zone::Sort}};
    const auto tool_words = [&](int n) {
        return n == 0 && search[0] ? fitted(Face::Bold, 28 * u / ui::scale(), search, 220 * u) : n == 1 && filters_on ? std::string(Tr("Filter")) + " " + std::to_string(filters_on) : std::string(Tr(kTools[n].words));
    };
    // (no room for their words beside the places: the pictures only)
    float tools_wide = 0;
    for (int n = 0; n < 3; n++) {
        tools_wide += big_wide(Face::Bold, 28, tool_words(n), u) + 102 * u;
    }
    const bool small = x + tools_wide > right;
    for (int n = 2; n >= 0; n--) {
        const auto &one = kTools[n];
        const std::string words = small ? "" : tool_words(n);
        const float wide = small ? high : big_wide(Face::Bold, 28, words, u) + 90 * u;
        right -= wide;
        const bool live = (n == 0 && search[0]) || (n == 1 && filters_on);
        const Hit h = big_button(one.id, ImVec2(right, y), ImVec2(wide, high), words, small ? nullptr : one.picture, zone == Zone::Top && top_at == kTabCount + n, false, n != 2 || flow_place != Place::Recent, u);
        if (small) {
            icon(d, *one.picture, ImVec2(right + high / 2, y + high / 2), 32 * u, ui::fade(c.ink, n != 2 || flow_place != Place::Recent ? 1 : .6f));
        }
        if (live) { // (something is left out)
            d->AddCircleFilled(ImVec2(right + wide - 12 * u, y + 10 * u), 9 * u, mare::accent(), 24);
        }
        if (h.pressed) {
            flow_open(one.opens);
        }
        right -= 12 * u;
    }
}

// A cover (or its made-up poster) as a card, flat
void flow_card(ImDrawList &flat, size_t base, ImVec2 size_now, float rounding, float ring) {
    const size_t which = version(base);
    int w = 0, h = 0;
    SDL_Texture *texture = a->tile_picture(which, w, h);
    if (texture && w > 0 && h > 0) {
        const App::Picture &picture = a->pictures_[a->slots_[which]->id];
        const float wide = static_cast<float>(w), high = static_cast<float>(h);
        if ((picture.whole || picture.wide) && picture.behind) {
            mare::card_picture(flat, ref(picture.behind), wide, high, size_now, rounding, IM_COL32(150, 150, 150, 255), false);
            mare::card_picture(flat, ref(texture), wide, high, size_now, 0, IM_COL32_WHITE, true);
        } else {
            mare::card_picture(flat, ref(texture), wide, high, size_now, rounding, IM_COL32_WHITE, false);
        }
    } else {
        mare::poster(&flat, ImVec2(0, 0), size_now, e(base).id, e(base).title, e(base).board, mare::system_colour(e(base).family), 1, rounding, ImDrawFlags_RoundCornersAll);
    }
    if (ring > 0) {
        const float thick = size_now.y * .009f;
        flat.AddRect(ImVec2(thick, thick) / 2, size_now - ImVec2(thick, thick) / 2, ui::fade(c.hot, ring), rounding - thick / 2, thick);
    }
}
void flow_covers(ImVec2 at, ImVec2 box, float u, float dt, size_t index) {
    const float tall = std::min(box.y * .94f, box.x * .7f); // (a screen on its side: as wide as leaves the next ones to be seen)
    const ImVec2 card(std::round(tall * 3 / 4), std::round(tall));
    const float step = card.x * .46f;
    // A drag takes the covers along; the wheel, a click and the controls set where they go
    ImGui::SetCursorScreenPos(at);
    ImGui::InvisibleButton("##covers", box);
    const bool held = ImGui::IsItemActive(), over = ImGui::IsItemHovered();
    const float dragged = ImGui::GetIO().MousePos.x - ImGui::GetIO().MouseClickedPos[0].x;
    if (ImGui::IsItemActivated()) {
        flow_from = flow_at;
        flow_dragged = false;
    }
    flow_dragged = flow_dragged || (held && std::abs(dragged) > 8 * u);
    const float last = static_cast<float>(listed.size() - 1);
    if (held && flow_dragged) {
        flow_at = std::clamp(flow_from - dragged / step, -.35f, last + .35f);
        choose(listed[static_cast<size_t>(std::clamp(std::round(flow_at), 0.0f, last))]);
    } else {
        const float to = static_cast<float>(index), rest = to - flow_at;
        flow_at = still || std::abs(rest) < .002f ? to : flow_at + rest * (1 - std::exp(-11 * dt));
    }
    if (flow_at != static_cast<float>(index)) {
        ui::request_frames(3);
    }
    const auto pose = [&](float away) {
        const float n = std::abs(away), s = away < 0 ? -1.0f : 1.0f, near = std::min(n, 1.0f);
        const float turn = near * near * (3 - 2 * near); // (it lies flat for a moment in the middle)
        mare::Pose p;
        p.size = card;
        p.eye = at + box / 2;
        p.distance = card.y * 3.1f;
        p.centre = p.eye + ImVec2(s * card.x * (n < 1 ? .80f * n : .34f + .46f * n), 0);
        p.scale = 1 - .2f * turn;
        p.turn = -s * 42 * IM_PI / 180 * turn;
        p.light = 1 - .30f * turn;
        return p;
    };
    // (as many as reach the edges; the last of them fade in)
    const int reach = static_cast<int>(std::ceil(box.x / 2 / step)) + 1;
    const int middle = static_cast<int>(std::round(flow_at));
    std::vector<int> order;
    for (int k = std::max(0, middle - reach); k <= std::min(static_cast<int>(last), middle + reach); k++) {
        order.push_back(k);
    }
    std::sort(order.begin(), order.end(), [&](int x, int y) { return std::abs(static_cast<float>(x) - flow_at) > std::abs(static_cast<float>(y) - flow_at); });
    d->PushClipRect(at, at + box);
    ImDrawList flat(ImGui::GetDrawListSharedData());
    int under = -1;
    for (const int k : order) {
        const float away = static_cast<float>(k) - flow_at;
        const size_t base = listed[static_cast<size_t>(k)];
        mare::Pose p = pose(away);
        p.alpha = std::clamp(static_cast<float>(reach) - std::abs(away), 0.0f, 1.0f);
        if (!owned(base)) {
            p.light *= .5f;
        }
        flat._ResetForNewFrame();
        flat.PushTexture(ImGui::GetIO().Fonts->TexRef);
        flat.PushClipRect(ImVec2(0, 0), card);
        flow_card(flat, base, card, card.x * .035f, std::clamp(1 - std::abs(away) * 2.5f, 0.0f, 1.0f) * (zone == Zone::Covers ? 1 : .3f));
        mare::put(d, flat, p);
        // (which the mouse is on: the last drawn there, on top)
        const ImVec2 mouse = ImGui::GetIO().MousePos, a0 = mare::posed(p, ImVec2(0, 0)), b0 = mare::posed(p, card);
        if (over && mouse.x >= a0.x && mouse.x < b0.x && mouse.y >= std::min(a0.y, mare::posed(p, ImVec2(card.x, 0)).y) && mouse.y < std::max(b0.y, mare::posed(p, ImVec2(0, card.y)).y)) {
            under = k;
        }
    }
    d->PopClipRect();
    if (under >= 0 && !flow_dragged) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemDeactivated()) {
            const size_t base = listed[static_cast<size_t>(under)];
            if (base == pick && ImGui::GetIO().MouseClickedLastCount[0] == 2) {
                flow_play();
            } else {
                choose(base);
            }
        }
    }
}

// The chosen game's own attract show over its cover, once it has been the chosen one a moment (App::big_picture_live: its
// program, unseen), or the clip of it the player chose on the Captures page (App::big_picture_clip), which needs no program
void flow_live(ImVec2 at, ImVec2 box, float u, size_t index) {
    App::BigPictureState &big_now = a->big_picture_;
    const size_t which = version(pick);
    const bool can = zone != Zone::Search && std::abs(flow_at - static_cast<float>(index)) < .02f && !flow_dragged;
    if (!can) {
        a->stop_live_picture();
        live_shown = 0;
        return;
    }
    int clip_w = 0, clip_h = 0;
    SDL_Texture *shows = a->big_picture_clip(which, clip_w, clip_h);
    if (shows) {
        a->stop_live_picture();
    } else {
        if (!usable(which)) {
            a->stop_live_picture();
            live_shown = 0;
            return;
        }
        a->big_picture_live(which);
        if (big_now.preview_for != which || !big_now.preview.any() || !big_now.live) {
            live_shown = 0;
            return;
        }
        shows = big_now.live;
    }
    ui::request_frames(2); // (drawn as its frames come)
    live_shown = still ? 1 : std::min(1.0f, live_shown + ImGui::GetIO().DeltaTime * 3);
    const float high = std::min(box.y * .94f, box.x * .7f), wide = high * (std::string(e(pick).orientation) == "vertical" ? .75f : 4 / 3.0f), round = high * .026f;
    const ImVec2 from = at + ImVec2((box.x - wide) / 2, (box.y - high) / 2), to = from + ImVec2(wide, high);
    const int alpha = static_cast<int>(255 * live_shown);
    d->AddRectFilled(from, to, IM_COL32(0, 0, 0, alpha), round);
    d->AddImageRounded(ref(shows), from, to, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, alpha), round);
    d->AddRect(from, to, ui::fade(c.hot, live_shown * (zone == Zone::Covers ? 1 : .3f)), round, 6 * u);
}

// Under the covers: the game's name, what it is, its state, and its buttons
void flow_foot(ImVec2 at, ImVec2 whole, float u) {
    const size_t which = version(pick);
    const Entry &one = e(pick);
    const App::Slot &slot = *a->slots_[which];
    const float middle = at.x + whole.x / 2, foot = at.y + whole.y;
    const auto line = [&](Face font, float size_now, float y, ImU32 ink, const std::string &what) {
        const std::string shown_now = fitted(font, size_now * u / ui::scale(), what, whole.x - 112 * u);
        big(font, size_now, ImVec2(middle - big_wide(font, size_now, shown_now, u) / 2, y), ink, shown_now, u);
    };
    line(Face::Bold, 56, foot - 366 * u, c.ink, one.title);
    std::string makers = one.makers;
    for (size_t n; (n = makers.find('|')) != std::string::npos;) {
        makers.replace(n, 1, ", ");
    }
    const std::string players = one.players == 1 ? std::string(Tr("1 player")) : TrFormat("{} players", {std::to_string(one.players)}), dot = "  \u2022  ";
    line(Face::Regular, 28, foot - 291 * u, c.soft, std::string(one.year) + dot + makers + dot + one.board + dot + Tr(one.genre) + dot + players);
    const bool installed = slot.has_program();
    const bool running = installed && slot.game.running(), busy = installed && slot.checking, good = installed && usable(which);
    const bool dl_now = !installed && catalog_downloading(slot.id);
    const std::string dl_err = !installed ? catalog_download_error(slot.id) : "";
    const std::string state = !installed                 ? program_note(slot)
                              : running                  ? ""
                              : !slot.play_error.empty() ? slot.play_error
                              : slot.game.exit_code()    ? std::string(Tr("The game crashed"))
                              : !good && !busy           ? std::string(slot.file_path.empty() ? Tr("No ROM set") : Tr("Its ROM set can't be used"))
                              : !one.native              ? std::string(Tr("Not native yet"))
                                                         : "";
    if (!state.empty()) {
        line(Face::Medium, 24, foot - 246 * u, installed ? c.warn : c.soft, state);
    }
    if (dl_now || !dl_err.empty()) { // (under what the button installs, which is always said)
        line(Face::Medium, 24, foot - 216 * u, dl_now ? c.ink : c.warn, dl_now ? program_progress() : dl_err);
    }
    struct Part {
        Foot what;
        std::string words;
        const mare::Icon *picture;
        float wide;
        bool small = false;
    };
    std::vector<Part> parts;
    float total = 0;
    for (const Foot what : feet()) {
        Part part{what, "", nullptr, 0};
        switch (what) {
        case Foot::Play:
            part.words = !installed ? (dl_now ? Tr("Installing program…") : Tr("Install program")) : running ? Tr("Playing") : busy ? Tr("Checking") : good ? Tr("Play") : Tr("Find ROM");
            part.picture = !installed ? &mare::kDown : good || running || busy ? &mare::kPlay : &mare::kFolder;
            break;
        case Foot::Version:
            part.words = fitted(Face::Bold, 28 * u / ui::scale(), version_name(which), 380 * u);
            part.picture = &mare::kChevron;
            break;
        case Foot::Favorite:
            part.words = Tr("Favorite");
            part.picture = &mare::kStar;
            break;
        case Foot::Collections:
            part.words = Tr("Groups");
            part.picture = &mare::kStack;
            break;
        case Foot::Cover:
            part.words = Tr("Change cover");
            part.picture = &mare::kPicture;
            break;
        case Foot::Settings:
            part.words = Tr("Settings");
            part.picture = &mare::kSliders;
            break;
        case Foot::Recordings:
            part.words = Tr("Recordings");
            part.picture = &mare::kReplay;
            break;
        case Foot::Online:
            part.words = Tr("Online");
            part.picture = &mare::kNet;
            break;
        }
        part.wide = big_wide(Face::Bold, 28, part.words, u) + (what == Foot::Play ? 140 : 104) * u;
        total += part.wide + 18 * u;
        parts.push_back(part);
    }
    // (too wide for the screen: a shorter word for the cover, then less of a long version name)
    if (const auto cover = std::find_if(parts.begin(), parts.end(), [](const Part &part) { return part.what == Foot::Cover; });
        cover != parts.end() && total - 18 * u > whole.x - 80 * u) {
        cover->words = Tr("Cover");
        total -= cover->wide;
        cover->wide = big_wide(Face::Bold, 28, cover->words, u) + 104 * u;
        total += cover->wide;
    }
    if (const auto named = std::find_if(parts.begin(), parts.end(), [](const Part &part) { return part.what == Foot::Version; });
        named != parts.end() && total - 18 * u > whole.x - 80 * u) {
        const float less = std::min(total - 18 * u - (whole.x - 80 * u), named->wide - 190 * u);
        named->words = fitted(Face::Bold, 28 * u / ui::scale(), named->words, named->wide - 104 * u - less);
        named->wide -= less;
        total -= less;
    }
    // (still too wide: pictures only, the one the ring is on named under it)
    for (const Foot what : {Foot::Cover, Foot::Collections, Foot::Favorite, Foot::Recordings, Foot::Settings, Foot::Online}) {
        const auto one = std::find_if(parts.begin(), parts.end(), [&](const Part &part) { return part.what == what; });
        if (one != parts.end() && total - 18 * u > whole.x - 80 * u) {
            total -= one->wide - 96 * u;
            one->wide = 96 * u;
            one->small = true;
        }
    }
    float x = middle - (total - 18 * u) / 2;
    const float high = 72 * u, y = foot - 184 * u;
    if (std::none_of(parts.begin(), parts.end(), [this](const Part &part) { return part.what == foot_at; })) {
        foot_at = Foot::Settings; // (its button is gone: the last recording was deleted)
    }
    for (const Part &part : parts) {
        ImGui::PushID(static_cast<int>(part.what));
        const bool star = part.what == Foot::Favorite && a->favorite(pick);
        if (big_button("##foot", ImVec2(x, y), ImVec2(part.wide, high), part.small ? "" : part.words, part.small ? nullptr : part.picture, zone == Zone::Foot && foot_at == part.what, part.what == Foot::Play, part.what != Foot::Play || (!running && !busy), u).pressed) {
            zone = Zone::Foot;
            foot_at = part.what;
            flow_press(part.what);
        }
        if (part.small) {
            icon(d, star ? mare::kStarOn : *part.picture, ImVec2(x + part.wide / 2, y + high / 2), 34 * u, star ? c.star : c.ink);
            if (zone == Zone::Foot && foot_at == part.what) {
                big(Face::Medium, 24, ImVec2(x + (part.wide - big_wide(Face::Medium, 24, part.words, u)) / 2, y + high + 12 * u), c.soft, part.words, u);
            }
        } else if (star) { // (the star in its colour, over the plain one)
            icon(d, mare::kStarOn, ImVec2(x + (part.wide - big_wide(Face::Bold, 28, part.words, u) - 44 * u) / 2 + 15 * u, y + high / 2), 32 * u, c.star);
        }
        x += part.wide + 18 * u;
        ImGui::PopID();
        if (listed.empty()) {
            break;
        }
    }
}

void flow_rows(ImVec2 at, ImVec2 whole, float u) {
    make_rows();
    row_at = std::clamp(row_at, 0, std::max(0, static_cast<int>(lines.size()) - 1));
    d->AddRectFilled(at, at + whole, IM_COL32(0, 0, 0, 120));
    const float wide = rows_wide() * u;
    const ImVec2 from = at + ImVec2(whole.x - wide, 0);
    d->AddRectFilled(from, at + whole, c.ground);
    d->AddRectFilled(from, at + whole, c.tile);
    const std::string title = list_zone(zone) ? fitted(Face::Bold, 44 * u / ui::scale(), list_title(), wide - 96 * u) : zone == Zone::Filter ? Tr("Filter") : zone == Zone::Sort ? Tr("Sort") : zone == Zone::Version ? Tr("Version") : flow_asked.empty() ? Tr("Recordings") : Tr("Delete this recording?");
    big(Face::Bold, 44, from + ImVec2(48 * u, 40 * u), c.ink, title, u);
    if (zone == Zone::Filter) {
        const std::string many = listed.size() == 1 ? std::string(Tr("1 game")) : TrFormat("{} games", {std::to_string(listed.size())});
        big(Face::Medium, 28, from + ImVec2(wide - 48 * u - big_wide(Face::Medium, 28, many, u), 53 * u), c.soft, many, u);
    }
    if (hit("##scrim", at, ImVec2(whole.x - wide, whole.y), 0, false).pressed) {
        flow_close();
    }
    const float top = from.y + 124 * u, room = whole.y - (124 + 84) * u, row_high = 66 * u, heading_high = 78 * u;
    float y = 0, here = 0, here_high = row_high;
    for (size_t n = 0; n < lines.size(); n++) {
        const float high = lines[n].kind == Row::Heading ? heading_high : row_high;
        if (static_cast<int>(n) == row_at) {
            here = y;
            here_high = high;
        }
        y += high;
    }
    rows_most = std::max(0.0f, y - room);
    // (the row the ring is on kept in view, with the one before and after it)
    const float least = std::clamp(here + here_high * 2 - room, 0.0f, rows_most), most = std::clamp(here - here_high * 1.4f, least, std::max(least, rows_most));
    rows_scroll = std::clamp(rows_scroll, least, most);
    d->PushClipRect(ImVec2(from.x, top - 10 * u), ImVec2(at.x + whole.x, top + room), true);
    y = top - rows_scroll;
    for (size_t n = 0; n < lines.size(); n++) {
        const Row one = lines[n];
        const float high = one.kind == Row::Heading ? heading_high : row_high;
        const ImVec2 row(from.x + 32 * u, y), box(wide - 64 * u, high);
        y += high;
        if (row.y + high < top - 10 * u || row.y > top + room) {
            continue;
        }
        if (one.kind == Row::Heading) {
            big(Face::Bold, 24, row + ImVec2(16 * u, 38 * u), c.dim, one.label, u);
            continue;
        }
        const bool on = static_cast<int>(n) == row_at;
        ImGui::PushID(static_cast<int>(n));
        const Hit h = hit("##row", row, box, 0, false);
        ImGui::PopID();
        if (on || h.hovered) {
            d->AddRectFilled(row, row + box, on ? c.btn : c.tile, 18 * u);
        }
        if (on) {
            d->AddRect(row + ImVec2(2, 2) * u, row + box - ImVec2(2, 2) * u, c.hot, 17 * u, 4 * u);
        }
        const ImU32 ink = ui::fade(c.ink, one.enabled && !one.dim ? 1 : .4f);
        float x = row.x + 18 * u;
        const float middle = row.y + high / 2;
        if (one.kind == Row::Tick) {
            const ImVec2 tick(x, middle - 16 * u), side(32 * u, 32 * u);
            if (one.on) {
                d->AddRectFilled(tick, tick + side, c.hot, 8 * u);
                icon(d, mare::kTick, tick + side / 2, 26 * u, c.onhot, 3);
            } else {
                d->AddRect(tick, tick + side, c.dim, 8 * u, 2.5f * u);
            }
            x += 52 * u;
        }
        const float end = row.x + box.x - 20 * u, side_wide = one.side.empty() ? 0 : big_wide(Face::Regular, 26, one.side, u);
        big(one.on ? Face::Bold : Face::Medium, 30, ImVec2(x, middle - 18 * u), ink, fitted(Face::Bold, 30 * u / ui::scale(), one.label, end - x - std::max(side_wide, 40 * u) - 16 * u), u);
        if (!one.side.empty()) {
            big(Face::Regular, 26, ImVec2(end - side_wide, middle - 16 * u), c.dim, one.side, u);
        } else if (one.kind == Row::Pick && one.on) {
            icon(d, one.arrow > 0 ? mare::kDown : one.arrow < 0 ? mare::kUp : mare::kTick, ImVec2(end - 16 * u, middle), 32 * u, c.hot, 2.4f);
        }
        if (h.pressed) {
            row_press(static_cast<int>(n));
            break; // (the rows are others now)
        }
    }
    d->PopClipRect();
    if (zone == Zone::Recordings && !a->replay_said_.empty()) {
        big(Face::Medium, 26, ImVec2(from.x + 48 * u, at.y + whole.y - 60 * u), c.warn, a->replay_said_, u);
    }
}

static constexpr float kSearchHigh = 516;
void flow_search(ImVec2 at, ImVec2 whole, float u) {
    const float cell = 104 * u, gap = 12 * u, high = 66 * u, last = 212 * u;
    const float wide = (cell + gap) * kKeyColumns + last, left = at.x + (whole.x - wide) / 2;
    float y = at.y + whole.y - (kSearchHigh - 58) * u;
    if (!listed.empty()) {
        const std::string name = fitted(Face::Bold, 34 * u / ui::scale(), e(pick).title, wide);
        big(Face::Bold, 34, ImVec2(at.x + (whole.x - big_wide(Face::Bold, 34, name, u)) / 2, y - 54 * u), c.ink, name, u);
    }
    d->AddRectFilled(ImVec2(left, y), ImVec2(left + wide, y + high), c.tile, high / 2);
    icon(d, mare::kSearch, ImVec2(left + 40 * u, y + high / 2), 32 * u, c.soft);
    const std::string many = listed.size() == 1 ? std::string(Tr("1 game")) : TrFormat("{} games", {std::to_string(listed.size())});
    const float many_wide = big_wide(Face::Medium, 26, many, u);
    big(Face::Medium, 26, ImVec2(left + wide - 30 * u - many_wide, y + 18 * u), c.soft, many, u);
    std::string typed = search;
    while (!typed.empty() && big_wide(Face::Medium, 32, typed, u) > wide - many_wide - 150 * u) {
        typed.erase(0, 1);
    }
    const float end = left + 76 * u + big(Face::Medium, 32, ImVec2(left + 76 * u, y + 14 * u), c.ink, typed, u);
    d->AddRectFilled(ImVec2(end + 4 * u, y + 15 * u), ImVec2(end + 7 * u, y + high - 15 * u), c.hot);
    keys_drawn(ImVec2(left, y + high + 20 * u), u);
}
// The keys, for Search or a page's field
void keys_drawn(ImVec2 from, float u) {
    const bool named = typing || zone == Zone::Name;
    const float cell = 104 * u, gap = 12 * u, high = 66 * u, last = 212 * u;
    const float left = from.x;
    float y = from.y;
    for (int row = 0; row < kKeyRows; row++) {
        float x = left;
        for (int n = 0; n <= kKeyColumns; n++) {
            const bool on = row == key_row && n == key_at;
            const ImVec2 box(n < kKeyColumns ? cell : last, high);
            ImGui::PushID(row * 100 + n);
            const Hit h = typing ? field_hit(ImVec2(x, y), box) : hit("##key", ImVec2(x, y), box, 0, false);
            ImGui::PopID();
            d->AddRectFilled(ImVec2(x, y), ImVec2(x, y) + box, on || h.hovered ? c.btn : c.tile, 16 * u);
            if (on) {
                d->AddRect(ImVec2(x, y), ImVec2(x, y) + box, c.hot, 16 * u, 5 * u);
            }
            const std::string words = n == kKeyColumns ? std::string(Tr((named ? kFieldWide : kWide)[row]))
                                      : named          ? std::string(1, static_cast<char>(shift ? std::toupper(kFieldKeys[row][n]) : kFieldKeys[row][n]))
                                                       : std::string(1, static_cast<char>(std::toupper(kKeys[row][n])));
            if (named && shift && row == 1 && n == kKeyColumns) {
                d->AddRect(ImVec2(x, y), ImVec2(x, y) + box, c.ink, 16 * u, 3 * u);
            }
            big(Face::Bold, 30, ImVec2(x + (box.x - big_wide(Face::Bold, 30, words, u)) / 2, y + 15 * u), c.ink, words, u);
            if (h.pressed) {
                key_row = row;
                key_at = n;
                typing ? field_key(row, n) : named ? name_key(row, n) : key_press(row, n);
            }
            x += box.x + gap;
        }
        y += high + 12 * u;
    }
}

// A click or a touch on the keyboard over a page: taken before the page has it, as anything else pressed would end the typing
ImVec2 field_click{-1, -1};
int field_shown = 0; // (frames since the keyboard came up)
static constexpr float kFieldHigh = 520;
void field_clicks(ImVec2 at, ImVec2 whole, float u) {
    ImGuiIO &io = ImGui::GetIO();
    field_click = ImVec2(-1, -1);
    if (typing && io.MousePos.y >= at.y + whole.y - kFieldHigh * u && io.MouseClicked[0]) {
        field_click = io.MousePos;
        io.MouseClicked[0] = false;
    }
}
Hit field_hit(ImVec2 from, ImVec2 box) const {
    Hit h{};
    h.hovered = ImRect(from, from + box).Contains(ImGui::GetIO().MousePos) && ImGui::GetTime() - flow_mouse < 2.5;
    h.pressed = ImRect(from, from + box).Contains(field_click);
    return h;
}
// The field being typed in, if any, and the keyboard for it
void flow_field(ImVec2 at, ImVec2 whole, float u) {
    ImGuiContext &g = *ImGui::GetCurrentContext();
    ImGuiInputTextState *state = g.ActiveId && g.InputTextState.ID == g.ActiveId ? &g.InputTextState : nullptr;
    if (!state) {
        typed_in = 0;
        typing = false;
        return;
    }
    if (typed_in != state->ID) {
        typed_in = state->ID;
        typing = a->big_picture_.pad || g.IO.MouseSource == ImGuiMouseSource_TouchScreen;
        shift = false;
        key_row = 1;
        key_at = 0;
        a->big_picture_.held = ~0u; // (a direction held is not the keyboard's)
        if (typing) {
            state->SetSelection(state->TextLen, state->TextLen); // (typed after what is there, not in its place)
            field_shown = 0;
            ui::request_frames(4);
        }
    }
    if (!typing) {
        return;
    }
    if (ImGuiWindow *page = g.ActiveIdWindow; page && field_shown < 3 && ++field_shown == 2 && !(page->Flags & ImGuiWindowFlags_Popup)) {
        // (the page is the part above the keyboard now: its field brought into it)
        const float below = ImGui::WindowRectRelToAbs(page, page->NavRectRel[ImGuiNavLayer_Main]).Max.y + 70 * u - page->InnerRect.Max.y;
        if (below > 0) {
            ImGui::SetScrollY(page, page->Scroll.y + below);
        }
    }
    d = ImGui::GetForegroundDrawList(); // (over a list open on the page, too)
    const float wide = (104 + 12) * u * kKeyColumns + 212 * u, left = at.x + (whole.x - wide) / 2, high = 66 * u;
    const ImVec2 from = at + ImVec2(0, whole.y - kFieldHigh * u);
    d->AddRectFilled(from, at + whole, c.ground);
    d->AddRectFilled(from, at + whole, c.tile);
    const float y = from.y + 26 * u;
    d->AddRectFilled(ImVec2(left, y), ImVec2(left + wide, y + high), c.tile, high / 2);
    std::string typed(state->GetText(), static_cast<size_t>(state->TextLen));
    while (!typed.empty() && big_wide(Face::Medium, 32, typed, u) > wide - 80 * u) {
        typed.erase(0, 1);
        while (!typed.empty() && (static_cast<unsigned char>(typed[0]) & 0xC0) == 0x80) { // (a letter of more than a byte, whole)
            typed.erase(0, 1);
        }
    }
    const float end = left + 34 * u + big(Face::Medium, 32, ImVec2(left + 34 * u, y + 14 * u), c.ink, typed, u);
    d->AddRectFilled(ImVec2(end + 4 * u, y + 15 * u), ImVec2(end + 7 * u, y + high - 15 * u), c.hot);
    keys_drawn(ImVec2(left, y + high + 20 * u), u);
}

// One of App's own pages, at a TV's size: Dear ImGui has the keys and buttons there
void flow_app_page(App &app, ImVec2 at, ImVec2 whole, float u) {
    if (page_first) {
        ImGui::SetWindowFocus();
        focus_part = zone == Zone::Page && settings_on(); // (the ring on its first thing: Settings' part, in the list beside it)
        app.focus_page_ = zone == Zone::Page && !focus_part;
        page_first = false;
    }
    if (zone == Zone::Browser) {
        app.browser();
        if (!app.browse_open_ && !ImGui::IsPopupOpen("##browse")) {
            page_done();
        }
        flow_field(at, whole, u);
        return;
    }
    if (app.own_page(app.page_) == Page::Tools) { // (App's Tools tab: in Settings here)
        open_settings(kPictures);
    }
    const float side = 56 * u, high = 64 * u;
    const Hit back = big_button("##back", at + ImVec2(side, 36 * u), ImVec2(high, high), "", nullptr, false, false, true, u);
    icon(d, mare::kLeft, at + ImVec2(side + high / 2, 36 * u + high / 2), 34 * u, c.ink);
    big(Face::Bold, 40, at + ImVec2(side + high + 26 * u, 44 * u), c.ink, app.own_page(app.page_) == Page::Online ? Tr("Online") : Tr("Settings"), u);
    beside = settings_on(); // (its parts, in the list the window has beside it)
    const float list = beside ? px(258) : 0;
    const float wide = std::min(whole.x - side * 2 - list, px(skin.column + 2 * 44)), top = 124 * u;
    const ImVec2 list_at = at + ImVec2(std::round((whole.x - wide - list) / 2), top), page_at = list_at + ImVec2(list, 0), box(wide, whole.y - top - 80 * u);
    if (beside) {
        const Column column(list_at, ImVec2(px(250), box.y), true);
        sections_pane(list_at, ImVec2(px(250), box.y));
        d = ImGui::GetWindowDrawList();
    }
    const Column column(page_at, box, beside);
    d->AddRectFilled(page_at, page_at + box, c.pane, 28 * u);
    ImGui::SetCursorScreenPos(page_at + ImVec2(0, 6 * u));
    app.page(box.x, typing ? whole.y - top - (kFieldHigh + 6) * u : box.y - 12 * u, page_inside());
    d = ImGui::GetWindowDrawList();
    if (back.pressed || app.page_ == 0) {
        page_done();
        return;
    }
    ring_rail.clear(); // (the window's)
    ring_log(page_at.y, page_at.x);
    flow_field(at, whole, u);
}
void page_done() {
    typing = false;
    typed_in = 0;
    zone = zone_before;
    a->page_ = 0;
    a->focus_page_ = false;
    a->big_picture_.held = ~0u; // (what is held was the page's)
    a->big_picture_.repeat_at = static_cast<Uint64>(ImGui::GetTime() * 1000) + 400;
}
// (before anything is drawn: Back leaves the page, the shoulder buttons do nothing)
void page_keys(App &app) {
    const int page = app.page_;
    app.navigation();
    app.page_ = page;
    if (app.focus_sidebar_) {
        app.focus_sidebar_ = false;
        const bool back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGui::GetIO().ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight, false);
        // (not the Back that closes a list, the file browser or a path's box over the page)
        if (back && zone == Zone::Page && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            page_done();
        } else if (!back && settings_on()) { // (Left, with nothing more there: to the list beside the page)
            focus_part = true;
        }
    }
}

void big_picture(App &app) {
    wake(app);
    if (!flow_on) {
        flow_enter();
    }
    flow_again();
    if ((zone == Zone::Page || zone == Zone::Browser) && !typing) {
        page_keys(app);
    } else {
        app.big_picture_pads();
    }
    const ImGuiViewport *view = ImGui::GetMainViewport();
    const ImVec2 at = view->Pos, whole = view->Size;
    const float u = std::min(whole.y / 1080, whole.x / 1700);
    app.big_picture_.scale = std::max(.5f, std::round(u * 1.5f * 100) / 100); // (App's pages)
    const bool page = zone == Zone::Page || zone == Zone::Browser;
    ImGui::SetNextWindowPos(at);
    ImGui::SetNextWindowSize(whole);
    ImGui::Begin("##flow", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse | (page ? 0 : ImGuiWindowFlags_NoNav));
    d = ImGui::GetWindowDrawList();
    const ImGuiIO &io = ImGui::GetIO();
    const float dt = std::min(io.DeltaTime, .05f);
    const ImVec4 system = ImGui::ColorConvertU32ToFloat4(pick == SIZE_MAX ? c.hot : mare::system_colour(e(pick).family));
    flow_ground = ImLerp(flow_ground, system, still ? 1.0f : 1 - std::exp(-5 * dt));
    const ImU32 ground = ImGui::ColorConvertFloat4ToU32(flow_ground);
    d->AddRectFilled(at, at + whole, ui::mix(c.ground, ground, dark ? .13f : .10f));
    const float glow = whole.y * .55f;
    d->AddRectFilledMultiColor(at + ImVec2(0, whole.y - glow), at + whole, ui::fade(ground, 0), ui::fade(ground, 0), ui::fade(ground, .30f), ui::fade(ground, .30f));
    backdrop(at, whole);
    if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || io.MouseDown[0]) { // (the mouse, while it is used)
        flow_mouse = ImGui::GetTime();
    }
    const bool mouse = ImGui::GetTime() - flow_mouse < 2.5;
    if (page) {
        field_clicks(at, whole, u);
        flow_app_page(app, at, whole, u);
    } else if (zone == Zone::Cover) {
        flow_covers_page(at, whole, u, dt);
    } else {
        if (pick != SIZE_MAX && !app.slots_[version(pick)]->game.running()) {
            app.saved_look(); // (every few seconds, on a thread of its own)
        }
        const bool over = listing() || zone == Zone::Name; // (a list is over the rest, which is not pressed then)
        if (over) {
            ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
        }
        flow_top(at, whole, u, mouse);
        const float below = zone == Zone::Search ? kSearchHigh : 386;
        const float top = 128 * u;
        if (listed.empty()) {
            app.stop_live_picture();
            const char *none = search[0] || narrowed(shown[flow_place]) ? Tr("No matching games") : flow_place == Place::Favorites ? Tr("No favorites") : flow_place == Place::Recent ? Tr("Nothing played yet") : flow_place == Place::List && kept.all.empty() ? Tr("No groups yet") : Tr("No games");
            big(Face::Bold, 48, at + ImVec2((whole.x - big_wide(Face::Bold, 48, none, u)) / 2, top + (whole.y - top - below * u) * .45f), c.ink, none, u);
        } else {
            const size_t index = flow_index();
            flow_covers(at + ImVec2(0, top), ImVec2(whole.x, whole.y - top - below * u), u, dt, index);
            flow_live(at + ImVec2(0, top), ImVec2(whole.x, whole.y - top - below * u), u, index);
            const double since = ImGui::GetTime() - flow_letter_at;
            if (!flow_letter.empty() && since < .9) {
                const float alpha = static_cast<float>(std::min(1.0, (.9 - since) / .25)), size_now = 210 * u;
                const ImVec2 middle(at.x + whole.x / 2, top + at.y + (whole.y - top - below * u) / 2);
                d->AddRectFilled(middle - ImVec2(size_now, size_now) / 2, middle + ImVec2(size_now, size_now) / 2, IM_COL32(10, 12, 20, static_cast<int>(225 * alpha)), 36 * u);
                big(Face::Bold, 150, middle - ImVec2(big_wide(Face::Bold, 150, flow_letter, u) / 2, 88 * u), ui::fade(IM_COL32_WHITE, alpha), flow_letter, u);
                ui::request_frames(3);
            }
            if (zone != Zone::Search) {
                flow_foot(at, whole, u);
                const std::string many = TrFormat("{} of {}", {std::to_string(index + 1), std::to_string(listed.size())});
                big(Face::Medium, 24, at + ImVec2(whole.x - 56 * u - big_wide(Face::Medium, 24, many, u), whole.y - 55 * u), c.dim, many, u);
            }
        }
        if (over) {
            ImGui::PopItemFlag();
            zone == Zone::Name ? flow_name_drawn(at, whole, u) : flow_rows(at, whole, u);
        }
        if (zone == Zone::Search) {
            flow_search(at, whole, u);
        }
    }
    flow_hints(at, whole, u);
    if (app.big_picture_.on) {
        ImGui::SetMouseCursor(mouse || !app.interactive_ ? ImGui::GetMouseCursor() : ImGuiMouseCursor_None);
    }
    ImGui::End();
}
