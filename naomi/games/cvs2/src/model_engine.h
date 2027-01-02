// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Capcom vs. SNK 2's model viewer's facts (runtime/model.h), for either disc: included by its model.cpp (games/cvs2,
// games/cvs2mf) after the disc's facts header, with `cv` naming its namespace (as engine.h)
//
// A character's animations are four lists (A to D; the game's pl_char_set takes the list's number and the animation's):
// the record's +0x3A4 points at a table of the lists' places in the character's file (longs, from the file's start,
// which is at +0x14 of the file's record at +0xA0), and a list is longs of where its animations' first frames are, from
// the same start. The frames follow the lists. A frame is 20 bytes (char_move, char_set3): byte 0 how many frames of the
// game it is shown for, byte 1 flags (bit 7: the next one is where the long after it says, from the file's start; bit 6:
// the animation ends on it), +04 the picture, +08 the box set, +09 the attack, +0A the move data's number. Showing one
// is putting in the record what char_set3 does, with its time kept high so that the game's stepping never comes round.
// The place's lists end where the next list (or the first frames) begin; some entries are not animations and are left
// out (their frames have flags no animation has, a picture number past any, or no end: Vega's D36 to D41, drawn, sent
// the game into nothing). Found from char_move and pl_char_set
// read in a training fight's RAM, and every list of Ryu's walked.
//
// The picture: the fighters are 8x8 to 32x32 pieces of 16-colour textures (format 5) in the player's own colour sets,
// player 1's in sets 0 to 7 and player 2's in 8 to 15; player 1's shadow is the same pieces drawn again upside down in
// black, a little deeper. The stage is polygons of other formats, mostly behind depth 0.009; what it has in front of
// that (and the panel and words, whose textures are all from 0x400000 to 0x480000) is told apart by the texture. The character stands where the game's camera puts its feet (cvs2.h kCamera).
#pragma once

#include "../../../machine/naomi.h"
#include "../../../runtime/colours.h"
#include "../../../runtime/model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace naomicomp {
namespace {

    constexpr uint32_t kListsTable = 0x3A4, kFileRecord = 0xA0, kFileStart = 0x14;
    constexpr uint32_t kFrameBytes = 20, kFrameFlags = 1, kFrameBox = 8, kFrameAct = 10, kFramePicture = 4,
                       kFrameByte2 = 2, kFrameByte14 = 14;
    constexpr uint8_t kLoops = 0x80, kEnds = 0x40, kNoFlags = 0x3C; // (no animation has these; the data that lies among them does)
    // The record's copies of the frame's (char_set3)
    constexpr uint32_t kTime = 0xB4, kFlags = 0xB5, kByte2 = 0xB3, kPictureNumber = 0xB6, kByte14 = 0xB8,
                       kBoxTable = 0x178, kActTable = 0x3AC, kActNow = 0x3A8;
    constexpr int kForGood = 30; // frames a picture of time 0 or 255 is shown before the animation goes on
    constexpr uint16_t kNoPicture = 0x4000; // (no character has so many pictures)
    constexpr int kModelAnimations = 256, kFramesMost = 256;
    constexpr int kModelLists = 4;

    template<typename T> T Get(Naomi &naomi, uint32_t address) {
        T value;
        memcpy(&value, naomi.RamRead(address), sizeof value);
        return value;
    }
    template<typename T> void Put(Naomi &naomi, uint32_t address, T value) {
        memcpy(naomi.RamWrite(address, sizeof value), &value, sizeof value);
    }
    uint32_t Record(int side) {
        return cv::kHealthP1 - cv::kRecordFromHealth + static_cast<uint32_t>(side) * cv::kSideStride;
    }
    bool InRam(uint32_t address) {
        return address >= 0x0C010000 && address < 0x0E000000 && !(address & 1);
    }
    uint32_t FileStart(Naomi &naomi) {
        const uint32_t record = Get<uint32_t>(naomi, Record(0) + kFileRecord);
        return InRam(record) ? Get<uint32_t>(naomi, record + kFileStart) : 0;
    }

