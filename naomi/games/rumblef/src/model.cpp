// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Rumble Fish: the model viewer's facts (runtime/model.h).
//
// A character is many parts, each posed by keyframes. Its animations are the motions of its pose data (the pose at the
// fighter's +0x8C keeps them at +0x124: a count at +0x10 and, at +0x14, 16 bytes a motion with its last frame at +8).
// A move's step (+0xA0) names a motion in its first halfword and a speed at +0x0C; the game adds the speed to the frame
// (+0x98) each frame and works the parts out from the whole number of it (0x8C03CC6C). Showing a frame is setting the
// motion as 0x8C0160E4 does and the frame one step short, so that the game's own stepping arrives at it and poses the
// parts.
//
// The picture: the stage is behind depth 0.4; a fighter's parts are 256-colour textures in front of it, and its shadow
// the same parts again, black.
#include "../../../machine/naomi.h"
#include "../../../runtime/model.h"
#include "rumblef.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <iterator>

namespace naomicomp::rumblef {

namespace {
    template<typename T> T Get(Naomi &naomi, uint32_t address) {
        T value;
        memcpy(&value, &naomi.cpu.ram[address & (SH4::kRamSize - 1)], sizeof value);
        return value;
    }
    template<typename T> void Put(Naomi &naomi, uint32_t address, T value) {
        memcpy(&naomi.cpu.ram[address & (SH4::kRamSize - 1)], &value, sizeof value);
    }
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Get<uint32_t>(naomi, address);
        return (p >> 24) == 0x8C ? p : 0;
    }
    uint32_t Fighter(Naomi &naomi, int side) {
        const uint32_t list = Pointer(naomi, kObjects);
        return list ? Pointer(naomi, list + kObjectList + 4 * static_cast<uint32_t>(side)) : 0;
    }

    void Choose(Naomi &naomi, int character, int stage) {
        if (Get<int16_t>(naomi, kScene) == kSceneSelect && !(Get<uint32_t>(naomi, kSceneMoving))) {
            if (static_cast<uint32_t>(character) == kGreed) {
                Put<uint32_t>(naomi, kLastCharacter, kGreed);
            }
            Put<uint32_t>(naomi, kCursor, static_cast<uint32_t>(character));
            Put<uint32_t>(naomi, kCursor + 4, static_cast<uint32_t>(character == 0 ? 1 : 0));
        }
        Put<uint32_t>(naomi, kStage, static_cast<uint32_t>(stage));
    }
    bool Ready(Naomi &naomi) {
        const uint32_t match = Pointer(naomi, kMatch);
        return Get<int16_t>(naomi, kScene) == kSceneFight && match && (Get<uint32_t>(naomi, match + kMatchState) & (kControls | kRoundOver)) == kControls &&
               Fighter(naomi, 0) && Fighter(naomi, 1);
    }
    void Stand(Naomi &naomi, uint32_t object, float across) {
        Put<float>(naomi, object + kAcross, across);
        Put<float>(naomi, object + kAcrossBefore, across);
    }
    void Begin(Naomi &naomi) {
        if (const uint32_t object = Fighter(naomi, 0)) {
            Stand(naomi, object, 0);
        }
        Put<float>(naomi, Pointer(naomi, kMatch) + kMatchView, 0);
    }
    void Keep(Naomi &naomi) {
        const uint32_t one = Fighter(naomi, 0), two = Fighter(naomi, 1), match = Pointer(naomi, kMatch);
        if (!one || !two || !match) {
            return;
        }
        const uint32_t clock = std::min<uint32_t>(Get<uint32_t>(naomi, kSettingVersusTime), 2);
        Put<uint32_t>(naomi, match + kMatchClock, Get<uint32_t>(naomi, kTimes + 4 * clock));
        for (const uint32_t object : {one, two}) {
            Put<float>(naomi, object + kHealth, kHealthFull);
        }
        // (the second player with the first, for the view to follow the first alone, and far under the floor, where
        // nothing of either touches the other)
        Stand(naomi, two, Get<float>(naomi, one + kAcross));
        Put<float>(naomi, two + kUp, kAway);
        Put<float>(naomi, two + kUpBefore, kAway);
        Put<int16_t>(naomi, two + kFreeze, 2);
    }

