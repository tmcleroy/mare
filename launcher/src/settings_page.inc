// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// (inside FrontView, front.cpp)
//
// Settings: one page in six sections, opened from the rail. The list beside it (sections_pane) has the sections, and the
// open one's headings. Rows that are App's own (backups, covers, controls and so on) are drawn by App; the games' rows are
// their features marked for the launcher (--list-features), put under a heading here by name. The search looks through
// every section (settings_index).

enum Part { kGeneral, kGames, kControls, kPictures, kBackups, kHelp, kPartCount };
static constexpr const char *kParts[kPartCount] = {"General", "Games", "Controls", "Pictures and scenes", "Backups", "Help"};
int part_now = kGeneral;
char settings_search[96] = {};
bool focus_settings_search = false;

bool settings_on() const {
    const Page page = a->page_ ? a->own_page(a->page_) : Page::Library;
    return page == Page::Features || page == Page::Controllers;
}
static Page settings_page_of(Page page) { return page == Page::Controllers ? Page::Features : page; } // (its place on the rail)
int settings_part() const { return a->own_page(a->page_) == Page::Controllers ? kControls : part_now == kControls ? kGeneral : part_now; }
void open_settings(int part, const std::string &heading = "") {
    show_page(part == kControls ? Page::Controllers : Page::Features);
    part_now = part;
    a->focus_page_ = false;
    layout::sections().wanted = section_asked = heading;
    section_frame = ImGui::GetFrameCount();
    focus_part = ui::focus_shown() && heading.empty();
}

// ---- the games' rows

struct GameRow {
    const char *feature;          // its name in the games' settings
    const char *title = nullptr;  // (nullptr: the game's own words for it)
    const char *detail = nullptr;
};
struct GameHeading {
    const char *name;
    std::vector<GameRow> rows;
};
static const std::vector<GameHeading> &game_headings() {
    static const std::vector<GameHeading> all = {
        {"Display",
         {{"display_borderless"},
          {"shader"},
          {"scanline_direction"},
          {"resolution", "Resolution (NAOMI, Atomiswave)", "Not used with a shader."},
          {"picture_by", "Accuracy at 1x (NAOMI, Atomiswave)"},
          {"internal_resolution", "Resolution (ZN, Namco, Model 2)", "Not used with a shader."},
          {"renderer"},
          {"screen"},
          {"menu_orientation"}}},
        {"Playing", {{"boot"}, {"slowdown_off"}, {"keep_awake"}}},
        {"CRT", {{"crt_output"}, {"crt_display"}}},
    };
    return all;
}
// Every row for the games called `name` (two when games have different choices for it), set for all that have it
std::map<std::string, recomp::FeatureInfo> said_as; // (a row's words where they are this page's)
std::vector<App::FeatureRow> game_rows(const GameRow &wanted) {
    std::vector<App::FeatureRow> rows;
    for (size_t i = 0; i < a->shared_.size(); i++) {
        const App::Shared &shared = a->shared_[i];
        if (shared.info.name != wanted.feature) {
            continue;
        }
        int value = 0;
        size_t first = SIZE_MAX, feature = 0;
        bool differ = false;
        for (const auto &[which, index] : shared.where) {
            if (!a->shown(which)) {
                continue;
            }
            const auto &one = *a->slots_[which];
            const int now = recomp::FeatureValues(one.settings, one.features)[index];
            if (first == SIZE_MAX) {
                first = which;
                feature = index;
                value = now;
            }
            differ = differ || now != value;
        }
        if (first == SIZE_MAX) {
            continue;
        }
        const recomp::FeatureInfo *info = &shared.info;
        if (wanted.title) {
            recomp::FeatureInfo &mine = said_as[std::string(wanted.feature) + "/" + std::to_string(i)];
            mine = shared.info;
            mine.title = wanted.title;
            mine.description = wanted.detail ? wanted.detail : mine.description;
            info = &mine;
        }
        rows.push_back({info, value, differ ? Tr("Your games differ. Choosing here changes them all.") : "", i, a->hidden_choices(*a->slots_[first], feature)});
    }
    return rows;
}
void draw_game_row(float width, const App::FeatureRow &row) { a->shared_row(width, row); }
// (a row a game marks for the launcher that no list here names yet: shown under Playing, never lost)
std::vector<GameRow> other_rows() const {
    static const std::set<std::string> elsewhere = {"scene_clip_length", "socd"};
    std::vector<GameRow> rows;
    for (const App::Shared &shared : a->shared_) {
        const std::string &name = shared.info.name;
        if (!a->in_launcher(shared.info) || shared.info.category == "Online" || elsewhere.count(name) || a->controller_feature(name)) {
            continue;
        }
        const bool listed_here = std::any_of(game_headings().begin(), game_headings().end(), [&](const GameHeading &heading) {
            return std::any_of(heading.rows.begin(), heading.rows.end(), [&](const GameRow &row) { return name == row.feature; });
        });
        if (!listed_here && std::none_of(rows.begin(), rows.end(), [&](const GameRow &row) { return name == row.feature; })) {
            rows.push_back({shared.info.name.c_str()});
        }
    }
    return rows;
}
// A card of them under its heading; `before`: rows of its own first (true: it drew some)
void game_card(float width, const char *heading, const std::vector<GameRow> &wanted, const std::function<bool()> &before = {}) {
    std::vector<App::FeatureRow> rows;
    for (const GameRow &one : wanted) {
        for (App::FeatureRow &row : game_rows(one)) {
            rows.push_back(std::move(row));
        }
    }
    if (rows.empty() && !before) {
        return;
    }
    ui::gap(28);
    layout::section(heading);
    ui::gap(10);
    layout::Card card(width);
    bool any = before && before();
    for (const App::FeatureRow &row : rows) {
        if (any) {
            layout::inset_separator(width);
        }
        any = true;
        draw_game_row(width, row);
    }
    card.end();
}

