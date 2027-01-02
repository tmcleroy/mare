// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The player's collections (games they picked, in their order) and saved views (a search, filters and an order, whose games
// are looked for anew each time), as files: collections/<id>.json in the player's folder, one a list.
//
//   {"kind": "collection", "name": "Friday night", "order": 1, "games": ["tekken3", "garou"], "rail": true, "home": false, "sort": "own"}
//   {"kind": "view", "name": "Fighters", "order": 2, "from": "all", "search": "", "in": {"g": ["Fighting"]}, "out": {}, "sort": "title", ...}
//
// Nothing of the player's is lost: a field this doesn't know is written back as it was, a game this build doesn't have stays in
// its collection, and a file that can't be read is left alone and its name not used again. A file is written whole beside the
// old one, then put in its place.
#pragma once

#include "json.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace mare::lists {

namespace fs = std::filesystem;
using launcher::Json;
using Chosen = std::map<std::string, std::set<std::string>>; // (a facet's key, and the values chosen of it)

constexpr const char *kFolder = "collections";
constexpr size_t kLongest = 60; // (a name's bytes)

struct List {
    std::string id; // (its file's name without .json)
    std::string name;
    bool view = false;
    double order = 0;
    bool rail = false, home = false; // (shown in the left menu, and as a row on Home)
    std::vector<std::string> games;  // (a collection's, by id)
    std::string from = "all";        // (a view's: which games it looks in: all, catalog, my_games, favorites)
    std::string search;
    Chosen in, out;
    std::string sort = "title", group;
    bool back = false;
    Json file; // (as read: what is not known here is kept)

    bool has(const std::string &game) const { return std::find(games.begin(), games.end(), game) != games.end(); }
    void put(const std::string &game, bool on) {
        if (on && !has(game)) {
            games.push_back(game);
        } else if (!on) {
            games.erase(std::remove(games.begin(), games.end(), game), games.end());
        }
    }
};

// ---- JSON, written

inline void Quote(std::string &out, const std::string &text) {
    out += '"';
    for (const char one : text) {
        if (one == '"' || one == '\\') {
            out += '\\';
            out += one;
        } else if (static_cast<unsigned char>(one) < 0x20) {
            char code[8];
            std::snprintf(code, sizeof code, "\\u%04x", static_cast<unsigned>(one));
            out += code;
        } else {
            out += one;
        }
    }
    out += '"';
}
inline void Write(std::string &out, const Json &one, int deep = 0) {
    const std::string line = "\n" + std::string(static_cast<size_t>(deep + 1) * 2, ' '), last = "\n" + std::string(static_cast<size_t>(deep) * 2, ' ');
    switch (one.type) {
    case Json::Type::Null: out += "null"; break;
    case Json::Type::Bool: out += one.boolean ? "true" : "false"; break;
    case Json::Type::Number: out += one.text; break;
    case Json::Type::String: Quote(out, one.text); break;
    case Json::Type::Array:
        out += '[';
        for (size_t n = 0; n < one.items.size(); n++) {
            out += n ? ", " : "";
            Write(out, one.items[n], deep + 1);
        }
        out += ']';
        break;
    case Json::Type::Object:
        out += '{';
        for (size_t n = 0; n < one.fields.size(); n++) {
            out += n ? "," : "";
            out += line;
            Quote(out, one.fields[n].first);
            out += ": ";
            Write(out, one.fields[n].second, deep + 1);
        }
        out += one.fields.empty() ? "}" : last + "}";
        break;
    }
}
inline Json Of(const std::string &text) {
    Json one;
    one.type = Json::Type::String;
    one.text = text;
    return one;
}
inline Json Of(const char *text) { return Of(std::string(text)); }
inline Json Of(bool on) {
    Json one;
    one.type = Json::Type::Bool;
    one.boolean = on;
    return one;
}
inline Json Of(double number) {
    Json one;
    one.type = Json::Type::Number;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << number;
    one.text = out.str();
    return one;
}
template <typename Texts> Json OfAll(const Texts &texts) {
    Json one;
    one.type = Json::Type::Array;
    for (const std::string &text : texts) {
        one.items.push_back(Of(text));
    }
    return one;
}
inline Json Of(const Chosen &chosen) {
    Json one;
    one.type = Json::Type::Object;
    for (const auto &[key, values] : chosen) {
        if (!values.empty()) {
            one.fields.emplace_back(key, OfAll(values));
        }
    }
    return one;
}
inline void Put(Json &object, const char *key, Json value) {
    object.type = Json::Type::Object;
    for (auto &[name, old] : object.fields) {
        if (name == key) {
            old = std::move(value);
            return;
        }
    }
    object.fields.emplace_back(key, std::move(value));
}

// ---- a file