    // --- the animations ---
    uint32_t Bank(Naomi &naomi) {
        const uint32_t object = Fighter(naomi, 0), pose = object ? Pointer(naomi, object + kPose) : 0;
        return pose ? Pointer(naomi, pose + kPoseBank) : 0;
    }
    int Motions(Naomi &naomi) {
        const uint32_t bank = Bank(naomi);
        return bank ? std::min<int>(static_cast<int>(Get<uint32_t>(naomi, bank + kBankMotions)), 256) : 0;
    }
    int LastFrame(Naomi &naomi, int motion) {
        const uint32_t table = Pointer(naomi, Bank(naomi) + kBankTable);
        return table ? std::min<int>(static_cast<int>(Get<uint32_t>(naomi, table + 16u * static_cast<uint32_t>(motion) + 8)), 0xFFF) : 0;
    }
    // The speed of the first step that plays the motion (1: none does)
    float Speed(Naomi &naomi, int motion) {
        const uint32_t object = Fighter(naomi, 0), work = object ? Pointer(naomi, object + kWork) : 0;
        const uint32_t data = work ? Pointer(naomi, work + kWorkData) : 0, steps = data ? Pointer(naomi, data + kDataSteps) : 0;
        const int count = steps ? std::min<int>(static_cast<int>(Get<uint32_t>(naomi, data + kDataStepCount)), 1024) : 0;
        for (int n = 0; n < count; n++) {
            const uint32_t step = steps + kStepSize * static_cast<uint32_t>(n);
            const float speed = Get<float>(naomi, step + kStepSpeed);
            if (Get<int16_t>(naomi, step) == motion && speed > 0) {
                return speed;
            }
        }
        return 1;
    }
    // A frame's number: its motion, one up, over its frame
    uint32_t Number(int motion, int frame) {
        return static_cast<uint32_t>(motion + 1) << 16 | static_cast<uint32_t>(frame);
    }
    int MotionOf(uint32_t number) {
        return static_cast<int>(number >> 16) - 1;
    }
    // (the game's frames from a motion's start until it shows `frame` or past it)
    int Ticks(float speed, int frame) {
        return static_cast<int>(std::ceil(static_cast<float>(frame) / speed - 0.001f));
    }
    uint32_t AnimationAt(Naomi &naomi, int, int index) {
        return index < Motions(naomi) ? Number(index, 0) : 0;
    }
    int FrameTime(Naomi &naomi, uint32_t number) {
        const float speed = Speed(naomi, MotionOf(number));
        const int frame = static_cast<int>(number & 0xFFFF);
        return std::max(Ticks(speed, frame + 1) - Ticks(speed, frame), 1);
    }
    uint32_t NextFrame(Naomi &naomi, uint32_t number) {
        const int motion = MotionOf(number), frame = static_cast<int>(number & 0xFFFF), last = LastFrame(naomi, motion);
        const float speed = Speed(naomi, motion);
        // (faster than a frame a frame: the ones the game passes over are not shown)
        const int next = std::max(frame + 1, static_cast<int>(static_cast<float>(Ticks(speed, frame + 1)) * speed + 0.001f));
        return next <= last ? Number(motion, next) : 0;
    }
    // The motion set on the fighter's pose, as 0x8C0160E4 does
    void SetMotion(Naomi &naomi, uint32_t object, int motion) {
        const uint32_t pose = Pointer(naomi, object + kPose);
        const uint32_t wanted = 0x10000u | static_cast<uint32_t>(motion);
        Put<uint32_t>(naomi, object + kMotion, static_cast<uint32_t>(motion));
        Put<float>(naomi, object + kFrameLast, static_cast<float>(LastFrame(naomi, motion)));
        if (!pose || Get<uint32_t>(naomi, pose + kPoseMotion) == wanted) {
            return;
        }
        const uint32_t cache = Pointer(naomi, pose + kPoseCache);
        const int parts = std::min<int>(static_cast<int>(Get<uint32_t>(naomi, pose + kPoseParts)), 64);
        for (int part = 0; cache && part < parts; part++) {
            for (uint32_t at = 48; at <= 64; at += 4) {
                Put<int32_t>(naomi, cache + kPoseCacheSize * static_cast<uint32_t>(part) + at, -1);
            }
        }
        Put<uint32_t>(naomi, pose + kPoseMotion, wanted);
        Put<float>(naomi, pose + kPosePosed, -1);
    }
    void ShowFrame(Naomi &naomi, uint32_t number) {
        const uint32_t object = Fighter(naomi, 0), step = object ? Pointer(naomi, object + kStep) : 0;
        if (!object || !step) {
            return;
        }
        if (!number) {
            const int16_t motion = Get<int16_t>(naomi, step);
            SetMotion(naomi, object, motion < 0 ? 0 : motion);
            Put<float>(naomi, object + kFrameNow, 0);
            return;
        }
        SetMotion(naomi, object, MotionOf(number));
        Put<float>(naomi, object + kFrameNow, static_cast<float>(number & 0xFFFF) - Get<float>(naomi, step + kStepSpeed));
    }

