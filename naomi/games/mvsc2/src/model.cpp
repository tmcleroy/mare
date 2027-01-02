// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Marvel vs. Capcom 2: the model viewer's facts (runtime/model.h).
//
// A character's animations are lists (the game's pl_char_set takes the list's number and the animation's): the record's
// +0x168 is where the character's file is, +0x132 (16 bits) where in it the table of the lists' places is, and a list is
// longs of where its animations' first frames are, all from the file's start (0: none of that number). The frames follow
// the lists. A frame is 20 bytes, copied to the record's +0x140 as it is taken up: +2 how many frames of the game it is
// shown for, +3 flags (bit 7: the next is where the long after it says), +4 the picture, +18 the box set's number (16
// bytes each, from the table at +0x16C; where it is goes to +0x1C0). Showing one is putting it there with its time kept
// high, so that the game's stepping never comes round. Found from pl_char_set and pl_char_move read in a training
// fight's RAM, and the six characters' lists walked. There are 27 lists that are animations (the game asks for none past
// the 27th); the viewer's Z is the last two.
// An entry that is data rather than an animation is told by a frame's picture number (Colossus's P18, shown, stopped the
// game); one that draws nothing in any frame is left out.
//
// The picture: a sprite is pieces of 16-colour textures (format 5) in the colour sets of its team place, player 1's
// first character's from 16, player 2's from 24. The stage is behind depth 0.004; the panel and the words are in front.
// A fighter's shadow is two strips of its own kind (the two words below), player 1's two the first. The character's feet
// on the picture are the record's +0xE0, +0xE4. Only the point character is shown: player 2's is held in the air
// over player 1's place across it (the camera is between the two, and follows the higher).
#include "../../../machine/naomi.h"
#include "../../../runtime/colours.h"
#include "../../../runtime/model.h"
#include "mvsc2.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

namespace naomicomp::mvsc2 {

namespace {
    constexpr uint32_t kFile = 0x168, kTableAt = 0x132, kFrameAt = 0x154, kFrameCopy = 0x140, kBoxSets = 0x16C;
    constexpr uint32_t kFrameBytes = 20, kFrameTime = 2, kFrameFlags = 3, kFrameBoxSet = 18;
    constexpr uint8_t kLoops = 0x80;
    // (a picture's number, +4: 0xFFFF is none; its top bit is the character's second lot. What is no picture's is data)
    constexpr uint32_t kFramePicture = 4;
    constexpr uint16_t kNoPicture = 0xFFFF, kPicturesMost = 0x4000;
    constexpr float kAbove = 110.0f; // (not pushing from there, and the camera is as it is for the character alone)
    constexpr uint32_t kPicked = 0x52C; // byte: the character under the cursor as it was picked (sel_pl_pick_char)
    constexpr int kListsShown = 26, kListsReal = 27, kAnimationsMost = 256, kFramesMost = 400;
    constexpr int kForGood = 30; // frames a picture of time 0 or 255 is shown before the animation goes on

    template<typename T> T Get(Naomi &naomi, uint32_t address) {
        T value;
        memcpy(&value, naomi.RamRead(address), sizeof value);
        return value;
    }
    template<typename T> void Put(Naomi &naomi, uint32_t address, T value) {
        memcpy(naomi.RamWrite(address, sizeof value), &value, sizeof value);
    }
    uint32_t Record(int slot) {
        return kCharacters + static_cast<uint32_t>(slot) * kCharacterSize;
    }
    bool InRam(uint32_t address) {
        return address >= 0x0C010000 && address < 0x0E000000 && !(address & 1);
    }

    void Choose(Naomi &naomi, int character, int stage) {
        if (Get<uint8_t>(naomi, kScene) == kSceneFight) {
            return;
        }
        // (player 1's team, once its three are chosen: the character in each place)
        if (Get<uint8_t>(naomi, Record(0) + kSelectCount) == 3) {
            for (int slot = 0; slot < 6; slot += 2) {
                Put<uint8_t>(naomi, Record(slot) + kCharacterId, static_cast<uint8_t>(character));
                Put<uint8_t>(naomi, Record(slot) + kPicked, static_cast<uint8_t>(character));
            }
        }
        Put<uint8_t>(naomi, kStage, static_cast<uint8_t>(stage));
    }
    bool Ready(Naomi &naomi) {
        return Get<uint8_t>(naomi, kScene) == kSceneFight && Get<uint8_t>(naomi, kRoundStep) == kRoundFought;
    }
    // Where the character is while an animation is shown: something in the game walks it a little to a side with each
    // (after a whole list it stood at the picture's edge)
    bool g_held = false;
    float g_heldX = 0;
    void Begin(Naomi &naomi) {
        g_held = false;
        Put<float>(naomi, Record(0) + kXPos, 0.0f);
        for (const uint32_t copy : kCameraCopies) {
            Put<float>(naomi, copy, 0.0f);
        }
        Put<float>(naomi, kCameraLeftEdge, -kCameraHalfWidth);
        Put<float>(naomi, kCameraRightEdge, kCameraHalfWidth);
    }
    void Keep(Naomi &naomi) {
        // (nobody loses on time or health)
        Put<uint8_t>(naomi, kClock, 99);
        Put<uint8_t>(naomi, kClockShown, 99);
        for (int slot = 0; slot < 6; slot++) {
            Put<uint16_t>(naomi, Record(slot) + kHealth, kFullHealth);
            Put<uint16_t>(naomi, Record(slot) + kRedHealth, kFullHealth);
        }
        // (player 2's over player 1's head, so that the camera is on the character)
        const float x = Get<float>(naomi, Record(0) + kXPos), y = Get<float>(naomi, Record(0) + kYPos);
        for (int slot = 1; slot < 6; slot += 2) {
            Put<uint8_t>(naomi, Record(slot) + kActive, 0);
            Put<float>(naomi, Record(slot) + kXPos, x + 1.0f);
            Put<float>(naomi, Record(slot) + kYPos, y + kAbove);
        }
    }

