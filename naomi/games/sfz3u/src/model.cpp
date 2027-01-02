// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Street Fighter Zero 3 Upper: the model viewer's facts (runtime/model.h).
//
// A character's animations are four lists, each of where its animations' first frames are (longs); the record's +190
// points at the four lists' places (04E2F2, 04E306, 04E344 and 04E378 start an animation of each). They lie one after the
// other, a set-up long that is no address behind the last. A frame is ten bytes: how many frames of the game it is shown
// for (FF: for good), a byte whose bit 6 says it is the move's end, and at +06 how many frames on the next is (signed:
// 04E438 steps them). Showing one is putting it in the record with its time kept high, so that the game's own stepping
// never comes round; the game goes on believing the player stands. (As Alpha 3's, cps2recomp's games/sfa3/src/model.cpp.)
//
// The picture: a player's pieces are 16-colour textures in its own palettes, player 1's from 0, player 2's from 5, five
// each, as on the CPS-2; the stage is behind depth 0.01, and what is drawn from there on is numbered in order.
#include "../../../machine/naomi.h"
#include "../../../runtime/colours.h"
#include "../../../runtime/model.h"
#include "sfz3u.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace naomicomp::sfz3u {

namespace {
    constexpr uint32_t kLists = 0x190;
    constexpr uint32_t kFrameTime = 0x3A, kFrameBytes = 10, kFrameFlags = 1, kFrameNext = 6;
    constexpr uint8_t kForGood = 0xFF, kEnds = 0x40;
    constexpr int kForGoodShown = 30;         // frames a picture shown for good is shown before the animation starts again
    constexpr uint32_t kNotFollowed = 0x233;  // byte: not zero, the camera does not follow the player (033E36)
    constexpr int kMostAnimations = 256;

    template<typename T> T Get(Naomi &naomi, uint32_t address) {
        T value;
        memcpy(&value, &naomi.cpu.ram[address & (SH4::kRamSize - 1)], sizeof value);
        return value;
    }
    template<typename T> void Put(Naomi &naomi, uint32_t address, T value) {
        memcpy(&naomi.cpu.ram[address & (SH4::kRamSize - 1)], &value, sizeof value);
    }
    bool InRam(uint32_t address) {
        return address >= 0x8C010000 && address < 0x8E000000 && !(address & 1);
    }

    // The characters (their numbers in the game; 0x12 and 0x14 are nobody, Upper's own from 0x20 on)
    constexpr struct {
        uint8_t number;
        const char *name;
    } kFighters[] = {{0x00, "Ryu"},       {0x01, "Ken"},     {0x02, "Akuma"},   {0x03, "Charlie"}, {0x04, "Chun-Li"},  {0x05, "Adon"},   {0x06, "Sodom"},
                     {0x07, "Guy"},       {0x08, "Birdie"},  {0x09, "Rose"},    {0x0A, "M. Bison"}, {0x0B, "Sagat"},   {0x0C, "Dan"},    {0x0D, "Sakura"},
                     {0x0E, "Rolento"},   {0x0F, "Dhalsim"}, {0x10, "Zangief"}, {0x11, "Gen"},     {0x15, "Balrog"},   {0x16, "Cammy"},  {0x18, "E. Honda"},
                     {0x19, "Blanka"},    {0x1A, "R. Mika"}, {0x1B, "Cody"},    {0x1C, "Vega"},    {0x1D, "Karin"},    {0x1E, "Juli"},   {0x1F, "Juni"}};

    void Choose(Naomi &naomi, int character, int stage) {
        const uint8_t numbers[2] = {kFighters[character].number, kFighters[(character + 1) % std::size(kFighters)].number};
        for (int n = 0; n < 2; n++) {
            // (once it is chosen, up to the match: what is loaded and set up is by this byte)
            if ((Get<uint8_t>(naomi, Player(n) + kChoices) & 1) && Get<uint8_t>(naomi, kGameStep) == kGameChoosing) {
                Put<uint8_t>(naomi, Player(n) + kCharacter, numbers[n]);
            }
        }
        Put<uint8_t>(naomi, kStageNext, kStageNumbers[stage]);
        if (Get<uint8_t>(naomi, kGameStep) == kGameChoosing) {
            Put<uint8_t>(naomi, kStage, kStageNumbers[stage]);
        }
    }
    bool Ready(Naomi &naomi) {
        return Get<uint8_t>(naomi, kGameStep) == kGameMatch && Get<uint8_t>(naomi, kRoundStep) == kRoundFought;
    }
    void Begin(Naomi &naomi) {
        constexpr int16_t kMiddle = (kStageLeft + kStageRight) / 2;
        Put<int16_t>(naomi, Player(0) + kX, kMiddle);
        for (const uint32_t copy : kCameraCopies) {
            Put<int16_t>(naomi, copy, kMiddle - 192);
        }
    }
    void Keep(Naomi &naomi) {
        // (the second player not followed, frozen high above the first: beside it, it was brought back to the picture's edge,
        // where it pushed and had its shadow; this way its shadow is on the first's. Nobody loses on time or health)
        Put<uint8_t>(naomi, Player(1) + kNotFollowed, 1);
        Put<int16_t>(naomi, Player(1) + kX, static_cast<int16_t>(Get<int16_t>(naomi, Player(0) + kX) + 1));
        Put<int16_t>(naomi, Player(1) + kY, kGround + 0x300);
        Put<uint8_t>(naomi, Player(1) + kHitStop, 2);
        Put<uint8_t>(naomi, kClock, kClockFull);
        for (int n = 0; n < 2; n++) {
            Put<uint16_t>(naomi, Player(n) + kHealth, kHealthFull);
        }
    }

