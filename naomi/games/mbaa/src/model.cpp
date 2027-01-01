// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Melty Blood Actress Again: the model viewer's facts (runtime/model.h; mbaa.h has the addresses and how each was found).
//
// The characters in the viewer are each character in each of the three styles, which have their own actions. A frame is
// shown by writing its action and its place in it into the fighter's record with the freeze of a hit held, in which the
// game steps neither. The other fighters (player 2, and the second body of those who fight in pairs) are marked not in
// use, which the game goes on without.
//
// The picture: the fighters' pieces are format 6 textures past the first 128 KB of video memory (the HUD's small format 6
// pieces are below); the shadow is the same pieces pressed flat on the ground, drawn
// in black. The stage is in 256 x 256 pieces of other
// formats; an action's effects are the other pieces of those formats that are not the HUD's, known by their sizes and the
// HUD's own texture.
#include "../../../machine/naomi.h"
#include "../../../runtime/model.h"
#include "mbaa.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>

namespace naomicomp::mbaa {

namespace {
    template <typename T>
    T Get(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof v);
        return v;
    }
    template <typename T>
    void Put(Naomi &naomi, uint32_t address, T v) {
        std::memcpy(naomi.RamWrite(address, sizeof v), &v, sizeof v);
    }
    bool InRam(uint32_t address) {
        return (address & 0x1E000000u) == 0x0C000000u && !(address & 3);
    }

    // The characters: the game's numbers (16, 21, 24, 26, 27 and 36 on are nobody; 19, 29, 32 and 33 have a name but no
    // round with them ever began)
    constexpr struct {
        uint8_t number;
        const char *name;
    } kCharacters[] = {{0, "Sion"},          {1, "Arcueid"},      {2, "Ciel"},           {3, "Akiha"},
                       {4, "Hisui&Kohaku"},  {5, "Hisui"},        {6, "Kohaku"},         {7, "Shiki"},
                       {8, "Miyako"},        {9, "Warachia"},     {10, "Nrvnqsr"},       {11, "Sion Tatari"},
                       {12, "Red Arcueid"},  {13, "Akiha Verm."}, {14, "Mech-Hisui"},    {15, "Nanaya"},
                       {17, "Satsuki"},      {18, "Len"},         {20, "Neco-Arc"},      {22, "Aoko"},
                       {23, "White Len"},    {25, "Neco Chaos"},  {28, "Kouma"},         {30, "Riesbyfe"},
                       {31, "Roa"},          {34, "Neco&Mech"},   {35, "Koha&Mech"},     {40, "Dust of Osiris"}};
    constexpr uint8_t kNoStyles = 40; // (the last boss: one entry)
    constexpr const char *kStyles[] = {"Crescent", "Full", "Half"};

    // The menu's characters: (character, style)
    struct Entry {
        uint8_t number, style;
        std::string name;
    };
    const std::vector<Entry> &Entries() {
        static const std::vector<Entry> entries = [] {
            std::vector<Entry> all;
            for (const auto &c : kCharacters) {
                const int styles = c.number == kNoStyles ? 1 : static_cast<int>(std::size(kStyles));
                for (int s = 0; s < styles; s++) {
                    all.push_back({c.number, static_cast<uint8_t>(s), styles == 1 ? std::string(c.name) : std::string(c.name) + " " + kStyles[s]});
                }
            }
            return all;
        }();
        return entries;
    }

    constexpr uint32_t Fighter(int side) {
        return kFighters + kFighterSize * static_cast<uint32_t>(side);
    }
    bool g_showing = false;                   // (a frame of an animation is being held)
    uint32_t g_tableOf = 0, g_tableMark = 0; // (the action table found: in whose data, and where)