// ---- the sections

int settings_choice(float width, const char *id, const char *title, const char *detail, const std::vector<std::string> &names, int now, float wide = 220) {
    const int was = now;
    layout::row(width, title, detail, wide, 36, [&] { ui::dropdown(id, names, now, wide); });
    return now == was ? -1 : now;
}

void general_part(float width) {
    layout::section("Look");
    ui::gap(10);
    layout::Card look(width);
    a->language_row(width);
    layout::inset_separator(width);
    a->ui_scale_row(width);
    layout::inset_separator(width);
    if (const int now = settings_choice(width, "##font", Tr("Font"), Tr("For MARE and the in-game menu."), {Tr("Retro"), Tr("Modern")}, a->prefs_.get("launcher", "font") == "modern"); now >= 0) {
        a->set_font(now ? "modern" : "retro");
    }
    layout::inset_separator(width);
    const std::string is = pref("look");
    const char *light_theme = Tr("Light (theme)");
    if (std::strcmp(light_theme, "Light (theme)") == 0) {
        light_theme = "Light";
    }
    if (const int now = settings_choice(width, "##look", Tr("Colors"), "", {Tr("Dark"), light_theme, Tr("Like the system")}, is == "light" ? 1 : is == "system" ? 2 : 0); now >= 0) {
        keep("look", now == 1 ? "light" : now == 2 ? "system" : "dark");
    }
    layout::inset_separator(width);
    const int moves = static_cast<int>(std::find(std::begin(kMoves), std::end(kMoves), pref("shapes")) - std::begin(kMoves));
    if (const int now = settings_choice(width, "##shapes", Tr("Background"), "", {Tr("Rising"), Tr("Falling"), Tr("Bouncing"), Tr("Still"), Tr("Off")}, moves % 5); now >= 0) {
        keep("shapes", kMoves[now]);
        read_motion();
    }
    layout::inset_separator(width);
    if (const int now = settings_choice(width, "##floating", Tr("Background shapes"), "", {Tr("Buttons"), Tr("Logos")}, pref("floating") == "logos"); now >= 0) {
        keep("floating", now ? "logos" : "buttons");
        read_motion();
    }
    layout::inset_separator(width);
    // (App::big_picture_live starts no program while it is off)
    const bool live = a->prefs_.get("big_picture", "live") != "0";
    layout::row(width, Tr("Live preview in Big Picture"), Tr("Shows the chosen game running."), 42, 24, [&] {
        if (ui::toggle("##live", live)) {
            a->prefs_.set("big_picture", "live", live ? "0" : "1");
            a->prefs_.save();
        }
    });
    layout::inset_separator(width);
    const bool discord = discord_shown();
    layout::row(width, Tr("Join Discord button"), Tr("Beside the logo."), 42, 24, [&] {
        if (ui::toggle("##discord-button", discord)) {
            keep("discord", discord ? "0" : "1");
        }
    });
    look.end();
    a->startup_card(width, [this, width] {
        static constexpr const char *kFirst[] = {"games", "recent", "favorites", "collections", "online"};
        const auto is = std::find(std::begin(kFirst), std::end(kFirst), pref("open"));
        if (const int now = settings_choice(width, "##open", Tr("Start page"), "", {Tr("Games"), Tr("Recently played"), Tr("Favorites"), Tr("Groups"), Tr("Online")},
                                            is == std::end(kFirst) ? 0 : static_cast<int>(is - std::begin(kFirst)));
            now >= 0) {
            keep("open", kFirst[now]);
        }
    });
}