    uint32_t AnimationAt(Naomi &naomi, int list, int index) {
        const uint32_t lists = Get<uint32_t>(naomi, Player(0) + kLists);
        if (!InRam(lists)) {
            return 0;
        }
        const uint32_t from = Get<uint32_t>(naomi, lists + static_cast<uint32_t>(list) * 4);
        const uint32_t at = from + static_cast<uint32_t>(index) * 4;
        if (!InRam(from)) {
            return 0;
        }
        for (uint32_t other = 0; other < 4; other++) {
            const uint32_t next = Get<uint32_t>(naomi, lists + other * 4);
            if (next > from && at >= next) {
                return 0; // (the next list's)
            }
        }
        for (uint32_t a = from; a <= at; a += 4) {
            if (!InRam(Get<uint32_t>(naomi, a))) {
                return 0; // (past the last list)
            }
        }
        const uint32_t frame = Get<uint32_t>(naomi, at);
        return Get<uint8_t>(naomi, frame) ? frame : 0;
    }
    int FrameTime(Naomi &naomi, uint32_t frame) {
        const uint8_t time = Get<uint8_t>(naomi, frame);
        return time == kForGood ? kForGoodShown : time;
    }
    uint32_t NextFrame(Naomi &naomi, uint32_t frame) {
        if (Get<uint8_t>(naomi, frame) == kForGood || (Get<uint8_t>(naomi, frame + kFrameFlags) & kEnds)) {
            return 0;
        }
        const int on = Get<int16_t>(naomi, frame + kFrameNext);
        return on ? frame + static_cast<uint32_t>(on * static_cast<int>(kFrameBytes)) : 0;
    }
    void ShowFrame(Naomi &naomi, uint32_t frame) {
        if (!frame) {
            // (the game's own "standing" from its start, which sets its animation again)
            Put<uint16_t>(naomi, Player(0) + kAction, 0);
            Put<uint8_t>(naomi, Player(0) + kFrameTime, 1);
            return;
        }
        Put<uint32_t>(naomi, Player(0) + kFrame, frame);
        Put<uint8_t>(naomi, Player(0) + kFrameTime, 0x7F);
        Put<uint8_t>(naomi, Player(0) + kFrameTime + 1, 0);
    }

    // The depth of the first shadow of the picture, player 1's (the second player's comes after it)
    float g_shadow = 0;
    void Look(Naomi &) {
        g_shadow = 0;
    }
    // Both faces beside the bars use the fighter's own row. Their tiles lie on a fixed grid in the top corners.
    bool Portrait(const video::ModelPoly &p) {
        constexpr float kPiece = 640.0f / 24;
        const float tile = std::round(p.left / kPiece);
        return p.Palette() < 10 * 16 && (p.right < 81 || p.left > 559) && p.bottom < 73 &&
               std::abs(p.left - tile * kPiece) < 0.7f && (std::abs(p.top - 8) < 0.02f || std::abs(p.top - 40) < 0.02f);
    }
    video::ModelPart Part(const video::ModelPoly &p) {
        using video::ModelPart;
        constexpr float kFront = 0.0099f, kEdges = 0.5f; // the players', shadows' and panel's depths; the picture's black edges
        constexpr uint32_t kPanelFrom = 0xBDD800, kPanelTo = 0xC3D800;
        constexpr unsigned k16Colours = 5, kSetsEach = 5, kShadows = 32, kPanelSets = 0x13;
        if (p.nearest < kFront || p.nearest > kEdges) {
            return ModelPart::Stage;
        }
        if (!p.Textured() || p.Format() != k16Colours) {
            // (the bars, and the panel's own textures, always at the same place; others are what the stage has in front)
            return p.Textured() && p.Format() == 0 && (p.Address() < kPanelFrom || p.Address() >= kPanelTo) ? ModelPart::Stage : ModelPart::Hidden;
        }
        const unsigned set = p.Palette() / 16;
        if (set < kSetsEach) {
            return Portrait(p) ? ModelPart::Hidden : ModelPart::Model;
        }
        if (set == kShadows) {
            g_shadow = g_shadow > 0 ? g_shadow : p.nearest;
            return p.nearest == g_shadow ? ModelPart::Shadow : ModelPart::Hidden;
        }
        return set >= kPanelSets ? ModelPart::Stage : ModelPart::Hidden;
    }
    void Anchor(Naomi &naomi, float &x, float &y) {
        // (384 across the picture's 640, each line doubled and eight down)
        x = static_cast<float>(Get<int16_t>(naomi, Player(0) + kX) - Get<int16_t>(naomi, kCameraX)) * 640 / 384;
        y = static_cast<float>(239 - (Get<int16_t>(naomi, Player(0) + kY) - Get<int16_t>(naomi, kCameraY))) * 2 + 8;
    }
    int FighterIndex(uint8_t number) {
        if (number == 0x13) {
            number = 0x11; // Gen's alternate stance
        }
        for (int i = 0; i < static_cast<int>(std::size(kFighters)); i++) {
            if (kFighters[i].number == number) {
                return i;
            }
        }
        return -1;
    }
} // namespace