    void Choose(Naomi &naomi, int character, int /*stage*/) {
        const Entry &e = Entries()[static_cast<size_t>(character) % Entries().size()];
        for (int player = 0; player < 2; player++) {
            const uint32_t entry = kSelectEntry + kSelectStride * static_cast<uint32_t>(player);
            const uint8_t step = Get<uint8_t>(naomi, kSelectStep + kSelectStride * static_cast<uint32_t>(player));
            if (step < kStepCharacter || step > kStepColour) {
                continue;
            }
            if (step == kStepCharacter) {
                Put<uint32_t>(naomi, entry + kSelectCharacter, player == 0 ? e.number : (e.number == 11 ? 0 : 11));
            }
            if (step < kStepColour) {
                Put<uint32_t>(naomi, entry + kSelectStyle, player == 0 ? e.style : 0);
            }
        }
    }
    bool Ready(Naomi &naomi) {
        const int32_t clock = Get<int32_t>(naomi, kClock);
        return Get<uint32_t>(naomi, Fighter(0) + kInUse) && InRam(Get<uint32_t>(naomi, Fighter(0) + kFrame)) && clock > 0 &&
               clock < kClockFull;
    }
    void Begin(Naomi &naomi) {
        g_showing = false;
        g_tableOf = 0;
        for (const uint32_t at : {kPosX, kPosY, kLastX}) {
            Put<int32_t>(naomi, Fighter(0) + at, 0);
        }
        for (const uint32_t at : kCameraX) {
            Put<int32_t>(naomi, at, 0);
        }
        Put<uint8_t>(naomi, Fighter(0) + kFacingLeft, 0);
    }
    void Keep(Naomi &naomi) {
        for (int k = 1; k < static_cast<int>(kFighterCount); k++) {
            Put<uint32_t>(naomi, Fighter(k) + kInUse, 0);
        }
        Put<int32_t>(naomi, kClock, kClockFull - 48);
        Put<int32_t>(naomi, Fighter(0) + kHealth, kHealthFull);
        Put<int32_t>(naomi, Fighter(0) + kRedHealth, kHealthFull);
        if (g_showing) {
            Put<uint16_t>(naomi, Fighter(0) + kFreeze, 2);
        }
    }