void games_part(float width) {
    a->find_card(width);
    ui::gap(28);
    layout::section("All games");
    ui::gap(10);
    layout::Card all(width);
    // (the one every game has, or Custom where they differ)
    static constexpr const char *kPresets[] = {"pure", "enhanced", "custom"};
    std::string preset;
    for (const auto &one : a->slots_) {
        if (one->has_program()) {
            const std::string its = recomp::Preset(one->settings);
            preset = preset.empty() || preset == its ? its : "custom";
        }
    }
    const int is = preset == "pure" ? 0 : preset == "enhanced" ? 1 : 2;
    if (const int now = settings_choice(width, "##preset", Tr("Preset"), Tr("Pure: like the arcade. Enhanced: with improvements. Changes every game's settings."), {Tr("Pure"), Tr("Enhanced"), Tr("Custom")}, is); now >= 0) {
        a->set_preset(kPresets[now]);
    }
    all.end();
    if (a->features_loading_) {
        ui::gap(20);
        ui::text(Tr("Loading game features…"), ui::Font::Regular, ui::size::kDetail, c.soft);
    }
    a->own_shader_slots_.clear();
    for (const App::Shared &shared : a->shared_) {
        if (a->own_shader_feature(shared.info)) {
            for (const auto &at : shared.where) {
                a->own_shader_slots_.push_back(a->slots_[at.first].get());
            }
        }
    }
    for (const GameHeading &heading : game_headings()) {
        std::vector<GameRow> rows = heading.rows;
        if (std::strcmp(heading.name, "Playing") == 0) {
            const std::vector<GameRow> more = other_rows();
            rows.insert(rows.end(), more.begin(), more.end());
        }
        const bool display = std::strcmp(heading.name, "Display") == 0;
        const auto toggles = display ? a->global_toggles() : std::vector<std::pair<size_t, const launcher::Toggle *>>{};
        game_card(width, heading.name, rows, toggles.empty() ? std::function<bool()>() : [&] {
            for (size_t n = 0; n < toggles.size(); n++) {
                auto &one = *a->slots_[toggles[n].first];
                const launcher::Toggle &toggle = *toggles[n].second;
                if (n) {
                    layout::inset_separator(width);
                }
                const bool on = a->toggle_on(one, toggle);
                layout::row(width, toggle.title, toggle.detail, 42, 24, [&] {
                    if (ui::toggle((std::string("##all_") + toggle.key).c_str(), on)) {
                        a->set_toggle(one, toggle, !on);
                    }
                });
            }
            return true;
        });
    }
}

void controls_part(float width) {
    a->controls_more_ = [this](float wide) { game_card(wide, "Opposite directions", {{"socd"}}); ui::gap(28); };
    a->controllers_page(width);
}

void pictures_part(float width) {
#ifndef __ANDROID__
    const launcher::Tool *art = nullptr, *viewer = nullptr;
    for (const launcher::Tool &tool : a->collection_->tools) {
        if (!tool.each_game.empty()) {
            art = &tool;
        } else if (!a->tool_file(tool).empty()) {
            viewer = &tool;
        }
    }
#endif
    a->covers_card(width);
#ifndef __ANDROID__
    if (art) {
        ui::gap(28);
        layout::section("Side art");
        ui::gap(10);
        layout::Card card(width);
        a->tool_row(*art, width);
        card.end();
    }
#endif
    if (a->collection_->scene_viewer && !recomp::scenes::Shipped(a->program_folder_, a->collection_->scene_viewer).empty()) {
        ui::gap(28);
        a->saved_look();
        const std::string game = std::exchange(a->saved_game_, ""); // (every game's here: the one game is the Recordings page's)
        a->scenes_card(width, [&] {
#ifndef __ANDROID__
            if (viewer) {
                layout::inset_separator(width);
                a->tool_row(*viewer, width);
            }
#endif
            for (const App::FeatureRow &row : game_rows({"scene_clip_length"})) {
                layout::inset_separator(width);
                draw_game_row(width, row);
            }
        });
        a->saved_game_ = game;
    }
}

