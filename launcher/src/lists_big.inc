// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Collections and saved views (lists.inc) in Big Picture: a part of FrontView (front.cpp includes this inside it).
//
//   the top       a place of its own after Catalog; pressed, the list of them all, to open one
//   the foot      Collections: the game into its collections
//   Filter        Save as a view
//
// The lists at the right are front_big.inc's (make_rows): Lists, ListEdit, ListDelete and Collect. A name is typed on its keyboard.

std::string big_edit;         // (ListEdit's and ListDelete's)
Zone name_back = Zone::Covers; // (where Name goes back to)
std::string desk_list;        // (the window's, while this has its own)
Shown desk_shown;

static bool list_zone(Zone one) { return one == Zone::Lists || one == Zone::ListEdit || one == Zone::ListDelete || one == Zone::Collect; }
// The place at the top: the one last open, else the first
void flow_lists_tab() {
    if (!open_list()) {
        load_list(kept.find(pref("big_list")) ? pref("big_list") : kept.all.empty() ? "" : kept.all.front().id);
    }
}
void flow_show_list(const std::string &id) {
    load_list(id);
    keep("big_list", id);
    flow_tab(Place::List);
    zone = Zone::Covers;
}
// (another list at the right in place of this one)
void flow_sub(Zone what, int row = 0) {
    zone = what;
    rows_scroll = 0;
    row_at = row;
    make_rows();
    while (row_at + 1 < static_cast<int>(lines.size()) && !row_goes(row_at)) {
        row_at++;
    }
}
void flow_name(Zone back) {
    name_back = back;
    zone = Zone::Name;
    shift = false;
    key_row = kKeyRows - 1; // (on Done: a name is there already)
    key_at = kKeyColumns;
}
void name_done(bool take) {
    const Naming what = naming;
    const std::string id = take ? name_taken() : "";
    if (take && id.empty() && naming != Naming::None) {
        return; // (no name yet)
    }
    naming = Naming::None;
    if (what == Naming::View && !id.empty()) {
        flow_show_list(id);
    } else if (what == Naming::Collection && !id.empty() && name_back == Zone::Lists) {
        flow_show_list(id);
    } else if (list_zone(name_back)) {
        flow_sub(name_back);
    } else {
        zone = name_back;
    }
}
void name_type(int what) { // ('\b': the last letter off)
    std::string name = name_box;
    if (what == '\b') {
        while (!name.empty() && (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80) {
            name.pop_back();
        }
        if (!name.empty()) {
            name.pop_back();
        }
    } else if (what >= ' ' && what < 0x7f && name.size() + 1 < sizeof name_box) {
        name += static_cast<char>(what);
    }
    SDL_strlcpy(name_box, name.c_str(), sizeof name_box);
}
void name_key(int row, int column) {
    if (column < kKeyColumns) {
        name_type(shift ? std::toupper(kFieldKeys[row][column]) : kFieldKeys[row][column]);
        shift = false;
    } else if (row == 0) {
        name_type('\b');
    } else if (row == 1) {
        shift = !shift;
    } else if (row == 2) {
        name_type(' ');
    } else {
        name_done(true);
    }
}
void name_do(Do what, int n) {
    const int wide = kKeyColumns + 1;
    switch (what) {
    case Do::Left: key_at = (key_at + wide - 1) % wide; break;
    case Do::Right: key_at = (key_at + 1) % wide; break;
    case Do::Up: key_row = (key_row + kKeyRows - 1) % kKeyRows; break;
    case Do::Down: key_row = (key_row + 1) % kKeyRows; break;
    case Do::Accept: name_key(key_row, key_at); break;
    case Do::Type: name_type(n); break;
    case Do::West:
    case Do::Erase: name_type('\b'); break;
    case Do::LettersBack:
    case Do::LettersOn: shift = !shift; break;
    case Do::North: name_type(' '); break;
    case Do::Start: name_done(true); break;
    case Do::Back: name_done(false); break;
    default: break;
    }
}
void flow_name_drawn(ImVec2 at, ImVec2 whole, float u) {
    const float wide = (104 + 12) * u * kKeyColumns + 212 * u, left = at.x + (whole.x - wide) / 2, high = 66 * u;
    d->AddRectFilled(at, at + whole, IM_COL32(0, 0, 0, 120));
    const ImVec2 from = at + ImVec2(0, whole.y - (kFieldHigh + 70) * u);
    d->AddRectFilled(from, at + whole, c.ground);
    d->AddRectFilled(from, at + whole, c.tile);
    big(Face::Bold, 34, ImVec2(left, from.y + 26 * u), c.ink, naming == Naming::Rename ? Tr("Rename") : naming == Naming::View ? Tr("Save as a view") : Tr("New collection"), u);
    const float y = from.y + 92 * u;
    d->AddRectFilled(ImVec2(left, y), ImVec2(left + wide, y + high), c.tile, high / 2);
    std::string typed = name_box;
    while (!typed.empty() && big_wide(Face::Medium, 32, typed, u) > wide - 80 * u) {
        typed.erase(0, 1);
        while (!typed.empty() && (static_cast<unsigned char>(typed[0]) & 0xC0) == 0x80) {
            typed.erase(0, 1);
        }
    }
    const float end = left + 34 * u + big(Face::Medium, 32, ImVec2(left + 34 * u, y + 14 * u), c.ink, typed, u);
    d->AddRectFilled(ImVec2(end + 4 * u, y + 15 * u), ImVec2(end + 7 * u, y + high - 15 * u), c.hot);
    keys_drawn(ImVec2(left, y + high + 20 * u), u);
}

// ---- the rows

void list_rows() {
    const auto plain = [&](const std::string &words, bool enabled, std::function<void()> press) { lines.push_back({Row::Action, words, "", false, enabled, 0, std::move(press)}); };
    if (zone == Zone::Lists) {
        for (const bool views : {false, true}) {
            bool first = true;
            for (const List &one : kept.all) {
                if (one.view != views) {
                    continue;
                }
                if (std::exchange(first, false)) {
                    lines.push_back({Row::Heading, views ? Tr("Saved views") : Tr("Collections"), "", false, false, 0, {}});
                }
                // (which one a row is: list_of)
                lines.push_back({Row::Pick, one.name, std::to_string(games_of(one.id).size()), flow_place == Place::List && one.id == list_id, true, 0, [this, id = one.id] { flow_show_list(id); }, false, one.id});
            }
        }
        plain(Tr("New collection…"), true, [this] {
            ask_new_collection({});
            flow_name(Zone::Lists);
        });
        return;
    }
    if (zone == Zone::Collect) {
        const std::string game = game_id(pick);
        for (const List &one : kept.all) {
            if (!one.view) {
                const bool on = one.has(game);
                lines.push_back({Row::Tick, one.name, "", on, true, 0, [this, id = one.id, game, on] { put_games(id, {game}, !on); }});
            }
        }
        plain(Tr("New collection…"), true, [this, game] {
            ask_new_collection({game});
            flow_name(Zone::Collect);
        });
        return;
    }
    const List *one = kept.find(big_edit);
    if (!one) {
        return;
    }
    const std::string id = one->id;
    if (zone == Zone::ListDelete) {
        lines.push_back({Row::Heading, one->name, "", false, false, 0, {}});
        plain(Tr("Cancel"), true, [this] { flow_close(); });
        plain(Tr("Delete"), true, [this, id] {
            delete_list(id);
            zone = kept.all.empty() ? Zone::Covers : Zone::Lists;
            row_at = 0;
            flow_lists_tab();
        });
        return;
    }
    const auto pin = [&](const char *words, bool List::*what) {
        lines.push_back({Row::Tick, words, "", one->*what, true, 0, [this, id, what] {
                             if (List *it = kept.find(id)) {
                                 it->*what = !(it->*what);
                                 save_kept(*it);
                             }
                         }});
    };
    pin(Tr("Show in the left menu"), &List::rail);
    pin(Tr("Show on Home"), &List::home);
    plain(Tr("Rename…"), true, [this, id] {
        ask_rename(id);
        flow_name(Zone::ListEdit);
    });
    plain(Tr("Delete…"), true, [this] { flow_sub(Zone::ListDelete); });
}
std::string list_title() const {
    const List *one = const_cast<FrontView *>(this)->kept.find(big_edit);
    return zone == Zone::ListEdit && one ? one->name : zone == Zone::ListDelete && one ? std::string(Tr("Delete")) : std::string(Tr("Collections"));
}
// X on one of them: its own list
void list_edit() {
    if (zone == Zone::Lists && row_at < static_cast<int>(lines.size()) && !lines[static_cast<size_t>(row_at)].id.empty()) {
        big_edit = lines[static_cast<size_t>(row_at)].id;
        flow_sub(Zone::ListEdit);
    }
}
bool list_close() { // (Back, in one of these: true when it went one back)
    if (zone == Zone::ListEdit) {
        flow_sub(Zone::Lists);
        for (size_t n = 0; n < lines.size(); n++) {
            row_at = lines[n].id == big_edit ? static_cast<int>(n) : row_at;
        }
        return true;
    }
    if (zone == Zone::ListDelete) {
        flow_sub(Zone::ListEdit);
        return true;
    }
    return false;
}
