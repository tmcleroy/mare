// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// MARE's launcher: panes over moving shapes (the design is the "candy" prototype's, after a community
// member's concept for cps2recomp's launcher). It draws the window for recomp-common's launcher (launcher::Front), which
// still does everything behind it: the games' files and their checks, starting games, settings, covers, online play. Its
// own pages (Online, Tools, a game's page, Settings, Controllers) are shown here in the main pane.
//
//   Games      the installed ones, what was played last over them; a search or the Status filter has every game
//   Groups     Favorites, Recently played and the player's own (lists.inc), each of which can be pinned to the left menu
//   the pane   the game chosen: its picture, version, controls, extras, ROM set; Play and Stop
//
// Kept in launcher.ini [mare]: look (dark, light, system), shapes (rising, falling, bouncing, still, off), open (games), size, view (list), pick, details,
// filters, seen (the games of the last visit: those not in it are new).
#include "app.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iomanip>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include <tuple>
#include <utility>

#include "backups.h"
#include "covers.h"
#include "front_draw.h"
#include "game_mode.h"
#include "kept_lists.h"
#ifdef LAUNCHER_UPDATE_REPO
#include "program_install.h"
#endif
#include "front_flow.h"
#include "i18n.h"
#include "jpeg_to_png.h"
#include "layout.h"
#include "../../frontend/pad_names.h"
#include "../../naomi/games/totd/src/words.h"
#include "ui.h"

using mare::Face;
using mare::fitted;
using mare::icon;
using mare::measure;
using mare::text;
using recomp::Tr;
using recomp::i18n::TrFormat;
using ui::px;

namespace {

struct Entry { // (made from the games' catalog entries by launcher/catalog.py)
    const char *id, *title, *family, *system, *board_key, *board, *genre_key, *genre, *makers, *series, *extras, *year, *orientation;
    int players, buttons;
    bool together, versus, native;
};
// What a game's picture, speed and sound were held against (docs/ACCURACY.md)
struct Held {
    bool itself;      // (this game; else only the chips it shares with others)
    const char *what; // (the word; "": nothing)
    bool partly;      // (a part of it against nothing)
};
struct Accuracy {
    const char *id;
    Held picture, speed, sound;
    const Held &of(int part) const { return part == 0 ? picture : part == 1 ? speed : sound; } // (kHeldParts)
};
const Accuracy kAccuracy[] = {
#include "game_accuracy.inc"
};
const char *const kHeldParts[] = {"Picture", "Speed", "Sound"};
struct HeldWord {
    const char *word, *name, *means;
};
const HeldWord kHeldWords[] = {
    {"board", "Real board", "A recording of a real arcade board, or times taken on one."},
    {"fpga", "FPGA core", "An FPGA core of the board or its chips, run and compared."},
    {"console", "Console, same chips", "A real console with the same chips, not the arcade board itself."},
    {"chip", "Chip's own program", "The program inside the chip, run as it is."},
    {"documents", "Documents", "The maker's manuals or published timing: worked from, not compared."},
    {"emulator", "Emulator", "An emulator, which is no proof by itself."},
    {"other", "Other", "Something else, named in the game's record."},
    {"", "Nothing yet", "Not compared with anything independent."},
};
const HeldWord &held_word(const Held &held) {
    for (const HeldWord &one : kHeldWords) {
        if (std::string(one.word) == held.what) {
            return one;
        }
    }
    return kHeldWords[IM_ARRAYSIZE(kHeldWords) - 1];
}
const Entry kEntries[] = {
#include "front_games.inc"
};

std::vector<std::string> split(const std::string &text, char at = '|') {
    std::vector<std::string> parts;
    std::istringstream in(text);
    for (std::string one; std::getline(in, one, at);) {
        if (!one.empty()) {
            parts.push_back(one);
        }
    }
    return parts;
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// (a name for sorting: "The Rumble Fish 2" under R)
std::string sort_name(const std::string &title) {
    std::string name = lower(title);
    return name.rfind("the ", 0) == 0 ? name.substr(4) : name;
}

ImTextureRef ref(SDL_Texture *texture) {
    return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture)));
}

void image_filling(ImDrawList *list, SDL_Texture *texture, float w, float h, ImVec2 at, ImVec2 size, ImU32 tint, float rounding, ImDrawFlags corners = 0) {
    const float box = size.x / size.y, own = w / std::max(1.0f, h);
    ImVec2 a(0, 0), b(1, 1);
    if (own > box) {
        a.x = (1 - box / own) / 2;
        b.x = 1 - a.x;
    } else {
        a.y = (1 - own / box) / 2;
        b.y = 1 - a.y;
    }
    list->AddImageRounded(ref(texture), at, at + size, a, b, tint, rounding, corners);
}

} // namespace

struct FrontView {
    enum class Place { Mine, Favorites, Replays, Recent, Collections, List }; // (Mine: Games; Collections: Groups; List: the group of the player's open)
    static bool games_place(Place one) { return one != Place::Replays && one != Place::Collections; }
    struct Facet {
        const char *key, *name;
    };
    static constexpr Facet kFacets[] = {{"have", "Status"}, {"cat", "Category"}, {"fam", "System"}, {"g", "Genre"}, {"d", "Developer"}, {"s", "Series"}, {"b", "Board"}, {"pl", "Players"}, {"x", "Extras"}, {"y", "Decade"}, {"o", "Screen"}};
    using Chosen = std::map<std::string, std::set<std::string>>;
    struct Shown { // (what each place's list is narrowed and ordered by)
        Chosen in, out;
        int sort = 0, group = 0;
        bool back = false;
    };
    struct Hit {
        bool pressed = false, hovered = false, nav = false;
    };

    App *a = nullptr;
    ImDrawList *d = nullptr;
    mare::Colours c{};
    ui::Palette palette{};
    inline static ui::Skin skin{nullptr, nullptr, nullptr, mare::kEm, 900}; // (App's own pages in these pages' type)
    mare::Motion motion = mare::Motion::Rise;
    bool logos = false;                // (the Background shapes setting)
    SDL_Texture *floating = nullptr;   // (the logo's picture, made when it is first wanted)
    bool ready = false, dark = true, still = false, no_shapes = false, list_look = false, pane = true, filters = true, first_visit = false;
    int size = 2;
    Place place = Place::Mine;
    bool none_here = false;  // (no game installed: Games has them all)
    bool find_asked = false; // (a folder was looked in from Games: what came of it stays there)
    std::map<Place, Shown> shown;
    std::set<std::string> open{"fam", "g"}, fresh;
    std::vector<const Entry *> entry; // (each slot's, or its game's)
    std::vector<size_t> listed;       // (the list as last drawn: the pane's place in it)
    size_t pick = SIZE_MAX;
    char search[96] = {};
    bool focus_search = false, focus_rail = false, details_top = false;
    bool focus_filters = false, focus_clear = false;
    bool focus_part = false;                        // (the ring to go to the part of Settings shown)
    int section_frame = 0;
    std::string section_asked;                      // (the heading last pressed in the list beside a page)
    bool shut = false;   // (the details closed with their cross: not kept)
    double open_at = 0;  // (when they come back, a card pressed)
    bool narrow = false, drawer = false, narrow_filters = false, filters_drawer = false; // (no room for the pane beside the games: it is shown in their place, when asked for)
    std::string blur_path;
    std::filesystem::file_time_type blur_time{};
    bool picture_open = false; // (the choice of a cover, cover_chooser.inc, is to open)
    std::string said; // (a line at the foot of the window for a while: what something just done came to)
    double said_at = 0;
    SDL_Texture *blur = nullptr;
    std::map<ImGuiID, float> slide;
    std::map<std::string, long long> played; // (seconds since 1970; none: never)
    double played_at = -10;

    // ---- the games

    const Entry &e(size_t which) const { return *entry[which]; }
    std::string pref(const char *key) const { return a->prefs_.get("mare", key); }
    void keep(const char *key, const std::string &value) {
        a->prefs_.set("mare", key, value);
        a->prefs_.save();
    }
    static const char *list_key(Place where) {
        return where == Place::Mine ? "my_games" : where == Place::Favorites ? "favorites" : where == Place::Recent ? "recent" : "collections";
    }
    void save_list() {
        const Shown &by = shown[place];
        if (place == Place::List) { // (a collection keeps its order at once; a view is saved when asked)
            if (List *one = kept.find(list_id); one && !one->view) {
                take_shown(*one, by);
                save_kept(*one);
            }
            return;
        }
        std::ostringstream out;
        out << by.sort << ' ' << by.group << ' ' << by.back;
        for (bool exclude : {false, true}) {
            for (const auto &[key, items] : exclude ? by.out : by.in) {
                for (const std::string &value : items) {
                    out << ' ' << exclude << ' ' << key << ' ' << std::quoted(value);
                }
            }
        }
        keep(list_key(place), out.str());
    }
    void restore_list(Place where) {
        std::istringstream in(pref(list_key(where)));
        Shown by;
        if (!(in >> by.sort >> by.group >> by.back) || by.sort < 0 || by.sort >= 8 || by.sort == kOwnOrder || by.group < 0 || by.group >= 6) {
            return;
        }
        bool exclude;
        std::string key, value;
        while (in >> exclude >> key >> std::quoted(value)) {
            if (std::any_of(std::begin(kFacets), std::end(kFacets), [&](const Facet &facet) { return key == facet.key; })) {
                (exclude ? by.out : by.in)[key].insert(value);
            }
        }
        shown[where] = std::move(by);
    }
    bool checking(size_t which) const { return a->slots_[which]->checking; }
    bool usable(size_t which) const {
        const App::Slot &one = *a->slots_[which];
        std::lock_guard<std::mutex> lock(a->mutex_);
        return !one.file_path.empty() && !one.checking && one.file.usable();
    }
    bool installed(size_t which) const { return a->slots_[which]->has_program(); }
    bool own_card(size_t which) const { return a->mod_base(which) == std::string::npos; } // (not a version of another)
    bool top(size_t which) const { return installed(which) && own_card(which); }
    std::vector<size_t> family(size_t base) const {
        std::vector<size_t> all{base};
        for (size_t one : a->mods_in_library(base)) {
            all.push_back(one);
        }
        return all;
    }
    size_t version(size_t base) const { return installed(base) ? a->tile_choice(base) : base; }
    bool owned(size_t base) const {
        const auto all = family(base);
        return std::any_of(all.begin(), all.end(), [&](size_t one) { return usable(one) || (checking(one) && !a->slots_[one]->file_path.empty()); });
    }
    const char *rom_problem(size_t base) const {
        return a->slots_[version(base)]->file_path.empty() ? Tr("No ROM set") : Tr("Check ROM");
    }
    long long last_played(size_t base) const {
        long long most = 0;
        for (size_t one : family(base)) {
            const auto it = played.find(a->slots_[one]->id);
            most = std::max(most, it == played.end() ? 0 : it->second);
        }
        return most;
    }
    std::vector<size_t> recent_games() const {
        std::vector<size_t> games;
        for (size_t which = 0; which < a->slots_.size(); which++) {
            if (top(which) && last_played(which)) {
                games.push_back(which);
            }
        }
        std::stable_sort(games.begin(), games.end(), [&](size_t x, size_t y) { return last_played(x) > last_played(y); });
        return games;
    }
    static std::string ago(long long when) {
        const long long now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const long long days = (now - when) / 86400;
        return days < 1 ? std::string(Tr("played today")) : days == 1 ? std::string(Tr("played yesterday")) : TrFormat("played {} days ago", {std::to_string(days)});
    }
    void look_played() {
        if (ImGui::GetTime() < played_at + 3) {
            return;
        }
        played_at = ImGui::GetTime();
        const auto file_now = std::filesystem::file_time_type::clock::now();
        const long long now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        for (const auto &one : a->slots_) {
            std::error_code error;
            const auto when = std::filesystem::last_write_time(one->folder / "logs" / "game.log", error);
            if (!error) {
                played[one->id] = now - std::chrono::duration_cast<std::chrono::seconds>(file_now - when).count();
            }
        }
    }
    // Whether there is homebrew among the games, installed or not: the Category filter is there only then
    bool any_homebrew() const {
        return std::any_of(a->slots_.begin(), a->slots_.end(), [](const auto &one) { return one->homebrew; });
    }
    std::vector<std::string> values(const Entry &one, const std::string &key) const {
        if (key == "fam") {
            return {one.system};
        }
        if (key == "g") {
            return {one.genre};
        }
        if (key == "x") {
            return split(one.extras);
        }
        if (key == "s") {
            return split(one.series);
        }
        if (key == "d") {
            return split(one.makers);
        }
        if (key == "y") {
            return {std::string(one.year).substr(0, 3) + "0s"};
        }
        if (key == "b") {
            return {one.board};
        }
        if (key == "have") {
            const auto slot = std::find_if(a->slots_.begin(), a->slots_.end(), [&](const auto &game) { return game->id == one.id; });
            return {slot != a->slots_.end() && (*slot)->has_program() ? "Installed" : "Not installed"};
        }
        if (key == "cat") {
            const auto slot = std::find_if(a->slots_.begin(), a->slots_.end(), [&](const auto &game) { return game->id == one.id; });
            return {slot != a->slots_.end() && (*slot)->homebrew ? "Homebrew" : "Official releases"};
        }
        if (key == "o") {
            return {std::string(one.orientation) == "vertical" ? "Vertical" : "Horizontal"};
        }
        std::vector<std::string> players{one.players == 1 ? "1 player" : std::to_string(one.players) + " players"};
        if (one.together) {
            players.push_back("Co-op");
        }
        if (one.versus) {
            players.push_back("Versus");
        }
        return players;
    }
    // Games has only the installed ones until something is searched for or its Status filter says otherwise
    bool only_installed(const Shown &by) const {
        const auto chosen = [](const Chosen &side) {
            const auto it = side.find("have");
            return it != side.end() && !it->second.empty();
        };
        return place == Place::Mine && !search[0] && !none_here && !chosen(by.in) && !chosen(by.out);
    }
    bool passes(size_t base, const Shown &by, const std::string &skip = "") const {
        const Entry &one = e(base);
        if (skip != "have" && only_installed(by) && !installed(base)) {
            return false;
        }
        const auto any = [&](const std::set<std::string> &wanted, const std::vector<std::string> &has) {
            return std::any_of(has.begin(), has.end(), [&](const std::string &v) { return wanted.count(v); });
        };
        for (const auto &[key, wanted] : by.in) {
            if (key == "fav") { // (Big Picture's: only the favourites)
                if (key != skip && !wanted.empty() && !a->favorite(base)) {
                    return false;
                }
                continue;
            }
            if (key != skip && !wanted.empty() && !any(wanted, values(one, key))) {
                return false;
            }
        }
        for (const auto &[key, unwanted] : by.out) {
            if (!unwanted.empty() && key != skip && any(unwanted, values(one, key))) {
                return false;
            }
        }
        return true;
    }
    // How well a game answers the search: 0 not at all
    int rank(size_t base) const {
        const std::string asked = lower(search);
        if (asked.empty()) {
            return 1;
        }
        const Entry &one = e(base);
        const std::string title = lower(one.title);
        if (one.id == asked || title.rfind(asked, 0) == 0) {
            return 3;
        }
        std::string hay = title + " " + lower(std::string(one.makers) + " " + one.genre + " " + one.series + " " + one.board + " " + one.system + " " + one.id + " " + one.year);
        for (size_t v : family(base)) {
            hay += " " + lower(a->slots_[v]->name) + " " + a->slots_[v]->id;
        }
        for (const std::string &word : split(asked, ' ')) {
            if (hay.find(word) == std::string::npos) {
                return 0;
            }
        }
        return title.find(asked) != std::string::npos ? 2 : 1;
    }
    std::vector<size_t> pool() const {
        std::vector<size_t> games;
        if (place == Place::List) {
            games = list_pool();
            games.erase(std::remove_if(games.begin(), games.end(), [&](size_t which) { return !rank(which); }), games.end());
            return games;
        }
        for (size_t which = 0; which < a->slots_.size(); which++) {
            const bool here = place == Place::Mine || (place == Place::Favorites ? a->favorite(which) : installed(which) && last_played(which));
            if (own_card(which) && here && rank(which)) {
                games.push_back(which);
            }
        }
        return games;
    }
    void by_name(std::vector<size_t> &games) const {
        std::sort(games.begin(), games.end(), [&](size_t x, size_t y) { return sort_name(e(x).title) < sort_name(e(y).title); });
    }
    void choose(size_t base) {
        if (base != pick) {
            pick = base;
            details_top = true;
            keep("pick", a->slots_[base]->id);
        }
    }
    bool details_shown() const { return pane && !shut; }
    // The details' own cross: away until a card is pressed, and back at the next start (the button over the games is the lasting switch)
    void close_details() {
        if (narrow) {
            show_details(false);
        } else {
            shut = true;
            open_at = 0;
        }
    }
    // A card pressed: the details are back. With the mouse once it can't be the first half of a double click, or the
    // cards would move under the second.
    void open_details(bool mouse) {
        if (!shut) {
            return;
        }
        if (!mouse) {
            shut = false;
        } else if (ImGui::GetIO().MouseClickedLastCount[ImGuiMouseButton_Left] == 1) {
            open_at = ImGui::GetTime() + ImGui::GetIO().MouseDoubleClickTime;
        }
    }
    void show_details(bool on) {
        if (narrow) {
            drawer = on;
            if (ui::focus_shown()) { // (the ring into it, and back to the game when it closes)
                focus_panel = on;
                ring_start = on ? 0 : 1;
                enter_frames = on ? 0 : 3;
                ui::request_frames(4);
            }
        } else {
            pane = on;
            shut = false;
            keep("details", on ? "1" : "0");
        }
    }
    void start(size_t base) {
        choose(base);
        open_at = 0;
        const size_t which = version(base);
        if (!a->slots_[which]->has_program()) {
            start_catalog_download(which);
            return;
        }
        if (usable(which)) {
            a->play(which);
        } else if (!checking(which)) {
            choose_rom(which);
        }
    }
    void choose_rom(size_t which) {
        if (ui::gamepad_in_use()) {
            a->open_browser(which, false);
        } else {
            a->choose_game_file(which);
        }
    }
    void go(Place to) {
        if (const List *one = place == Place::List ? open_list() : nullptr; one && one->view && one->search == search) {
            search[0] = 0; // (the view's own)
        }
        place = to;
        drawer = false;
        a->page_ = 0;
        a->focus_page_ = false;
    }
    void show_page(Page kind) {
        for (int i = 0; i < a->fixed_pages(); i++) {
            if (a->own_page(i) == kind) {
                a->page_ = i;
            }
        }
    }
    void only(const char *key, const std::string &value) { // (Games, narrowed to one thing)
        go(Place::Mine);
        search[0] = 0;
        shown[Place::Mine].in = {{key, {value}}};
        shown[Place::Mine].out.clear();
        save_list();
    }

    // A game's tag (its genre, a maker, an extra...) pressed: the list narrowed to it, or no longer
    bool tag_on(const char *key, const std::string &value) const {
        const auto by = shown.find(place);
        const auto in = by == shown.end() || !games_place(place) ? Chosen::const_iterator() : by->second.in.find(key);
        return by != shown.end() && games_place(place) && in != by->second.in.end() && in->second.count(value);
    }
    void press_tag(const char *key, const std::string &value) {
        if (!games_place(place)) {
            only(key, value);
            return;
        }
        std::set<std::string> &in = shown[place].in[key];
        in.count(value) ? (void)in.erase(value) : (void)in.insert(value);
        shown[place].out[key].erase(value);
        save_list();
    }