void backups_part(float width) {
    launcher::Front::tools_cards(*a, width);
    a->files_card(width);
}

void help_part(float width) {
#ifdef LAUNCHER_UPDATE_REPO
    if (flow_on && a->update_news()) { // (Big Picture: a new version comes first. In the window the strip at the top says it)
        layout::section(Tr("NEW VERSION"), ui::palette().accent);
        ui::gap(10);
        a->update_card(width, true, true, false);
        ui::gap(28);
    }
#endif
    layout::section("Help");
    ui::gap(10);
    layout::Card help(width);
    // (one file to send: which games are set up, and the logs of the last ones played)
    layout::row(width, Tr("Save a problem report"), report_said.empty() ? Tr("Attach it when you report a problem. No IP addresses or match codes.") : report_said.c_str(), 110, 36, [&] {
        if (ui::button(Tr("Save"), ui::Kind::Secondary, 110)) {
            report_said = a->save_problem_report();
        }
    });
    const auto page = [&](const char *title, const char *detail, const char *id, const char *address) {
        layout::inset_separator(width);
        layout::row(width, title, detail, 110, 36, [&] {
            if (ui::button(id, ui::Kind::Secondary, 110) && a->interactive_) {
                launcher::open_outside(address);
            }
        });
    };
    page(Tr("GitHub issues"), Tr("Report a problem or see what is known."), "Open##issues", "https://github.com/tmcleroy/mare/issues");
    page(Tr("Discord"), Tr("Ask for help or talk about the games."), "Open##discord", kDiscord);
    help.end();
    ui::gap(28);
#ifdef LAUNCHER_UPDATE_REPO
    if (!flow_on || !a->update_news()) {
        a->update_card(width, true, true);
    }
#else
    layout::section("Version");
    ui::gap(10);
    layout::Card version(width);
    layout::row(width, "MARE " LAUNCHER_VERSION, "", 0, 0, [] {});
    version.end();
#endif
}
std::string report_said; // (where the last problem report went)

// ---- the search, over every section

