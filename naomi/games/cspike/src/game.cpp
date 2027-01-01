// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Cannon Spike: the game's features (games/cspike/PROGRESS.md)
#include "cspike.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/box_rows.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <cstring>

namespace naomicomp {

namespace {
    namespace cs = cspike;

    enum Feature { kFreePlay, kOneButtonSpecial, kHiddenCharacters, kStartMission, kInfiniteHealth, kInfiniteSpecials, kHitBoxes, kInputDisplay };

    // (the input display's names for the board's buttons 1 to 6)
    const char *const kButtonNames[6] = {"S", "A", "M", "4", "5", "6"};

    training::InputHistory g_inputs;
    bool g_hidden = false;  // (the Hidden characters choice, for the native calls)
    int g_startMission = 0; // (the Start at mission choice, for the native call: 0 the game's own, Mission 1)

    // (from a step's own hit areas to its picture: runtime/shown_boxes.h)
    constexpr unsigned kBoxesBehind = 1;

    template <typename T>
    T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof(T));
        return v;
    }
    template <typename T>
    void Write(Naomi &naomi, uint32_t address, T v) {
        if (Read<T>(naomi, address) != v) {
            std::memcpy(naomi.RamWrite(address, sizeof(T)), &v, sizeof(T));
        }
    }

    // The player's object while they are in play and alive (0: not in, or at the continue screen)
    uint32_t Alive(Naomi &naomi, int player) {
        const uint32_t object = Read<uint32_t>(naomi, cs::kHud + cs::kHudSize * static_cast<uint32_t>(player) + cs::kHudObject);
        if (object < cs::kObjectsFrom || object >= cs::kObjectsTo || (object & 3)) {
            return 0;
        }
        const float health = Read<float>(naomi, object + cs::kHealth), full = Read<float>(naomi, object + cs::kHealthFull);
        return full >= cs::kHealthAtStart && full <= cs::kHealthMost && health > 0.0f && health <= full ? object : 0;
    }

    // Start at mission: as a new game's player select begins, just after the game puts its first mission there
    bool AtNewGame(SH4 &, void *context) {
        if (g_startMission > 0) {
            Write<uint32_t>(*static_cast<Naomi *>(context), cs::kMission, static_cast<uint32_t>(g_startMission));
        }
        return false;
    }
    // Hidden characters: the player select goes through all seven, and Cammy's second outfit is open. The board's own settings
    // are not written
    bool AtSelectBegins(SH4 &, void *context) {
        if (g_hidden) {
            Write<uint32_t>(*static_cast<Naomi *>(context), cs::kSelectCount, cs::kSelectAll);
        }
        return false;
    }
    bool AtCammy2Open(SH4 &cpu, void *) {
        if (!g_hidden) {
            return false;
        }
        cpu.R[0] = 1;
        cpu.PC = cpu.PR;
        return true;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(cs::kSelectBegins, AtSelectBegins, &naomi);
        naomi.cpu.SetNativeCall(cs::kCammy2Open, AtCammy2Open, &naomi);
        naomi.cpu.SetNativeCall(cs::kNewGame, AtNewGame, &naomi);
    }

    // The kinds of box, and the Hit boxes page's row for each (its first choice the color it has here)
    enum BoxKind : size_t { kBoxShip, kBoxStrike, kBoxShot, kBoxTarget };
    constexpr boxes::Kind kBoxKinds[] = {
        {"hit_box_ship", "Player", "Where each player can be hit.", boxes::kYellow, 255, 255, 0},
        {"hit_box_strike", "Enemy attacks", "What hits the players: bullets, blows and the like.", boxes::kRed, 255, 70, 70},
        {"hit_box_shot", "Player attacks", "What the players' shots and attacks hit with. Shown with Everything.", boxes::kOrange, 255, 160, 0},
        {"hit_box_target", "Where enemies are hit", "Where enemies and objects can be hit. Shown with Everything.", boxes::kGreen, 60, 255, 60},
    };
    boxes::Colors g_boxColors(kBoxKinds);

    // Hit boxes: the spheres of the hit tests (cspike.h, kAreas), each put where the picture shows it through the game's camera
    ShownBoxes g_picture(kBoxesBehind);
    bool InRam(uint32_t address) {
        return (address & 0x1C000003u) == 0x0C000000u;
    }
    class BoxMaker {
    public:
        explicit BoxMaker(Naomi &naomi)
            : m_naomi(naomi), m_scale(Read<float>(naomi, cs::kViewScale)) {
            for (uint32_t n = 0; n < 16; n++) {
                m_view[n] = Read<float>(naomi, cs::kView + 4 * n);
            }
        }
        void List(uint32_t group, uint32_t channel, BoxKind kind) {
            if (!g_boxColors.Put(kind, m_colour)) {
                return;
            }
            const uint32_t at = 4 * channel;
            uint32_t thing = Next(cs::kAreas + 0xC * group + at);
            for (int n = 0; n < 512 && InRam(thing); n++, thing = Next(thing + 0xC + at)) {
                uint32_t part = Next(thing + at);
                for (int k = 0; k < 64 && InRam(part); k++, part = Next(part + at)) {
                    Spheres(Next(part + 0xC + at), channel == cs::kAreaHits);
                }
            }
        }
        std::vector<HudBox> boxes;

    private:
        uint32_t Next(uint32_t address) const {
            return Read<uint32_t>(m_naomi, address);
        }
        void Spheres(uint32_t sphere, bool way) {
            for (int n = 0; n < 64 && InRam(sphere) && boxes.size() < kMost; n++, sphere = Next(sphere + 0x14)) {
                Sphere(sphere);
                if (way) {
                    Spheres(Next(sphere + 0x18), false);
                }
            }
        }
        void Sphere(uint32_t sphere) {
            const uint32_t record = Next(sphere + 0x10);
            if (!InRam(record)) {
                return;
            }
            const float p[3] = {Read<float>(m_naomi, sphere), Read<float>(m_naomi, sphere + 4), Read<float>(m_naomi, sphere + 8)};
            const float radius = Read<float>(m_naomi, sphere + 0xC) * Read<float>(m_naomi, record + 0xC);
            const auto axis = [&](int a) { return m_view[a] * p[0] + m_view[4 + a] * p[1] + m_view[8 + a] * p[2] + m_view[12 + a]; };
            const float away = -axis(2);
            if (!(away > 1.0f) || !(radius > 0.0f)) {
                return;
            }
            const float x = cs::kShownWidth / 2 + m_scale * axis(0) / away, y = cs::kShownHeight / 2 - m_scale * axis(1) / away;
            const float half = std::max(m_scale * radius / away, 1.5f);
            // (a wide picture shows a third more of the board's: what is past that is left out)
            if (!(x + half > -kSide && x - half < cs::kShownWidth + kSide && y + half > 0 && y - half < cs::kShownHeight && half < 2000.0f)) {
                return;
            }
            HudBox box = m_colour;
            box.left = (x - half) / cs::kShownWidth;
            box.right = (x + half) / cs::kShownWidth;
            box.top = (y - half) / cs::kShownHeight;
            box.bottom = (y + half) / cs::kShownHeight;
            box.round = true;
            boxes.push_back(box);
        }
        static constexpr size_t kMost = 1024;
        static constexpr float kSide = 110.0f;
        Naomi &m_naomi;
        float m_view[16] = {}, m_scale = 0;
        HudBox m_colour;
    };

    void AfterFrame(Naomi &naomi, const std::vector<int> &values) {
        const int choice = static_cast<size_t>(kHitBoxes) < values.size() ? values[kHitBoxes] : 0;
        if (choice == 0 || (!Alive(naomi, 0) && !Alive(naomi, 1))) {
            g_picture.Clear();
            return;
        }
        g_boxColors.Read(values);
        BoxMaker maker(naomi);
        if (choice == 2) {
            for (uint32_t group = 1; group < cs::kAreaGroups; group++) {
                maker.List(group, cs::kAreaHurt, kBoxTarget);
            }
            maker.List(0, cs::kAreaHits, kBoxShot);
        }
        for (uint32_t group = 1; group < cs::kAreaGroups; group++) {
            maker.List(group, cs::kAreaHits, kBoxStrike);
        }
        maker.List(0, cs::kAreaHurt, kBoxShip); // (the players last, over the rest)
        g_picture.Frame(naomi, std::move(maker.boxes));
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        // Free play: the credits kept up (two players can join)
        if (on(kFreePlay) && Read<uint32_t>(naomi, cs::kCredits) < 2) {
            Write<uint32_t>(naomi, cs::kCredits, 9);
        }
        g_hidden = on(kHiddenCharacters);
        g_startMission = static_cast<size_t>(kStartMission) < values.size() ? values[kStartMission] : 0;
        for (int player = 0; player < 2; player++) {
            if (on(kOneButtonSpecial)) {
                uint16_t &bits = naomi.mie.inputs.player[player];
                if (bits & cs::kButton4) {
                    bits = static_cast<uint16_t>((bits & ~cs::kButton4) | cs::kShot | cs::kAttack | cs::kMarking);
                }
            }
            const uint32_t object = Alive(naomi, player);
            if (object && on(kInfiniteHealth)) {
                Write<float>(naomi, object + cs::kHealth, Read<float>(naomi, object + cs::kHealthFull));
            }
            const uint32_t specials = cs::kHud + cs::kHudSize * static_cast<uint32_t>(player) + cs::kHudSpecials;
            if (object && on(kInfiniteSpecials) && Read<uint32_t>(naomi, specials) < cs::kSpecialsAtStart) {
                Write<uint32_t>(naomi, specials, cs::kSpecialsAtStart);
            }
        }
        std::vector<HudLine> lines;
        if (on(kInputDisplay)) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], false);
                g_inputs.Hud(player, kButtonNames, lines);
            }
        } else {
            g_inputs.Clear();
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"one_button_special", "Game", "Special on one button",
             "The fourth button does the special. Off: it marks, like the third.",
             recomp::kFeatureEnhanced, {}},
            {"hidden_characters", "Game", "Hidden characters",
             "Baby Bonnie Hood and Mega Man come after the last character. Up or down on Cammy: her second outfit.",
             recomp::kFeatureEnhanced, {}},
            {"start_mission", session::kPage, "Start at mission", "A game begins at this mission.", 0,
             {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10"}},
            {"infinite_health", "Cheats", "Infinite health", "Each player's health stays full.", 0, {}},
            {"infinite_specials", "Cheats", "Infinite specials", "The specials never run out: two are always in stock.", 0, {}},
            {"hit_boxes", session::kBoxPage, "Show hit boxes",
             "Everything adds your attacks and where the enemies can be hit.",
             0, {"Off", "Players and attacks", "Everything"}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. S shot, A attack, M marking.",
             0, {}},
        };
        g.wideDescription = "16:9 in play and its scenes: more of each arena, nothing stretched. The player select stays 4:3 in "
                            "the middle.";
        boxes::AddRows(g.features, kBoxKinds);
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        return g;
    }();
    return game;
}

} // namespace naomicomp
