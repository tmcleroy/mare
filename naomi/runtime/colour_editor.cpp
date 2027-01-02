// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from neogecomp's runtime/colour_editor.cpp.
#include "colour_editor.h"

#include "colour_parts.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <map>
#include <random>
#include <utility>

namespace naomicomp::colour_editor {

using namespace colours;

namespace {
    enum ColourRow { kPart, kColour, kScope, kHue, kSaturation, kBrightness, kRed, kGreen, kBlue, kLock, kPutBack, kColourRows };
    enum SetRow { kPreset, kSavePreset, kDeletePreset, kRandom, kUndo, kRedo, kCopy, kPaste, kResetSet, kPicture, kSetRows };
    enum Scope { kOne, kShades, kWholePart, kEverything, kScopes };
    constexpr const char *kScopeNames[kScopes] = {"This color", "Its shades", "Whole part", "Everything"};
    using Entries = std::bitset<kEntries>;

    constexpr int kSaveAfter = 45, kBlinkFor = 40, kBlinkEvery = 5, kAskFor = 120; // (frames)
    constexpr size_t kMostUndo = 200;
    constexpr float kGrey = 0.14f, kDark = 0.10f; // (a color with less saturation or brightness than these has no hue to go by)
    constexpr float kNear = 32;                   // (degrees of hue, from one shade to the next)