    // ---- pieces

    // Whether the ring may go to something here: not from outside the list it is scrolled out of. (From a shelf of Home to the
    // next one, further down: yes, but only to what that shelf shows)
    static bool in_reach(const ImRect &box) {
        const ImGuiWindow *here = ImGui::GetCurrentWindow(), *ring = ImGui::GetCurrentContext()->NavWindow;
        if (!ring || ring == here || here->ClipRect.Overlaps(box)) {
            return true;
        }
        const auto list = [](const ImGuiWindow *w) {
            while (w->ParentWindow && w->ParentWindow != w->RootWindow) {
                w = w->ParentWindow;
            }
            return w;
        };
        return ring != ring->RootWindow && list(ring) == list(here) && box.Max.x > here->InnerRect.Min.x && box.Min.x < here->InnerRect.Max.x;
    }
    Hit hit(const char *id, ImVec2 at, ImVec2 box, float rounding = 10, bool nav = true, bool under = false) {
        ImGui::SetCursorScreenPos(at);
        if (under) {
            ImGui::SetNextItemAllowOverlap();
        }
        nav = nav && in_reach(ImRect(at, at + box));
        main_items += nav;
        Hit h;
        h.pressed = ImGui::InvisibleButton(id, ImVec2(std::max(1.0f, box.x), std::max(1.0f, box.y)), nav ? ImGuiButtonFlags_EnableNav : 0);
        h.hovered = ImGui::IsItemHovered();
        if (h.hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (nav && ImGui::IsItemFocused() && ui::focus_shown()) {
            h.nav = true;
            const ImVec2 out(px(3), px(3));
            ImGui::GetWindowDrawList()->AddRect(at - out, at + box + out, c.hot, px(rounding + 3), px(2.5f));
        }
        return h;
    }
    // (as it is let go: Dear ImGui closes every popup in the frame it goes down)
    static bool right_click(bool hovered) {
        return hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right);
    }
    // (`beside`: where it goes, its left edge and middle; else by the pointer)
    void hint(const Hit &h, const char *words, const ImVec2 *beside = nullptr) {
        if (h.hovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
            if (beside) {
                ImGui::SetNextWindowPos(*beside, ImGuiCond_Always, ImVec2(0, .5f));
            }
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(10), px(7)));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(9));
            if (ImGui::BeginTooltip()) {
                ImGui::PushFont(mare::face(Face::Medium), 13 * mare::kEm);
                ImGui::TextUnformatted(words);
                ImGui::PopFont();
                ImGui::EndTooltip();
            }
            ImGui::PopStyleVar(2);
        }
    }
    Hit icon_button(const char *id, const mare::Icon &what, ImVec2 at, const char *words, bool on = false, float side = 42) {
        const Hit h = hit(id, at, ImVec2(px(side), px(side)), 13);
        d->AddRectFilled(at, at + ImVec2(px(side), px(side)), on || h.hovered ? c.btn : c.tile, px(13));
        icon(d, what, at + ImVec2(px(side), px(side)) / 2, px(side * .5f), on ? c.hot : c.ink);
        hint(h, words);
        return h;
    }
    // What closes MARE: red, the same in the window and in Big Picture
    void close_mark(const Hit &h, ImVec2 at, float side, float rounding) {
        const ImU32 red = IM_COL32(214, 40, 40, 255);
        d->AddRectFilled(at, at + ImVec2(side, side), h.hovered ? ui::mix(red, IM_COL32_WHITE, .2f) : red, rounding);
        icon(d, mare::kCross, at + ImVec2(side, side) / 2, side * .5f, IM_COL32_WHITE);
        hint(h, Tr("Close MARE"));
    }
    // A button with words; `primary`: the light one. Its width: button_width
    static float button_width(const char *words, bool with_icon = false) { return measure(Face::Bold, 14, words).x + px(with_icon ? 58 : 36); }
    Hit button(const char *id, const char *words, ImVec2 at, bool primary = false, float height = 40, const mare::Icon *what = nullptr, float wide = 0, bool enabled = true) {
        const ImVec2 box(wide > 0 ? wide : button_width(words, what), px(height));
        Hit h = hit(id, at, box, height / 2);
        const ImU32 ground = primary ? (c.dark ? c.ink : c.hot) : h.hovered ? c.btn : c.tile;
        const ImU32 ink = primary ? (c.dark ? c.onhot : c.onhot) : c.ink;
        d->AddRectFilled(at, at + box, ui::fade(primary && h.hovered ? ui::mix(ground, c.hot, .2f) : ground, enabled ? 1 : .5f), box.y / 2);
        const float w = measure(Face::Bold, 14, words).x;
        float x = at.x + (box.x - w - (what ? px(22) : 0)) / 2;
        if (what) {
            icon(d, *what, ImVec2(x + px(7), at.y + box.y / 2), px(20), ink);
            x += px(22);
        }
        text(d, Face::Bold, 14, ImVec2(x, at.y + (box.y - px(14) * 1.180f) / 2), ui::fade(ink, enabled ? 1 : .6f), words);
        if (!enabled) {
            h.pressed = false;
        }
        return h;
    }
    bool link(const char *id, const char *words, ImVec2 at) {
        const Hit h = hit(id, at - ImVec2(px(4), px(4)), measure(Face::Bold, 14, words) + ImVec2(px(8), px(8)), 6);
        text(d, Face::Bold, 14, at, h.hovered ? c.ink : c.hot, words);
        return h.pressed;
    }
    // A tag that is plain words
    void tag_words(const char *id, const std::string &words, const char *key, const std::string &value, ImVec2 at, Face face, float size_now, ImU32 ink) {
        const bool on = tag_on(key, value);
        const ImVec2 out(px(6), px(3));
        const Hit h = hit(id, at - out, measure(face, size_now, words) + out * 2, 7);
        if (on || h.hovered) {
            d->AddRectFilled(at - out, at + measure(face, size_now, words) + out, on ? c.hot : c.btn, px(7));
        }
        text(d, face, size_now, at, on ? c.onhot : h.hovered ? c.ink : ink, words);
        hint(h, on ? Tr("Remove filter") : Tr("Filter"));
        if (h.pressed) {
            press_tag(key, value);
        }
    }
    // The panel's Play, and Host online beside it: large, with an icon where there is room for it
    enum class Look { Blue, Grey, Quiet };
    Hit large_button(const char *id, const char *words, const mare::Icon *what, ImVec2 at, float wide, Look look, bool enabled) {
        const ImVec2 box(wide, px(58));
        Hit h = hit(id, at, box, 16);
        const bool host = look == Look::Quiet;
        float size = host ? 14.0f : 20.0f;
        while (size > 13 && measure(Face::Bold, size, words).x > wide - px(20)) { // (a longer word in a narrow panel: smaller, not cut off)
            size -= 1;
        }
        const float pic = px(host ? 20 : 24), gap = px(host ? 8 : 9);
        const ImU32 ground = look == Look::Blue ? mare::rgb(0x1a74d4) : host ? c.tile : c.btn, ink = look == Look::Blue ? IM_COL32_WHITE : c.ink;
        const ImU32 over = look == Look::Blue ? mare::rgb(0x2f86e4) : host ? c.btn : ui::mix(c.btn, c.ink, .12f);
        d->AddRectFilled(at, at + box, ui::fade(h.hovered && enabled ? over : ground, enabled ? 1 : .5f), px(16));
        const std::string shown_words = fitted(Face::Bold, size, words, wide - px(20));
        const float w = measure(Face::Bold, size, shown_words).x;
        const bool with = what && w + pic + gap <= wide - px(20);
        float x = at.x + (wide - w - (with ? pic + gap : 0)) / 2;
        const ImU32 faded = ui::fade(ink, enabled ? 1 : .45f);
        if (with) {
            icon(d, *what, ImVec2(x + pic / 2, at.y + box.y / 2), pic, faded);
            x += pic + gap;
        }
        text(d, Face::Bold, size, ImVec2(x, at.y + (box.y - px(size) * 1.180f) / 2), faded, shown_words);
        h.pressed = h.pressed && enabled;
        return h;
    }
    // A way to another page: its words with an arrow, `x` moved past it
    bool page_link(const char *id, const std::string &words, float &x, float y, bool enabled) {
        const float w = measure(Face::Bold, 14, words).x, whole = w + px(3 + 16);
        const Hit h = hit(id, ImVec2(x - px(6), y + px(2)), ImVec2(whole + px(12), px(32)), 9, enabled);
        const ImU32 ink = ui::fade(h.hovered && enabled ? c.ink : c.hot, enabled ? 1 : .4f);
        text(d, Face::Bold, 14, ImVec2(x, y + px(10)), ink, words);
        icon(d, mare::kRight, ImVec2(x + w + px(11), y + px(18)), px(16), ink, 2.4f);
        x += whole + px(28);
        return h.pressed && enabled;
    }
    // A choice from a list: a button that opens it (`label`: what it is of, at its left; the choice is then at its right)
    bool menu(const char *id, const std::vector<std::string> &names, int &chosen, ImVec2 at, float wide, const char *label = nullptr) {
        const float height = px(40);
        const Hit h = hit(id, at, ImVec2(wide, height), 20);
        d->AddRectFilled(at, at + ImVec2(wide, height), label && h.hovered ? ui::mix(c.btn, c.ink, .12f) : label || h.hovered ? c.btn : c.tile, height / 2);
        if (label) {
            const float after = text(d, Face::Medium, 14, at + ImVec2(px(16), px(12)), c.soft, label) + px(28);
            const std::string now = fitted(Face::Bold, 14, names[static_cast<size_t>(chosen)], wide - after - px(38));
            text(d, Face::Bold, 14, at + ImVec2(wide - px(38) - measure(Face::Bold, 14, now).x, px(12)), c.ink, now);
        } else {
            text(d, Face::Bold, 14, at + ImVec2(px(16), px(12)), c.ink, fitted(Face::Bold, 14, names[static_cast<size_t>(chosen)], wide - px(50)));
        }
        icon(d, mare::kChevron, at + ImVec2(wide - px(20), height / 2), px(18), c.dim);
        const std::string popup = std::string(id) + "-list";
        if (h.pressed) {
            ImGui::OpenPopup(popup.c_str());
        }
        bool changed = false;
        float widest = label ? px(174) : wide - px(16);
        for (const std::string &name : names) {
            widest = std::max(widest, measure(Face::Medium, 14, name).x + px(48));
        }
        // (under the button, a labelled one's at its right end; over it where the window ends first)
        ImVec2 from(label ? at.x + wide - widest - px(16) : at.x, at.y + height + px(6));
        if (const float tall = px(34) * static_cast<float>(names.size()) + px(16), end = ImGui::GetMainViewport()->Pos.y + ImGui::GetMainViewport()->Size.y; label && from.y + tall > end - px(8)) {
            from.y = std::max(px(8), at.y - px(6) - tall);
        }
        ImGui::SetNextWindowPos(from);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(8), px(8)));
        if (ImGui::BeginPopup(popup.c_str())) {
            ImDrawList *outer = d;
            d = ImGui::GetWindowDrawList();
            for (size_t n = 0; n < names.size(); n++) {
                ImGui::PushID(static_cast<int>(n));
                const ImVec2 row = ImGui::GetCursorScreenPos();
                const Hit one = hit("##one", row, ImVec2(widest, px(34)), 9);
                if (one.hovered) {
                    d->AddRectFilled(row, row + ImVec2(widest, px(34)), c.tile, px(9));
                }
                text(d, Face::Medium, 14, row + ImVec2(px(12), px(9)), c.ink, names[n]);
                if (static_cast<int>(n) == chosen) {
                    icon(d, mare::kTick, row + ImVec2(widest - px(16), px(17)), px(16), c.hot, 2.4f);
                }
                if (one.pressed) {
                    changed = chosen != static_cast<int>(n);
                    chosen = static_cast<int>(n);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::PopID();
            }
            d = outer;
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
        return changed;
    }
    // A pane's inside: a child window that scrolls, with the arrows and a gamepad free to go in and out of it
    // (its scroll bar, once shown, stays until what is in it changes: a page that is only too long without the bar's width
    // taken off it went in and out of having one, every other frame)
    struct Bar {
        ImVec2 box;
        size_t pick = SIZE_MAX, many = 0;
        Place place = Place::Mine;
        bool on = false;
    };
    std::map<std::string, Bar> bars;
    void inside(const char *id, ImVec2 at, ImVec2 box, ImVec2 padding, ImGuiWindowFlags flags = 0) {
        Bar &bar = bars[id];
        if (bar.box.x != box.x || bar.box.y != box.y || bar.pick != pick || bar.many != listed.size() || bar.place != place) {
            bar = {box, pick, listed.size(), place, false};
        }
        flags |= bar.on ? ImGuiWindowFlags_AlwaysVerticalScrollbar : 0;
        ImGui::SetCursorScreenPos(at);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
        ImGui::BeginChild(id, box, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground | flags);
        ImGui::PopStyleVar();
        d = ImGui::GetWindowDrawList();
        bar.on = bar.on || ImGui::GetCurrentWindow()->ScrollbarY;
    }
    void outside() {
        ImGui::EndChild();
        d = ImGui::GetWindowDrawList();
    }
    void room_to(float bottom) { // (the page as long as what was drawn at places of its own)
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, bottom));
        ImGui::Dummy(ImVec2(1, 1));
    }

    // A game's picture, or its made-up poster
    void art(size_t base, ImVec2 at, ImVec2 box, float rounding, ImDrawFlags corners = ImDrawFlags_RoundCornersAll, float alpha = 1) {
        const size_t which = version(base);
        int w = 0, h = 0;
        SDL_Texture *texture = a->tile_picture(which, w, h);
        if (texture && w > 0 && h > 0) {
            const App::Picture &picture = a->pictures_[a->slots_[which]->id];
            const ImU32 tint = IM_COL32(255, 255, 255, static_cast<int>(255 * alpha));
            if ((picture.whole || picture.wide) && picture.behind) {
                image_filling(d, picture.behind, static_cast<float>(w), static_cast<float>(h), at, box, IM_COL32(150, 150, 150, static_cast<int>(255 * alpha)), rounding, corners);
                const float scale = std::min(box.x / static_cast<float>(w), box.y / static_cast<float>(h));
                const ImVec2 size_now(static_cast<float>(w) * scale, static_cast<float>(h) * scale), from = at + (box - size_now) / 2;
                d->AddImage(ref(texture), from, from + size_now, ImVec2(0, 0), ImVec2(1, 1), tint);
            } else {
                image_filling(d, texture, static_cast<float>(w), static_cast<float>(h), at, box, tint, rounding, corners);
            }
            return;
        }
        mare::poster(d, at, box, e(base).id, e(base).title, e(base).board, mare::system_colour(e(base).family), alpha, rounding, corners);
    }
    void tag(ImVec2 at, const char *words, ImU32 ground, ImU32 ink) {
        const ImVec2 box = measure(Face::Bold, 12, words) + ImVec2(px(16), px(7));
        d->AddRectFilled(at, at + box, ground, px(8));
        text(d, Face::Bold, 12, at + ImVec2(px(8), px(3.5f)), ink, words);
    }
    static float tile_height(float wide) { return std::round(wide * 4 / 3) + px(54); }
    void tile(size_t base, ImVec2 at, float wide) {
        const float picture = std::round(wide * 4 / 3), high = tile_height(wide);
        ImGui::PushID(static_cast<int>(base));
        Hit h = hit("##tile", at, ImVec2(wide, high), 13, true, true);
        if (menu_pressed(h)) {
            h.pressed = false; // (Dear ImGui takes Y for a press too)
            choose(base);
            ask_game_menu({base}, at + ImVec2(wide * .5f, wide * .5f));
        }
        if (ring_start && !ring_strip && base == ring_game()) {
            start_here();
        }
        if (h.pressed) {
            // (a gamepad's second press, or the mouse's double click, plays it)
            if (pick == base && (h.nav || ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))) {
                start(base);
            } else {
                open_details(!h.nav);
            }
            choose(base);
        } else if (h.hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            start(base);
        }
        const bool installed = a->slots_[base]->has_program();
        const bool have = installed && owned(base), running = installed && a->slots_[version(base)]->game.running(), on = pick == base;
        // (the whole tile's, its buttons too)
        if (right_click(ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(at, at + ImVec2(wide, high)))) {
            choose(base);
            ask_game_menu({base}, ImGui::GetIO().MousePos);
        }
        if (ImGui::IsRectVisible(at, at + ImVec2(wide, high))) {
            const float lift = ui::animate(ImGui::GetID("##lift"), h.hovered ? 1.0f : 0.0f);
            const ImVec2 p = at - ImVec2(0, std::round(px(3) * lift));
            if (installed) {
                d->AddRectFilled(p + ImVec2(0, px(3)), p + ImVec2(wide, high + px(4)), IM_COL32(0, 0, 0, c.dark ? 60 : 24), px(14));
            }
            // (not installed: an outline and a faint picture; without its ROM set: a dimmed one)
            d->AddRectFilled(p, p + ImVec2(wide, high), installed ? c.card : ui::fade(c.card, .35f), px(13));
            art(base, p, ImVec2(wide, picture), px(13), ImDrawFlags_RoundCornersTop);
            if (!have) { // (over it, as some pictures take no transparency)
                d->AddRectFilled(p, p + ImVec2(wide, picture), ui::fade(c.ground, installed ? .45f : .74f), px(13), ImDrawFlags_RoundCornersTop);
            }
            if (!installed) {
                d->AddRect(p, p + ImVec2(wide, high), c.dim, px(13), px(1.5f));
            }
            if (on) {
                const ImVec2 out(px(2), px(2));
                d->AddRect(p - out, p + ImVec2(wide, high) + out, c.hot, px(15), px(4));
            }
            const Entry &one = e(base);
            text(d, Face::Medium, 14, p + ImVec2(px(11), picture + px(9)), have ? c.ink : c.soft, fitted(Face::Medium, 14, one.title, wide - px(22)));
            d->AddCircleFilled(p + ImVec2(px(15.5f), picture + px(38)), px(4.5f), mare::system_colour(one.family));
            const float year = measure(Face::Regular, 13, one.year).x;
            text(d, Face::Regular, 13, p + ImVec2(px(26), picture + px(30)), c.dim, fitted(Face::Regular, 13, one.board, wide - year - px(46)));
            text(d, Face::Regular, 13, p + ImVec2(wide - year - px(11), picture + px(30)), c.dim, one.year);
            const ImVec2 corner = p + ImVec2(px(8), px(8));
            if (running) {
                tag(corner, Tr("Playing"), mare::rgb(0x8ff0b8), mare::rgb(0x06331a));
            } else if (!installed) {
                tag(corner, Tr("Not installed"), mare::rgb(0x14171e, .88f), IM_COL32_WHITE);
            } else if (!have) {
                tag(corner, rom_problem(base), mare::rgb(0x14171e, .88f), IM_COL32_WHITE);
            } else if (!one.native && wide > px(120)) {
                tag(corner, Tr("Not native yet"), mare::rgb(0x14171e, .88f), mare::rgb(0xffc46b));
            } else if (fresh.count(one.id)) {
                tag(corner, Tr("New"), mare::accent(), mare::accent_ink());
            }
            // The star, and Play, on the picture while the mouse is over it (the star always, on a favourite)
            const bool faved = a->favorite(base);
            const bool over = ImGui::IsMouseHoveringRect(at, at + ImVec2(wide, high));
            if (over || faved) {
                const ImVec2 where = p + ImVec2(wide - px(41), px(7));
                const Hit s = hit("##star", where, ImVec2(px(34), px(34)), 17, false);
                d->AddCircleFilled(where + ImVec2(px(17), px(17)), px(17), mare::rgb(0x14171e, .85f));
                ui::star(d, where + ImVec2(px(17), px(17)), px(9), faved ? mare::rgb(0xffc95c) : IM_COL32_WHITE, faved);
                if (s.pressed) {
                    a->set_favorite(base, !faved);
                }
                hint(s, faved ? Tr("Remove from favorites") : Tr("Add to favorites"));
            }
            if (over) {
                const ImVec2 where = p + ImVec2(wide - px(41), px(46));
                const Hit m = hit("##picture", where, ImVec2(px(34), px(34)), 17, false);
                d->AddCircleFilled(where + ImVec2(px(17), px(17)), px(17), mare::rgb(0x14171e, m.hovered ? 1 : .85f));
                icon(d, mare::kDots, where + ImVec2(px(17), px(17)), px(20), IM_COL32_WHITE, 2.4f);
                if (m.pressed) {
                    choose(base);
                    ask_game_menu({base}, where + ImVec2(0, px(38)));
                }
                hint(m, Tr("More"));
            }
            // What it lacks, said in words: the program (always there to press), or the ROM set (with the mouse over it)
            if (const bool loading = catalog_downloading(one.id); !installed || (over && !have && !checking(version(base)))) {
                const char *words = installed ? Tr("Find ROM") : loading ? Tr("Installing…") : Tr("Install program");
                const mare::Icon &sign = installed ? mare::kFolder : mare::kDown;
                const float whole = measure(Face::Bold, 13, words).x + px(42);
                const bool worded = whole <= wide - px(12); // (small cards: only the sign)
                const ImVec2 pill(worded ? whole : px(38), px(36)), where = p + ImVec2((wide - pill.x) / 2, picture - pill.y - px(10));
                const bool off = !installed && catalog_any_downloading();
                const Hit g = hit("##get", where, pill, 18, false);
                d->AddRectFilled(where, where + pill, IM_COL32(255, 255, 255, off && !loading ? 130 : g.hovered ? 255 : 232), px(18));
                icon(d, sign, where + ImVec2(worded ? px(20) : pill.x / 2, px(18)), px(19), mare::rgb(0x10141f));
                if (worded) {
                    text(d, Face::Bold, 13, where + ImVec2(px(33), px(10.5f)), mare::rgb(0x10141f), words);
                }
                if (g.hovered) { // (its size is asked for then, not for every card)
                    hint(g, installed ? Tr("Find ROM") : program_note(*a->slots_[base]).c_str());
                }
                if (g.pressed && !off) {
                    start(base);
                }
            }
            if (over && have && !running) {
                const ImVec2 middle = p + ImVec2(wide / 2, picture / 2);
                const Hit g = hit("##go", middle - ImVec2(px(27), px(27)), ImVec2(px(54), px(54)), 27, false);
                d->AddCircleFilled(middle, px(g.hovered ? 29 : 27), IM_COL32(255, 255, 255, 240));
                icon(d, mare::kPlay, middle + ImVec2(px(1), 0), px(28), mare::rgb(0x10141f));
                if (g.pressed) {
                    start(base);
                }
            }
        }
        ImGui::PopID();
    }
    // A heading and a row of games that slides sideways; the place under it returned
    float shelf(const char *title, const std::vector<size_t> &games, ImVec2 at, float wide, float card) {
        if (games.empty()) {
            return at.y;
        }
        ImGui::PushID(title);
        at.y += px(24);
        const float after = text(d, Face::Bold, 18, at + ImVec2(0, px(7)), c.ink, title);
        text(d, Face::Regular, 14, at + ImVec2(after + px(9), px(10)), c.dim, std::to_string(games.size()));
        const float step = card + px(14), all = step * static_cast<float>(games.size()) - px(14);
        float &to = slide[ImGui::GetID("##to")];
        const float most = std::max(0.0f, all - wide);
        if (most > 0) {
            const float page = std::max(step, std::floor(wide / step) * step);
            if (icon_button("##back", mare::kLeft, at + ImVec2(wide - px(80), 0), Tr("Scroll back"), false, 36).pressed) {
                to = std::max(0.0f, to - page);
            }
            if (icon_button("##on", mare::kRight, at + ImVec2(wide - px(36), 0), Tr("Scroll on"), false, 36).pressed) {
                to = std::min(most, to + page);
            }
        }
        const ImVec2 row(at.x - px(6), at.y + px(42));
        const float high = tile_height(card) + px(16);
        // Out of view Dear ImGui leaves a child's contents out: something in its place for the ring to go to, which brings it
        // into view, and then the ring goes on to its first game there
        if (!ImGui::IsRectVisible(row, row + ImVec2(wide + px(12), high))) {
            hit("##shelf", row, ImVec2(wide + px(12), high));
            ImGui::PopID();
            return row.y + high;
        }
        bool ring_here = ImGui::GetFocusID() && ImGui::GetFocusID() == ImGui::GetID("##shelf");
        inside("##strip", row, ImVec2(wide + px(12), high), ImVec2(px(6), px(7)), ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_HorizontalScrollbar);
        const float now = ui::animate(ImGui::GetID("##slide"), to, 12);
        if (std::fabs(now - to) > .5f) {
            ImGui::SetScrollX(now);
        } else if (std::fabs(ImGui::GetScrollX() - to) > 1) { // (slid with a wheel, or by the ring)
            to = ImGui::GetScrollX();
            ui::set_value(ImGui::GetID("##slide"), to);
        }
        const ImVec2 start_at = ImGui::GetCursorScreenPos();
        for (size_t n = 0; n < games.size(); n++) {
            const ImVec2 tile_at = start_at + ImVec2(step * static_cast<float>(n), 0);
            if (ring_here && tile_at.x >= row.x) {
                ring_here = false;
                ImGui::PushID(static_cast<int>(games[n]));
                ImGui::SetFocusID(ImGui::GetID("##tile"), ImGui::GetCurrentWindow());
                ImGui::PopID();
                ImGui::ScrollToRect(ImGui::GetCurrentWindow(), ImRect(tile_at, tile_at + ImVec2(card, tile_height(card))));
            }
            tile(games[n], tile_at, card);
        }
        outside();
        ImGui::PopID();
        return row.y + high;
    }

    // ---- the pages

    // What was played last, one line over the games: a press on one chooses it, its button (or a second press) plays it.
    // The place under it returned
    float recent_strip(ImVec2 at, float wide) {
        std::vector<size_t> games = recent_games();
        games.erase(std::remove_if(games.begin(), games.end(), [&](size_t which) { return !owned(which); }), games.end());
        ring_strip = ring_strip && !games.empty();
        if (games.empty()) {
            return at.y;
        }
        text(d, Face::Bold, 15, at, c.ink, Tr("Recently played"));
        at.y += px(27);
        const float gap = px(10), high = px(76);
        const int across = std::max(1, static_cast<int>((wide + gap) / px(250)));
        const float card = std::floor((wide - gap * static_cast<float>(across - 1)) / static_cast<float>(across));
        ImGui::PushID("##recent");
        for (size_t n = 0; n < games.size() && n < static_cast<size_t>(across); n++) {
            const size_t which = games[n];
            const ImVec2 p = at + ImVec2((card + gap) * static_cast<float>(n), 0), middle = p + ImVec2(card - px(30), high / 2);
            const bool running = a->slots_[version(which)]->game.running();
            ImGui::PushID(static_cast<int>(which));
            Hit h = hit("##one", p, ImVec2(card, high), 14, true, true);
            if (n == 0 && ring_strip) {
                start_here();
                ring_strip = ring_start != 0;
            }
            const bool wanted_menu = menu_pressed(h);
            const bool twice = h.hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
            d->AddRectFilled(p, p + ImVec2(card, high), h.hovered ? c.btn : c.tile, px(14));
            art(which, p + ImVec2(px(8), px(8)), ImVec2(px(45), px(60)), px(7));
            const float room = card - px(64 + 56);
            text(d, Face::Medium, 15, p + ImVec2(px(64), px(18)), c.ink, fitted(Face::Medium, 15, e(which).title, room));
            text(d, Face::Regular, 13, p + ImVec2(px(64), px(41)), c.soft, fitted(Face::Regular, 13, running ? std::string(Tr("Playing")) : ago(last_played(which)), room));
            bool play = false;
            if (!running) {
                const Hit g = hit("##play", middle - ImVec2(px(19), px(19)), ImVec2(px(38), px(38)), 19, false);
                d->AddCircleFilled(middle, px(g.hovered ? 20 : 18), n ? c.btn : mare::accent());
                icon(d, mare::kPlay, middle + ImVec2(px(1), 0), px(20), n ? c.ink : mare::accent_ink());
                hint(g, Tr("Play"));
                play = g.pressed;
            }
            if (wanted_menu) {
                choose(which);
                ask_game_menu({which}, p + ImVec2(px(64), high));
            } else if (right_click(ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(p, p + ImVec2(card, high)))) {
                choose(which);
                ask_game_menu({which}, ImGui::GetIO().MousePos);
            } else if (play || twice || (h.pressed && h.nav)) {
                start(which);
            } else if (h.pressed) {
                open_details(true);
                choose(which);
            }
            ImGui::PopID();
        }
        ImGui::PopID();
        return at.y + high + px(18);
    }
    // While no installed game has its ROM set: a folder to look in, and what the look found. The place under it returned
    float find_strip(ImVec2 at, float wide) {
        bool any = false, usable_one = false;
        for (size_t which = 0; which < a->slots_.size(); which++) {
            if (top(which)) {
                any = true;
                usable_one = usable_one || owned(which);
            }
        }
        if (!any || a->features_loading_ || (usable_one && !find_asked)) {
            return at.y;
        }
        const std::string said = a->finding_ ? std::string(Tr("Looking through the folder and checking each set. This can take a minute.")) : a->find_message_;
        const char *label = Tr("Look in a folder");
        const float button_w = button_width(label), room = wide - button_w - px(50);
        const std::string under = said.empty() ? std::string(Tr("The files stay where they are.")) : said;
        const float tall = std::max(px(64), measure(Face::Regular, 14, under, room).y + px(54));
        d->AddRectFilled(at, at + ImVec2(wide, tall), c.tile, px(18));
        text(d, Face::Bold, 15, at + ImVec2(px(18), px(15)), c.ink, usable_one ? Tr("ROM folder") : Tr("Show MARE your ROM sets."));
        text(d, Face::Regular, 14, at + ImVec2(px(18), px(38)), c.soft, under, room);
        if (button("##find", label, at + ImVec2(wide - button_w - px(14), (tall - px(40)) / 2), true, 40, nullptr, 0, !a->finding_).pressed) {
            find_asked = true;
            a->choose_folder();
        }
        return at.y + tall + px(18);
    }

    void filter_pane(ImVec2 at, ImVec2 box) {
        d->AddRectFilled(at, at + box, c.pane, px(20));
        text(d, Face::Bold, 18, at + ImVec2(px(18), px(21)), c.ink, Tr("Filters"));
        if (icon_button("##hide-filters", mare::kLeft, at + ImVec2(box.x - px(52), px(11)), Tr("Hide the filters")).pressed) {
            if (narrow_filters) {
                filters_drawer = false;
            } else {
                filters = false;
                keep("filters", "0");
            }
        }
        const std::vector<size_t> base = pool();
        Shown &by = shown[place];
        if (any_of(by.in) || any_of(by.out)) {
            const char *words = Tr("Clear");
            const ImVec2 from = at + ImVec2(px(30) + measure(Face::Bold, 18, Tr("Filters")).x, px(17)), pill(button_width(words), px(30));
            const Hit clear = hit("##clear-filters", from, pill, 15);
            if (std::exchange(focus_clear, false)) {
                ui::focus_item();
            }
            d->AddRectFilled(from, from + pill, clear.hovered ? ui::mix(mare::accent(), IM_COL32_WHITE, .2f) : mare::accent(), px(15));
            text(d, Face::Bold, 14, from + ImVec2(px(18), px(7)), mare::accent_ink(), words);
            if (clear.pressed) {
                by.in.clear();
                by.out.clear();
                save_list();
                focus_filters = ui::focus_shown(); // (it is gone now: the ring to the first of them)
            }
        }
        const bool to_clear = any_of(by.in) || any_of(by.out);
        bool first = true;
        inside("##filters", at + ImVec2(0, px(62)), box - ImVec2(0, px(70)), ImVec2(px(10), 0));
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float wide = ImGui::GetContentRegionAvail().x;
        for (const Facet &facet : kFacets) {
            std::map<std::string, int> count;
            for (size_t which : base) {
                if (passes(which, by, facet.key)) {
                    for (const std::string &v : values(e(which), facet.key)) {
                        count[v]++;
                    }
                }
            }
            for (const Chosen *side : {&by.in, &by.out}) {
                if (const auto it = side->find(facet.key); it != side->end()) {
                    for (const std::string &v : it->second) {
                        count.emplace(v, 0);
                    }
                }
            }
            if (count.empty() || (std::string(facet.key) == "have" && count.size() < 2 && by.in["have"].empty() && by.out["have"].empty()) || (std::string(facet.key) == "cat" && !any_homebrew() && by.in["cat"].empty() && by.out["cat"].empty())) {
                continue;
            }
            ImGui::PushID(facet.key);
            d->AddLine(p, p + ImVec2(wide, 0), c.line);
            const bool is_open = open.count(facet.key);
            const Hit fold = hit("##fold", p + ImVec2(0, px(2)), ImVec2(wide, px(38)), 9);
            if (std::exchange(first, false) && fold.nav && to_clear &&
                (ImGui::IsKeyPressed(ImGuiKey_UpArrow, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadLStickUp, false))) {
                ImGui::NavMoveRequestCancel(); // (up from the first: to Clear, not to what hides them)
                focus_clear = true;
                ui::request_frames(3);
            }
            if (std::exchange(focus_filters, false)) {
                ui::focus_item();
                ui::request_frames(3);
            }
            const float w = text(d, Face::Bold, 14.5f, p + ImVec2(px(8), px(12)), c.ink, Tr(facet.name));
            const size_t picked = by.in[facet.key].size() + by.out[facet.key].size();
            if (picked) {
                const ImVec2 dot = p + ImVec2(px(8) + w + px(18), px(21));
                d->AddCircleFilled(dot, px(9), mare::accent());
                const std::string n = std::to_string(picked);
                text(d, Face::Bold, 11.5f, dot - measure(Face::Bold, 11.5f, n) / 2, mare::accent_ink(), n);
            }
            icon(d, is_open ? mare::kChevron : mare::kRight, p + ImVec2(wide - px(16), px(21)), px(16), c.dim);
            if (fold.pressed) {
                is_open ? (void)open.erase(facet.key) : (void)open.insert(facet.key);
            }
            p.y += px(42);
            if (is_open) {
                std::vector<std::pair<std::string, int>> ordered(count.begin(), count.end());
                if (std::string(facet.key) != "y") {
                    std::stable_sort(ordered.begin(), ordered.end(), [](const auto &x, const auto &y) { return x.second > y.second; });
                }
                for (const auto &[value, many] : ordered) {
                    ImGui::PushID(value.c_str());
                    std::set<std::string> &in = by.in[facet.key], &out = by.out[facet.key];
                    const bool is_in = in.count(value), is_out = out.count(value);
                    const Hit h = hit("##value", p, ImVec2(wide, px(35)), 9, true, true);
                    // (not where the mouse was left while a gamepad or the keys are used)
                    const bool over = ImGui::IsMouseHoveringRect(p, p + ImVec2(wide, px(35))) && !ImGui::GetCurrentContext()->NavHighlightItemUnderNav;
                    if (over) {
                        d->AddRectFilled(p, p + ImVec2(wide, px(35)), c.tile, px(9));
                    }
                    const ImVec2 tick = p + ImVec2(px(8), px(8.5f));
                    if (is_in) {
                        d->AddRectFilled(tick, tick + ImVec2(px(18), px(18)), c.hot, px(5));
                        icon(d, mare::kTick, tick + ImVec2(px(9), px(9)), px(14), c.onhot, 3);
                    } else {
                        d->AddRect(tick, tick + ImVec2(px(18), px(18)), is_out ? c.warn : c.dim, px(5), px(1.6f));
                        if (is_out) {
                            icon(d, mare::kMinus, tick + ImVec2(px(9), px(9)), px(14), c.warn, 3);
                        }
                    }
                    text(d, Face::Regular, 14, p + ImVec2(px(37), px(9.5f)), is_out ? c.dim : c.ink, fitted(Face::Regular, 14, Tr(value), wide - px(over ? 116 : 94)));
                    const std::string n = std::to_string(many);
                    text(d, Face::Regular, 14, p + ImVec2(wide - px(12) - measure(Face::Regular, 14, n).x, px(9.5f)), c.dim, n);
                    if (over) { // (leave these out: beside the count, which stays)
                        const ImVec2 minus = p + ImVec2(wide - px(74), px(3));
                        const Hit no = hit("##no", minus, ImVec2(px(29), px(29)), 9, false);
                        d->AddRectFilled(minus, minus + ImVec2(px(29), px(29)), no.hovered || is_out ? c.btn : c.tile, px(9));
                        icon(d, mare::kMinus, minus + ImVec2(px(14.5f), px(14.5f)), px(15), is_out ? c.warn : c.soft, 2.4f);
                        hint(no, is_out ? Tr("Let them back in") : Tr("Leave these out"));
                        if (no.pressed) {
                            is_out ? (void)out.erase(value) : (void)out.insert(value);
                            in.erase(value);
                            save_list();
                        }
                    }
                    if (h.pressed) {
                        is_in || is_out ? (void)in.erase(value) : (void)in.insert(value);
                        out.erase(value);
                        save_list();
                    }
                    ImGui::PopID();
                    p.y += px(35);
                }
                p.y += px(6);
            }
            ImGui::PopID();
        }
        room_to(p.y);
        outside();
    }

    // The place's games as its filters, its order and the search have them, into `listed`
    void make_list() {
        const Shown &by = shown[place];
        listed.clear();
        for (size_t which : pool()) {
            if (passes(which, by)) {
                listed.push_back(which);
            }
        }
        const int way = by.back ? -1 : 1;
        std::map<size_t, int> own; // (a collection's own order)
        if (by.sort == kOwnOrder) {
            for (size_t which : listed) {
                own.emplace(which, static_cast<int>(own.size()));
            }
        }
        const auto board = [&](size_t which) { return std::string(e(which).board); };
        std::stable_sort(listed.begin(), listed.end(), [&](size_t x, size_t y) {
            const Entry &p = e(x), &q = e(y);
            if (search[0]) {
                if (const bool p_here = installed(x), q_here = installed(y); place == Place::Mine && p_here != q_here) {
                    return p_here;
                }
                if (const int p_rank = rank(x), q_rank = rank(y); p_rank != q_rank) {
                    return p_rank > q_rank;
                }
            }
            int by_this = 0;
            if (by.sort == kOwnOrder) {
                by_this = own[x] - own[y];
            } else if (by.sort == 1) {
                by_this = std::string(p.year).compare(q.year);
            } else if (by.sort == 2) {
                const long long l = last_played(x), r = last_played(y);
                by_this = l == r ? 0 : l > r ? -1 : 1;
            } else if (by.sort == 3) {
                by_this = std::string(p.makers).compare(q.makers);
            } else if (by.sort == 4) {
                by_this = board(x).compare(board(y));
            } else if (by.sort == 5) {
                by_this = std::string(p.genre).compare(q.genre);
            } else if (by.sort == kAddedOrder) {
                const std::string &l = a->slots_[x]->added, &r = a->slots_[y]->added;
                by_this = l == r ? 0 : l > r ? -1 : 1;
            } else {
                by_this = sort_name(p.title).compare(sort_name(q.title));
            }
            return by_this ? by_this * way < 0 : sort_name(p.title) < sort_name(q.title);
        });
    }
    void games(ImVec2 at, ImVec2 box) {
        std::vector<std::string> sorts = {Tr("Title"), Tr("Release date"), Tr("Last played"), Tr("Developer"), Tr("Board"), Tr("Genre")};
        std::vector<int> sort_ids = {0, 1, 2, 3, 4, 5};
        const std::string this_list = place == Place::List ? list_id : "";
        const List *one_list = place == Place::List ? open_list() : nullptr;
        const bool collection = one_list && !one_list->view;
        if (collection) {
            sorts.push_back(Tr("My order"));
            sort_ids.push_back(kOwnOrder);
        }
        sorts.push_back(Tr("Date added"));
        sort_ids.push_back(kAddedOrder);
        const std::vector<std::string> groups = {Tr("No sections"), Tr("By series"), Tr("By system"), Tr("By genre"), Tr("By developer"), Tr("By decade")};
        static const char *kGroupKeys[] = {"", "s", "fam", "g", "d", "y"};
        static const float kSizes[] = {104, 136, 168, 220, 290};
        static const char *kSizeNames[] = {"XS", "S", "M", "L", "XL"};
        Shown &by = shown[place];
        // The head: what this is, how many, and how they are shown
        ImVec2 p = at + ImVec2(px(18), px(14));
        const float right = at.x + box.x - px(18);
        const bool filters_shown = narrow_filters ? filters_drawer : filters;
        if (icon_button("##filters", mare::kFilter, p, filters_shown ? Tr("Hide the filters") : Tr("Filters"), filters_shown).pressed) {
            if (narrow_filters) {
                filters_drawer = !filters_drawer;
            } else {
                filters = !filters;
                keep("filters", filters ? "1" : "0");
            }
        }
        const bool narrowed = search[0] || std::any_of(by.in.begin(), by.in.end(), [](const auto &one) { return !one.second.empty(); }) ||
                              std::any_of(by.out.begin(), by.out.end(), [](const auto &one) { return !one.second.empty(); });
        if (listed.empty()) {
            start_here(); // (Right, from the rail, with no game to go to)
        }
        p.x += px(52);
        const std::string name = one_list ? fitted(Face::Bold, 27, one_list->name, std::max(px(120), right - p.x - px(210)))
                                          : std::string(place == Place::Mine ? Tr("Games") : place == Place::Recent ? Tr("Recently played") : Tr("Favorites"));
        const float w = text(d, Face::Bold, 27, p + ImVec2(0, px(5)), c.ink, name);
        const std::string many = listed.size() == 1 ? std::string(Tr("1 game")) : TrFormat("{} games", {std::to_string(listed.size())});
        float x = p.x + w + px(10);
        size_t here = 0, more = 0;
        for (size_t which = 0; which < a->slots_.size(); which++) {
            if (own_card(which)) {
                (installed(which) ? here : more)++;
            }
        }
        if (place == Place::Mine && !narrowed && more) {
            x += text(d, Face::Regular, 15, ImVec2(x, p.y + px(14)), c.soft, TrFormat("{} installed", {std::to_string(here)}) + "  ·  ");
            const std::string others = TrFormat("{} more available", {std::to_string(more)});
            if (link("##more", others.c_str(), ImVec2(x, p.y + px(14)))) {
                by.in["have"] = {"Not installed"};
                save_list();
            }
            x += measure(Face::Bold, 14, others).x + px(16);
        } else {
            x += text(d, Face::Regular, 15, ImVec2(x, p.y + px(14)), c.soft, place == Place::Mine && !narrowed ? TrFormat("{} installed", {std::to_string(here)}) : many) + px(16);
        }
        if (one_list) {
            if (icon_button("##this-list", mare::kDots, ImVec2(x - px(4), p.y), Tr("This group")).pressed) {
                ask_list_menu(this_list, ImVec2(x - px(4), p.y + px(48)));
            }
            x += px(52);
        }
        // (the controls beside the title where there is room, else under it)
        const bool sizes = right - at.x > px(672); // (room for them all)
        const bool with_sizes = !list_look && sizes;
        const float need = px(158 + 50 + (with_sizes ? 142 + 134 : 0) + (listed.empty() ? 122 : 172) + 18);
        float line = p.y;
        if (right - x < need) {
            line += px(52);
            x = at.x + px(18);
        } else {
            x = right - need + px(18);
        }
        int sort_idx = static_cast<int>(std::find(sort_ids.begin(), sort_ids.end(), by.sort) - sort_ids.begin());
        if (sort_idx >= static_cast<int>(sort_ids.size())) {
            sort_idx = 0;
        }
        if (menu("##sort", sorts, sort_idx, ImVec2(x, line + px(1)), px(150))) {
            by.sort = sort_ids[static_cast<size_t>(sort_idx)];
            by.back = false;
            save_list();
        }
        x += px(158);
        if (icon_button("##way", by.back ? mare::kUp : mare::kDown, ImVec2(x, line), Tr("Turn the order around")).pressed) {
            by.back = !by.back;
            save_list();
        }
        x += px(50);
        if (with_sizes) {
            if (menu("##group", groups, by.group, ImVec2(x, line + px(1)), px(134))) {
                save_list();
            }
            x += px(142);
            if (icon_button("##smaller", mare::kMinus, ImVec2(x, line), Tr("Smaller"), false).pressed && size > 0) {
                keep("size", std::to_string(--size));
            }
            const std::string label = kSizeNames[size];
            text(d, Face::Bold, 14, ImVec2(x + px(63) - measure(Face::Bold, 14, label).x / 2, line + px(13)), c.soft, label);
            if (icon_button("##bigger", mare::kPlus, ImVec2(x + px(84), line), Tr("Bigger"), false).pressed && size < 4) {
                keep("size", std::to_string(++size));
            }
            x += px(134);
        }
        {
            // (the three ways to look at the games, one group)
            d->AddRectFilled(ImVec2(x, line), ImVec2(x + px(122), line + px(42)), c.tile, px(13));
            const auto look = [&](const char *id, const mare::Icon &what, int n, const char *words, bool on) {
                const ImVec2 one(x + px(4 + 38 * static_cast<float>(n)), line + px(3)), side(px(38), px(36));
                const Hit h = hit(id, one, side, 10);
                if (on || h.hovered) {
                    d->AddRectFilled(one, one + side, on ? c.btn : c.tile, px(10));
                }
                icon(d, what, one + side / 2, px(21), on ? c.hot : c.ink);
                hint(h, words);
                return h.pressed;
            };
            if (look("##cards", mare::kCards, 0, Tr("Cards"), !list_look)) {
                list_look = false;
                keep("view", "cards");
            }
            if (look("##list", mare::kList, 1, Tr("List"), list_look)) {
                list_look = true;
                keep("view", "list");
            }
            if (look("##flow", mare::kFlow, 2, Tr("Big Picture"), false)) {
                a->open_big_picture();
            }
        }
        if (!listed.empty() && icon_button("##pane", mare::kPane, ImVec2(x + px(130), line), details_shown() && !narrow ? Tr("Hide the details") : Tr("Details"), details_shown() && !narrow).pressed) {
            show_details(narrow || !details_shown());
        }
        float y = line + px(54);
        // What it is narrowed to, each taken off with a press
        {
            float cx = at.x + px(18);
            bool any = false;
            const auto chip = [&](const std::string &id, const std::string &words, ImU32 ink) {
                const std::string label = words + "  ×";
                const float cw = measure(Face::Medium, 13.5f, label).x + px(24);
                if (cx + cw > right && any) {
                    cx = at.x + px(18);
                    y += px(38);
                }
                const Hit h = hit(id.c_str(), ImVec2(cx, y), ImVec2(cw, px(32)), 16);
                d->AddRectFilled(ImVec2(cx, y), ImVec2(cx + cw, y + px(32)), h.hovered ? c.btn : c.tile, px(16));
                text(d, Face::Medium, 13.5f, ImVec2(cx + px(12), y + px(8)), ink, label);
                cx += cw + px(8);
                any = true;
                return h.pressed;
            };
            if (search[0] && chip("##q", std::string("“") + search + "”", c.ink)) {
                search[0] = 0;
            }
            std::pair<std::string, std::string> off;
            for (const bool out : {false, true}) {
                for (const auto &[key, set] : out ? by.out : by.in) {
                    for (const std::string &v : set) {
                        if (chip("##" + key + v, out ? TrFormat("Not {}", {Tr(v)}) : Tr(v), out ? c.warn : c.ink)) {
                            off = {key, v};
                        }
                    }
                }
            }
            if (!off.first.empty()) {
                by.in[off.first].erase(off.second);
                by.out[off.first].erase(off.second);
                save_list();
            }
            const bool changed = view_changed() && place == Place::List;
            if (any || changed) {
                const auto small = [&](const char *id, const char *words, bool main) {
                    const float cw = button_width(words);
                    if (cx + cw > right) {
                        cx = at.x + px(18);
                        y += px(38);
                    }
                    const Hit h = hit(id, ImVec2(cx, y), ImVec2(cw, px(32)), 16);
                    d->AddRectFilled(ImVec2(cx, y), ImVec2(cx + cw, y + px(32)), main ? (h.hovered ? ui::mix(mare::accent(), IM_COL32_WHITE, .2f) : mare::accent()) : h.hovered ? c.btn : c.tile, px(16));
                    text(d, Face::Bold, 14, ImVec2(cx + px(18), y + px(8)), main ? mare::accent_ink() : c.ink, words);
                    cx += cw + px(8);
                    return h.pressed;
                };
                // (a view's own filters are not something to clear until they are changed)
                const bool clear = any && small("##clear", Tr("Clear"), place != Place::List || collection || changed);
                const ImVec2 under(cx, y + px(38));
                if (changed && small("##save-changes", Tr("Save changes"), false)) {
                    save_view();
                }
                if (changed && small("##undo", Tr("Undo"), false)) {
                    load_list(this_list);
                }
                if (any && !collection && (place != Place::List || changed) && small("##save-view", place == Place::List ? Tr("Save as a new group") : Tr("Save as a group"), false)) {
                    ask_new_view(place);
                }
                if (any && !listed.empty() && small("##add-all", Tr("Add to a group"), false)) {
                    ask_game_menu(listed, under);
                }
                if (clear) {
                    by.in.clear();
                    by.out.clear();
                    save_list();
                    search[0] = 0;
                }
                y += px(42);
            }
        }
        d->AddLine(ImVec2(at.x, y), ImVec2(at.x + box.x, y), c.line);
        inside(("##games" + std::to_string(static_cast<int>(place)) + this_list).c_str(), ImVec2(at.x, y + 1), ImVec2(box.x, at.y + box.y - y - px(6)), ImVec2(px(20), px(18)));
        p = ImGui::GetCursorScreenPos();
        const float wide = ImGui::GetContentRegionAvail().x;
        if (place == Place::Mine && !narrowed) {
            p.y = find_strip(p, wide);
            p.y = recent_strip(p, wide);
        } else {
            ring_strip = false;
        }
        if (listed.empty()) {
            const std::string head = narrowed ? Tr("No matching games") : place == Place::Favorites ? Tr("No favorites yet") : place == Place::Recent ? Tr("Nothing played yet") : Tr("No games yet");
            const std::string under = narrowed ? Tr("Clear the search or the filters.") : collection ? Tr("Add a game from its menu.") : "";
            text(d, Face::Bold, 20, p + ImVec2((wide - measure(Face::Bold, 20, head).x) / 2, px(90)), c.ink, head);
            text(d, Face::Regular, 15, p + ImVec2((wide - measure(Face::Regular, 15, under).x) / 2, px(120)), c.soft, under);
        } else if (list_look) {
            rows(p, wide);
        } else {
            const float want = px(kSizes[size]), gap = px(14);
            int columns = std::max(1, static_cast<int>((wide + gap) / (want + gap)));
            const auto card_with = [&](int n) { return std::floor((wide - gap * static_cast<float>(n - 1)) / static_cast<float>(n)); };
            // (in a low window, smaller: one taller than the list can't be seen whole, and a gamepad's ring can't get past it)
            const float room = ImGui::GetWindowHeight() - px(8);
            while (tile_height(card_with(columns)) > room && card_with(columns + 1) >= px(84)) {
                columns++;
            }
            const float card = card_with(columns);
            const auto grid = [&](const std::vector<size_t> &these) {
                for (size_t n = 0; n < these.size(); n++) {
                    tile(these[n], ImVec2(p.x + (card + gap) * static_cast<float>(n % static_cast<size_t>(columns)), p.y + (tile_height(card) + gap) * static_cast<float>(n / static_cast<size_t>(columns))), card);
                }
                p.y += (tile_height(card) + gap) * std::ceil(static_cast<float>(these.size()) / static_cast<float>(columns));
            };
            if (by.group) {
                std::map<std::string, std::vector<size_t>> groups;
                for (size_t which : listed) {
                    const auto in = values(e(which), kGroupKeys[by.group]);
                    // (a game of two series, with one of them filtered for: under that one)
                    const auto asked = std::find_if(in.begin(), in.end(), [&](const std::string &v) { return tag_on(kGroupKeys[by.group], v); });
                    groups[in.empty() ? std::string() : asked != in.end() ? *asked : in.front()].push_back(which);
                }
                std::vector<size_t> loose = groups[""];
                groups.erase("");
                for (auto it = groups.begin(); it != groups.end();) {
                    if (by.group == 1 && it->second.size() == 1 && !tag_on(kGroupKeys[by.group], it->first)) {
                        loose.push_back(it->second.front());
                        it = groups.erase(it);
                    } else {
                        ++it;
                    }
                }
                std::string asked; // (the heading pressed: only its games, or all the sections again)
                const auto section = [&](const std::string &name, const std::vector<size_t> &these, bool all_of_one) {
                    ImGui::PushID(name.c_str());
                    const std::string words = Tr(name);
                    const float after = measure(Face::Bold, 18, words).x, many = measure(Face::Regular, 14, std::to_string(these.size())).x;
                    if (all_of_one) {
                        const bool on = tag_on(kGroupKeys[by.group], name);
                        const ImVec2 out(px(8), px(4)), box(after + px(9) + many + px(26), px(22));
                        const Hit h = hit("##heading", p - out, box + out * 2, 9);
                        if (h.hovered) {
                            d->AddRectFilled(p - out, p + box + out, c.btn, px(9));
                        }
                        icon(d, on ? mare::kCross : mare::kRight, p + ImVec2(after + px(9) + many + px(15), px(11)), px(15), h.hovered ? c.ink : c.dim);
                        hint(h, on ? Tr("Remove filter") : Tr("Show only these"));
                        asked = h.pressed ? name : asked;
                    }
                    text(d, Face::Bold, 18, p, c.ink, words);
                    text(d, Face::Regular, 14, p + ImVec2(after + px(9), px(3)), c.dim, std::to_string(these.size()));
                    p.y += px(34);
                    grid(these);
                    p.y += px(16);
                    ImGui::PopID();
                };
                for (const auto &[name, these] : groups) {
                    section(name, these, true);
                }
                if (!loose.empty()) {
                    by_name(loose);
                    section("Other", loose, false);
                }
                if (!asked.empty()) {
                    press_tag(kGroupKeys[by.group], asked);
                }
            } else {
                grid(listed);
            }
            room_to(p.y);
        }
        outside();
    }
    void rows(ImVec2 p, float wide) {
        const bool all = wide > px(640);
        const float columns[] = {px(56), all ? wide * .46f : wide * .62f, wide * .56f, wide * .76f};
        for (size_t which : listed) {
            ImGui::PushID(static_cast<int>(which));
            const ImVec2 box(wide, px(56));
            Hit h = hit("##row", p, box, 14, true, true);
            if (menu_pressed(h)) {
                h.pressed = false;
                choose(which);
                ask_game_menu({which}, p + ImVec2(px(90), px(50)));
            }
            if (ring_start && which == ring_game()) {
                start_here();
            }
            if (h.pressed) {
                if (pick == which && h.nav) {
                    start(which);
                } else {
                    open_details(!h.nav);
                }
                choose(which);
            }
            if (h.hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                start(which);
            }
            if (right_click(h.hovered)) {
                choose(which);
                ask_game_menu({which}, ImGui::GetIO().MousePos);
            }
            if (ImGui::IsRectVisible(p, p + box)) {
                const Entry &one = e(which);
                const bool have = installed(which) && owned(which);
                d->AddRectFilled(p, p + box, h.hovered ? c.btn : c.tile, px(14));
                if (pick == which) {
                    d->AddRect(p + ImVec2(1, 1), p + box - ImVec2(1, 1), c.hot, px(14), px(3));
                }
                const bool faved = a->favorite(which);
                const Hit s = hit("##star", p + ImVec2(px(8), px(11)), ImVec2(px(34), px(34)), 17, false);
                ui::star(d, p + ImVec2(px(25), px(28)), px(8.5f), faved ? c.star : s.hovered ? c.ink : c.dim, faved);
                if (s.pressed) {
                    a->set_favorite(which, !faved);
                }
                art(which, p + ImVec2(px(50), px(5)), ImVec2(px(34), px(46)), px(6), ImDrawFlags_RoundCornersAll, have ? 1 : .42f);
                text(d, Face::Medium, 14.5f, p + ImVec2(px(98), px(19)), have ? c.ink : c.soft, fitted(Face::Medium, 14.5f, one.title, columns[1] - px(108)));
                text(d, Face::Regular, 14, p + ImVec2(columns[1], px(19.5f)), c.soft, one.year);
                if (all) {
                    std::string makers = one.makers;
                    std::replace(makers.begin(), makers.end(), '|', ',');
                    text(d, Face::Regular, 14, p + ImVec2(columns[2], px(19.5f)), c.soft, fitted(Face::Regular, 14, makers, wide * .19f));
                }
                text(d, Face::Regular, 14, p + ImVec2(columns[3], px(19.5f)), have ? c.soft : c.dim, fitted(Face::Regular, 14, have ? one.board : installed(which) ? rom_problem(which) : Tr("Not installed"), wide * .23f));
            }
            ImGui::PopID();
            p.y += px(60);
        }
        room_to(p.y);
    }

    void blurred(size_t base) { // (the chosen game's picture made small and soft, for behind itself)
        const App::Picture &picture = a->pictures_[a->slots_[version(base)]->id];
        const std::string path = picture.path.u8string();
        if (path == blur_path && picture.time == blur_time) {
            return;
        }
        blur_path = path;
        blur_time = picture.time; // (a picture of the player's put in place of another has the same name)
        if (blur) {
            SDL_DestroyTexture(blur);
            blur = nullptr;
        }
        SDL_Surface *now = path.empty() ? nullptr : SDL_LoadPNG(path.c_str());
        if (SDL_Surface *plain = now ? SDL_ConvertSurface(now, SDL_PIXELFORMAT_RGBA32) : nullptr) {
            SDL_DestroySurface(now);
            now = plain;
        }
        for (const int side : {256, 64, 16, 8, 32, 128, 256}) { // (down by steps and up again: soft, without a blur's cost)
            if (now) {
                SDL_Surface *next = SDL_ScaleSurface(now, side, side * 3 / 4, SDL_SCALEMODE_LINEAR);
                SDL_DestroySurface(now);
                now = next;
            }
        }
        if (now) {
            blur = SDL_CreateTextureFromSurface(SDL_GetRenderer(a->window_), now);
            SDL_DestroySurface(now);
            if (blur) {
                SDL_SetTextureScaleMode(blur, SDL_SCALEMODE_LINEAR);
            }
        }
    }

    // Another of the player's games, of those listed (nothing to press with no other)
    void random_button(ImVec2 at) {
        const bool list_place = games_place(place);
        std::vector<size_t> from;
        const auto look = [&](size_t n) {
            if (n != pick && top(n) && owned(n)) {
                from.push_back(n);
            }
        };
        if (list_place) {
            std::for_each(listed.begin(), listed.end(), look);
        } else {
            for (size_t n = 0; n < a->slots_.size(); n++) {
                look(n);
            }
        }
        if (!from.empty() && button("##random", Tr("Random"), at, false, 36, &mare::kDice).pressed) {
            static std::mt19937 chance(std::random_device{}());
            choose(from[chance() % from.size()]);
        }
    }
    // The set a game wants, by its file's name (from what App says with none chosen)
    static std::string wanted(const App::Slot &slot) {
        const std::string words = slot.about->fileEmpty();
        const size_t from = words.find("Drop ");
        const size_t to = from == std::string::npos ? from : std::min(words.find(" or ", from), words.find(" here", from));
        return to == std::string::npos ? std::string() : words.substr(from + 5, to - from - 5);
    }
    // Asked to stop, and when it was first seen running: a double click on Play is not also a press of Stop
    struct Running {
        double since = 0, asked = 0;
    };
    std::map<size_t, Running> runs;
    // Play and Host online; under them how the game is, and what is wrong
    void play_row(size_t base, size_t which, ImVec2 &p, float wide) {
        App::Slot &slot = *a->slots_[which];
        const bool installed = slot.has_program();
        const bool running = installed && slot.game.running(), good = installed && usable(which), busy = installed && slot.checking;
        const launcher::Online &online = slot.about->online;
        const auto extras = split(e(base).extras); // (a game for two may still have no online play)
        const bool host = installed && online.host_argument && (good || running || busy) && std::find(extras.begin(), extras.end(), "Online play") != extras.end();
        const char *host_label = Tr("Host online");
        const float hw = host ? std::min(measure(Face::Bold, 14, host_label).x + px(28 + 36), std::round(wide * .48f)) : 0, pw = wide - (host ? hw + px(10) : 0);
        const double now = ImGui::GetTime();
        if (!running) {
            runs.erase(which);
        }
        std::string status;
        ImU32 ink = c.soft, dot = c.good;
        Hit main;
        if (!installed) {
            const bool dl_now = catalog_downloading(slot.id), dl_busy = catalog_any_downloading();
            const std::string dl_err = catalog_download_error(slot.id);
            const float cw = dl_now ? std::min(measure(Face::Bold, 14, Tr("Cancel")).x + px(36), std::round(wide * .4f)) : 0;
            main = large_button("##play", dl_now ? Tr("Installing program…") : Tr("Install program"), &mare::kDown, p, dl_now ? wide - cw - px(10) : pw, Look::Blue, !dl_busy);
            if (main.pressed) {
                start_catalog_download(which);
            }
            if (dl_now && large_button("##cancel-program", Tr("Cancel"), nullptr, p + ImVec2(wide - cw, 0), cw, Look::Quiet, true).pressed) {
                cancel_program();
            }
            status = dl_now ? program_progress() : std::string(Tr(dl_err.empty() ? "Program not installed" : "The program wasn't installed"));
            dot = dl_now ? c.hot : !dl_err.empty() ? c.warn : c.dim;
            ink = !dl_err.empty() ? c.warn : c.soft;
        } else if (running) {
            Running &run = runs.try_emplace(which, Running{now, 0}).first->second;
            const bool deaf = run.asked && now > run.asked + 5;
            main = large_button("##play", run.asked && !deaf ? Tr("Stopping…") : deaf ? Tr("Force stop") : Tr("Stop"), &mare::kStop, p, pw, Look::Grey, !run.asked || deaf);
            if (main.pressed && now > run.since + 1.5 && slot.game.stop(deaf)) {
                run.asked = now;
            }
            status = Tr("Playing");
            ink = c.good;
            if (run.asked) {
                ui::request_frames(2);
            }
        } else if (good || busy) {
            main = large_button("##play", busy ? Tr("Checking…") : Tr("Play"), busy ? nullptr : &mare::kPlay, p, pw, Look::Blue, !busy);
            if (main.pressed) {
                a->play(which);
            }
            const long long when = last_played(base);
            const bool stopped = !busy && slot.game.exit_code() != 0; // (what went wrong is said below)
            status = busy ? std::string(Tr("Checking ROM set")) : stopped ? std::string(Tr("Stopped with an error")) : when ? TrFormat("Ready, {}", {ago(when)}) : std::string(Tr("Ready"));
            dot = busy ? c.dim : stopped ? c.warn : c.good;
            ink = stopped ? c.warn : ink;
        } else {
            main = large_button("##play", Tr("Choose ROM set"), &mare::kFolder, p, pw, Look::Blue, true);
            if (main.pressed) {
                choose_rom(which);
            }
            status = slot.file_path.empty() ? Tr("No ROM set") : Tr("Can’t use this ROM set");
            ink = dot = c.warn;
        }
        if (focus_panel) {
            ui::focus_item();
            focus_panel = false;
        }
        if (host && large_button("##host", host_label, &mare::kNet, p + ImVec2(pw + px(10), 0), hw, Look::Quiet, good && !running && !a->online_elsewhere(which)).pressed) {
            a->play(which, a->host_arguments(online));
        }
        p.y += px(58 + 13);
        d->AddCircleFilled(p + ImVec2(px(4.5f), px(8.5f)), px(4.5f), dot);
        const char *still = e(base).native || !installed ? "" : Tr("Not native yet"); // (its code still runs on an interpreter)
        const float sw = *still ? measure(Face::Bold, 13, still).x : 0;
        text(d, Face::Regular, 14, p + ImVec2(px(16), 0), ink, fitted(Face::Regular, 14, status, wide - px(16) - (*still ? sw + px(12) : 0)));
        if (*still) {
            text(d, Face::Bold, 13, p + ImVec2(wide - sw, px(1)), c.warn, still);
        }
        p.y += px(17 + 14);
        if (!installed) { // (what the button installs, always said: never taken for a ROM)
            const std::string dl_err = catalog_download_error(slot.id), note = program_note(slot);
            for (const auto &[words, colour] : {std::pair<std::string, ImU32>(dl_err, c.warn), std::pair<std::string, ImU32>(note, c.soft)}) {
                if (!words.empty()) {
                    text(d, Face::Regular, 14, p, colour, words, wide);
                    p.y += measure(Face::Regular, 14, words, wide).y + px(8);
                }
            }
            p.y += px(6);
        }
    }

    // How Play starts it: full screen or in a window (Settings > Games has the same switch, one for every game)
    void full_screen_row(App::Slot &slot, ImVec2 &p, float wide) {
        const auto &display = slot.about->display;
        const auto full = std::find_if(display.begin(), display.end(), [](const launcher::Toggle &one) { return std::strcmp(one.key, "fullscreen") == 0; });
        if (!slot.has_program() || full == display.end()) {
            return;
        }
        const bool on = a->toggle_on(slot, *full);
        const float tall = px(42);
        const Hit h = hit("##fullscreen", p, ImVec2(wide, tall), 13);
        d->AddRectFilled(p, p + ImVec2(wide, tall), h.hovered ? c.btn : c.tile, px(13));
        text(d, Face::Medium, 14.5f, p + ImVec2(px(14), px(12)), c.ink, fitted(Face::Medium, 14.5f, Tr(full->title), wide - px(80)));
        const ImVec2 knob(px(40), px(22)), at = p + ImVec2(wide - px(12) - knob.x, (tall - knob.y) / 2);
        d->AddRectFilled(at, at + knob, on ? c.hot : c.line, knob.y / 2);
        d->AddCircleFilled(at + ImVec2(on ? knob.x - knob.y / 2 : knob.y / 2, knob.y / 2), px(8), on ? c.onhot : c.soft);
        hint(h, Tr("For every game. F11 switches while you play."));
        if (h.pressed) {
            a->set_toggle(slot, *full, !on);
        }
        p.y += tall + px(12);
    }

    void details(ImVec2 at, ImVec2 box) {
        d->AddRectFilled(at, at + box, c.pane, px(20));
        random_button(at + ImVec2(px(16), px(12)));
        if (icon_button("##close-details", mare::kCross, at + ImVec2(box.x - px(52), px(10)), Tr("Close")).pressed) {
            close_details();
        }
        const size_t base = pick, which = version(base);
        const Entry &one = e(base);
        App::Slot &slot = *a->slots_[which];
        inside("##details", at + ImVec2(0, px(60)), box - ImVec2(0, px(66)), ImVec2(px(16), 0));
        panel = ImGui::GetCurrentWindow();
        if (details_top) {
            ImGui::SetScrollY(0);
            details_top = false;
        }
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float wide = ImGui::GetContentRegionAvail().x;
        // Its picture, whole, on itself blurred
        const ImVec2 screen(wide, std::round(std::min(wide * .635f, px(240)))); // (a drawer is wide: Play stays in sight)
        int w = 0, h = 0;
        SDL_Texture *texture = a->tile_picture(which, w, h);
        d->AddRectFilled(p, p + screen, mare::rgb(0x0c0e13), px(16));
        if (texture && w > 0 && h > 0) {
            blurred(base);
            if (blur) {
                image_filling(d, blur, 4, 3, p, screen, IM_COL32(180, 180, 180, 255), px(16));
            }
            const float scale = std::min((screen.x - px(16)) / static_cast<float>(w), (screen.y - px(24)) / static_cast<float>(h));
            const ImVec2 size_now(static_cast<float>(w) * scale, static_cast<float>(h) * scale), from = p + (screen - size_now) / 2;
            d->AddImage(ref(texture), from, from + size_now);
        } else {
            d->AddRectFilled(p, p + screen, ui::fade(mare::system_colour(one.family), .5f), px(16));
            const float ph = screen.y - px(24), pw = ph * .75f;
            mare::poster(d, p + ImVec2((screen.x - pw) / 2, px(12)), ImVec2(pw, ph), one.id, one.title, one.board, mare::system_colour(one.family), 1, px(12), 0);
        }
        {
            const ImVec2 where = p + ImVec2(screen.x - px(47), px(9));
            const Hit m = hit("##picture", where, ImVec2(px(38), px(38)), 19);
            d->AddCircleFilled(where + ImVec2(px(19), px(19)), px(19), mare::rgb(0x0b0d12, m.hovered ? 1 : .79f));
            icon(d, mare::kDots, where + ImVec2(px(19), px(19)), px(22), IM_COL32_WHITE, 2.4f);
            hint(m, Tr("Picture"));
            if (m.pressed) {
                ask_picture(base, where + ImVec2(px(38), px(44)));
            } else if (right_click(ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseHoveringRect(p, p + screen))) {
                ask_picture(base, ImGui::GetIO().MousePos);
            }
        }
        p.y += screen.y + px(14);
        // Its name, and the star
        const float room = wide - px(94);
        text(d, Face::Bold, 26, p, c.ink, one.title, room);
        {
            const ImVec2 s = ImVec2(p.x + wide - px(82), p.y - px(3));
            const Hit add = hit("##lists", s, ImVec2(px(38), px(38)), 12);
            const bool in_one = std::any_of(kept.all.begin(), kept.all.end(), [&](const List &it) { return !it.view && it.has(game_id(base)); });
            d->AddRectFilled(s, s + ImVec2(px(38), px(38)), add.hovered ? c.btn : c.tile, px(12));
            icon(d, mare::kStack, s + ImVec2(px(19), px(19)), px(20), in_one ? c.hot : c.ink);
            hint(add, Tr("Collections"));
            if (add.pressed) {
                ask_game_menu({base}, s + ImVec2(0, px(44)));
            }
        }
        const bool faved = a->favorite(base);
        {
            const ImVec2 s = ImVec2(p.x + wide - px(38), p.y - px(3));
            const Hit star = hit("##fav", s, ImVec2(px(38), px(38)), 12);
            d->AddRectFilled(s, s + ImVec2(px(38), px(38)), star.hovered ? c.btn : c.tile, px(12));
            ui::star(d, s + ImVec2(px(19), px(19)), px(9), faved ? c.star : c.ink, faved);
            hint(star, faved ? Tr("Remove from favorites") : Tr("Add to favorites"));
            if (star.pressed) {
                a->set_favorite(base, !faved);
            }
        }
        p.y += std::max(px(38), measure(Face::Bold, 26, one.title, room).y) + px(8);
        // The facts, each a way to more like it
        {
            float x = p.x;
            int n = 0;
            const auto fact = [&](const std::string &words, const char *key, const std::string &value) {
                const float fw = std::min(wide, measure(Face::Medium, 14, words).x + px(20));
                if (x + fw > p.x + wide) {
                    x = p.x;
                    p.y += px(36);
                }
                ImGui::PushID(n++);
                const ImVec2 f(x, p.y);
                const bool on = tag_on(key, value);
                const Hit over = hit("##fact", f, ImVec2(fw, px(30)), 9);
                d->AddRectFilled(f, f + ImVec2(fw, px(30)), on ? c.hot : over.hovered ? c.btn : c.tile, px(9));
                text(d, Face::Medium, 14, f + ImVec2(px(10), px(7)), on ? c.onhot : c.ink, fitted(Face::Medium, 14, words, fw - px(18)));
                hint(over, on ? Tr("Remove filter") : Tr("Filter"));
                if (over.pressed) {
                    press_tag(key, value);
                }
                ImGui::PopID();
                x += fw + px(6);
            };
            fact(one.year, "y", values(one, "y").front());
            for (const std::string &maker : split(one.makers)) {
                fact(maker, "d", maker);
            }
            fact(one.board, "b", one.board);
            fact(Tr(one.genre), "g", one.genre);
            for (const std::string &series : split(one.series)) {
                fact(TrFormat("{} series", {series}), "s", series);
            }
            if (std::string(one.orientation) == "vertical") {
                fact(Tr("Vertical screen"), "o", "Vertical");
            }
            p.y += px(30 + 18);
        }
        play_row(base, which, p, wide);
        full_screen_row(slot, p, wide);
        const auto note = [&](const std::string &words, ImU32 ink) {
            const float tall = measure(Face::Regular, 14, words, wide - px(28)).y + px(24);
            d->AddRectFilled(p, p + ImVec2(wide, tall), c.tile, px(15));
            text(d, Face::Regular, 14, p + ImVec2(px(14), px(12)), ink, words, wide - px(28));
            p.y += tall + px(12);
        };
        if (!slot.play_error.empty()) {
            note(slot.play_error, c.warn);
        } else if (!slot.game.running() && slot.game.exit_code() != 0) {
            ImGui::SetCursorScreenPos(p);
            a->stopped_note(slot, wide);
            p.y = ImGui::GetCursorScreenPos().y + px(12);
        }
        std::string refused; // (why its ROM set can't be used: here, as the ROM set itself is far down)
        {
            std::lock_guard<std::mutex> lock(a->mutex_);
            if (!slot.checking && !slot.file_path.empty() && !slot.file.usable()) {
                refused = slot.file.message;
            }
        }
        if (!refused.empty()) {
            note(refused, c.warn);
        }
        // Its version, and the ways to its settings and its recordings
        const auto all = family(base);
        if (all.size() > 1) {
            std::vector<std::string> names;
            for (size_t one_of : all) {
                std::string name = one_of == base ? std::string(Tr("Original")) : a->short_name(one_of);
                if (name.size() > 2 && name.front() == '(' && name.find(')') == name.size() - 1) { // ("(Japan)": what is left of the title)
                    name = name.substr(1, name.size() - 2);
                }
                names.push_back(name);
            }
            int now = static_cast<int>(std::find(all.begin(), all.end(), which) - all.begin());
            if (menu("##version", names, now, p, wide, Tr("Version"))) {
                set_version(base, all[static_cast<size_t>(now)]);
            }
            p.y += px(40 + 4);
        }
        {
            float x = p.x + px(2);
            if (page_link("##settings", Tr("Settings"), x, p.y, slot.has_program() && usable(which))) {
                a->open_details(which);
            }
            a->saved_look(); // (every few seconds, on a thread of its own)
            const long kept = std::count_if(a->saved_.replays.begin(), a->saved_.replays.end(), [&](const App::SavedReplay &r) { return r.slot == which; });
            const std::string rec_label = kept ? TrFormat("Recordings ({})", {std::to_string(kept)}) : std::string(Tr("Recordings"));
            if (x + measure(Face::Bold, 14, rec_label).x + px(19) > p.x + wide) {
                x = p.x + px(2);
                p.y += px(34);
            }
            if (page_link("##recordings", rec_label, x, p.y, true)) {
                a->saved_game_ = kept ? slot.id : "";
                go(Place::Replays);
            }
            p.y += px(36 + 12);
        }
        // Who plays, and with what
        {
            const float tall = px(68);
            d->AddRectFilled(p, p + ImVec2(wide, tall), c.tile, px(15));
            const std::string count = one.players == 1 ? std::string(Tr("1 player")) : TrFormat("{} players", {std::to_string(one.players)});
            const float pw = measure(Face::Medium, 15, count).x;
            tag_words("##players", count, "pl", values(one, "pl").front(), p + ImVec2(px(14), px(13)), Face::Medium, 15, c.ink);
            const std::string how = one.together && one.versus ? Tr("together, or against each other") : one.together ? Tr("together") : one.versus ? Tr("against each other") : one.players > 1 ? Tr("taking turns") : "";
            text(d, Face::Regular, 13, p + ImVec2(px(22) + pw, px(15)), c.dim, fitted(Face::Regular, 13, how, std::max(px(40), wide - px(36) - pw)));
            const std::string with = std::string(one.id) == "totd" ? std::string(Tr("Keyboard"))
                                     : one.buttons < 1              ? std::string()
                                     : one.buttons == 1             ? std::string(Tr("1 button"))
                                                                    : TrFormat("{} buttons", {std::to_string(one.buttons)});
            text(d, Face::Regular, 13, p + ImVec2(px(14), px(39)), c.soft, with);
            p.y += tall + px(12);
        }
        const auto section = [&](const char *title, float tall) {
            d->AddRectFilled(p, p + ImVec2(wide, tall), c.tile, px(15));
            text(d, Face::Medium, 15, p + ImVec2(px(14), px(13)), c.ink, title);
        };
        if (const auto extras = split(one.extras); !extras.empty()) {
            const size_t lines = (extras.size() + 1) / 2;
            section(Tr("Extras"), px(48) + px(23) * static_cast<float>(lines));
            for (size_t n = 0; n < extras.size(); n++) {
                ImGui::PushID(static_cast<int>(n));
                tag_words("##extra", fitted(Face::Regular, 14, Tr(extras[n]), wide / 2 - px(18)), "x", extras[n], p + ImVec2(px(14) + (n % lines == n ? 0 : wide / 2), px(40) + px(23) * static_cast<float>(n % lines)), Face::Regular, 14, c.soft);
                ImGui::PopID();
            }
            p.y += px(60) + px(23) * static_cast<float>(lines);
        }
        {
            const Accuracy *held = accuracy(which);
            const bool star = [&] {
                bool any = false;
                for (int n = 0; n < 3; n++) {
                    any = any || (!held->of(n).itself && *held->of(n).what);
                }
                return any;
            }();
            const char *under = Tr("* Only chips it shares with other games");
            section(Tr("Measured against"), px(114 + (star ? 24 : 0)));
            float label_w = px(68);
            for (int n = 0; n < 3; n++) {
                label_w = std::max(label_w, measure(Face::Regular, 14, Tr(kHeldParts[n])).x + px(14));
            }
            for (int n = 0; n < 3; n++) {
                const float y = p.y + px(40) + px(23) * static_cast<float>(n);
                const Held &one_held = held->of(n);
                const std::string words = std::string(Tr(held_word(one_held).name)) + (!one_held.itself && *one_held.what ? " *" : "");
                text(d, Face::Regular, 14, ImVec2(p.x + px(14), y), c.dim, Tr(kHeldParts[n]));
                text(d, Face::Regular, 14, ImVec2(p.x + px(14) + label_w, y), *one_held.what ? c.soft : c.dim, fitted(Face::Regular, 14, words, wide - px(28) - label_w));
            }
            if (star) {
                text(d, Face::Regular, 13, p + ImVec2(px(14), px(111)), c.dim, fitted(Face::Regular, 13, under, wide - px(28)));
            }
            p.y += px(126 + (star ? 24 : 0));
        }
        // Its ROM set (only when installed)
        if (slot.has_program()) {
            launcher::FileCheck file;
            {
                std::lock_guard<std::mutex> lock(a->mutex_);
                file = slot.file;
            }
            const bool none = slot.file_path.empty(), bad = !none && !slot.checking && !file.usable();
            const std::string set = wanted(slot);
            const std::string words = slot.checking ? std::string(Tr("Checking…")) : none ? (set.empty() ? std::string(Tr("None")) : TrFormat("Needs {}", {set})) : std::filesystem::path(slot.file_path).filename().u8string();
            // (with none, or one that can't be used, Choose ROM set is the panel's main button)
            const bool change = !none && !bad;
            const char *change_label = Tr("Change…");
            const float bw = button_width(change_label), tw = wide - px(28) - (change ? bw + px(14) : 0), tall = std::max(px(66), measure(Face::Regular, 13.5f, words, tw).y + px(50));
            section(Tr("ROM set"), tall);
            text(d, Face::Regular, 13.5f, p + ImVec2(px(14), px(36)), none || bad ? c.warn : c.soft, words, tw);
            if (change && button("##rom", change_label, p + ImVec2(wide - bw - px(14), px(13)), false, 40, nullptr, 0, !slot.checking && !slot.game.running()).pressed) {
                choose_rom(which);
            }
            p.y += tall + px(4);
        }
        std::vector<size_t> more;
        for (const std::string &series : split(one.series)) {
            for (size_t other = 0; other < a->slots_.size(); other++) {
                const auto has = split(e(other).series);
                if (other != base && top(other) && std::find(has.begin(), has.end(), series) != has.end() && std::find(more.begin(), more.end(), other) == more.end()) {
                    more.push_back(other);
                }
            }
        }
        std::stable_sort(more.begin(), more.end(), [&](size_t x, size_t y) { return std::string(e(x).year) < e(y).year; });
        if (!more.empty()) {
            p.y = shelf(TrFormat("More {}", {split(one.series).front()}).c_str(), more, p, wide, px(136));
        }
        room_to(p.y + px(12));
        outside();
    }
    void say(const std::string &words) {
        said = words;
        said_at = ImGui::GetTime();
    }
    // What was said last, at the foot of the window, for a few seconds
    void toast(ImVec2 at, ImVec2 box) {
        if (!a->cover_said_.empty()) {
            say(a->cover_said_);
            a->cover_said_.clear();
        }
        if (said.empty() || ImGui::GetTime() > said_at + 5) {
            said.clear();
            return;
        }
        const std::string words = fitted(Face::Medium, 14.5f, said, box.x - px(80));
        const ImVec2 room(measure(Face::Medium, 14.5f, words).x + px(40), px(42)), from(at.x + (box.x - room.x) / 2, at.y - room.y - px(12));
        ImDrawList *over = ImGui::GetForegroundDrawList();
        over->AddRectFilled(from, from + room, c.ink, px(21));
        text(over, Face::Medium, 14.5f, from + ImVec2(px(20), px(12)), dark ? c.onhot : IM_COL32_WHITE, words);
        ui::request_frames(2);
    }

    void set_version(size_t base, size_t which) {
        a->search_choice_.erase(a->slots_[base]->id);
        a->prefs_.set("games", "version." + a->slots_[base]->id, a->slots_[which]->id);
        a->prefs_.save();
    }

    float replays_wide = 0; // (its list's, as last drawn: less where it has a scroll bar)
    void replays(ImVec2 at, ImVec2 box) {
        // (the row that turns the pages stays at the foot, the list scrolls over it)
        const float room = replays_wide > 0 ? std::min(replays_wide, box.x - px(56)) : std::min(box.x - px(56), px(900)), row = ui::pages_height(a->replays_total_, room);
        const float foot = row > 0 ? row + px(26) : 0;
        const ImVec2 below = at + ImVec2(0, box.y - foot);
        const auto pages = [&] {
            if (foot > 0) {
                d->AddLine(below + ImVec2(px(28), 0), below + ImVec2(px(28) + room, 0), ui::palette().separator, px(1));
                inside("##replays-foot", below, ImVec2(box.x, foot), ImVec2(px(28), px(13)), ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                a->replays_pages(room);
                outside();
            }
        };
        inside("##replays", at, box - ImVec2(0, foot), ImVec2(px(28), px(22)));
        a->saved_look();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float wide = std::min(ImGui::GetContentRegionAvail().x, px(900));
        text(d, Face::Bold, 27, p, c.ink, Tr("Recordings"));
        ImGui::SetCursorScreenPos(p + ImVec2(0, px(46)));
        if (a->saved_known_ && std::none_of(a->saved_.replays.begin(), a->saved_.replays.end(), [&](const auto &one) { return a->saved_shown(one.slot); })) {
            a->replays_total_ = 0;
            const ImVec2 middle = at + box / 2 - ImVec2(0, px(40));
            icon(d, mare::kReplay, middle, px(56), c.dim, 1.6f);
            const char *head = Tr("No recordings yet");
            const char *under = Tr("Turn on Save all recordings in a game's menu, under Recordings.");
            const float room = box.x - px(56);
            text(d, Face::Bold, 20, middle + ImVec2(-measure(Face::Bold, 20, head).x / 2, px(46)), c.ink, head);
            const ImVec2 line = measure(Face::Regular, 15, under, room);
            text(d, Face::Regular, 15, middle + ImVec2(-line.x / 2, px(78)), c.soft, under, room);
            focus_replays = false;
            outside();
            return;
        }
        if (focus_replays) { // (Right, from the rail)
            ImGui::SetScrollY(0);
            ui::focus_next_item();
            focus_replays = false;
        }
        layout::sections().untitled = Tr("Recordings"); // (App's own heading, left out: the page has its title)
        replays_wide = wide;
        a->replays_card(wide, false);
        layout::sections().untitled.clear();
        layout::sections().all.clear();
        if (!a->saved_game_.empty()) {
            const ImVec2 under = ImGui::GetCursorScreenPos() + ImVec2(0, px(14));
            if (link("##every", Tr("Show every game's"), under)) {
                a->saved_game_.clear();
            }
            room_to(under.y + px(30));
        }
        outside();
        pages();
    }

    bool focus_replays = false;
    std::string ring_rail; // (the rail's place the ring is on: ring_log)
    // From what is to its right, the ring comes to the rail at the place shown, not at the one level with it
    static bool to_rail(float right) {
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        return g.NavMoveScoringItems && g.NavMoveDir == ImGuiDir_Left && g.NavWindow && ImGui::WindowRectRelToAbs(g.NavWindow, g.NavWindow->NavRectRel[g.NavLayer]).GetCenter().x >= right;
    }
    struct Way { // (a place in the left menu)
        std::string id, name;
        const mare::Icon *what;
        Place to;
        Page page;
        std::string list; // (a collection or view the player pinned)
    };
    static constexpr int kRailTop = 2; // (over the pinned ones)
    std::vector<Way> rail_ways() const {
        std::vector<Way> ways = {{"##mine", Tr("Games"), &mare::kPad, Place::Mine, Page::Library, ""},
                                 {"##collections", Tr("Groups"), &mare::kStack, Place::Collections, Page::Library, ""}};
        for (const Group &one : groups()) {
            if (one.built && built_pinned(*one.built)) {
                ways.push_back({std::string("##") + one.built->key, Tr(one.built->name), &mare::kStack, one.built->place, Page::Library, one.id});
            } else if (one.list && one.list->rail) {
                ways.push_back({"##" + one.id, one.list->name, &mare::kStack, Place::List, Page::Library, one.id});
            }
        }
        ways.push_back({"##replays", Tr("Recordings"), &mare::kReplay, Place::Replays, Page::Library, ""});
        ways.push_back({"##online", Tr("Online"), &mare::kNet, Place::Mine, Page::Online, ""});
        ways.push_back({"##settings", Tr("Settings"), &mare::kCog, Place::Mine, Page::Features, ""});
        return ways;
    }
    void go_way(const Way &one) {
        if (one.page == Page::Features) {
            open_settings(kGeneral);
        } else if (one.page != Page::Library) {
            show_page(one.page);
        } else if (one.to == Place::List) {
            show_list(one.list);
        } else {
            go(one.to);
        }
        a->focus_page_ = false;
    }
    // A pinned one's name: too long for its place it ends in "…", and scrolls while the ring or the mouse is on it, as a long
    // name in the games' menu does (DrawMarquee's times: a second still at each end)
    std::string pin_on;
    double pin_since = 0;
    void pin_name(const Way &one, ImVec2 at, float wide, bool live, ImU32 ink) {
        const float full = measure(Face::Medium, 11, one.name).x, more = full - wide;
        if (live && pin_on != one.id) {
            pin_on = one.id;
            pin_since = ImGui::GetTime();
        } else if (!live && pin_on == one.id) {
            pin_on.clear();
        }
        if (more <= 0 || !live) {
            const std::string words = fitted(Face::Medium, 11, one.name, wide);
            text(d, Face::Medium, 11, at + ImVec2((wide - measure(Face::Medium, 11, words).x) / 2, 0), ink, words);
            return;
        }
        constexpr double kStill = 1;
        const double travel = more / px(24), t = std::fmod(ImGui::GetTime() - pin_since, 2 * kStill + travel);
        d->PushClipRect(at - ImVec2(0, px(2)), at + ImVec2(wide, px(17)), true);
        text(d, Face::Medium, 11, at - ImVec2(more * static_cast<float>(std::clamp((t - kStill) / travel, 0.0, 1.0)), 0), ink, one.name);
        d->PopClipRect();
        ui::request_frames(2);
    }
    void rail(ImVec2 at, ImVec2 box) {
        ring_rail.clear();
        d->AddRectFilled(at, at + box, c.rail, px(20));
        const Page page = a->page_ ? a->own_page(a->page_) : Page::Library;
        const bool coming = page != Page::Title && to_rail(at.x + box.x); // (a game's page has no place here)
        const std::vector<Way> ways = rail_ways();
        const auto shown_now = [&](const Way &one) { return one.page == Page::Features ? settings_on() : one.page != Page::Library ? page == one.page : page == Page::Library && place == one.to && (one.to != Place::List || one.list == list_id); };
        // (a group open that is not pinned: its place is Groups)
        const bool pinned = std::any_of(ways.begin(), ways.end(), [&](const Way &one) { return shown_now(one); });
        const int count = static_cast<int>(std::count_if(ways.begin(), ways.end(), [](const Way &one) { return one.list.empty(); }));
        // (and smaller to leave room for a pinned one: the same 28 and pin_h as middle_h below)
        const bool pins_too = static_cast<int>(ways.size()) > count;
        const bool tight = box.y < (pins_too ? px(59) * static_cast<float>(count) + px(28) + px(70) : px(60) * static_cast<float>(count) + px(20));
        // (a low window with a strip over it: smaller still, never over one another)
        const float step = std::min(px(tight ? 47 : 59), (box.y - px(20)) / static_cast<float>(count)), side = step - px(tight ? 5 : 9);
        const float middle_y = at.y + px(12) + step * kRailTop, middle_h = box.y - px(24) - step * static_cast<float>(count) - px(4), pin_h = px(70);
        const auto place_of = [&](const Way &one, const ImVec2 b, const ImVec2 area) {
            const bool on = shown_now(one) || (!pinned && page == Page::Library && group_open() && one.to == Place::Collections);
            const Hit h = hit(one.id.c_str(), b, area, 17, on || !coming);
            const bool moved = !one.list.empty() && drag_group(one.list, true, b);
            if (!one.list.empty() && dragging(true)) {
                drag_past(one.list, b, area);
            }
            const int first_drawn = d->VtxBuffer.Size;
            if (h.nav) {
                ring_rail = one.id.substr(2);
            }
            if (focus_rail && on) {
                ui::focus_item();
                focus_rail = false;
            }
            d->AddRectFilled(b, b + area, on || h.hovered ? c.btn : c.tile, px(17));
            if (on) {
                d->AddRectFilled(ImVec2(at.x, b.y + area.y * .22f), ImVec2(at.x + px(5), b.y + area.y * .78f), c.dark ? IM_COL32_WHITE : c.hot, px(4), ImDrawFlags_RoundCornersRight);
            }
            if (h.nav && (a->page_ || place == Place::Replays) && right_pressed()) {
                (!a->page_ ? focus_replays : beside ? focus_part : a->focus_page_) = true;
                ui::request_frames(3);
            }
            if (!one.list.empty()) {
                pile(one.to == Place::List ? games_of(one.list) : built_games(one.to), b + ImVec2(px(9), px(7)), ImVec2(area.x - px(18), px(36)));
                pin_name(one, b + ImVec2(px(4), px(47)), area.x - px(8), h.hovered || h.nav, on ? c.ink : c.soft);
                if (right_click(ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(b, b + area))) {
                    ask_list_menu(one.list, ImGui::GetIO().MousePos);
                } else if (menu_pressed(h)) {
                    ask_list_menu(one.list, b + ImVec2(area.x + px(8), 0));
                    return;
                }
            } else {
                icon(d, *one.what, b + area / 2, std::min(px(24), area.x * .7f), on ? c.hot : h.hovered ? c.ink : c.soft);
            }
            if (moved) {
                faint(first_drawn);
                return;
            }
            const ImVec2 beside = b + ImVec2(area.x + px(12), area.y / 2); // (not over the next tab)
            hint(h, one.name.c_str(), &beside);
            if (h.pressed) {
                go_way(one);
            }
        };
        int top_n = 0, low_n = 0;
        const int pins = static_cast<int>(ways.size()) - count, low = count - kRailTop;
        bool strip = false;
        std::map<std::string, ImVec2> pins_at;
        for (const Way &one : ways) {
            if (one.list.empty()) {
                if (strip) {
                    if (dragging(true)) {
                        drag_scroll();
                    }
                    outside();
                    strip = false;
                }
                const float y = top_n < kRailTop ? at.y + px(12) + step * static_cast<float>(top_n) : at.y + box.y - px(12) - side - step * static_cast<float>(low - 1 - low_n);
                (top_n < kRailTop ? top_n : low_n)++;
                place_of(one, ImVec2(at.x + (box.x - side) / 2, y), ImVec2(side, side));
            } else if (middle_h >= pin_h || strip) { // (the player's own, between them: they scroll)
                if (!strip) {
                    d->AddLine(ImVec2(at.x + px(20), middle_y), ImVec2(at.x + box.x - px(20), middle_y), c.line);
                    inside("##pins", ImVec2(at.x + px(5), middle_y + px(1)), ImVec2(box.x - px(10), std::min(middle_h, pin_h * static_cast<float>(pins) + px(6))), ImVec2(px(4), px(5)), ImGuiWindowFlags_NoScrollbar);
                    strip = true;
                }
                const ImVec2 from = ImGui::GetCursorScreenPos();
                place_of(one, from, ImVec2(box.x - px(18), pin_h - px(6)));
                pins_at[one.list] = from;
                ImGui::SetCursorScreenPos(from + ImVec2(0, pin_h));
                focus_part = false;
            }
        }
        if (dragging(true)) {
            const float pin_w = box.x - px(18);
            const auto held = std::find_if(ways.begin(), ways.end(), [&](const Way &one) { return one.list == dragged.id; });
            if (held != ways.end()) {
                ImDrawList *under = std::exchange(d, ImGui::GetForegroundDrawList());
                const ImVec2 b = ImGui::GetIO().MousePos - dragged.held, area(pin_w, pin_h - px(6));
                d->AddRectFilled(b, b + area, c.btn, px(17));
                d->AddRect(b, b + area, c.hot, px(17), px(2));
                pile(held->to == Place::List ? games_of(held->list) : built_games(held->to), b + ImVec2(px(9), px(7)), ImVec2(area.x - px(18), px(36)));
                const std::string words = fitted(Face::Medium, 11, held->name, area.x - px(8));
                text(d, Face::Medium, 11, b + ImVec2((area.x - measure(Face::Medium, 11, words).x) / 2, px(47)), c.ink, words);
                d = under;
            }
            // (over the one held, which covers most of the menu's width)
            const auto mark = pins_at.find(dragged.other);
            if (mark != pins_at.end() && dragged.other != dragged.id) {
                // (an end scrolled out of sight is where it will be scrolled to)
                const float y = std::clamp(mark->second.y + (dragged.after ? pin_h - px(3) : -px(3)), middle_y + px(3), middle_y + middle_h);
                ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(mark->second.x, y - px(1.5f)), ImVec2(mark->second.x + pin_w, y + px(1.5f)), c.hot, px(2));
            }
            drag_end(true);
        }
        focus_rail = false;
    }

    static constexpr const char *kDiscord = "https://discord.gg/cyVJBEgvbE";
    bool discord_shown() const { return pref("discord") != "0"; }
    void head(ImVec2 at, ImVec2 box) {
        const Hit logo = hit("##logo", at + ImVec2(px(16), px(6)), ImVec2(px(128), px(46)), 10, false);
        if (logo.pressed) {
            go(Place::Mine);
        }
        mare::logo(d, at + ImVec2(px(20), px(6)), px(48));
        {
            // (what the letters stand for, a word a line)
            const std::pair<const char *, const char *> words[] = {{"M", "ultiple"}, {"A", "rcade"}, {"RE", "comp"}};
            float y = at.y + px(7);
            for (const auto &[bold, rest] : words) {
                const float x = at.x + px(77);
                text(d, Face::Regular, 12, ImVec2(x + text(d, Face::Bold, 12, ImVec2(x, y), c.ink, bold), y), c.soft, rest);
                y += px(15);
            }
        }
        // Where the players talk, beside it (Settings can hide it)
        float taken = at.x + px(152); // (where the search may start)
        if (discord_shown()) {
            const char *join = Tr("Join Discord");
            const ImVec2 link(at.x + px(152), at.y + px(13)), link_box(measure(Face::Medium, 14, join).x + px(26), px(34));
            const Hit discord = hit("##join-discord", link, link_box, 17);
            d->AddRectFilled(link, link + link_box, discord.hovered ? c.btn : c.tile, px(17));
            text(d, Face::Medium, 14, link + ImVec2(px(13), px(8)), discord.hovered ? c.ink : c.soft, join);
            if (discord.pressed && a->interactive_) {
                launcher::open_outside(kDiscord);
            }
            taken = link.x + link_box.x + px(14);
        }
        // The search, over every game
        const float wide = std::clamp(box.x - px(460), px(160), px(560));
        const ImVec2 s(std::max(taken, at.x + (box.x - wide) / 2), at.y + px(9));
        d->AddRectFilled(s, s + ImVec2(wide, px(42)), ui::mix(c.card, c.ground, .1f), px(21));
        icon(d, mare::kSearch, s + ImVec2(px(25), px(21)), px(20), c.dim);
        ImGui::SetCursorScreenPos(s + ImVec2(px(46), px(12)));
        ImGui::PushFont(mare::face(Face::Regular), 15.5f * mare::kEm);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, c.dim);
        ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32(0, 0, 0, 0));
        const float input_width = wide - px(110);
        const char *hint = Tr("Search titles, developers, genres");
        if (measure(Face::Regular, 15.5f, hint).x + 2 * ImGui::GetStyle().FramePadding.x > input_width) {
            hint = Tr("Search");
        }
        ImGui::SetNextItemWidth(input_width);
        if (focus_search) {
            ImGui::SetKeyboardFocusHere();
            focus_search = false;
        }
        if (ImGui::InputTextWithHint("##search", hint, search, sizeof search, ImGuiInputTextFlags_EscapeClearsAll) && search[0]) {
            if (a->page_ || !games_place(place)) {
                go(Place::Mine);
            }
        }
        const bool typing = ImGui::IsItemActive(), searched = ImGui::IsItemFocused();
        ImGui::PopStyleColor(3);
        ImGui::PopFont();
        if (typing || (searched && ui::focus_shown())) {
            d->AddRect(s, s + ImVec2(wide, px(42)), c.hot, px(21), px(2));
        }
        if (search[0]) {
            if (icon_button("##no-search", mare::kCross, s + ImVec2(wide - px(37), px(5)), Tr("Clear"), false, 32).pressed) {
                search[0] = 0;
            }
        } else {
#ifdef __APPLE__
            const char *key = "Cmd K";
#else
            const char *key = "Ctrl K";
#endif
            const float kw = measure(Face::Medium, 12, key).x + px(14);
            const ImVec2 k = s + ImVec2(wide - kw - px(10), px(10));
            d->AddRectFilled(k, k + ImVec2(kw, px(22)), c.btn, px(6));
            text(d, Face::Medium, 12, k + ImVec2(px(7), px(4)), c.dim, key);
        }
        const float x = at.x + box.x - px(16) - px(42);
        if (icon_button("##big", mare::kTv, ImVec2(x - px(50), at.y + px(9)), Tr("Big Picture")).pressed) {
            a->open_big_picture();
        }
        const ImVec2 cross(x, at.y + px(9));
        const Hit close = hit("##close", cross, ImVec2(px(42), px(42)), 13);
        close_mark(close, cross, px(42), px(13));
        if (close.pressed) {
            a->close_launcher();
        }
    }

    // ---- Settings, and the list beside the launcher's own pages

