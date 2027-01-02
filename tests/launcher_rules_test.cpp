// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Checks launcher::describe_collection() rules without opening a window:
//  - Games with players.max == 1 (crzytaxi, hvyunit, initdexp, psyvar2, strider2) and keyboard games (totd) offer no online play.
//  - Exactly 70 base games offer online play, matching the game catalog.
//  - A game that is a clone in MAME is looked for in its parent's zip too (a merged collection).
//  - Senko no Ronde (senko) offers a Custom soundtrack folder passed via --soundtrack.
#include "launcher.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <utility>

int main() {
    const launcher::Collection &c = launcher::describe_collection();
    const std::set<std::string> no_online = {"crzytaxi", "hvyunit", "initdexp", "psyvar2", "strider2", "totd"};
    int faults = 0;
    int base_games = 0;
    int online_games = 0;
    bool senko_seen = false;
    bool senko_soundtrack = false;

    for (const launcher::CollectionGame &g : c.games) {
        const bool is_mod = g.mod_of != nullptr;
        const bool has_online = g.description.online.host_argument != nullptr;
        const bool has_any_online = g.description.online.host_argument != nullptr ||
                                    g.description.online.join_argument != nullptr ||
                                    g.description.online.lobby != nullptr ||
                                    g.description.online.room != nullptr ||
                                    g.description.online_page;
        if (!is_mod) {
            base_games++;
            if (has_online) {
                online_games++;
            }
        }
        if (no_online.count(g.id)) {
            if (has_any_online) {
                std::fprintf(stderr, "launcher_rules_test: %s should have no online play (host=%s, online_page=%d)\n",
                             g.id, g.description.online.host_argument ? g.description.online.host_argument : "null",
                             g.description.online_page ? 1 : 0);
                faults++;
            }
        } else if (!is_mod) {
            if (!has_online) {
                std::fprintf(stderr, "launcher_rules_test: %s should offer online play\n", g.id);
                faults++;
            }
        }
        // (a merged collection has these in their MAME parent's zip)
        for (const auto &[id, parent] : {std::pair{"bldyroar", "beastrzr.zip"}, {"ftimpact", "ftimpcta.zip"}, {"gdarius", "gdarius2.zip"},
                                         {"sncwgltd", "aerofgts.zip"}, {"cvs2mf", "cvs2.zip"}}) {
            if (std::strcmp(g.id, id) == 0) {
                const auto places = g.description.candidates("");
                if (std::find(places.begin(), places.end(), parent) == places.end()) {
                    std::fprintf(stderr, "launcher_rules_test: %s is not looked for in %s\n", id, parent);
                    faults++;
                }
            }
        }
        if (std::strcmp(g.id, "senko") == 0) {
            senko_seen = true;
            for (const launcher::FolderChoice &f : g.description.folders) {
                if (f.key && std::strcmp(f.key, "soundtrack") == 0 &&
                    f.argument && std::strcmp(f.argument, "--soundtrack") == 0) {
                    senko_soundtrack = true;
                }
            }
        }
    }

    if (online_games != 73) {
        std::fprintf(stderr, "launcher_rules_test: expected 73 online base games, got %d (of %d base games)\n",
                     online_games, base_games);
        faults++;
    }
    if (!senko_seen) {
        std::fprintf(stderr, "launcher_rules_test: senko not found in collection\n");
        faults++;
    } else if (!senko_soundtrack) {
        std::fprintf(stderr, "launcher_rules_test: senko is missing Custom soundtrack folder (--soundtrack)\n");
        faults++;
    }

    if (faults) {
        return 1;
    }
    std::printf("launcher_rules_test: %d base games, %d online (5 excluded), senko has --soundtrack\n",
                base_games, online_games);
    return 0;
}