    // --- the animations ---
    // The character's table of actions. Their data holds more than one that looks like it; the game's is the one that
    // names the action record the fighter holds, looked for as the round begins (he stands then) and kept
    uint32_t ActionTable(Naomi &naomi) {
        const uint32_t data = Get<uint32_t>(naomi, Fighter(0) + kCharacterData);
        if (!InRam(data)) {
            return 0;
        }
        const auto marks = [&](uint32_t at) {
            return Get<uint32_t>(naomi, at) == kActionTableMark && Get<uint32_t>(naomi, at + 4) == 1 &&
                   Get<uint32_t>(naomi, at + 12) == 4 && Get<uint32_t>(naomi, at + 16) == kActionPlaces &&
                   InRam(Get<uint32_t>(naomi, at + 8));
        };
        if (g_tableOf != data || !marks(g_tableMark)) {
            const uint32_t action = Get<uint16_t>(naomi, Fighter(0) + kAction);
            const uint32_t record = Get<uint32_t>(naomi, Fighter(0) + kRecord);
            g_tableOf = 0;
            for (uint32_t at = data; at < data + kActionMarkWithin && !g_tableOf; at += 4) {
                if (marks(at) && action < kActionPlaces && Get<uint32_t>(naomi, Get<uint32_t>(naomi, at + 8) + 4 * action) == record) {
                    g_tableOf = data, g_tableMark = at;
                }
            }
        }
        return g_tableOf ? Get<uint32_t>(naomi, g_tableMark + 8) : 0;
    }
    // Where an action's frames are, and how many (false: the character has no such action)
    bool Frames(Naomi &naomi, uint32_t action, uint32_t &first, uint32_t &count) {
        const uint32_t table = ActionTable(naomi);
        if (!table || action >= kActionPlaces) {
            return false;
        }
        const uint32_t record = Get<uint32_t>(naomi, table + 4 * action);
        if (!InRam(record)) {
            return false;
        }
        const uint32_t frames = Get<uint32_t>(naomi, record + kActionFrames);
        if (!InRam(frames) || Get<uint32_t>(naomi, frames + 8) != kFrameBytes) {
            return false;
        }
        first = Get<uint32_t>(naomi, frames + 4);
        count = Get<uint32_t>(naomi, frames + 12);
        return InRam(first) && count > 0 && count < 1024;
    }
    // A frame's number here: action << 16 | its place, and 1 (0 is no frame)
    uint32_t Number(uint32_t action, uint32_t index) {
        return (action << 16 | index) + 1;
    }
    // Some actions draw nothing at all (places for effects and sounds): in each of their frames the picture is wholly
    // transparent, or moved off the screen
    bool Seen(Naomi &naomi, uint32_t first, uint32_t count) {
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t at = first + i * kFrameBytes;
            const bool clear = Get<uint32_t>(naomi, at + kFrameBlend) >> 24 && Get<uint32_t>(naomi, at + kFrameAlpha) <= 1;
            if (!clear && std::abs(Get<int32_t>(naomi, at + kFrameX)) < kOffScreen &&
                std::abs(Get<int32_t>(naomi, at + kFrameY)) < kOffScreen) {
                return true;
            }
        }
        return false;
    }
    constexpr int kPerList = 250;
    uint32_t AnimationAt(Naomi &naomi, int list, int index) {
        const auto action = static_cast<uint32_t>(list * kPerList + index);
        uint32_t first = 0, count = 0;
        return Frames(naomi, action, first, count) && Seen(naomi, first, count) ? Number(action, 0) : 0;
    }
    int FrameTime(Naomi &naomi, uint32_t frame) {
        uint32_t first = 0, count = 0;
        const uint32_t action = (frame - 1) >> 16, index = (frame - 1) & 0xFFFF;
        if (!Frames(naomi, action, first, count) || index >= count) {
            return 1;
        }
        return std::clamp<int>(Get<uint16_t>(naomi, first + index * kFrameBytes + mbaa::kFrameTime), 1, 120);
    }
    uint32_t NextFrame(Naomi &naomi, uint32_t frame) {
        uint32_t first = 0, count = 0;
        const uint32_t action = (frame - 1) >> 16, index = (frame - 1) & 0xFFFF;
        return Frames(naomi, action, first, count) && index + 1 < count ? Number(action, index + 1) : 0;
    }
    void ShowFrame(Naomi &naomi, uint32_t frame) {
        g_showing = frame != 0;
        const uint32_t action = frame ? (frame - 1) >> 16 : 0, index = frame ? (frame - 1) & 0xFFFF : 0;
        Put<uint16_t>(naomi, Fighter(0) + kAction, static_cast<uint16_t>(action));
        Put<uint32_t>(naomi, Fighter(0) + kFrameIndex, index);
        Put<uint32_t>(naomi, Fighter(0) + kFrameElapsed, 0);
        Put<uint16_t>(naomi, Fighter(0) + kFreeze, frame ? 2 : 0);
    }

    // --- the picture ---
    float g_ground = kGround; // (where the ground is in the picture now)
    void Look(Naomi &naomi) {
        g_ground = kGround - static_cast<float>(Get<int32_t>(naomi, kCameraY)) / kUnit;
    }
    bool Sized(const video::ModelPoly &p, float width, float height) {
        return std::abs(p.right - p.left - width) < 3 && std::abs(p.bottom - p.top - height) < 3;
    }
    video::ModelPart Part(const video::ModelPoly &p) {
        if (!p.Textured()) { // (the bars' fills: a stage has no plain pieces)
            return video::ModelPart::Hidden;
        }
        if (p.Format() == 6 && p.Address() < 0x20000) { // (the HUD's names and figures)
            return video::ModelPart::Hidden;
        }
        if (p.Format() != 6) {
            // The stage is drawn in 256 x 256 pieces; the HUD is the two portraits (192 x 96), the clock's ring (64 x 64 at
            // the top) and pieces of one texture of its own; what is left is an action's effects
            if (Sized(p, 256, 256)) {
                return video::ModelPart::Stage;
            }
            const bool ring = Sized(p, 64, 64) && p.top < 30 && std::abs((p.left + p.right) / 2 - 320) < 30;
            const bool clock = p.bottom < 40 && std::abs((p.left + p.right) / 2 - 320) < 40;
            if (p.Address() == 0x1C1800u || Sized(p, 192, 96) || ring || clock) {
                return video::ModelPart::Hidden;
            }
            return video::ModelPart::Model;
        }
        // (the shadow: the fighter's own pieces pressed flat and leaned, in black, on the ground)
        const bool shadow = !(p.colour & 0x00FFFFFFu) && p.top > g_ground - 70;
        return shadow ? video::ModelPart::Shadow : video::ModelPart::Model;
    }
    void Anchor(Naomi &naomi, float &x, float &y) {
        x = kPictureWidth / 2 +
            static_cast<float>(Get<int32_t>(naomi, Fighter(0) + kPosX) - Get<int32_t>(naomi, kCameraX[0])) / kUnit;
        y = kGround + static_cast<float>(Get<int32_t>(naomi, Fighter(0) + kPosY) - Get<int32_t>(naomi, kCameraY)) / kUnit;
    }
} // namespace

const model::Description &Viewer() {
    static const model::Description d = [] {
        model::Description v;
        for (const Entry &e : Entries()) {
            v.characters.push_back(e.name.c_str());
        }
        v.stages = {"The versus stage"};
        v.buttons[0] = "A", v.buttons[1] = "B", v.buttons[2] = "C", v.buttons[3] = "D";
        v.choose = Choose;
        v.ready = Ready;
        v.pressed = 0x0200;
        v.begin = Begin;
        v.keep = Keep;
        v.lists = 4;
        v.perList = kPerList;
        v.animationAt = AnimationAt;
        v.frameTime = FrameTime;
        v.nextFrame = NextFrame;
        v.showFrame = ShowFrame;
        v.look = Look;
        v.part = Part;
        v.anchor = Anchor;
        v.behind = 2;
        return v;
    }();
    return d;
}

} // namespace naomicomp::mbaa
