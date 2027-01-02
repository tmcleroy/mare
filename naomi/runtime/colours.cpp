// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from neogecomp's runtime/colours.cpp.
#include "colours.h"

#include "../machine/naomi.h"
#include "../machine/pvr.h"
#include "../video/model_view.h"
#include "../video/ta_scene.h"
#include "game.h"
#include "model.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>

namespace naomicomp::colours {

namespace {
    std::string g_folder; // (the player's saves folder)
    size_t g_at = SIZE_MAX;
    bool g_on = true;
    const Set *g_preview = nullptr;
    int g_previewOf = -1;

    struct Character {
        bool read = false;
        std::map<int, Set> sets;
    };
    std::map<int, Character> g_own;

    std::filesystem::path PathOf(const std::string &text) {
        return std::filesystem::path(std::u8string(text.begin(), text.end()));
    }
    std::string NameOf(int character) {
        const model::Description *m = ThisGame().model;
        if (!m || character < 0 || character >= static_cast<int>(m->characters.size())) {
            return "";
        }
        std::string name = m->characters[static_cast<size_t>(character)];
        while (!name.empty() && (name.back() == '.' || name.back() == ' ')) {
            name.pop_back(); // (Windows will not have them at the end)
        }
        return name;
    }
    std::string PresetFolder(int character) {
        return Folder() + "presets/" + NameOf(character) + "/";
    }
    int Lines() {
        return std::bit_width(TheDescription().rows);
    }

    int Digit(char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    }
    std::optional<uint32_t> Parse(const std::string &word) {
        if ((word.size() != 7 && word.size() != 4) || word[0] != '#') {
            return std::nullopt;
        }
        uint32_t v[3];
        for (size_t part = 0; part < 3; part++) {
            const bool two = word.size() == 7;
            const int high = Digit(word[two ? 1 + 2 * part : 1 + part]), low = two ? Digit(word[2 + 2 * part]) : high;
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            v[part] = static_cast<uint32_t>(high << 4 | low);
        }
        return Quantize((v[0] << 16) | (v[1] << 8) | v[2], TheDescription().format);
    }
    std::vector<std::string> Words(const std::string &line) {
        std::vector<std::string> list;
        std::istringstream in(line);
        for (std::string word; in >> word;) {
            if (word[0] == '#' && !Parse(word)) {
                break; // (a remark)
            }
            list.push_back(word);
        }
        return list;
    }
    void ReadRow(const std::vector<std::string> &list, Set &set, int row) {
        for (size_t n = 0; n < list.size() && n < kInRow; n++) {
            if (const auto colour = Parse(list[n])) {
                uint32_t &at = set[static_cast<size_t>(row) * kInRow + n];
                at = Text(at) == Text(*colour) ? at : *colour;
            }
        }
    }
    std::string RowText(const Set &set, const Set *game, int row) {
        std::string line;
        bool any = false;
        for (int n = 0; n < kInRow; n++) {
            const size_t at = static_cast<size_t>(row * kInRow + n);
            const bool same = n == 0 || (game && (*game)[at] == set[at]);
            any = any || !same;
            line += (n ? " " : "") + (same ? std::string("-") : Text(set[at]));
        }
        return any ? line : "-";
    }

    Character &Read(Naomi &naomi, int character) {
        Character &c = g_own[character];
        if (c.read) {
            return c;
        }
        c.read = true;
        std::ifstream in(PathOf(Folder() + NameOf(character) + ".txt"));
        int set = -1, row = 0;
        for (std::string line; std::getline(in, line);) {
            const std::vector<std::string> list = Words(line);
            if (list.empty()) {
                continue;
            }
            if (list[0][0] == '[') {
                const size_t from = line.find('[') + 1;
                const size_t end = line.find(']');
                const std::string name = end != std::string::npos ? line.substr(from, end - from) : "";
                set = -1;
                row = 0;
                for (int n = 0; n < Sets(character); n++) {
                    if (name == TheDescription().sets[static_cast<size_t>(n)]) {
                        set = n;
                        c.sets[n] = GameSet(naomi, character, n);
                    }
                }
                if (set < 0) {
                    fprintf(stderr, "custom colors: %s has no set called %s\n", NameOf(character).c_str(), name.c_str());
                }
            } else if (set >= 0 && row < Lines()) {
                ReadRow(list, c.sets[set], row++);
            }
        }
        return c;
    }