    void ModelChoose(Naomi &naomi, int character, int stage) {
        if (Get<uint8_t>(naomi, cv::kScene) == cv::kSceneFight) {
            return;
        }
        // (player 1's team, once chosen: the character three times over, whatever order is then taken)
        uint8_t *team = naomi.RamWrite(cv::kTeams, 8);
        const bool complete = Get<uint8_t>(naomi, cv::kSelectScreen) != cv::kScreenPlayers ||
                              Get<uint8_t>(naomi, cv::kSelectStep) == cv::kPlayersDone;
        if (complete && team[cv::kTeamChosen] != cv::kNotChosen && team[cv::kTeamChosen + 1] != cv::kNotChosen &&
            team[cv::kTeamChosen + 2] != cv::kNotChosen) {
            team[0] = team[1] = team[2] = static_cast<uint8_t>(character);
        }
        const uint32_t match = Get<uint32_t>(naomi, cv::kMatchPointer);
        if (InRam(match)) {
            Put<uint8_t>(naomi, cv::kStageAt, static_cast<uint8_t>(stage));
        }
    }
    bool ModelReady(Naomi &naomi) {
        const uint32_t match = Get<uint32_t>(naomi, cv::kMatchPointer);
        return Get<uint8_t>(naomi, cv::kScene) == cv::kSceneFight && InRam(match) &&
               Get<uint8_t>(naomi, match + cv::kRoundStep) == cv::kRoundFought;
    }
    void ModelBegin(Naomi &naomi) {
        const uint32_t match = Get<uint32_t>(naomi, cv::kMatchPointer);
        Put<int16_t>(naomi, Record(0) + cv::kPosX, 0);
        Put<int16_t>(naomi, match + cv::kCameraMiddle, 0);
        Put<int16_t>(naomi, match + cv::kCameraLeft, -cv::kCameraMost);
        Put<int16_t>(naomi, match + cv::kCameraRight, cv::kCameraMost);
    }
    void ModelKeep(Naomi &naomi) {
        const uint32_t match = Get<uint32_t>(naomi, cv::kMatchPointer);
        // (nobody loses on time or health)
        Put<uint16_t>(naomi, match + cv::kClockSeconds, 99);
        for (int side = 0; side < 2; side++) {
            const uint32_t health = cv::kHealthP1 + static_cast<uint32_t>(side) * cv::kSideStride;
            const uint16_t most = Get<uint16_t>(naomi, health + cv::kHealthMost);
            Put<uint16_t>(naomi, health + cv::kHealthNow, most);
            Put<uint16_t>(naomi, health + cv::kHealthShown, most);
        }
        // (player 2 just right of player 1, so the camera is on the character; standing, with the box set 0, which has
        // nothing to hit or push with)
        const int x = std::clamp<int>(Get<int16_t>(naomi, Record(0) + cv::kPosX) + 32, -cv::kWall, cv::kWall);
        Put<int16_t>(naomi, Record(1) + cv::kPosX, static_cast<int16_t>(x));
        Put<uint8_t>(naomi, Record(1) + kTime, 0x7F);
        Put<uint32_t>(naomi, Record(1) + cv::kSelection, Get<uint32_t>(naomi, Record(1) + kBoxTable));
    }

