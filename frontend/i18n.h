// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp; after cps2recomp's.
//
// The port's words in the player's language (recomp-common/i18n.h), beside recomp-common's own tables (the shared
// menu's and launcher's): in Spanish, Korean and Brazilian Portuguese, every feature's, the boards' options' and the
// launcher's. A text neither has stays in English. The games' own words (on the board's screen) are never changed.
#pragma once

#ifndef MARE_I18N_INCLUDED
#include "../recomp-common/i18n.h"
#endif
#include "gadget_rows.h"
#include "i18n_es.h"
#include "i18n_ko.h"
#include "i18n_pt_br.h"

#include <initializer_list>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>

namespace port {

// A text put together from a pattern ({}, as recomp::i18n::Format) and its parts, in English; and, so that it is found
// when it is looked up whole (a feature's description, which goes from the game's program to the launcher in English),
// the same put together in Spanish, Korean and Brazilian Portuguese, of the pattern and the parts there is a translation for.
inline std::string Compose(const std::string &pattern, std::initializer_list<std::string> parts) {
    struct LangTables {
        const char *code;
        std::unordered_map<std::string, std::string> table;
        std::map<std::string, std::string> composed; // (kept as long as the program runs: Add keeps no copy)
    };
    static LangTables langs[] = {
        {"es",
         [] {
             std::unordered_map<std::string, std::string> all;
             for (const recomp::i18n::Entry &one : kSpanish) {
                 all.emplace(one.english, one.translated);
             }
             return all;
         }(),
         {}},
        {"pt-BR",
         [] {
             std::unordered_map<std::string, std::string> all;
             for (const recomp::i18n::Entry &one : kPortuguese) {
                 all.emplace(one.english, one.translated);
             }
             return all;
         }(),
         {}},
        {"ko",
         [] {
             std::unordered_map<std::string, std::string> all;
             for (const recomp::i18n::Entry &one : kKorean) {
                 all.emplace(one.english, one.translated);
             }
             return all;
         }(),
         {}},
    };
    static std::mutex lock;
    std::string english = recomp::i18n::Format(pattern, parts);
    std::lock_guard<std::mutex> hold(lock);
    for (LangTables &lang : langs) {
        if (lang.composed.count(english)) {
            continue;
        }
        bool any = false;
        auto look = [&](const std::string &text) {
            const auto whole = lang.table.find(text);
            const auto put = lang.composed.find(text);
            any = any || whole != lang.table.end() || put != lang.composed.end();
            return whole != lang.table.end() ? whole->second : put != lang.composed.end() ? put->second : text;
        };
        // (Format takes a list written out: the most parts a pattern has is five)
        std::string part[5];
        size_t n = 0;
        for (const std::string &one : parts) {
            if (n < 5) {
                part[n++] = look(one);
            }
        }
        const std::string text = recomp::i18n::Format(look(pattern), {part[0], part[1], part[2], part[3], part[4]});
        if (any) {
            const auto kept = lang.composed.emplace(english, text).first;
            const recomp::i18n::Entry entry{kept->first.c_str(), kept->second.c_str()};
            recomp::i18n::Add(lang.code, &entry, 1);
        }
    }
    return english;
}

namespace detail {
    // The features' texts that are put together in runtime/ (features.cpp, shmup.cpp), which knows
    // nothing of languages: the same patterns and parts, here
    inline void ComposeFeatures() {
        // (the buttons: every game.cfg's)
        for (const char *button : {"A", "Attack", "Attack 1", "Attack 2", "B", "Beast", "Bomb", "Boost", "C", "Capture ball", "Change weapon",
                                   "Dodge", "Free", "Guard", "Heavy Kick", "Heavy Punch", "Heavy attack", "Heavy kick",
                                   "Heavy punch", "High attack", "Horizontal", "Hug launcher", "Jump", "Kick", "Laser",
                                   "Left kick", "Left punch", "Light Kick", "Light Punch", "Light attack", "Light kick",
                                   "Light punch", "Low attack", "Medium kick", "Medium punch", "Overhead", "Punch",
                                   "Right kick", "Right punch", "Roll", "Rotate left", "Rotate left (2nd)", "Rotate right", "Rotate right (2nd)",
                                   "Shot", "Sidestep", "Slash 1", "Slash 2", "Slash A", "Slash B", "Special",
                                   "Special attack", "Special item", "Sword", "Tag", "Vertical",
                                   "Full auto", "Rapid", "Hyper", "Formation", "Charge", "Option", "Phantom", "Dragon",
                                   "Beam", "Capture", "Choose magic", "Kakusei", "Guard barrier", "Lard attack",
                                   "Shot left", "Shot right", "Rapid shot", "Weapon", "Button B", "Button C", "Button 3"}) {
            Compose("Autofire: {}", {button});
        }
        // (the gadgets)
        const std::string about = port::kGadgetAbout;
        for (const char *what : {port::kCountersDescription, port::kCommonGadgets[0].description, port::kCommonGadgets[1].description,
                                 port::kCommonGadgets[2].description}) {
            Compose("{}{}", {what, about});
        }
        Compose("{}{}", {"Fills the sides of a wide window with the game's own pictures, or a blur of it.",
                         " Make the pictures in MARE: Settings > Make side art."});
    }
} // namespace detail

inline void AddTranslations() {
    static const bool added = [] {
        recomp::i18n::Add("pt-BR", kPortuguese);
        recomp::i18n::Add("es", kSpanish);
        recomp::i18n::Add("ko", kKorean);
        detail::ComposeFeatures();
        return true;
    }();
    (void)added;
}

} // namespace port