    video::ModelPart Part(const video::ModelPoly &p) {
        using video::ModelPart;
        // (the stage is behind this depth, the fighters and the HUD in front of it)
        constexpr float kFront = 0.4f;
        constexpr unsigned k256Colours = 5; // (the fighters' parts, and nothing of the stage's or the HUD's in front)
        constexpr uint32_t kBlack = 0xFF000000;
        // (the nearest of a stage's floor comes past it too, opaque: the fighters and the HUD are all translucent)
        if (p.list != 2 || p.nearest < kFront) {
            return ModelPart::Stage;
        }
        // (player 2, kept far under the floor, is wholly off the picture)
        if (p.Format() != k256Colours || p.top > 900 || p.bottom < -200) {
            return ModelPart::Hidden;
        }
        return p.colour == kBlack ? ModelPart::Shadow : ModelPart::Model; // (its parts again, black, on the floor)
    }
    // Where the fighter's origin is in the picture being made: the lists have it where the record kept it "a frame ago",
    // not where the step just taken has put it (a jump at 3x: with this and no frames behind, the belt stays within a few
    // pixels of one place; with where it is now, it swings by a hundred)
    void Anchor(Naomi &naomi, float &x, float &y) {
        const uint32_t object = Fighter(naomi, 0), match = Pointer(naomi, kMatch);
        if (!object || !match) {
            return;
        }
        x = Get<float>(naomi, object + kAcrossBefore) - (Get<float>(naomi, match + kMatchView) - 320);
        y = 480 - (Get<float>(naomi, object + kUpBefore) - Get<float>(naomi, match + kMatchViewUp));
    }
} // namespace

const model::Description &Viewer() {
    static const model::Description d = [] {
        model::Description m;
        m.characters.assign(std::begin(kCharacters), std::end(kCharacters));
        m.stages.assign(std::begin(kStages), std::end(kStages));
        std::copy_n(kButtonNames, 4, m.buttons);
        m.choose = Choose;
        m.ready = Ready;
        m.begin = Begin;
        m.keep = Keep;
        m.lists = 1;
        m.perList = 256;
        m.animationAt = AnimationAt;
        m.frameTime = FrameTime;
        m.nextFrame = NextFrame;
        m.showFrame = ShowFrame;
        m.part = Part;
        m.anchor = Anchor;
        m.behind = 0;
        return m;
    }();
    return d;
}

} // namespace naomicomp::rumblef