    // --- Check mode (NAOMICOMP_REPORT_COLOURS=1) ---
    // Swaps red and blue of every active fighter's set and prints "colours: SIDE CHARACTER SET FOUND OTHER"
    bool Reporting() {
        static const bool report = getenv("NAOMICOMP_REPORT_COLOURS") != nullptr;
        return report;
    }
    Set Swapped(Set set) {
        for (uint32_t &c : set) {
            c = ((c & 0xFF) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFF);
        }
        return set;
    }

    bool ApplyPalette(Naomi &naomi, Pvr &pvr) {
        if (!HasColours() || (!g_on && !g_preview && !Reporting())) {
            return false;
        }
        const Description &d = TheDescription();
        if (!d.slots || !d.palette) {
            return false;
        }
        const std::vector<Description::Slot> active = d.slots(naomi);
        if (active.empty()) {
            return false;
        }
        const Format fmt = static_cast<Format>(pvr.regs[ta::kPalRamCtrl >> 2] & 3);
        bool changed = false;
        bool previewed = false;
        static std::map<int, std::array<uint64_t, 4>> lastReport;
        for (const Description::Slot &slot : active) {
            if (slot.character < 0 || slot.set < 0 || slot.set >= Sets(slot.character)) {
                continue;
            }
            const uint64_t rowMask = slot.rows ? slot.rows : d.rows;
            const Set game = GameSet(naomi, slot.character, slot.set);
            Set swapped;
            const Set *own = nullptr;
            if (Reporting()) {
                uint64_t found = 0, other = 0;
                for (int row = 0; row < Lines(); row++) {
                    if (!(rowMask >> row & 1)) {
                        continue;
                    }
                    const int palRow = slot.paletteRow + row;
                    if (palRow < 0 || palRow >= kRows) {
                        continue;
                    }
                    const uint32_t *at = &game[static_cast<size_t>(row) * kInRow];
                    if (std::all_of(at + 1, at + kInRow, [&](uint32_t c) { return c == at[1]; })) {
                        continue;
                    }
                    const uint32_t *nowRaw = &pvr.regs[(ta::kPalette >> 2) + palRow * kInRow];
                    uint32_t outRaw[kInRow];
                    (RepaintRow(at, at, nowRaw, fmt, outRaw) ? found : other) |= uint64_t{1} << row;
                }
                const std::array<uint64_t, 4> key{static_cast<uint64_t>(slot.character), static_cast<uint64_t>(slot.set), found, other};
                const int slotKey = slot.side * 16 + slot.paletteRow;
                if (lastReport[slotKey] != key) {
                    lastReport[slotKey] = key;
                    printf("colours: %d %d %d %llX %llX\n", slot.side, slot.character, slot.set,
                           static_cast<unsigned long long>(found), static_cast<unsigned long long>(other));
                }
                swapped = Swapped(game);
                own = &swapped;
            } else if (!previewed && g_preview && slot.side == 0 && (g_previewOf < 0 || slot.character == g_previewOf)) {
                own = g_preview;
                previewed = true;
            } else if (g_on) {
                const Character &c = Read(naomi, slot.character);
                const auto it = c.sets.find(slot.set);
                own = it != c.sets.end() ? &it->second : nullptr;
            }
            if (!own) {
                continue;
            }
            for (int row = 0; row < Lines(); row++) {
                if (!(rowMask >> row & 1)) {
                    continue;
                }
                const int palRow = slot.paletteRow + row;
                if (palRow < 0 || palRow >= kRows) {
                    continue;
                }
                const size_t at = static_cast<size_t>(row) * kInRow;
                if (std::equal(&game[at] + 1, &game[at] + kInRow, &(*own)[at] + 1)) {
                    continue;
                }
                uint32_t *pal = &pvr.regs[(ta::kPalette >> 2) + palRow * kInRow];
                uint32_t outRaw[kInRow];
                if (RepaintRow(&game[at], &(*own)[at], pal, fmt, outRaw)) {
                    if (!std::equal(pal, pal + kInRow, outRaw)) {
                        std::copy_n(outRaw, kInRow, pal);
                        changed = true;
                    }
                }
            }
        }
        return changed;
    }
} // namespace

bool HasColours() {
    return ThisGame().colours != nullptr;
}
const Description &TheDescription() {
    return *ThisGame().colours;
}
void SavesFolder(const std::string &folder) {
    g_folder = folder;
}
std::string Folder() {
    return (g_folder.empty() ? std::string(".") : g_folder) + "/palettes/";
}
std::string Text(uint32_t rgb) {
    char text[8];
    snprintf(text, sizeof text, "#%02X%02X%02X", (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    return text;
}

bool RepaintRow(const uint32_t game[kInRow], const uint32_t own[kInRow], const uint32_t nowRaw[kInRow], Format fmt, uint32_t outRaw[kInRow]) {
    uint32_t now[kInRow];
    for (int n = 0; n < kInRow; n++) {
        now[n] = Unpack(nowRaw[n], fmt);
    }
    if (std::equal(game + 1, game + kInRow, now + 1)) {
        outRaw[0] = nowRaw[0];
        for (int n = 1; n < kInRow; n++) {
            outRaw[n] = own[n] == game[n] ? nowRaw[n] : Pack(own[n], fmt, nowRaw[n]);
        }
        return true;
    }
    // A light or a glow is a few colors the game goes on changing by themselves: those stay the game's
    int same = 0, others = 0;
    for (int n = 1; n < kInRow; n++) {
        same += game[n] == now[n] && game[n] != 0;
        others += game[n] != now[n];
    }
    if (others <= 4 && same >= 8) {
        outRaw[0] = nowRaw[0];
        for (int n = 1; n < kInRow; n++) {
            outRaw[n] = game[n] == now[n] && own[n] != game[n] ? Pack(own[n], fmt, nowRaw[n]) : nowRaw[n];
        }
        return true;
    }
    // A fade or a flash: single scale + per-channel offset by least squares (in 0..255 channel units)
    const auto ch = [](uint32_t rgb, int part) { return static_cast<float>((rgb >> (16 - 8 * part)) & 0xFF); };
    float meanGame[3] = {}, meanNow[3] = {}, both = 0, square = 0;
    for (int part = 0; part < 3; part++) {
        for (int n = 1; n < kInRow; n++) {
            meanGame[part] += ch(game[n], part) / 15.0f;
            meanNow[part] += ch(now[n], part) / 15.0f;
        }
        for (int n = 1; n < kInRow; n++) {
            const float g = ch(game[n], part) - meanGame[part];
            both += g * (ch(now[n], part) - meanNow[part]);
            square += g * g;
        }
    }
    const float scale = square > 0 ? both / square : 0;
    constexpr float kFar = 37.0f; // (~4.5 levels of 31 in 0..255 units)
    if (square <= 0 || scale < -0.05f || scale > 1.5f) {
        return false;
    }
    for (int n = 1; n < kInRow; n++) {
        for (int part = 0; part < 3; part++) {
            const float made = std::clamp(meanNow[part] + scale * (ch(game[n], part) - meanGame[part]), 0.0f, 255.0f);
            if (std::abs(made - ch(now[n], part)) > kFar) {
                return false;
            }
        }
    }
    outRaw[0] = nowRaw[0];
    for (int n = 1; n < kInRow; n++) {
        if (own[n] == game[n]) {
            outRaw[n] = nowRaw[n];
            continue;
        }
        uint32_t rgb = 0;
        for (int part = 0; part < 3; part++) {
            const uint32_t v = static_cast<uint32_t>(std::clamp(meanNow[part] + scale * (ch(own[n], part) - meanGame[part]), 0.0f, 255.0f) + 0.5f);
            rgb |= v << (16 - 8 * part);
        }
        outRaw[n] = Pack(rgb, fmt, nowRaw[n]);
    }
    return true;
}

int Sets(int character) {
    const int all = static_cast<int>(TheDescription().sets.size());
    return TheDescription().setsOf ? std::clamp(TheDescription().setsOf(character), 1, all) : all;
}
Set GameSet(Naomi &naomi, int character, int set) {
    Set out{};
    const Description &d = TheDescription();
    for (int row = 0; row < Lines(); row++) {
        uint32_t *at = &out[static_cast<size_t>(row) * kInRow];
        if (!(d.rows >> row & 1) || !d.palette || !d.palette(naomi, character, set, row, at)) {
            std::fill_n(at, kInRow, uint32_t{0});
        }
    }
    return out;
}
const Set &OwnSet(Naomi &naomi, int character, int set) {
    Character &c = Read(naomi, character);
    const auto it = c.sets.find(set);
    return it != c.sets.end() ? it->second : c.sets[set] = GameSet(naomi, character, set);
}
void Change(Naomi &naomi, int character, int set, const Set &colours) {
    Read(naomi, character).sets[set] = colours;
}
void Reload() {
    g_own.clear();
}
void Preview(const Set *colours, int character) {
    g_preview = colours;
    g_previewOf = character;
}

int EntryOf(Naomi &naomi, int entry) {
    if (!HasColours() || entry < 0 || entry >= kEntries || !TheDescription().slots) {
        return -1;
    }
    const std::vector<Description::Slot> active = TheDescription().slots(naomi);
    for (const Description::Slot &slot : active) {
        if (slot.side != 0) {
            continue;
        }
        const int own = entry - slot.paletteRow * kInRow;
        if (own >= 0 && own < Lines() * kInRow) {
            return own;
        }
    }
    return -1;
}

bool Save(Naomi &naomi, int character) {
    const Character &c = Read(naomi, character);
    std::string text;
    for (const auto &[set, colours] : c.sets) {
        const Set game = GameSet(naomi, character, set);
        std::string rows;
        bool any = false;
        for (int row = 0; row < Lines(); row++) {
            const std::string line = RowText(colours, &game, row);
            any = any || line != "-";
            rows += line + "\n";
        }
        if (any) {
            text += std::string("\n[") + TheDescription().sets[static_cast<size_t>(set)] + "]\n" + rows;
        }
    }
    const std::string path = Folder() + NameOf(character) + ".txt";
    std::error_code error;
    if (text.empty()) {
        std::filesystem::remove(PathOf(path), error);
        return !error;
    }
    std::filesystem::create_directories(PathOf(Folder()), error);
    {
        std::ofstream out(PathOf(path + ".new"));
        out << "# " << NameOf(character) << ": colors made in the color editor. A [name] for each button's set, then a line for each of\n"
            << "# its " << Lines() << " palettes: 16 colors as #RRGGBB or #RGB, or - for the game's own.\n"
            << text;
        out.flush();
        if (!out) {
            return false;
        }
    }
    std::filesystem::rename(PathOf(path + ".new"), PathOf(path), error);
    return !error;
}

std::vector<std::string> Presets(int character) {
    std::vector<std::string> names;
    std::error_code error;
    for (std::filesystem::directory_iterator at(PathOf(PresetFolder(character)), error), end; !error && at != end; at.increment(error)) {
        if (at->path().extension() == ".txt") {
            const std::u8string name = at->path().stem().u8string();
            names.emplace_back(name.begin(), name.end());
        }
    }
    std::sort(names.begin(), names.end(), [](const std::string &x, const std::string &y) {
        const auto number = [](const std::string &s) {
            const size_t at = s.find_last_not_of("0123456789") + 1;
            return std::pair{s.substr(0, at), at < s.size() && s.size() - at < 9 ? std::stoi(s.substr(at)) : 0};
        };
        return number(x) < number(y);
    });
    return names;
}
bool SavePreset(Naomi &naomi, int character, int set, std::string &name) {
    std::error_code error;
    std::filesystem::create_directories(PathOf(PresetFolder(character)), error);
    for (int n = 1;; n++) {
        name = "Mine " + std::to_string(n);
        if (!std::filesystem::exists(PathOf(PresetFolder(character) + name + ".txt"), error)) {
            break;
        }
    }
    std::ofstream out(PathOf(PresetFolder(character) + name + ".txt"));
    out << "# " << NameOf(character) << ": a set of colors for any of the character's buttons: " << Lines() << " lines, a palette each.\n";
    for (int row = 0; row < Lines(); row++) {
        out << RowText(OwnSet(naomi, character, set), nullptr, row) << "\n";
    }
    out.flush();
    return static_cast<bool>(out);
}
bool ReadPreset(int character, const std::string &name, Set &colours) {
    std::ifstream in(PathOf(PresetFolder(character) + name + ".txt"));
    int row = 0;
    for (std::string line; row < Lines() && std::getline(in, line);) {
        const std::vector<std::string> list = Words(line);
        if (!list.empty() && list[0][0] != '[') {
            ReadRow(list, colours, row++);
        }
    }
    return row > 0;
}
bool RemovePreset(int character, const std::string &name) {
    std::error_code error;
    return std::filesystem::remove(PathOf(PresetFolder(character) + name + ".txt"), error);
}

void Attach(Naomi &naomi) {
    if (HasColours()) {
        naomi.onPalette = [](Naomi &n, Pvr &pvr, const uint32_t *original, std::vector<uint32_t> &lists) {
            if (!ApplyPalette(n, pvr)) {
                return false;
            }
            if (const auto portrait = TheDescription().portrait; portrait && !n.onScene) {
                video::KeepPortraits(pvr.renderData, lists, original, &pvr.regs[ta::kPalette >> 2], portrait);
            }
            return true;
        };
    } else {
        naomi.onPalette = nullptr;
    }
}
void BeforeFrame(const std::vector<int> &values) {
    if (!HasColours()) {
        return;
    }
    if (g_at == SIZE_MAX) {
        g_at = FeatureIndex(kFeature);
    }
    g_on = g_at >= values.size() || values[g_at] == 0;
}

} // namespace naomicomp::colours