#include "settings_page.inc"
#include "words_card.inc"

    // A column of the window (the rail, a list, the pages, the details): up and down stay in the one the ring is in, then go
    // to what is over or under them all. Dear ImGui's search takes the nearest, which can be in the next column.
    struct Column {
        bool shut = false;
        // `others`: from the head only into the column under the ring (not when the main one is empty)
        Column(ImVec2 at, ImVec2 box, bool others) {
            const ImGuiContext &g = *ImGui::GetCurrentContext();
            if (g.NavMoveScoringItems && (g.NavMoveDir == ImGuiDir_Up || g.NavMoveDir == ImGuiDir_Down) && g.OpenPopupStack.empty() && g.NavWindow && g.NavLayer == ImGuiNavLayer_Main) {
                const ImVec2 ring = ImGui::WindowRectRelToAbs(g.NavWindow, g.NavWindow->NavRectRel[g.NavLayer]).GetCenter();
                shut = (others || (ring.y >= at.y && ring.y < at.y + box.y)) && (ring.x < at.x || ring.x >= at.x + box.x);
            }
            if (shut) {
                ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
            }
        }
        ~Column() {
            if (shut) {
                ImGui::PopItemFlag();
            }
        }
        Column(const Column &) = delete;
        Column &operator=(const Column &) = delete;
    };
    // The list the ring is in, when up or down is pressed and it has more to show that way: the head is not to be
    // reached before its end. With nothing more for the ring in it, it scrolls (list_scroll, when all is drawn)
    ImGuiWindow *list_on = nullptr;
    void list_more() {
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        list_on = nullptr;
        if (!g.NavMoveScoringItems || (g.NavMoveDir != ImGuiDir_Up && g.NavMoveDir != ImGuiDir_Down) || !g.OpenPopupStack.empty() || !g.NavWindow || g.NavLayer != ImGuiNavLayer_Main ||
            g.NavWindow == g.NavWindow->RootWindow || g.NavWindow->RootWindow != ImGui::GetCurrentWindow()) {
            return;
        }
        ImGuiWindow *list = g.NavWindow;
        while (list->ParentWindow != list->RootWindow) {
            list = list->ParentWindow;
        }
        if (g.NavMoveDir == ImGuiDir_Up ? list->Scroll.y > 1 : list->Scroll.y < list->ScrollMax.y - 1) {
            list_on = list;
        }
    }
    void list_scroll() {
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        if (list_on && g.NavMoveScoringItems && !g.NavMoveResultLocal.ID && !g.NavMoveResultLocalVisible.ID && !g.NavMoveResultOther.ID) {
            const float by = list_on->InnerRect.GetHeight() * .4f;
            ImGui::SetScrollY(list_on, std::clamp(list_on->Scroll.y + (g.NavMoveDir == ImGuiDir_Up ? -by : by), 0.0f, list_on->ScrollMax.y));
            ui::request_frames(3);
        }
    }
    // Right, from the rail or the filters, with no game level with it: to the game chosen (Home: Play), never past
    // the games to the details
    bool right_from_side = false;
    void side_right(float main_x) {
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        right_from_side = !a->page_ && g.NavMoveScoringItems && g.NavMoveDir == ImGuiDir_Right && g.OpenPopupStack.empty() && g.NavWindow && g.NavLayer == ImGuiNavLayer_Main &&
                          ImGui::WindowRectRelToAbs(g.NavWindow, g.NavWindow->NavRectRel[g.NavLayer]).GetCenter().x < main_x;
    }
    // Right from the last game of a row (`edge`: where the games end) into the panel, and left from the panel to the game
    // chosen: Dear ImGui's own search only finds what is level
    ImGuiWindow *panel = nullptr;
    bool focus_panel = false;
    void panel_ways(ImVec2 main_at, ImVec2 main, bool list_place) {
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        if (!panel || !g.NavMoveScoringItems || (g.NavMoveDir != ImGuiDir_Right && g.NavMoveDir != ImGuiDir_Left) || !g.OpenPopupStack.empty() || !g.NavWindow || g.NavLayer != ImGuiNavLayer_Main) {
            return;
        }
        const float edge = main_at.x + main.x;
        const auto in_panel = [&](const ImGuiWindow *window, const ImRect &box) {
            for (const ImGuiWindow *w = window; w; w = w->ParentWindow) {
                if (w == panel) {
                    return true;
                }
            }
            return window == window->RootWindow && box.GetCenter().x >= edge;
        };
        const ImRect ring = ImGui::WindowRectRelToAbs(g.NavWindow, g.NavWindow->NavRectRel[g.NavLayer]);
        const ImVec2 centre = ring.GetCenter();
        if (centre.y < main_at.y || centre.y >= main_at.y + main.y) {
            return;
        }
        const bool from_panel = in_panel(g.NavWindow, ring), right = g.NavMoveDir == ImGuiDir_Right;
        if (from_panel == right || (right && centre.x < main_at.x)) {
            return;
        }
        for (const ImGuiNavItemData *found : {&g.NavMoveResultLocal, &g.NavMoveResultLocalVisible, &g.NavMoveResultOther}) {
            if (found->ID && in_panel(found->Window, ImGui::WindowRectRelToAbs(found->Window, found->RectRel)) == from_panel) {
                return; // (there is something next to it on its own side)
            }
        }
        if (right) {
            focus_panel = details_top = true;
        } else if (list_place) {
            ring_start = 1;
            enter_frames = 3;
        } else {
            return;
        }
        ImGui::NavMoveRequestCancel();
        ui::request_frames(4);
    }
    int enter_frames = 0;
    bool ring_strip = true; // (the ring starts on what was played last, where that is shown: the game chosen may be far down)
    void enter() {
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        if (enter_frames && --enter_frames == 0) {
            ring_start = 0; // (there was nothing to go to)
        }
        if (right_from_side && !g.NavMoveResultLocal.ID && !g.NavMoveResultLocalVisible.ID && !g.NavMoveResultOther.ID) {
            ring_start = 1;
            enter_frames = 3;
            ui::request_frames(4);
        }
    }
    // MARE_RING_LOG=1: where the ring goes, a line each time it changes (tools/check_rail.py)
    void ring_log(float under_head, float page_x) {
        static const bool on = getenv("MARE_RING_LOG") != nullptr;
        const ImGuiContext &g = *ImGui::GetCurrentContext();
        if (!on || !ui::focus_shown() || !g.NavId || !g.NavWindow) {
            return;
        }
        static std::string last;
        const ImVec2 ring = ImGui::WindowRectRelToAbs(g.NavWindow, g.NavWindow->NavRectRel[g.NavLayer]).GetCenter();
        if (ring_rail.empty() && ring.y >= under_head && ring.x < ImGui::GetMainViewport()->Pos.x + px(92)) {
            return; // (just come to the rail: named by the next frame)
        }
        const std::string now = !ring_rail.empty() ? "rail " + ring_rail : ring.y < under_head ? "head" : ring.x < page_x ? "side" : "page";
        const std::string line = now + " " + std::to_string(a->page_) + "/" + std::to_string(static_cast<int>(place)) + " " + std::to_string(g.NavId) + (a->page_ && settings_on() ? std::string(" ") + kParts[settings_part()] : "");
        if (line != last) {
            last = line;
            fprintf(stderr, "ring %s\n", line.c_str());
        }
    }
    int main_items = 0, main_had = 0; // (what the ring can go to in the main column: this frame so far, and the last)
    // Where the ring starts, before anything was pressed or back from Big Picture: what was played last, or the game chosen
    // (a few frames in: Dear ImGui puts it on the window's first box, the search, when the window appears)
    int ring_start = 4;
    bool ring_seen = false; // (back from Big Picture with a gamepad: shown at once)
    size_t ring_game() const {
        return listed.empty() || std::find(listed.begin(), listed.end(), pick) != listed.end() ? pick : listed.front();
    }
    void start_here() {
        if (ring_start && --ring_start == 0) {
            ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
            if (enter_frames || ring_seen) {
                ui::show_focus();
            }
            ring_seen = false;
            ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
        }
    }

    // Right, from the rail or the list beside a page: into what is next to it (Dear ImGui's own search only finds what is level)
    static bool right_pressed() {
        const bool pressed = ui::focus_shown() && (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadLStickRight, false));
        if (pressed) {
            ImGui::NavMoveRequestCancel(); // (or its find is where the ring ends up)
        }
        return pressed;
    }
    bool beside = false; // (that list is shown)

    // What is on a page, at its left: its headings, each going to its cards; with Settings, its three parts over them
    void page_lists(ImVec2 at) { // (the game's page: its collections)
        size_t which = SIZE_MAX;
        a->own_page(a->page_, &which);
        if (which < a->slots_.size() && icon_button("##lists", mare::kStack, at, Tr("Collections")).pressed) {
            const size_t base = a->mod_base(which);
            ask_game_menu({base == std::string::npos ? which : base}, at + ImVec2(0, px(48)));
        }
    }
    // What is on a page, at its left: its headings, each going to its cards; with Settings, its parts over them
    void sections_pane(ImVec2 at, ImVec2 box) {
        d->AddRectFilled(at, at + box, c.pane, px(20));
        const Page page = a->own_page(a->page_);
        const bool parts = settings_on();
        const char *title = parts ? Tr("Settings") : page == Page::Online ? Tr("Online") : Tr("Game");
        float x = at.x + px(18);
        if (page == Page::Title) {
            if (icon_button("##back", mare::kLeft, at + ImVec2(px(10), px(11)), Tr("Back to the games")).pressed) {
                a->page_ = 0;
            }
            x += px(44);
            page_lists(at + ImVec2(box.x - px(52), px(11)));
        }
        if (!flow_on) { // (Big Picture has it over the page)
            text(d, Face::Bold, 18, ImVec2(x, at.y + px(21)), c.ink, title);
        }
        const float under = px(flow_on ? 4 : 62);
        inside("##sections", at + ImVec2(0, under), box - ImVec2(0, under + px(8)), ImVec2(px(10), px(flow_on ? 8 : 0)));
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float wide = ImGui::GetContentRegionAvail().x;
        const layout::Sections &those = layout::sections();
        // (the one at the page's top; at its end, the one asked for, which may not get that far up)
        std::string now;
        for (const layout::Section &one : those.all) {
            if (now.empty() || one.y <= those.scroll + px(60)) {
                now = one.name;
            }
        }
        if (!section_asked.empty() && (those.end || now == section_asked)) {
            now = section_asked;
        } else if (ImGui::GetFrameCount() > section_frame + 4) { // (the page takes a frame or two to get there)
            section_asked.clear();
        } else {
            now = section_asked;
        }
        const auto headings = [&] {
            for (size_t n = 0; n < those.all.size(); n++) {
                ImGui::PushID(static_cast<int>(n));
                const std::string &name = those.all[n].name;
                const bool on = name == now;
                const Hit h = hit("##section", p, ImVec2(wide, px(34)), 9);
                if (focus_part && !parts) {
                    ui::focus_item();
                    focus_part = false;
                }
                if (on || h.hovered) {
                    d->AddRectFilled(p, p + ImVec2(wide, px(34)), on ? c.tile : ui::fade(c.tile, .5f), px(9));
                }
                text(d, on ? Face::Medium : Face::Regular, 14, p + ImVec2(px(parts ? 44 : 12), px(9)), on ? c.ink : c.soft, fitted(Face::Medium, 14, name, wide - px(parts ? 52 : 20)));
                if (h.pressed || (h.nav && right_pressed())) {
                    layout::sections().wanted = section_asked = name;
                    section_frame = ImGui::GetFrameCount();
                }
                p.y += px(37);
                ImGui::PopID();
            }
        };
        if (!parts) {
            headings();
        } else {
            const mare::Icon *icons[kPartCount] = {&mare::kCog, &mare::kSliders, &mare::kPad, &mare::kPicture, &mare::kFolder, &mare::kNote};
            const int part = settings_part();
            for (int n = 0; n < kPartCount; n++) {
                ImGui::PushID(100 + n);
                const Hit h = hit("##part", p, ImVec2(wide, px(42)), 12);
                if (focus_part && n == part) {
                    ui::focus_item();
                    focus_part = false;
                }
                d->AddRectFilled(p, p + ImVec2(wide, px(42)), ui::fade(c.btn, n == part ? 1 : h.hovered ? .4f : 0), px(12));
                icon(d, *icons[n], p + ImVec2(px(22), px(21)), px(20), n == part ? c.hot : c.soft);
                text(d, Face::Bold, 14.5f, p + ImVec2(px(44), px(12.5f)), c.ink, Tr(kParts[n]));
                ImGui::PopID();
                p.y += px(48);
                if (n == part) {
                    headings();
                    p.y += px(8);
                }
                if (h.nav && right_pressed() && n == part) {
                    a->focus_page_ = true;
                }
                if (h.pressed && n != part) {
                    open_settings(n);
                    break; // (the headings are the other part's from the next frame on)
                }
            }
        }
        room_to(p.y);
        outside();
    }
    // ... where there is no room for it: Settings' parts in a row, and the way back from a game's page
    void sections_row(ImVec2 at) {
        if (a->own_page(a->page_) == Page::Title) {
            if (icon_button("##back", mare::kLeft, at + ImVec2(px(14), px(12)), Tr("Back to the games")).pressed) {
                a->page_ = 0;
            }
            page_lists(at + ImVec2(px(64), px(12)));
        }
        if (settings_on()) {
            std::vector<std::string> names;
            for (const char *name : kParts) {
                names.push_back(Tr(name));
            }
            int part = settings_part();
            ImGui::SetCursorScreenPos(at + ImVec2(px(24), px(14)));
            if (ui::dropdown("##settings-part", names, part, 280)) {
                open_settings(part);
                focus_part = false;
            }
        }
    }

    // The top of a game's own page: its picture, its name and facts, and Play
    bool game_head(size_t which, float width) {
        size_t base = which;
        if (const size_t of = a->mod_base(which); of != std::string::npos) {
            base = of;
        }
        d = ImGui::GetWindowDrawList();
        const Entry &one = e(which);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 cover(px(150), px(200));
        art(base, p, cover, px(14));
        const float x = cover.x + px(24), room = width - x;
        ImGui::SetCursorScreenPos(p + ImVec2(x, 0));
        ImGui::BeginGroup();
        ui::text(a->slots_[which]->name.c_str(), ui::Font::Semibold, ui::size::kHeading, c.ink, room);
        ui::gap(6);
        std::string facts;
        for (const std::string &fact : {std::string(one.year), split(one.makers).empty() ? std::string() : split(one.makers).front(), std::string(one.board), std::string(one.genre)}) {
            facts += fact.empty() ? "" : (facts.empty() ? "" : "  ·  ") + fact;
        }
        ui::text(facts.c_str(), ui::Font::Medium, ui::size::kBody, c.soft, room);
        ui::gap(18);
        const bool can = a->play_button(which, room);
        if (!usable(which) && !checking(which)) { // (which set it wants)
            ui::gap(16);
            ui::text(a->slots_[which]->about->fileIntro().c_str(), ui::Font::Regular, ui::size::kDetail, c.soft, std::min(room, px(620)));
        }
        ImGui::EndGroup();
        const float bottom = std::max(ImGui::GetItemRectMax().y, p.y + cover.y);
        ImGui::SetCursorScreenPos(ImVec2(p.x, bottom));
        ImGui::Dummy(ImVec2(width, 0));
        return can;
    }

    // Settings' first part: how the launcher looks, and everything else that is its own
    const Accuracy *accuracy(size_t which) const { // (its own, else its game's)
        for (const std::string &id : {a->slots_[which]->id, std::string(e(which).id)}) {
            for (const Accuracy &one : kAccuracy) {
                if (id == one.id) {
                    return &one;
                }
            }
        }
        static const Accuracy nothing{"", {false, "", false}, {false, "", false}, {false, "", false}}; // (no record of any)
        return &nothing;
    }
    // On a game's page: the same in full
    void game_measured(size_t which, float width) {
        const Accuracy *held = accuracy(which);
        ui::gap(36);
        layout::section(Tr("Measured against"));
        ui::gap(10);
        layout::Card card(width);
        for (int n = 0; n < 3; n++) {
            if (n) {
                layout::inset_separator(width);
            }
            const Held &one = held->of(n);
            const HeldWord &word = held_word(one);
            std::string words = Tr(word.means);
            if (std::string(one.what) == "documents") { // (nothing was compared)
                words += one.partly ? std::string(" ") + Tr("Part of it has not even that.") : "";
            } else if (*one.what) {
                words += std::string(" ") + (one.itself ? Tr("This game itself was compared.") : Tr("Only the chips it shares with other games were compared, not this game itself."));
                words += one.partly ? std::string(" ") + Tr("Part of it has been held against nothing.") : "";
            }
            layout::row(width, (std::string(Tr(kHeldParts[n])) + ": " + Tr(word.name)).c_str(), words.c_str(), 0, 0, [] {});
        }
        card.end();
    }
    // ---- the window

    // The Background setting, as launcher.ini has it (nothing: Rising)
    static constexpr const char *kMoves[] = {"rising", "falling", "bouncing", "still", "off"};
    void read_motion() {
        const std::string kept = pref("shapes");
        still = kept == "still";
        no_shapes = kept == "off";
        logos = pref("floating") == "logos";
        motion = kept == "falling" ? mare::Motion::Fall : kept == "bouncing" ? mare::Motion::Bounce : mare::Motion::Rise;
    }

    SDL_Texture *floating_logo() {
        constexpr int kSide = 256;
        if (!floating) {
            std::vector<unsigned> pixels = mare::logo_picture(kSide);
            if (SDL_Surface *surface = SDL_CreateSurfaceFrom(kSide, kSide, SDL_PIXELFORMAT_RGBA32, pixels.data(), kSide * 4)) {
                floating = SDL_CreateTextureFromSurface(SDL_GetRenderer(a->window_), surface);
                SDL_DestroySurface(surface);
            }
            if (floating) {
                SDL_SetTextureBlendMode(floating, SDL_BLENDMODE_BLEND);
                SDL_SetTextureScaleMode(floating, SDL_SCALEMODE_LINEAR);
            }
        }
        return floating;
    }

    void begin(App &app) {
        app.title_head_ = [this](size_t which, float width) { return game_head(which, width); };
        app.title_more_ = [this](size_t which, float width) {
            words_page(which, width);
            game_measured(which, width);
        };
        a = &app;
        entry.assign(app.slots_.size(), &kEntries[0]);
        std::map<std::string, const Entry *> by_id;
        for (const Entry &one : kEntries) {
            by_id[one.id] = &one;
        }
        std::string ids;
        const std::string seen = pref("seen");
        first_visit = seen.empty();
        std::istringstream before(seen);
        std::set<std::string> known;
        for (std::string id; before >> id;) {
            known.insert(id);
        }
        for (size_t which = 0; which < app.slots_.size(); which++) {
            const App::Slot &one = *app.slots_[which];
            auto it = by_id.find(one.id);
            if (it == by_id.end()) {
                it = by_id.find(one.mod_of); // (a mod with no entry of its own: its game's)
            }
            if (it != by_id.end()) {
                entry[which] = it->second;
            }
            if (one.has_program()) {
                ids += one.id + " ";
                if (!first_visit && !known.count(one.id)) {
                    fresh.insert(one.id);
                }
            }
            if (one.id == pref("pick") && top(which)) {
                pick = which;
            }
        }
        if (app.interactive_) {
            keep("seen", ids);
        }
        shown[Place::Recent].sort = 2;
        for (Place where : {Place::Mine, Place::Favorites, Place::Recent}) {
            restore_list(where);
        }
        shown[Place::Mine].in.erase("have"); // (it opens on what can be played)
        shown[Place::Mine].out.erase("have");
        kept.load(app.folder_);
        lists_at = -10;
        read_motion();
        list_look = pref("view") == "list";
        pane = pref("details") != "0"; // (not "pane", an earlier one: the cross set that too, so it says nothing of what was wanted)
        filters = pref("filters") != "0";
        if (const std::string kept = pref("size"); !kept.empty()) {
            size = std::clamp(std::atoi(kept.c_str()), 0, 4);
        }
        const std::string first = pref("open");
        place = first == "favorites" ? Place::Favorites : first == "recent" ? Place::Recent : first == "collections" ? Place::Collections : Place::Mine; // (an earlier version's "home" and "catalog": Games)
        if (first == "online" && !ready && !app.page_) {
            show_page(Page::Online);
        }
        ready = true;
    }
    void colours() {
        const std::string look = pref("look");
        dark = look == "light" ? false : look == "system" ? ui::dark() : true;
        mare::set_colours(dark);
        c = mare::colours();
        palette = {ui::fade(c.ground, 0), c.pane, c.tile, c.ink, c.soft, c.dim, c.line, c.tile, c.btn, c.btn, dark ? c.ink : c.hot, ui::mix(dark ? c.ink : c.hot, c.hot, .25f), c.onhot,
                   c.hot, ui::fade(c.hot, .25f), dark ? mare::rgb(0xff8a80) : mare::rgb(0xb3261e), c.good, IM_COL32(4, 6, 12, 150)};
        ui::set_palette(&palette);
        ImGuiStyle &style = ImGui::GetStyle();
        const auto set = [&](ImGuiCol which, ImU32 colour) { style.Colors[which] = ImGui::ColorConvertU32ToFloat4(colour); };
        set(ImGuiCol_Text, c.ink);
        set(ImGuiCol_WindowBg, c.ground);
        set(ImGuiCol_PopupBg, ui::mix(c.card, c.ground, .15f));
        set(ImGuiCol_Border, c.line);
        set(ImGuiCol_ScrollbarGrab, ui::fade(c.dim, .45f));
        set(ImGuiCol_ScrollbarGrabHovered, c.dim);
        set(ImGuiCol_ScrollbarGrabActive, c.soft);
        set(ImGuiCol_NavCursor, c.hot);
        set(ImGuiCol_ModalWindowDimBg, palette.overlay);
        set(ImGuiCol_TextSelectedBg, ui::fade(c.hot, .4f));
        style.PopupRounding = px(14);
    }

    void wake(App &app) {
        if (!ready || entry.size() != app.slots_.size()) {
            begin(app);
            // (Modern chosen while it was the usual one was kept as an empty value)
            if (app.prefs_.has("launcher", "font") && app.prefs_.get("launcher", "font").empty()) {
                app.set_font("modern");
            }
        }
        colours();
        look_played();
        none_here = true;
        for (size_t which = 0; which < app.slots_.size() && none_here; which++) {
            none_here = !top(which);
        }
        catalog_download_poll();
        if (pick == SIZE_MAX) { // (something in the panel from the start: what was played last, else the first game set up)
            long long most = -1;
            for (size_t which = 0; which < app.slots_.size(); which++) {
                if (top(which) && (owned(which) ? last_played(which) : -1) > most) {
                    most = owned(which) ? last_played(which) : -1;
                    pick = which;
                }
            }
        }
        // (the one the CRT launcher was left on, recomp-common's crt_launcher.cpp: chosen here too)
        if (const std::string id = std::exchange(app.crt_.left_on, std::string()); !id.empty()) {
            for (size_t which = 0; which < app.slots_.size(); which++) {
                if (app.slots_[which]->id == id && own_card(which)) {
                    choose(which);
                }
            }
        }
        if (pick != SIZE_MAX && app.prefs_.get("big_picture", "game") != app.slots_[pick]->id) {
            app.prefs_.set("big_picture", "game", app.slots_[pick]->id); // (the one the CRT launcher opens on)
        }
    }
    // (a screenshot's are still, unless MARE_SHAPES_MOVE is set, for checks: then a thirtieth of a second goes by each frame)
    void backdrop(ImVec2 at, ImVec2 whole) {
        static const bool move = getenv("MARE_SHAPES_MOVE") != nullptr;
        if (!no_shapes) {
            const ImTextureRef logo = ref(logos ? floating_logo() : nullptr);
            mare::shapes(d, at, whole, still || (!a->interactive_ && !move) ? -1 : move ? ImGui::GetFrameCount() / 30.0 : ImGui::GetTime(), motion, logos && floating ? &logo : nullptr);
        }
    }

    // ---- Big Picture