    // Whether what begins at `frame` is an animation: flags the game knows to its end, or to where it goes round
    bool Animation(Naomi &naomi, uint32_t start, uint32_t first, uint32_t frame) {
        uint32_t seen[kFramesMost];
        for (int n = 0; n < kFramesMost; n++) {
            if (frame < first || frame >= start + 0x200000 || !InRam(frame)) {
                return false;
            }
            if (std::find(seen, seen + n, frame) != seen + n) {
                return true;
            }
            seen[n] = frame;
            const uint8_t flags = Get<uint8_t>(naomi, frame + kFrameFlags);
            if ((flags & kNoFlags) || Get<uint16_t>(naomi, frame + kFramePicture) >= kNoPicture) {
                return false;
            }
            if (flags & kEnds) {
                return true;
            }
            frame = (flags & kLoops) ? start + Get<uint32_t>(naomi, frame + kFrameBytes) : frame + kFrameBytes;
        }
        return false;
    }
    uint32_t ModelAnimationAt(Naomi &naomi, int list, int index) {
        const uint32_t table = Get<uint32_t>(naomi, Record(0) + kListsTable), start = FileStart(naomi);
        if (!InRam(table) || !InRam(start)) {
            return 0;
        }
        uint32_t offsets[kModelLists];
        for (int n = 0; n < kModelLists; n++) {
            offsets[n] = Get<uint32_t>(naomi, table + static_cast<uint32_t>(n) * 4);
            if (offsets[n] >= 0x100000) {
                return 0;
            }
        }
        const uint32_t from = offsets[list], first = Get<uint32_t>(naomi, start + offsets[0]);
        uint32_t end = first;
        for (const uint32_t other : offsets) {
            if (other > from) {
                end = std::min(end, other);
            }
        }
        const uint32_t at = from + static_cast<uint32_t>(index) * 4;
        if (at >= end) {
            return 0;
        }
        const uint32_t offset = Get<uint32_t>(naomi, start + at);
        if (offset < first || offset >= 0x200000 || (offset & 3)) {
            return 0;
        }
        return Animation(naomi, start, start + first, start + offset) ? start + offset : 0;
    }
    int ModelFrameTime(Naomi &naomi, uint32_t frame) {
        const uint8_t time = Get<uint8_t>(naomi, frame);
        return time == 0 || time == 0xFF ? kForGood : time;
    }
    uint32_t ModelNextFrame(Naomi &naomi, uint32_t frame) {
        const uint8_t flags = Get<uint8_t>(naomi, frame + kFrameFlags);
        if (flags & kEnds) {
            return 0;
        }
        return (flags & kLoops) ? FileStart(naomi) + Get<uint32_t>(naomi, frame + kFrameBytes) : frame + kFrameBytes;
    }
    void Apply(Naomi &naomi, uint32_t frame, uint8_t time) {
        const uint32_t record = Record(0);
        Put<uint32_t>(naomi, record + cv::kFrame, frame);
        Put<uint8_t>(naomi, record + kTime, time);
        Put<uint8_t>(naomi, record + kFlags, 0);
        Put<uint8_t>(naomi, record + kByte2, Get<uint8_t>(naomi, frame + kFrameByte2));
        Put<uint16_t>(naomi, record + kPictureNumber, Get<uint16_t>(naomi, frame + kFramePicture));
        Put<uint8_t>(naomi, record + kByte14, Get<uint8_t>(naomi, frame + kFrameByte14));
        Put<uint32_t>(naomi, record + cv::kSelection,
                      Get<uint32_t>(naomi, record + kBoxTable) + Get<uint8_t>(naomi, frame + kFrameBox) * 8u);
        Put<uint32_t>(naomi, record + kActNow, Get<uint32_t>(naomi, record + kActTable) + Get<uint8_t>(naomi, frame + kFrameAct) * 4u);
    }
    void ModelShowFrame(Naomi &naomi, uint32_t frame) {
        if (frame) {
            Apply(naomi, frame, 0x7F);
            return;
        }
        // (standing: the first animation of the first list, from its start, the game stepping it again)
        if (const uint32_t stand = ModelAnimationAt(naomi, 0, 0)) {
            Apply(naomi, stand, 1);
        }
    }

    video::ModelPart ModelPartOf(const video::ModelPoly &p) {
        using video::ModelPart;
        constexpr float kStageFront = 0.009f; // (the panel, the words and the fighters are all in front of this)
        constexpr uint32_t kPanelFrom = 0x400000, kPanelTo = 0x480000; // (the panel's and the words' textures)
        constexpr unsigned kColours16 = 5, kSetsASide = 8;
        // (by the furthest corner: a sky reaching behind the camera has one very near)
        if (p.furthest < kStageFront) {
            return ModelPart::Stage;
        }
        if (!p.Textured()) {
            return ModelPart::Hidden;
        }
        if (p.Format() != kColours16) {
            // (the stage's own things in front of the fighters)
            return p.Address() >= kPanelFrom && p.Address() < kPanelTo ? ModelPart::Hidden : ModelPart::Stage;
        }
        if (p.Palette() / 16 >= kSetsASide) {
            return ModelPart::Hidden;
        }
        // (the shadow's pieces are black)
        return (p.colour & 0xFFFFFF) == 0 ? ModelPart::Shadow : ModelPart::Model;
    }