    struct Hsv {
        float h = 0, s = 0, v = 0; // (0 to 360, 0 to 1, 0 to 1)
    };
    Hsv ToHsv(const float (&c)[3]) {
        const float high = std::max({c[0], c[1], c[2]}), low = std::min({c[0], c[1], c[2]}), span = high - low;
        Hsv out;
        out.v = high;
        out.s = high > 0 ? span / high : 0;
        if (span > 0) {
            out.h = 60 * (high == c[0] ? (c[1] - c[2]) / span : high == c[1] ? 2 + (c[2] - c[0]) / span : 4 + (c[0] - c[1]) / span);
            out.h += out.h < 0 ? 360 : 0;
        }
        return out;
    }
    Hsv ToHsv(uint32_t rgb) {
        const float c[3] = {((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f};
        return ToHsv(c);
    }
    uint32_t ToRgb(const Hsv &c) {
        const Format fmt = TheDescription().format;
        const float h = std::fmod(c.h + 720, 360.0f) / 60;
        const auto part = [&](float n) {
            const float k = std::fmod(n + h, 6.0f);
            return static_cast<uint32_t>(std::clamp((c.v - c.v * c.s * std::clamp(std::min(k, 4 - k), 0.0f, 1.0f)) * 255.0f + 0.5f, 0.0f, 255.0f));
        };
        return Quantize((part(5) << 16) | (part(3) << 8) | part(1), fmt);
    }
    float Apart(float a, float b) {
        return std::fabs(std::fmod(a - b + 540, 360.0f) - 180);
    }
    uint32_t Shown(uint32_t rgb) { // (red in the low byte, 0xAABBGGRR)
        return 0xFF000000u | ((rgb & 0xFF) << 16) | (rgb & 0xFF00u) | ((rgb >> 16) & 0xFF);
    }

    struct Before {
        int set;
        Set colours;
    };
    struct Change {
        bool on = false;
        bool levels = false; // (red, green and blue, not hue and the rest)
        Set from{};
        Hsv first, now;      // (the color chosen's)
        int add[3] = {};
    };
    struct State {
        bool on = false;
        int character = 0, set = 0;
        int part = 0, colour = 1, scope = kShades;
        Entries locked;
        int page = kColours, row[kPages] = {0, kColour, 0, 0};
        Change change;
        std::vector<Before> undo, redo;
        int64_t copied = -1;
        std::vector<std::string> presets;
        std::vector<Description::Part> parts = {{0, -1}};
        int preset = 0;       // (0: none; the character's own buttons, then the saved ones)
        Set beforePreset{};
        int deleteFor = 0;
        int unsaved = -1;     // frames since a change not yet written (-1: none)
        int blink = 0;
        bool compare = false;
        int wanted = -3;
        bool picture = false;
        std::string said;
        Set shown{};          // (what the picture has now)
    } g;

    const std::vector<Description::Part> &Parts() {
        return g.parts;
    }
    int PartRow() {
        return Parts()[static_cast<size_t>(g.part)].row;
    }
    size_t At() {
        return static_cast<size_t>(PartRow() * kInRow + g.colour);
    }
    const Set &Now(Naomi &naomi) {
        return OwnSet(naomi, g.character, g.set);
    }

    bool Alike(const Set &game, int row, int other) {
        int same = 0;
        for (int n = 1; n < kInRow; n++) {
            const uint32_t *from = &game[static_cast<size_t>(row) * kInRow];
            same += std::find(from + 1, from + kInRow, game[static_cast<size_t>(other * kInRow + n)]) != from + kInRow;
        }
        return same >= 6;
    }
    bool Darker(const Hsv &a, const Hsv &b) {
        if (b.v > a.v + 0.02f) {
            return false;
        }
        const bool greyA = a.s < kGrey, greyB = b.s < kGrey;
        if (b.v < 0.28f) {
            return !greyA || greyB || b.v < kDark || Apart(a.h, b.h) < 60;
        }
        return greyA == greyB && (greyA || Apart(a.h, b.h) <= kNear);
    }
    std::array<int, kInRow> Ramps(Naomi &naomi, int row) {
        std::array<int, kInRow> ramp{};
        const int sets = std::min(Sets(g.character), 4);
        std::array<Set, 4> all;
        for (int n = 0; n < sets; n++) {
            all[static_cast<size_t>(n)] = GameSet(naomi, g.character, n);
        }
        for (int n = 2; n < kInRow; n++) {
            int on = 0;
            for (int set = 0; set < sets; set++) {
                const uint32_t *at = &all[static_cast<size_t>(set)][static_cast<size_t>(row * kInRow + n)];
                on += Darker(ToHsv(at[-1]), ToHsv(at[0])) ? (set ? 2 : 3) : 0;
            }
            ramp[static_cast<size_t>(n)] = ramp[static_cast<size_t>(n) - 1] + (on > sets ? 0 : 1);
        }
        return ramp;
    }
    Entries Reach(Naomi &naomi, int scope) {
        Entries out;
        const Set game = GameSet(naomi, g.character, g.set);
        const int row = PartRow();
        const size_t at = At();
        const std::array<int, kInRow> ramp = Ramps(naomi, row);
        for (int n = 1; n < kInRow; n++) {
            const size_t e = static_cast<size_t>(row * kInRow + n);
            out[e] = scope >= kWholePart || e == at || (scope == kShades && ramp[static_cast<size_t>(n)] == ramp[static_cast<size_t>(g.colour)]);
        }
        const Entries here = out;
        for (const Description::Part &part : Parts()) {
            if (part.row == row || (scope != kEverything && !Alike(game, row, part.row))) {
                continue;
            }
            for (int n = 1; n < kInRow; n++) {
                const size_t e = static_cast<size_t>(part.row * kInRow + n);
                bool same = scope == kEverything;
                for (int m = 1; m < kInRow && !same; m++) {
                    const size_t from = static_cast<size_t>(row * kInRow + m);
                    same = here[from] && game[from] == game[e];
                }
                out[e] = out[e] || same;
            }
        }
        return out;
    }
    Entries Changed(Naomi &naomi) {
        return Reach(naomi, g.scope) & ~g.locked;
    }

    void Say(std::string words) {
        g.said = std::move(words);
    }
    void Put(Naomi &naomi, const Set &colours) {
        colours::Change(naomi, g.character, g.set, colours);
        g.unsaved = 0;
        g.blink = 0;
    }
    void Remember(Naomi &naomi) {
        g.undo.push_back({g.set, Now(naomi)});
        if (g.undo.size() > kMostUndo) {
            g.undo.erase(g.undo.begin());
        }
        g.redo.clear();
    }
    void Settle() {
        g.change = Change();
    }
    void Took() {
        Settle();
        g.blink = kBlinkFor;
        g.deleteFor = 0;
    }
    void TakePart(int part, bool show) {
        g.part = part;
        if (show) {
            g.wanted = Parts()[static_cast<size_t>(part)].animation;
        }
        Took();
    }

    void MakeChange(Naomi &naomi) {
        const Format fmt = TheDescription().format;
        const Change &c = g.change;
        Set out = c.from;
        const Entries to = Changed(naomi);
        for (size_t e = 0; e < out.size(); e++) {
            if (!to[e]) {
                continue;
            }
            if (c.levels) {
                out[e] = FromLevels(Level(c.from[e], fmt, 0) + c.add[0], Level(c.from[e], fmt, 1) + c.add[1],
                                    Level(c.from[e], fmt, 2) + c.add[2], fmt);
                continue;
            }
            Hsv v = ToHsv(c.from[e]);
            if (e == At()) {
                v = c.now;
            } else {
                const bool wasGrey = v.s < 0.02f;
                v.h = wasGrey ? c.now.h : v.h + c.now.h - c.first.h;
                v.s = std::clamp(c.first.s > 0.05f ? v.s * c.now.s / c.first.s : v.s + c.now.s - c.first.s, 0.0f, 1.0f);
                v.v = std::clamp(c.first.v > 0.05f ? v.v * c.now.v / c.first.v : v.v + c.now.v - c.first.v, 0.0f, 1.0f);
            }
            out[e] = ToRgb(v);
        }
        Put(naomi, out);
    }
    void Slide(Naomi &naomi, int row, int by) {
        const Format fmt = TheDescription().format;
        const bool levels = row >= kRed;
        if (g.locked[At()]) {
            Say("LOCKED: UNLOCK IT TO CHANGE IT");
            return;
        }
        if (!g.change.on || g.change.levels != levels) {
            const Hsv last = g.change.now;
            const bool had = g.change.on && !g.change.levels;
            Remember(naomi);
            g.change = Change();
            g.change.on = true;
            g.change.levels = levels;
            g.change.from = Now(naomi);
            g.change.first = g.change.now = ToHsv(g.change.from[At()]);
            if (had && g.change.first.s < 0.02f) {
                g.change.first.h = g.change.now.h = last.h;
            }
        }
        Hsv &now = g.change.now;
        switch (row) {
        case kHue: now.h = std::fmod(now.h + 5.0f * static_cast<float>(by) + 360, 360.0f); break;
        case kSaturation: now.s = std::clamp(now.s + 0.04f * static_cast<float>(by), 0.0f, 1.0f); break;
        case kBrightness: now.v = std::clamp(now.v + 0.04f * static_cast<float>(by), 0.0f, 1.0f); break;
        default: {
            const int part = row - kRed;
            const int steps = Steps(fmt, part), step = steps > 64 ? 4 : 1;
            const int from = Level(g.change.from[At()], fmt, part);
            g.change.add[part] = std::clamp(from + g.change.add[part] + by * step, 0, steps) - from;
            break;
        }
        }
        MakeChange(naomi);
    }

    void SetButton(int set) {
        g.set = set;
        g.preset = 0;
        Settle();
        g.blink = 0;
    }
    void Swap(Naomi &naomi, std::vector<Before> &from, std::vector<Before> &to, const char *none, const char *done) {
        if (from.empty()) {
            Say(none);
            return;
        }
        const Before last = from.back();
        from.pop_back();
        SetButton(last.set);
        to.push_back({g.set, Now(naomi)});
        Put(naomi, last.colours);
        Say(done);
    }

    std::vector<std::string> Sources() {
        std::vector<std::string> list;
        for (int n = 0; n < Sets(g.character); n++) {
            list.push_back(std::string("Game's ") + TheDescription().sets[static_cast<size_t>(n)]);
        }
        list.insert(list.end(), g.presets.begin(), g.presets.end());
        return list;
    }
    void StepPreset(Naomi &naomi, int by) {
        const std::vector<std::string> list = Sources();
        const int count = static_cast<int>(list.size()) + 1;
        if (!g.preset) {
            g.beforePreset = Now(naomi);
            Remember(naomi);
        }
        g.preset = ((g.preset + by) % count + count) % count;
        Settle();
        Set out = g.beforePreset;
        if (g.preset > Sets(g.character)) {
            if (!ReadPreset(g.character, list[static_cast<size_t>(g.preset) - 1], out)) {
                Say("CANNOT READ IT");
            }
        } else if (g.preset) {
            out = GameSet(naomi, g.character, g.preset - 1);
        }
        Put(naomi, out);
        if (!g.preset && !g.undo.empty()) {
            g.undo.pop_back();
        }
    }

    void Randomise(Naomi &naomi) {
        static std::mt19937 random{std::random_device{}()};
        const auto between = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
        Remember(naomi);
        Settle();
        const Set game = GameSet(naomi, g.character, g.set);
        struct Thing {
            float turn, saturation, brightness;
        };
        std::map<uint32_t, Thing> known;
        Set out = Now(naomi);
        for (const Description::Part &part : Parts()) {
            const std::array<int, kInRow> ramp = Ramps(naomi, part.row);
            Thing thing{};
            for (int n = 1; n < kInRow; n++) {
                const size_t e = static_cast<size_t>(part.row * kInRow + n), at = static_cast<size_t>(n);
                const Hsv own = ToHsv(game[e]);
                if (n == 1 || ramp[at] != ramp[at - 1]) {
                    const auto same = known.find(game[e]);
                    thing = same != known.end() ? same->second : Thing{between(0, 360), between(0.6f, 1.25f), between(0.8f, 1.2f)};
                }
                known.emplace(game[e], thing);
                if (!g.locked[e]) {
                    out[e] = ToRgb({own.h + thing.turn, std::min(own.s * thing.saturation, 1.0f), std::min(own.v * thing.brightness, 1.0f)});
                }
            }
        }
        Put(naomi, out);
        Say("RANDOM COLORS");
    }
    void PutBackGames(Naomi &naomi, const Entries &which) {
        Remember(naomi);
        Settle();
        const Set game = GameSet(naomi, g.character, g.set);
        Set out = Now(naomi);
        for (size_t e = 0; e < out.size(); e++) {
            out[e] = which[e] ? game[e] : out[e];
        }
        Put(naomi, out);
    }
    void WriteFile(Naomi &naomi) {
        if (g.unsaved < 0) {
            return;
        }
        g.unsaved = -1;
        if (!Save(naomi, g.character)) {
            Say("NOT SAVED: CANNOT WRITE TO THE PALETTES FOLDER");
        }
    }
} // namespace

bool On() {
    return g.on;
}
void Begin(Naomi &naomi, int character) {
    if (g.on && character == g.character) {
        return;
    }
    if (g.on) {
        WriteFile(naomi);
    }
    State next;
    if (g.on) {
        next.page = g.page;
        std::copy(std::begin(g.row), std::end(g.row), next.row);
        next.scope = g.scope;
        next.copied = g.copied;
        next.set = std::min(g.set, Sets(character) - 1);
    }
    next.on = true;
    next.character = character;
    next.presets = Presets(character);
    if (TheDescription().parts) {
        next.parts = TheDescription().parts(naomi, character);
    } else {
        next.parts = DefaultParts(naomi, character);
    }
    if (next.parts.empty()) {
        next.parts = {{0, -1}};
    }
    g = std::move(next);
}
void End(Naomi &naomi) {
    if (g.on) {
        WriteFile(naomi);
        g = State();
        Preview(nullptr);
    }
}

Page ShownPage() {
    return static_cast<Page>(g.page);
}
void NextPage() {
    g.page = (g.page + 1) % kPages;
    g.preset = 0;
}
int Row() {
    return g.row[g.page];
}
void Down(int by) {
    constexpr int kCounts[kPages] = {kFighterRows, kColourRows, kSetRows, 1};
    g.row[g.page] = (g.row[g.page] + by + kCounts[g.page]) % kCounts[g.page];
    g.deleteFor = 0;
}
void StepButton(Naomi &, int by) {
    const int count = Sets(g.character);
    SetButton((g.set + by + count) % count);
}

void Across(Naomi &naomi, int by, bool again) {
    if (g.page == kColours) {
        const int row = g.row[kColours];
        switch (row) {
        case kPart: TakePart((g.part + by + static_cast<int>(Parts().size())) % static_cast<int>(Parts().size()), true); break;
        case kColour:
            g.colour = (g.colour - 1 + by + kInRow - 1) % (kInRow - 1) + 1;
            Took();
            break;
        case kScope:
            g.scope = (g.scope + by + kScopes) % kScopes;
            Took();
            break;
        case kLock:
            if (!again) {
                Act(naomi);
            }
            break;
        case kPutBack: break;
        default: Slide(naomi, row, by); break;
        }
    } else if (g.page == kSet && g.row[kSet] == kPreset) {
        StepPreset(naomi, by);
    }
}

bool Act(Naomi &naomi) {
    if (g.page == kColours) {
        const Entries reach = Reach(naomi, g.scope);
        if (g.row[kColours] == kLock) {
            g.locked = g.locked[At()] ? g.locked & ~reach : g.locked | reach;
            Settle();
            return true;
        }
        if (g.row[kColours] == kPutBack) {
            PutBackGames(naomi, reach & ~g.locked);
            return true;
        }
        return false;
    }
    const int asked = g.deleteFor;
    g.deleteFor = 0;
    switch (g.row[kSet]) {
    case kPreset: break;
    case kSavePreset: {
        std::string name;
        const bool saved = SavePreset(naomi, g.character, g.set, name);
        g.presets = Presets(g.character);
        Say(saved ? "SAVED AS PRESET: " + name : "NOT SAVED");
        break;
    }
    case kDeletePreset: {
        const int which = g.preset - Sets(g.character) - 1;
        if (which < 0) {
            Say("CHOOSE A SAVED PRESET ON THE PRESET ROW FIRST");
        } else if (!asked) {
            g.deleteFor = kAskFor;
            Say("DELETE " + g.presets[static_cast<size_t>(which)] + "? PRESS AGAIN");
        } else {
            const std::string name = g.presets[static_cast<size_t>(which)];
            Say(RemovePreset(g.character, name) ? "DELETED: " + name : "NOT DELETED");
            g.presets = Presets(g.character);
            g.preset = 0;
        }
        break;
    }
    case kRandom: Randomise(naomi); break;
    case kUndo: Undo(naomi); break;
    case kRedo: Swap(naomi, g.redo, g.undo, "NOTHING TO REDO", "DONE AGAIN"); break;
    case kCopy:
        g.copied = static_cast<int64_t>(Now(naomi)[At()]);
        Say("COPIED " + Text(static_cast<uint32_t>(g.copied)));
        break;
    case kPaste:
        if (g.copied < 0) {
            Say("COPY A COLOR FIRST");
        } else if (g.locked[At()]) {
            Say("LOCKED: UNLOCK IT TO CHANGE IT");
        } else {
            Remember(naomi);
            g.change = Change();
            g.change.from = Now(naomi);
            g.change.first = ToHsv(g.change.from[At()]);
            g.change.now = ToHsv(static_cast<uint32_t>(g.copied));
            MakeChange(naomi);
            Settle();
        }
        break;
    case kResetSet:
        PutBackGames(naomi, Entries().set());
        Say("THE GAME'S COLORS ARE BACK");
        break;
    case kPicture: g.picture = true; break;
    default: break;
    }
    if (g.row[kSet] != kPreset && g.row[kSet] != kSavePreset && g.row[kSet] != kPicture && g.row[kSet] != kDeletePreset) {
        g.preset = 0;
    }
    return true;
}
void Undo(Naomi &naomi) {
    Swap(naomi, g.undo, g.redo, "NOTHING TO UNDO", "UNDONE");
}
void Compare(bool on) {
    g.compare = on;
}

int Chosen() {
    return static_cast<int>(At());
}
void Choose(Naomi &, int entry) {
    for (size_t n = 0; n < Parts().size(); n++) {
        if (Parts()[n].row == entry / kInRow) {
            g.colour = entry % kInRow;
            TakePart(static_cast<int>(n), false);
        }
    }
}
bool Point(Naomi &naomi, int entry) {
    const bool own = entry >= 0 && (entry % kInRow) &&
                     std::any_of(Parts().begin(), Parts().end(), [&](const Description::Part &p) { return p.row == entry / kInRow; });
    if (own && entry != Chosen()) {
        Choose(naomi, entry);
    }
    return own;
}

int WantedAnimation() {
    return std::exchange(g.wanted, -3);
}
std::string Said() {
    return std::exchange(g.said, std::string());
}
bool WantsPicture() {
    return std::exchange(g.picture, false);
}

void Frame(Naomi &naomi) {
    if (g.unsaved >= 0 && ++g.unsaved > kSaveAfter) {
        WriteFile(naomi);
    }
    g.deleteFor = std::max(g.deleteFor - 1, 0);
    g.shown = g.compare ? GameSet(naomi, g.character, g.set) : Now(naomi);
    if (g.blink > 0) {
        if (!g.compare && g.page == kColours && g.blink / kBlinkEvery % 2) {
            const Entries reach = Changed(naomi);
            for (size_t e = 0; e < g.shown.size(); e++) {
                if (reach[e]) {
                    const uint32_t c = g.shown[e];
                    const int lum = 2 * static_cast<int>((c >> 16) & 0xFF) + 3 * static_cast<int>((c >> 8) & 0xFF) + static_cast<int>(c & 0xFF);
                    g.shown[e] = lum > 760 ? 0x000000u : 0xFFFFFFu;
                }
            }
        }
        g.blink--;
    }
    Preview(&g.shown, g.character);
}

void Fill(Naomi &naomi, model::Panel &p, std::vector<model::Panel::Row> viewer) {
    p.tabs = {"Fighter", "Colors", "Set"};
    p.tab = g.page;
    p.chosen = g.row[g.page];
    const Set &now = Now(naomi);
    const Set game = GameSet(naomi, g.character, g.set);
    const std::string button = TheDescription().sets[static_cast<size_t>(g.set)];
    const Entries reach = Reach(naomi, g.scope);
    if (g.page == kFighter) {
        p.rows = std::move(viewer);
        p.rows[kButton] = {button.size() <= 2 ? "Button" : "Colors", button, false, false, g.set != 0};
        return;
    }
    if (g.page == kSet) {
        const std::vector<std::string> list = Sources();
        p.rows.resize(kSetRows);
        p.rows[kPreset] = {"Preset", g.preset ? list[static_cast<size_t>(g.preset) - 1] : "-", false, false, g.preset != 0};
        p.rows[kSavePreset] = {"Save as a preset", ""};
        p.rows[kDeletePreset] = {"Delete preset", "", g.preset <= Sets(g.character)};
        p.rows[kRandom] = {"Random colors", "", false, true};
        p.rows[kUndo] = {"Undo", "", g.undo.empty()};
        p.rows[kRedo] = {"Redo", "", g.redo.empty()};
        p.rows[kCopy] = {"Copy the color", "", false, true};
        p.rows[kPaste] = {"Paste the color", "", g.copied < 0};
        p.rows[kResetSet] = {(button.size() <= 2 ? "Reset button " : "Reset ") + button, "", now == game, true};
        p.rows[kPicture] = {"Save picture", ""};
        p.rows[kCopy].chip = Shown(now[At()]);
        p.rows[kPaste].chip = g.copied >= 0 ? Shown(static_cast<uint32_t>(g.copied)) : 0;
        return;
    }
    const Format fmt = TheDescription().format;
    const uint32_t colour = now[At()];
    const Description::Part &part = Parts()[static_cast<size_t>(g.part)];
    const bool sliding = g.change.on && !g.change.levels;
    const Hsv hsv = sliding ? g.change.now : ToHsv(colour);
    p.rows.resize(kColourRows);
    p.rows[kPart] = {"Part", std::string(g.part == 0 ? "Body" : part.animation == -2 ? "In play" : "Effect") + "  " + std::to_string(g.part + 1) + "/" +
                                 std::to_string(Parts().size())};
    p.rows[kColour] = {"Color", std::to_string(g.colour) + "/15"};
    p.rows[kScope] = {"Change", kScopeNames[g.scope]};
    const auto percent = [](float v) { return std::to_string(static_cast<int>(v * 100 + 0.5f)); };
    p.rows[kHue] = {"Hue", std::to_string(static_cast<int>(hsv.h + 0.5f) % 360), false, true};
    p.rows[kSaturation] = {"Saturation", percent(hsv.s)};
    p.rows[kBrightness] = {"Brightness", percent(hsv.v)};
    p.rows[kRed] = {"Red", std::to_string(Level(colour, fmt, 0))};
    p.rows[kGreen] = {"Green", std::to_string(Level(colour, fmt, 1))};
    p.rows[kBlue] = {"Blue", std::to_string(Level(colour, fmt, 2))};
    constexpr int kCells = 24;
    for (int cell = 0; cell < kCells; cell++) {
        const float along = static_cast<float>(cell) / (kCells - 1);
        p.rows[kHue].bar.push_back(Shown(ToRgb({along * 359, std::max(hsv.s, 0.6f), std::max(hsv.v, 0.7f)})));
        p.rows[kSaturation].bar.push_back(Shown(ToRgb({hsv.h, along, std::max(hsv.v, 0.3f)})));
        p.rows[kBrightness].bar.push_back(Shown(ToRgb({hsv.h, hsv.s, along})));
        p.rows[kRed].bar.push_back(Shown(FromLevels(static_cast<int>(along * Steps(fmt, 0) + 0.5f), Level(colour, fmt, 1), Level(colour, fmt, 2), fmt)));
        p.rows[kGreen].bar.push_back(Shown(FromLevels(Level(colour, fmt, 0), static_cast<int>(along * Steps(fmt, 1) + 0.5f), Level(colour, fmt, 2), fmt)));
        p.rows[kBlue].bar.push_back(Shown(FromLevels(Level(colour, fmt, 0), Level(colour, fmt, 1), static_cast<int>(along * Steps(fmt, 2) + 0.5f), fmt)));
    }
    p.rows[kHue].at = hsv.h / 360.0f;
    p.rows[kSaturation].at = hsv.s;
    p.rows[kBrightness].at = hsv.v;
    for (int n = 0; n < 3; n++) {
        p.rows[static_cast<size_t>(kRed + n)].at = static_cast<float>(Level(colour, fmt, n)) / static_cast<float>(Steps(fmt, n));
    }
    p.rows[kLock] = {"Locked", g.locked[At()] ? "Yes" : "No", false, true, g.locked[At()]};
    p.rows[kPutBack] = {"Game's color back", "", (reach & ~g.locked).none()};
    p.swatchesAfter = kColour;
    for (int n = 1; n < kInRow; n++) {
        const size_t e = static_cast<size_t>(PartRow() * kInRow + n);
        p.swatches.push_back({Shown(now[e]), reach[e], g.locked[e]});
    }
    p.swatch = g.colour - 1;
    p.was = Shown(game[At()]);
    p.now = Shown(colour);
    p.colour = Text(colour);
}

} // namespace naomicomp::colour_editor