struct Entry2 {
    int part;
    std::string heading, title, more; // (more: other words it is found by)
};
std::vector<Entry2> settings_index() {
    struct Fixed {
        int part;
        const char *heading, *title, *more;
    };
    static constexpr Fixed kFixed[] = {
        {kGeneral, "Look", "Language", "For MARE and the in-game menu."},
        {kGeneral, "Look", "UI scale", ""},
        {kGeneral, "Look", "Font", "For MARE and the in-game menu."},
        {kGeneral, "Look", "Colors", "Dark"},
        {kGeneral, "Look", "Background", ""},
        {kGeneral, "Look", "Background shapes", ""},
        {kGeneral, "Look", "Live preview in Big Picture", "Shows the chosen game running."},
        {kGeneral, "Look", "Join Discord button", "Beside the logo."},
        {kGeneral, "STARTUP", "Open MARE when you sign in", ""},
        {kGeneral, "STARTUP", "Open in full screen", ""},
        {kGeneral, "STARTUP", "Open in Big Picture", ""},
        {kGeneral, "STARTUP", "Start page", ""},
        {kGeneral, "STARTUP", "Start a game right away", "Random game"},
        {kGeneral, "POWER", "Show restart and shut down", "Adds both to the in-game menu and here."},
        {kGames, "ROMS", "ROM folder", "MARE looks here for your games, and in the folders inside."},
        {kGames, "All games", "Preset", "Pure: like the arcade. Enhanced: with improvements. Changes every game's settings."},
        {kGames, "Display", "Full screen", "F11 switches while you play."},
        {kControls, "CONTROLLERS", "Set up buttons", "If the wrong buttons respond."},
        {kControls, "BUTTONS", "Change buttons for", "Choose a button below, then press the new one."},
        {kControls, "BUTTONS", "Clear keyboard", ""},
        {kControls, "AUTOFIRE", "Change autofire for", ""},
        {kControls, "MENUS", "Menu button", "Start+Select always works."},
        {kControls, "MENUS", "Switch tabs with LB and RB", "Turn off if your stick uses LB and RB for the game."},
        {kControls, "MENUS", "Confirm with the right button", "Like Nintendo controllers."},
        {kControls, "MENUS", "Hide the mouse pointer", "Shown only in the in-game menu."},
        {kControls, "SHORTCUTS", "Shortcuts", "Test menu"},
        {kPictures, "COVERS", "Download covers", ""},
        {kPictures, "COVERS", "Use your own covers", "Name each PNG as listed in games.txt."},
        {kPictures, "Side art", "Make side art", "Fills the sides of the screen. About a minute per game."},
        {kPictures, "3D SCENES", "Open the 3D viewer", "Opens in your browser."},
        {kBackups, "BACKUPS", "Restore a backup", "Settings and saves."},
        {kBackups, "BACKUPS", "Backup folder", ""},
        {kBackups, "IMPORT", "Import from another app", "Settings, saves, replays, scenes, covers and ROM locations from CPS-2 Recomp, SF3comp, Neogecomp or Spelunkomp."},
        {kBackups, "YOUR FILES", "Settings and saves folder", ""},
        {kHelp, "Help", "Save a problem report", "Attach it when you report a problem. No IP addresses or match codes."},
        {kHelp, "Help", "GitHub issues", "Report a problem or see what is known."},
        {kHelp, "Help", "Discord", "Ask for help or talk about the games."},
        {kHelp, "VERSION", "Version", "Check for updates at start"},
    };
    std::vector<Entry2> all;
    for (const Fixed &one : kFixed) {
        all.push_back({one.part, layout::shown_as(one.heading), Tr(one.title), Tr(one.more)});
    }
    const auto add = [&](int part, const char *heading, const GameRow &wanted) {
        for (const App::FeatureRow &row : game_rows(wanted)) {
            std::string more = Tr(row.info->description);
            for (const std::string &choice : row.info->choices) {
                more += std::string("\n") + Tr(choice);
            }
            all.push_back({part, layout::shown_as(heading), Tr(row.info->title), more});
        }
    };
    for (const GameHeading &heading : game_headings()) {
        for (const GameRow &row : heading.rows) {
            add(kGames, heading.name, row);
        }
    }
    for (const GameRow &row : other_rows()) {
        add(kGames, "Playing", row);
    }
    add(kControls, "Opposite directions", {"socd"});
    add(kPictures, "3D SCENES", {"scene_clip_length"});
    return all;
}
// What was found, each going to its place. True while something is typed
bool settings_found(float width) {
    std::vector<std::string> words;
    std::istringstream typed(lower(settings_search));
    for (std::string word; typed >> word;) {
        words.push_back(word);
    }
    if (words.empty()) {
        return false;
    }
    layout::Card card(width);
    int found = 0;
    for (const Entry2 &one : settings_index()) {
        const std::string text = lower(one.title + "\n" + one.heading + "\n" + Tr(kParts[one.part]) + "\n" + one.more);
        if (!std::all_of(words.begin(), words.end(), [&](const std::string &word) { return text.find(word) != std::string::npos; })) {
            continue;
        }
        if (found) {
            layout::inset_separator(width);
        }
        ImGui::PushID(found++);
        layout::row(width, one.title.c_str(), (std::string(Tr(kParts[one.part])) + " > " + one.heading).c_str(), 110, 36, [&] {
            if (ui::button("Show##found", ui::Kind::Secondary, 110)) {
                settings_search[0] = 0;
                open_settings(one.part, one.heading);
                ui::request_frames(3);
            }
        });
        ImGui::PopID();
    }
    if (!found) {
        layout::row(width, Tr("Nothing found"), "", 0, 0, [] {});
    }
    card.end();
    return true;
}

void settings_page(float width) {
    const int part = settings_part();
    ui::text(Tr(settings_search[0] ? "Settings" : kParts[part]), ui::Font::Semibold, ui::size::kHeading, c.ink);
    ui::gap(16);
    if (focus_settings_search) {
        ImGui::SetKeyboardFocusHere();
        focus_settings_search = false;
    }
    ui::search_box("##settings-search", settings_search, sizeof settings_search, Tr("Search settings"), width / ui::scale());
    ui::gap(24);
    if (settings_found(width)) {
        return;
    }
    switch (part) {
    case kGames: games_part(width); break;
    case kControls: controls_part(width); break;
    case kPictures: pictures_part(width); break;
    case kBackups: backups_part(width); break;
    case kHelp: help_part(width); break;
    default: general_part(width); break;
    }
}