    void ModelAnchor(Naomi &naomi, float &x, float &y) {
        const float z = Get<float>(naomi, cv::kCamera + cv::kCameraZ), view = Get<float>(naomi, cv::kCamera + cv::kCameraView);
        float left = 0, top = 95, scale = 1, shift = -0.41f;
        if (z > 1.0f && z < 100000.0f && view > 1.0f && view < 179.0f) {
            left = Get<float>(naomi, cv::kCamera + cv::kCameraX);
            top = Get<float>(naomi, cv::kCamera + cv::kCameraY);
            shift = Get<float>(naomi, cv::kCamera + cv::kCameraShiftY);
            scale = 320.0f / std::tan(view * 3.14159265f / 360.0f) / z;
        }
        const float px = Get<int16_t>(naomi, Record(0) + cv::kPosX), py = Get<int16_t>(naomi, Record(0) + cv::kPosY);
        x = 320.0f + (px * cv::kFightScaleX - left) * scale;
        y = 240.0f - shift * 240.0f - (py * cv::kFightScaleY - top) * scale;
    }

} // namespace

const model::Description &ModelFacts() {
    static const model::Description d = [] {
        model::Description m;
        m.characters.assign(std::begin(cv::kCharacterNames), std::end(cv::kCharacterNames));
        m.stages.assign(std::begin(cv::kStageNames), std::end(cv::kStageNames));
        std::copy_n(cv::kButtonNames, 4, m.buttons);
        m.choose = ModelChoose;
        m.ready = ModelReady;
        m.begin = ModelBegin;
        m.keep = ModelKeep;
        m.lists = kModelLists;
        m.perList = kModelAnimations;
        m.animationAt = ModelAnimationAt;
        m.frameTime = ModelFrameTime;
        m.nextFrame = ModelNextFrame;
        m.showFrame = ModelShowFrame;
        m.part = ModelPartOf;
        m.anchor = ModelAnchor;
        m.behind = 2;
        m.largeLift = 100;
        return m;
    }();
    return d;
}

const colours::Description &ColourFacts() {
    static const colours::Description d = [] {
        colours::Description c;
        c.sets = {"LP", "MP", "HP", "LK", "MK", "HK"};
        c.format = colours::Format::Argb1555;
        c.rows = 0x3F; // 6 rows of 16 colors per fighter
        c.slots = [](Naomi &naomi) {
            std::vector<colours::Description::Slot> out;
            if (Get<uint8_t>(naomi, cv::kScene) != cv::kSceneFight) {
                return out;
            }
            constexpr int kCount = static_cast<int>(std::size(cv::kCharacterNames));
            for (int side = 0; side < 2; side++) {
                const uint32_t rec = Record(side);
                const int ch = Get<uint8_t>(naomi, rec + cv::kCharacterId);
                const int col = Get<uint8_t>(naomi, rec + 0x25);
                const uint32_t fileRec = Get<uint32_t>(naomi, rec + kFileRecord);
                const uint32_t ptbl = InRam(fileRec) ? Get<uint32_t>(naomi, fileRec + 8) : 0;
                if (ch < kCount && col < 6 && InRam(ptbl)) {
                    out.push_back({side, ch, col, side * 8, 0});
                }
            }
            return out;
        };
        c.palette = [](Naomi &naomi, int character, int set, int row, uint32_t out[colours::kInRow]) {
            if (set < 0 || set >= 6 || row < 0 || row >= 6) {
                return false;
            }
            for (int side = 0; side < 2; side++) {
                const uint32_t rec = Record(side);
                if (Get<uint8_t>(naomi, rec + cv::kCharacterId) != character) {
                    continue;
                }
                const uint32_t fileRec = Get<uint32_t>(naomi, rec + kFileRecord);
                const uint32_t ptbl = InRam(fileRec) ? Get<uint32_t>(naomi, fileRec + 8) : 0;
                if (!InRam(ptbl)) {
                    continue;
                }
                const uint32_t at = ptbl + static_cast<uint32_t>((set * 6 + row) * 32);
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

} // namespace naomicomp