const model::Description &Viewer() {
    static const model::Description d = [] {
        model::Description m;
        for (const auto &f : kFighters) {
            m.characters.push_back(f.name);
        }
        m.stages.assign(std::begin(kStageNames), std::end(kStageNames));
        std::copy_n(kButtonNames, 4, m.buttons);
        m.choose = Choose;
        m.ready = Ready;
        m.begin = Begin;
        m.keep = Keep;
        m.lists = 4;
        m.perList = kMostAnimations;
        m.animationAt = AnimationAt;
        m.frameTime = FrameTime;
        m.nextFrame = NextFrame;
        m.showFrame = ShowFrame;
        m.look = Look;
        m.part = Part;
        m.anchor = Anchor;
        m.behind = 3;
        return m;
    }();
    return d;
}

const colours::Description &Colours() {
    static const colours::Description d = [] {
        constexpr uint32_t kPaletteTable = 0x0C446EC4; // P1's loaded 6-set x 5-row ARGB1555 table pointer; P2's at +4
        constexpr uint32_t kColourIndex = 0x168;       // player record byte: 0..5 (LP, LK, MP, MK, HP, HK)
        colours::Description c;
        c.portrait = Portrait;
        c.sets = {"LP", "LK", "MP", "MK", "HP", "HK"};
        c.format = colours::Format::Argb1555;
        c.rows = 0x1F; // 5 rows of 16 colors per fighter (P1: 0..4, P2: 5..9)
        c.slots = [](Naomi &naomi) {
            std::vector<colours::Description::Slot> out;
            if (Get<uint8_t>(naomi, kGameStep) != kGameMatch) {
                return out;
            }
            for (int side = 0; side < 2; side++) {
                const uint32_t ptbl = Get<uint32_t>(naomi, kPaletteTable + static_cast<uint32_t>(side) * 4);
                const int ch = FighterIndex(Get<uint8_t>(naomi, Player(side) + kCharacter));
                const int col = Get<uint8_t>(naomi, Player(side) + kColourIndex);
                if (ch >= 0 && col < 6 && InRam(ptbl)) {
                    out.push_back({side, ch, col, side * 5, 0});
                }
            }
            return out;
        };
        c.palette = [](Naomi &naomi, int character, int set, int row, uint32_t out[colours::kInRow]) {
            if (character < 0 || character >= static_cast<int>(std::size(kFighters)) || set < 0 || set >= 6 || row < 0 || row >= 5) {
                return false;
            }
            for (int side = 0; side < 2; side++) {
                if (FighterIndex(Get<uint8_t>(naomi, Player(side) + kCharacter)) != character) {
                    continue;
                }
                const uint32_t ptbl = Get<uint32_t>(naomi, kPaletteTable + static_cast<uint32_t>(side) * 4);
                if (!InRam(ptbl)) {
                    continue;
                }
                const uint32_t at = ptbl + static_cast<uint32_t>((set * 5 + row) * 32);
                if (!InRam(at) || !InRam(at + 30)) {
                    continue;
                }
                for (int i = 0; i < colours::kInRow; i++) {
                    out[i] = colours::Unpack(Get<uint16_t>(naomi, at + static_cast<uint32_t>(i * 2)), colours::Format::Argb1555);
                }
                return true;
            }
            return false;
        };
        return c;
    }();
    return d;
}

} // namespace naomicomp::sfz3u