    // Whether what begins at `frame` is an animation: flags the game knows, to where it goes round
    bool Animation(Naomi &naomi, uint32_t start, uint32_t first, uint32_t frame) {
        uint32_t seen[kFramesMost];
        bool drawn = false;
        for (int n = 0; n < kFramesMost; n++) {
            if (frame < first || frame >= start + 0x400000 || !InRam(frame)) {
                return false;
            }
            if (std::find(seen, seen + n, frame) != seen + n) {
                return drawn; // (one that draws nothing at all is left out)
            }
            seen[n] = frame;
            const uint8_t flags = Get<uint8_t>(naomi, frame + kFrameFlags);
            if (flags & ~kLoops) {
                return false;
            }
            const uint16_t picture = Get<uint16_t>(naomi, frame + kFramePicture);
            if (picture != kNoPicture && (picture & 0x7FFF) >= kPicturesMost) {
                return false;
            }
            drawn = drawn || picture != kNoPicture;
            frame = (flags & kLoops) ? start + Get<uint32_t>(naomi, frame + kFrameBytes) : frame + kFrameBytes;
        }
        return false;
    }
    uint32_t AnimationAt(Naomi &naomi, int list, int index) {
        const uint32_t start = Get<uint32_t>(naomi, Record(0) + kFile);
        if (!InRam(start)) {
            return 0;
        }
        const uint32_t tableAt = Get<uint16_t>(naomi, Record(0) + kTableAt), table = start + tableAt;
        const int lists = static_cast<int>((Get<uint32_t>(naomi, table) - tableAt) / 4);
        if (lists <= 0 || lists > 64) {
            return 0;
        }
        const auto offset = [&](int n) { return n < lists ? Get<uint32_t>(naomi, table + static_cast<uint32_t>(n) * 4) : 0u; };
        const uint32_t first = Get<uint32_t>(naomi, start + offset(0)); // (standing: the first frame of the file)
        const auto length = [&](int n) {
            const uint32_t from = offset(n);
            if (!from) {
                return 0;
            }
            uint32_t end = first;
            for (int other = 0; other < lists; other++) {
                if (offset(other) > from) {
                    end = std::min(end, offset(other));
                }
            }
            return end > from ? static_cast<int>((end - from) / 4) : 0;
        };
        if (list == kListsShown - 1 && index >= length(list)) {
            index -= length(list);
            list++;
        }
        if (list >= kListsReal || index >= length(list)) {
            return 0;
        }
        const uint32_t at = Get<uint32_t>(naomi, start + offset(list) + static_cast<uint32_t>(index) * 4);
        if (at < first || at >= 0x400000 || (at & 1)) {
            return 0;
        }
        return Animation(naomi, start, start + first, start + at) ? start + at : 0;
    }
    int FrameTime(Naomi &naomi, uint32_t frame) {
        const uint8_t time = Get<uint8_t>(naomi, frame + kFrameTime);
        return time == 0xFF ? kForGood : time;
    }
    uint32_t NextFrame(Naomi &naomi, uint32_t frame) {
        if (Get<uint8_t>(naomi, frame + kFrameFlags) & kLoops) {
            return Get<uint32_t>(naomi, Record(0) + kFile) + Get<uint32_t>(naomi, frame + kFrameBytes);
        }
        return frame + kFrameBytes;
    }
    void Apply(Naomi &naomi, uint32_t frame, uint8_t time) {
        const uint32_t record = Record(0);
        Put<uint32_t>(naomi, record + kFrameAt, frame);
        for (uint32_t n = 0; n < kFrameBytes; n += 4) {
            Put<uint32_t>(naomi, record + kFrameCopy + n, Get<uint32_t>(naomi, frame + n));
        }
        Put<uint8_t>(naomi, record + kFrameCopy + kFrameTime, time);
        Put<uint8_t>(naomi, record + kFrameCopy + kFrameFlags, 0);
        Put<uint32_t>(naomi, record + kBoxSelection, Get<uint32_t>(naomi, record + kBoxSets) + Get<uint16_t>(naomi, frame + kFrameBoxSet) * 16u);
    }
    void ShowFrame(Naomi &naomi, uint32_t frame) {
        if (frame) {
            if (!g_held) {
                g_held = true;
                g_heldX = Get<float>(naomi, Record(0) + kXPos);
            }
            Put<float>(naomi, Record(0) + kXPos, g_heldX);
            Apply(naomi, frame, 0x7F);
            return;
        }
        g_held = false;
        // (standing: the first animation of the first list, from its start, the game stepping it again)
        if (const uint32_t stand = AnimationAt(naomi, 0, 0)) {
            Apply(naomi, stand, 1);
        }
    }