#include "lists.inc"
#include "front_big.inc"
#include "lists_big.inc"
#include "cover_chooser.inc"
#include "catalog_download.inc"

    void frame(App &app) {
        wake(app);
        if (flow_on) { // (back from Big Picture: at the game it was on)
            flow_leave();
            details_top = true;
            ring_start = 4;
            ring_seen = app.big_picture_.pad;
        }
        // The shoulder buttons: the rail's places, one on or back (App's own turn its tabs, which are not here)
        {
            const int page = app.page_;
            app.navigation();
            const int by = (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) ? 1 : 0) - (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) ? 1 : 0);
            if (app.page_ != page && by) {
                app.page_ = page;
                const std::vector<Way> ways = rail_ways();
                const Page now = settings_page_of(page ? app.own_page(page) : Page::Library);
                const int count = static_cast<int>(ways.size());
                int n = 0, collections_at = 0;
                bool there = false;
                for (int i = 0; i < count; i++) {
                    const Way &one = ways[static_cast<size_t>(i)];
                    collections_at = one.to == Place::Collections ? i : collections_at;
                    if (one.page == now && (now != Page::Library || (one.to == place && (place != Place::List || one.list == list_id)))) {
                        n = i;
                        there = true;
                    }
                }
                n = !there && now == Page::Library && group_open() ? collections_at : n;
                go_way(ways[static_cast<size_t>((n + by + count) % count)]);
                focus_part = false;
                focus_rail = true;
                app.focus_page_ = false; // (App's own turn goes into the page)
            }
            if (app.focus_sidebar_) { // (Back: from a page to the games, then to the rail)
                app.focus_sidebar_ = false;
                const bool back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGui::GetIO().ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight, false);
                if (back && !app.page_ && narrow && drawer) {
                    show_details(false); // (what covers the games first)
                } else if (back && !app.page_ && narrow_filters && filters_drawer) {
                    filters_drawer = false;
                } else {
                    if (app.page_ && back) {
                        app.page_ = 0;
                    }
                    focus_rail = ui::focus_shown();
                }
            }
        }
        const ImGuiIO &io = ImGui::GetIO();
        if (app.page_ && app.own_page(app.page_) == Page::Tools) { // (App's Tools tab: in Settings here)
            open_settings(kPictures);
        }
        if ((io.KeyCtrl || io.KeySuper) && (ImGui::IsKeyPressed(ImGuiKey_K, false) || ImGui::IsKeyPressed(ImGuiKey_F, false))) {
            (settings_on() && ImGui::IsKeyPressed(ImGuiKey_F, false) ? focus_settings_search : focus_search) = true;
        }
        const ImGuiViewport *view = ImGui::GetMainViewport();
        const ImVec2 at = view->Pos, whole = view->Size;
        ImGui::SetNextWindowPos(at);
        ImGui::SetNextWindowSize(whole);
        ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
        d = ImGui::GetWindowDrawList();
        // The ground takes the chosen game's system's colour; the shapes drift over it
        const ImU32 system = pick == SIZE_MAX ? c.hot : mare::system_colour(e(pick).family);
        d->AddRectFilled(at, at + whole, ui::mix(c.ground, system, dark ? .13f : .10f));
        d->AddRectFilledMultiColor(at, at + ImVec2(px(260), whole.y), ui::fade(system, .34f), ui::fade(system, 0), ui::fade(system, 0), ui::fade(system, .34f));
        backdrop(at, whole);
        float top_h = px(60);
        list_more();
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, list_on != nullptr);
        head(at, ImVec2(whole.x, top_h));
        ImGui::PopItemFlag();
        // What is new, across the window: the player's files not backed up, or put back; a version to update to; then the
        // maintainer's messages
        const float strips = top_h;
        ImGui::SetCursorScreenPos(at + ImVec2(0, top_h));
        top_h += mare::backup_strip(app, whole.x, [&](const std::string &title, const std::string &detail, const std::function<void()> &dismiss) {
            const float button_wide = px(130);
            return app.notice_strip("backup", whole.x, title, detail, whole.x - button_wide - px(72) >= px(340), button_wide, px(36), [&](ImVec2) {
                if (ui::button(Tr("Dismiss"), ui::Kind::Notice, button_wide / ui::scale())) {
                    dismiss();
                    ui::request_frames(2);
                }
            });
        });