inline bool Read(const std::string &text, List &one) {
    Json file;
    if (!launcher::JsonReader(text).read(file) || file.type != Json::Type::Object || file["name"].type != Json::Type::String) {
        return false;
    }
    const std::string kind = file["kind"].text;
    if (kind != "collection" && kind != "view") {
        return false; // (a later version's kind of list)
    }
    one.view = kind == "view";
    one.name = file["name"].text;
    one.order = std::atof(file["order"].text.c_str());
    one.rail = file["rail"].boolean;
    one.home = file["home"].boolean;
    for (const Json &game : file["games"].items) {
        if (game.type == Json::Type::String) {
            one.put(game.text, true);
        }
    }
    one.from = file["from"].text.empty() ? "all" : file["from"].text;
    one.search = file["search"].text;
    for (const bool out : {false, true}) {
        for (const auto &[key, values] : file[out ? "out" : "in"].fields) {
            for (const Json &value : values.items) {
                (out ? one.out : one.in)[key].insert(value.text);
            }
        }
    }
    one.sort = file["sort"].text.empty() ? (one.view ? "title" : "own") : file["sort"].text;
    one.group = file["group"].text;
    one.back = file["back"].boolean;
    one.file = std::move(file);
    return true;
}
inline std::string Text(const List &one) {
    Json file = one.file;
    Put(file, "kind", Of(one.view ? "view" : "collection"));
    Put(file, "name", Of(one.name));
    Put(file, "order", Of(one.order));
    Put(file, "rail", Of(one.rail));
    Put(file, "home", Of(one.home));
    if (one.view) {
        Put(file, "from", Of(one.from));
        Put(file, "search", Of(one.search));
        Put(file, "in", Of(one.in));
        Put(file, "out", Of(one.out));
    } else {
        Put(file, "games", OfAll(one.games));
    }
    Put(file, "sort", Of(one.sort));
    Put(file, "group", Of(one.group));
    Put(file, "back", Of(one.back));
    std::string out;
    Write(out, file);
    return out + "\n";
}

// ---- all of them

class Store {
public:
    std::vector<List> all; // (in the player's order)

    void load(const fs::path &home) {
        folder_ = home / kFolder;
        all.clear();
        std::error_code error;
        for (fs::directory_iterator each(folder_, error), end; !error && each != end; each.increment(error)) {
            const fs::path path = each->path();
            if (path.extension() != ".json" || path.filename().u8string().rfind("._", 0) == 0) {
                continue;
            }
            std::ifstream in(path, std::ios::binary);
            std::stringstream text;
            text << in.rdbuf();
            List one;
            if (in && Read(text.str(), one)) {
                one.id = path.stem().u8string();
                all.push_back(std::move(one));
            }
        }
        sort();
    }
    List *find(const std::string &id) {
        const auto one = std::find_if(all.begin(), all.end(), [&](const List &it) { return it.id == id; });
        return one == all.end() ? nullptr : &*one;
    }
    bool save(const List &one) const {
        std::error_code error;
        fs::create_directories(folder_, error);
        const fs::path path = file_of(one.id), beside = folder_ / fs::u8path(one.id + ".json.tmp");
        {
            std::ofstream out(beside, std::ios::binary | std::ios::trunc);
            out << Text(one);
            out.close();
            if (!out) {
                fs::remove(beside, error);
                return false;
            }
        }
        fs::rename(beside, path, error);
        if (error) {
            std::error_code ignored;
            fs::remove(beside, ignored);
            return false;
        }
        return true;
    }
    // A new one, last of its kind; its id, or "" when it couldn't be written
    std::string add(List one) {
        std::string stem;
        for (const char letter : one.name) {
            if (std::isalnum(static_cast<unsigned char>(letter)) && static_cast<unsigned char>(letter) < 0x80) {
                stem += static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
            } else if (!stem.empty() && stem.back() != '-') {
                stem += '-';
            }
        }
        while (!stem.empty() && stem.back() == '-') {
            stem.pop_back();
        }
        // (never a name Windows keeps for itself, "con": the kind goes before it)
        stem = (one.view ? "view-" : "collection-") + (stem.empty() ? "1" : stem.substr(0, 40));
        one.id = stem;
        std::error_code error;
        for (int n = 2; fs::exists(file_of(one.id), error); n++) {
            one.id = stem + "-" + std::to_string(n);
        }
        one.order = 1;
        for (const List &other : all) {
            one.order = std::max(one.order, other.order + 1);
        }
        if (!save(one)) {
            return "";
        }
        all.push_back(one);
        return one.id;
    }
    bool remove(const std::string &id) {
        std::error_code error;
        fs::remove(file_of(id), error);
        if (error) {
            return false;
        }
        all.erase(std::remove_if(all.begin(), all.end(), [&](const List &it) { return it.id == id; }), all.end());
        return true;
    }
    // Each of those named given that place among them all; only what changed is written
    bool arrange(const std::map<std::string, double> &places) {
        bool good = true;
        for (List &one : all) {
            const auto place = places.find(one.id);
            if (place != places.end() && one.order != place->second) {
                one.order = place->second;
                good = save(one) && good;
            }
        }
        sort();
        return good;
    }
    // The one of the same kind before it, or after it; "" at the end
    std::string beside(const std::string &id, int way) {
        const List *one = find(id);
        if (!one) {
            return "";
        }
        for (long n = one - all.data() + way; n >= 0 && n < static_cast<long>(all.size()); n += way) {
            if (all[static_cast<size_t>(n)].view == one->view) {
                return all[static_cast<size_t>(n)].id;
            }
        }
        return "";
    }
    bool move(const std::string &id, int way) {
        List *one = find(id), *other = find(beside(id, way));
        if (!one || !other) {
            return false;
        }
        std::swap(*one, *other);
        // (numbered anew: two may have had the same, put there by hand)
        bool good = true;
        for (size_t n = 0; n < all.size(); n++) {
            if (const double order = static_cast<double>(n + 1); all[n].order != order) {
                all[n].order = order;
                good = save(all[n]) && good;
            }
        }
        return good;
    }

private:
    fs::path folder_;
    void sort() {
        std::sort(all.begin(), all.end(), [](const List &x, const List &y) { return x.order != y.order ? x.order < y.order : x.id < y.id; });
    }
    fs::path file_of(const std::string &id) const { return folder_ / fs::u8path(id + ".json"); }
};

} // namespace mare::lists
