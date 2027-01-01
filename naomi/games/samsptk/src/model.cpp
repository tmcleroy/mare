// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Samurai Shodown VI: the model viewer's facts (runtime/model.h); the animations as samsptk.h tells of them.
#include "../../../machine/naomi.h"
#include "../../../runtime/model.h"
#include "samsptk.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace naomicomp::samsptk {

namespace {
    // (40 and 41 of the program's list have no files: the list leaves them out)
    constexpr int kNoFiles = 40, kNoFilesCount = 2;
    constexpr int kShownCharacters = static_cast<int>(std::size(kCharacterNames)) - kNoFilesCount;
    constexpr uint32_t Id(int character) {
        return static_cast<uint32_t>(character < kNoFiles ? character : character + kNoFilesCount);
    }

    template<typename T> T Get(Naomi &naomi, uint32_t address) {
        T value;
        memcpy(&value, &naomi.cpu.ram[address & (SH4::kRamSize - 1)], sizeof value);
        return value;
    }
    template<typename T> void Put(Naomi &naomi, uint32_t address, T value) {
        if (Get<T>(naomi, address) != value) {
            memcpy(naomi.RamWrite(address, sizeof(T)), &value, sizeof value);
        }
    }
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Get<uint32_t>(naomi, address);
        return (p >> 24) == 0x8C ? p : 0;
    }
    uint32_t Player(Naomi &naomi, int side) {
        const uint32_t players = Pointer(naomi, kPlayers);
        return players ? players + static_cast<uint32_t>(side) * kPlayerSize : 0;
    }
    uint32_t Sprite(Naomi &naomi, int side) {
        const uint32_t player = Player(naomi, side);
        return player ? Pointer(naomi, player + kSprite) : 0;
    }

    void Choose(Naomi &naomi, int character, int stage) {
        g_viewerStage = stage + 1;
        if (Get<uint32_t>(naomi, kScreen) == kScreenSpirits) {
            // (player 1's record, read for the battle; the character select's own choice was whoever the cursor was on)
            Put<uint32_t>(naomi, kChoices, Id(character));
            Put<uint32_t>(naomi, kStage, static_cast<uint32_t>(stage));
        }
    }
    bool Ready(Naomi &naomi) {
        if (Get<uint32_t>(naomi, kScreen) != kScreenBattle) {
            return false;
        }
        const uint32_t battle = Pointer(naomi, kBattle);
        if (!battle || Get<uint32_t>(naomi, battle + kRoundStep) != kRoundFought) {
            return false;
        }
        for (int side = 0; side < 2; side++) {
            if (!Sprite(naomi, side) || Get<int32_t>(naomi, Player(naomi, side) + kHealth) <= 0) {
                return false;
            }
        }
        return true;
    }

    constexpr float kMiddle = kViewStart + kViewWidth / 2;
    constexpr float kBelow = -1000.0f; // (where the second player waits, under the picture)
    uint32_t g_shown = 0;             // the frame last asked for (0: none since standing)

    void Stand(Naomi &naomi, uint32_t sprite) {
        Put<float>(naomi, sprite + kAcross, kMiddle);
        Put<float>(naomi, sprite + kUp, 0.0f);
    }
    void Begin(Naomi &naomi) {
        g_shown = 0;
        if (const uint32_t battle = Pointer(naomi, kBattle)) {
            for (const uint32_t middle : kViewMiddles) {
                Put<float>(naomi, battle + middle, kMiddle);
            }
            Put<int32_t>(naomi, battle + kViewLeft, static_cast<int32_t>(kViewStart));
            Put<int32_t>(naomi, battle + kViewRight, static_cast<int32_t>(kViewStart + kViewWidth));
        }
        if (const uint32_t sprite = Sprite(naomi, 0)) {
            Stand(naomi, sprite);
        }
    }
    void Keep(Naomi &naomi) {
        const uint32_t one = Sprite(naomi, 0), two = Sprite(naomi, 1);
        if (one && g_shown) {
            Stand(naomi, one);
        }
        if (one && two) {
            Put<float>(naomi, two + kAcross, Get<float>(naomi, one + kAcross));
            Put<float>(naomi, two + kUp, kBelow);
        }
    }

    // An action's first frame's place among the side's frames, and how many it has
    uint16_t StartOf(Naomi &naomi, int action) {
        return Get<uint16_t>(naomi, kActionStarts + 2 * static_cast<uint32_t>(action));
    }
    uint8_t CountOf(Naomi &naomi, int action) {
        return Get<uint8_t>(naomi, kActionCounts + static_cast<uint32_t>(action));
    }
    uint32_t AnimationAt(Naomi &naomi, int, int index) {
        if (index >= kActions || !CountOf(naomi, index)) {
            return 0;
        }
        // (numbers with the same frames as an earlier one: each animation once)
        for (int before = 0; before < index; before++) {
            if (StartOf(naomi, before) == StartOf(naomi, index) && CountOf(naomi, before) == CountOf(naomi, index)) {
                return 0;
            }
        }
        return (static_cast<uint32_t>(index) << 16) + 1; // (a frame: the action over the frame's number, and 1)
    }
    int ActionOf(uint32_t frame) {
        return static_cast<int>((frame - 1) >> 16);
    }
    int NumberOf(uint32_t frame) {
        return static_cast<int>((frame - 1) & 0xFFFF);
    }
    int FrameTime(Naomi &naomi, uint32_t frame) {
        const uint32_t base = Pointer(naomi, kFrameBases);
        if (!base) {
            return 1;
        }
        const uint32_t at = base + (StartOf(naomi, ActionOf(frame)) + NumberOf(frame)) * kFrameSize;
        return std::clamp<int>(Get<uint16_t>(naomi, at + kFrameTicks), 1, 600);
    }
    uint32_t NextFrame(Naomi &naomi, uint32_t frame) {
        return NumberOf(frame) + 1 < CountOf(naomi, ActionOf(frame)) ? frame + 1 : 0;
    }
    void ShowFrame(Naomi &naomi, uint32_t frame) {
        const uint32_t sprite = Sprite(naomi, 0);
        if (!sprite) {
            return;
        }
        if (!frame && !g_shown) {
            return;
        }
        const uint32_t action = frame ? static_cast<uint32_t>(ActionOf(frame)) : 0;
        const int32_t number = frame ? NumberOf(frame) : 0;
        // (the game puts a picture up as its clock takes it to the next frame: the one before is set with its time run
        // out; then the clock is held so far back that it goes nowhere)
        if (frame != g_shown || !frame) {
            Stand(naomi, sprite);
            Put<uint32_t>(naomi, sprite + kAction, action);
            Put<int32_t>(naomi, sprite + kNumber, number - 1);
            Put<int32_t>(naomi, sprite + kClockRun, 0x7FFF0000);
        } else {
            Put<uint32_t>(naomi, sprite + kAction, action);
            Put<int32_t>(naomi, sprite + kNumber, number);
            Put<int32_t>(naomi, sprite + kClockRun, -0x40000000);
        }
        g_shown = frame;
    }

    // (the fighters, the referee and what goes with them are 4-bit textures, the stage 8-bit. Their palette banks go by
    // what is loaded, so they are told apart by depth, which is the same from match to match: the referee, who is of the
    // stage, is behind them all; then player 1's shadow, player 1 and player 2's shadow (player 2 itself is under the
    // picture); what goes with a fighter, Nakoruru's hawk, is in front. The shadows are black, the HUD nearest of all)
    video::ModelPart Part(const video::ModelPoly &p) {
        using video::ModelPart;
        constexpr float kHud = 3.0e30f, kShadows = 1.66e30f, kFighters = 1.70e30f, kSecondFrom = 1.729e30f, kSecondTo = 1.76e30f;
        constexpr unsigned k4Bits = 5;
        if (p.nearest >= kHud) {
            return ModelPart::Hidden;
        }
        if (!p.Textured() || p.Format() != k4Bits) {
            return ModelPart::Stage;
        }
        if ((p.colour & 0xFFFFFF) == 0) {
            return p.nearest < kShadows ? ModelPart::Stage : p.nearest >= kSecondFrom && p.nearest < kSecondTo ? ModelPart::Hidden : ModelPart::Shadow;
        }
        return p.nearest < kFighters ? ModelPart::Stage : ModelPart::Model;
    }
    // (the feet through the game's camera, as the hit boxes are put in the picture: game.cpp)
    void Anchor(Naomi &naomi, float &x, float &y) {
        const uint32_t sprite = Sprite(naomi, 0);
        if (!sprite) {
            return;
        }
        const float far = Get<float>(naomi, kCameraFar), away = Get<float>(naomi, sprite + kFar) - far;
        const float size = away != 0.0f ? (Get<float>(naomi, kCameraFlat) - far) / away : 1.0f;
        x = 2 * ((Get<float>(naomi, sprite + kAcross) - Get<float>(naomi, kCameraAcross)) * size + 160);
        y = 480 - 2 * ((Get<float>(naomi, sprite + kUp) + 12 - Get<float>(naomi, kCameraUp)) * size - Get<float>(naomi, kCameraFoot));
    }
} // namespace

const model::Description &Viewer() {
    static const model::Description d = [] {
        model::Description m;
        for (int c = 0; c < kShownCharacters; c++) {
            m.characters.push_back(kCharacterNames[Id(c)]);
        }
        m.stages.assign(std::begin(kStageNames), std::end(kStageNames));
        std::copy_n(kButtonNames, 4, m.buttons);
        m.choose = Choose;
        m.ready = Ready;
        m.pressed = kA;
        m.begin = Begin;
        m.keep = Keep;
        m.lists = 1;
        m.perList = kActions;
        m.animationAt = AnimationAt;
        m.frameTime = FrameTime;
        m.nextFrame = NextFrame;
        m.showFrame = ShowFrame;
        m.part = Part;
        m.anchor = Anchor;
        return m;
    }();
    return d;
}

} // namespace naomicomp::samsptk