#ifdef LAUNCHER_UPDATE_REPO
        ImGui::SetCursorScreenPos(at + ImVec2(0, top_h));
        top_h += app.update_banner(whole.x);
#ifdef LAUNCHER_MESSAGES_URL
        ImGui::SetCursorScreenPos(at + ImVec2(0, top_h));
        top_h += app.message_banner(whole.x, top_h > strips);
#endif
#endif
        top_h += top_h > strips ? px(8) : 0;
        const float y = at.y + top_h, high = whole.y - top_h - px(8);
        {
            const Column column(ImVec2(at.x + px(8), y), ImVec2(px(84), high), main_had);
            rail(ImVec2(at.x + px(8), y), ImVec2(px(84), high));
        }
        float x = at.x + px(100), right = at.x + whole.x - px(8);
        const bool list_place = app.page_ == 0 && games_place(place);
        const float details_w = std::clamp(whole.x * .235f, px(310), px(410));
        // (the selection first: the details are drawn before the games)
        if (list_place) {
            make_list();
            if (listed.empty()) {
                drawer = false;
            } else {
                choose(ring_game());
            }
        }
        if (open_at > 0) {
            ui::request_frames(2);
            if (ImGui::GetTime() >= open_at) {
                shut = false;
                open_at = 0;
            }
        }
        const bool has_selection = !list_place || !listed.empty();
        const bool has_details = app.page_ == 0 && place != Place::Replays && place != Place::Collections && pick != SIZE_MAX && has_selection;
        narrow = right - x - details_w - px(8) < px(600);
        side_right(x);
        if (narrow && drawer && has_details) {
            const Column column(ImVec2(x, y), ImVec2(right - x, high), true);
            details(ImVec2(x, y), ImVec2(right - x, high));
            right = x;
        } else if (has_details && details_shown() && !narrow) {
            const Column column(ImVec2(right - details_w, y), ImVec2(details_w, high), main_had);
            side_right(x + (list_place && filters && right - details_w - px(8) - x > px(610) ? px(250) : 0));
            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, right_from_side || column.shut);
            details(ImVec2(right - details_w, y), ImVec2(details_w, high));
            ImGui::PopItemFlag();
            right -= details_w + px(8);
        }
        narrow_filters = right - x <= px(610);
        if (!list_place) {
            filters_drawer = false;
        }
        if (list_place && !narrow_filters && filters) {
            const Column column(ImVec2(x, y), ImVec2(px(250), high), main_had);
            filter_pane(ImVec2(x, y), ImVec2(px(250), high));
            x += px(258);
        } else if (list_place && narrow_filters && filters_drawer && right > x) {
            const Column column(ImVec2(x, y), ImVec2(right - x, high), true);
            filter_pane(ImVec2(x, y), ImVec2(right - x, high));
            right = x;
        }
        beside = app.page_ && app.own_page(app.page_) != Page::Online && right - x > px(700); // (Online: one column)
        if (beside) {
            const Column column(ImVec2(x, y), ImVec2(px(250), high), main_had);
            sections_pane(ImVec2(x, y), ImVec2(px(250), high));
            x += px(258);
        }
        const ImVec2 main_at(x, y), main(right - x, high);
        if (main.x > 0) {
            d->AddRectFilled(main_at, main_at + main, c.pane, px(20));
        }
        {
            const Column column(main_at, main, true);
            main_items = app.page_ ? 1 : 0;
            if (main.x <= 0) {
                app.browser();
            } else if (app.page_) {
                // (one of the launcher's own pages, in the main pane)
                const bool row = !beside && (settings_on() || app.own_page(app.page_) == Page::Title);
                if (row) {
                    sections_row(main_at);
                }
                if (app.page_) {
                    const float top = px(row ? 60 : 0);
                    const float column = std::min(main.x - px(4), px(skin.column + 2 * 44));
                    ImGui::SetCursorScreenPos(main_at + ImVec2(std::round((main.x - column) / 2), top + px(4)));
                    app.page(column, main.y - top - px(8), settings_on() ? std::function<void(float)>([this](float width) { settings_page(width); }) : std::function<void(float)>());
                    d = ImGui::GetWindowDrawList();
                }
            } else {
                place == Place::Replays ? replays(main_at, main) : place == Place::Collections ? collections(main_at, main) : games(main_at, main);
                app.browser(); // (a gamepad's file browser, which App's own pages draw for themselves)
                if (app.room_url()) {
                    app.follow_room(false);
                }
            }
        }
        main_had = main_items;
        list_scroll();
        if (has_details && details_shown() && !narrow) {
            panel_ways(main_at, main, list_place);
        }
        enter();
        ring_log(y, x);
        list_windows();
        picture_menu();
        toast(ImVec2(at.x, at.y + whole.y - px(8)), whole);
        ImGui::End();
    }
};

namespace launcher {

namespace {
FrontView &the_view() {
    static FrontView view;
    return view;
}
} // namespace

void Front::frame(App &app) {
    the_view().frame(app);
}

void Front::big_picture(App &app) {
    the_view().big_picture(app);
}

void Front::big_picture_do(App &, Do control, int what) {
    the_view().flow_do(control, what);
}

Front::Keys Front::big_picture_keys(const App &) {
    return the_view().flow_keys();
}

void Front::fonts() {
    mare::add_fonts();
    FrontView::skin.regular = mare::face(Face::Regular);
    FrontView::skin.medium = mare::face(Face::Medium);
    FrontView::skin.bold = mare::face(Face::Bold);
    ui::set_skin(&FrontView::skin);
    ui::set_notice_colors(mare::accent(), mare::accent_ink());
}

} // namespace launcher