    int g_shadows = 0; // (the shadows' strips seen in the picture: player 1's two come first)
    void Look(Naomi &) {
        g_shadows = 0;
    }
    video::ModelPart Part(const video::ModelPoly &p) {
        using video::ModelPart;
        constexpr uint32_t kShadowTsp = 0x9491A4ED, kShadowPcw = 0x828C002C; // (the texture's place differs by stage)
        constexpr float kStageFront = 0.004f; // (the fighters, the panel and the words are all in front of this)
        constexpr unsigned kColours16 = 5, kPointFrom = 16, kPointTo = 24;
        if (p.Textured() && p.Format() == kColours16) {
            const unsigned set = p.Palette() / 16;
            if (set >= kPointFrom && set < kPointTo) {
                return ModelPart::Model;
            }
        }
        if (p.list == 2 && p.tsp == kShadowTsp && p.pcw == kShadowPcw) {
            return ++g_shadows <= 2 ? ModelPart::Shadow : ModelPart::Hidden;
        }
        // (by the furthest corner: a sky reaching behind the camera has one very near)
        return p.furthest < kStageFront && (!p.Textured() || p.Format() != kColours16) ? ModelPart::Stage : ModelPart::Hidden;
    }
    void Anchor(Naomi &naomi, float &x, float &y) {
        x = Get<float>(naomi, Record(0) + kScreenX);
        y = Get<float>(naomi, Record(0) + kScreenY);
    }
} // namespace

const model::Description &Viewer() {
    static const model::Description d = [] {
        model::Description m;
        m.characters.assign(std::begin(kCharacterNames), std::end(kCharacterNames));
        m.stages.assign(std::begin(kStageNames), std::end(kStageNames));
        std::copy_n(kButtonNames, 4, m.buttons);
        m.choose = Choose;
        m.ready = Ready;
        m.begin = Begin;
        m.keep = Keep;
        m.lists = kListsShown;
        m.perList = kAnimationsMost;
        m.animationAt = AnimationAt;
        m.frameTime = FrameTime;
        m.nextFrame = NextFrame;
        m.showFrame = ShowFrame;
        m.look = Look;
        m.part = Part;
        m.anchor = Anchor;
        m.behind = 2;
        m.largeLift = 130;
        return m;
    }();
    return d;
}

const colours::Description &Colours() {
    static const colours::Description d = [] {
        colours::Description c;
        c.sets = {"LP", "LK", "HP", "HK", "A1", "A2"};
        c.format = colours::Format::Argb4444;
        c.rows = 0xFF; // 8 rows of 16 colors per fighter
        c.slots = [](Naomi &naomi) {
            std::vector<colours::Description::Slot> out;
            if (Get<uint8_t>(naomi, kScene) != kSceneFight) {
                return out;
            }
            constexpr int kCount = static_cast<int>(std::size(kCharacterNames));
            for (int slot = 0; slot < 6; slot++) {
                const uint32_t rec = Record(slot);
                const int ch = Get<uint8_t>(naomi, rec + kCharacterId);
                const int col = Get<uint8_t>(naomi, rec + 0x25);
                const uint32_t ptbl = Get<uint32_t>(naomi, rec + 0x164);
                if (ch < kCount && col < 6 && InRam(ptbl)) {
                    out.push_back({slot & 1, ch, col, 16 + slot * 8, 0});
                }
            }
            return out;
        };
        c.palette = [](Naomi &naomi, int character, int set, int row, uint32_t out[colours::kInRow]) {
            if (set < 0 || set >= 6 || row < 0 || row >= 8) {
                return false;
            }
            for (int slot = 0; slot < 6; slot++) {
                const uint32_t rec = Record(slot);
                if (Get<uint8_t>(naomi, rec + kCharacterId) != character) {
                    continue;
                }
                const uint32_t ptbl = Get<uint32_t>(naomi, rec + 0x164);
                if (!InRam(ptbl)) {
                    continue;
                }
                const uint32_t at = ptbl + static_cast<uint32_t>((set * 8 + row) * 32);
                if (!InRam(at) || !InRam(at + 30)) {
                    continue;
                }
                for (int i = 0; i < colours::kInRow; i++) {
                    out[i] = colours::Unpack(Get<uint16_t>(naomi, at + static_cast<uint32_t>(i * 2)), colours::Format::Argb4444);
                }
                return true;
            }
            return false;
        };
        return c;
    }();
    return d;
}

} // namespace naomicomp::mvsc2
