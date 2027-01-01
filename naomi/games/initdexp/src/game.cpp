// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Initial D Arcade Stage: the game's features, and its cabinet's controls made from a pad's or a keyboard's
// (games/initdexp/PROGRESS.md)
#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"
#include "../../../runtime/steering.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

namespace {
    // The game's copy of the board's coin settings (the one it hands the BIOS's coin library each frame: runtime/hle_bios.cpp):
    // the word that says free play and the coin setting (26: free play)
    constexpr uint32_t kSettingsFree = 0x0C9020B0u, kSettingsCoin = 0x0C9020B4u;
    constexpr uint32_t kFreePlaySetting = 26;

    enum Feature { kFreePlay, kSteering, kStopClock };

    // The cabinet (MAME's initd inputs): Start and View Change (player 1's 0x1000) on player 1's side; the shift
    // lever, up and down, as player 2's stick up and down; the wheel on analog channel 0 (0x8000 straight ahead, more
    // to the right), the accelerator and brake on 1 and 2 (0 let go, 0xFF00 to the floor). The player's: buttons 1-5
    // are Gas, Brake, View, Shift up and Shift down (game.cfg), the left stick or left and right steer, the triggers
    // are the pedals as far as they are pressed
    constexpr uint16_t kStart = 0x8000, kUp = 0x2000, kDown = 0x1000, kLeft = 0x0800, kRight = 0x0400;
    constexpr uint16_t kGas = 0x0200, kBrake = 0x0100, kView = 0x0080, kShiftUp = 0x0040, kShiftDown = 0x0020;
    constexpr int kTriggerDeadZone = 1500;

    uint16_t Scaled(int value, int deadZone, int full) {
        // (past the dead zone, 0 to `full`)
        const int beyond = std::max(0, std::abs(value) - deadZone);
        return static_cast<uint16_t>(std::min(full, beyond * full / (32767 - deadZone)));
    }

    // What Controls keeps from frame to frame is in the analog channels the cabinet has nothing on, so that saved states
    // and rollback have it: how many frames a way has been held (for the menus' repeat), which way, and the step a menu
    // has yet to take (kStepAt: 0x8000 none, less a step back, more a step on)
    constexpr int kHeldAt = 7, kStepAt = 6;
    // (which of the screens that take other controls is up, in the top byte, and for how many frames more it is taken to
    // be: its own routine, run every frame, says so, AtScreen)
    constexpr int kScreenAt = 5;
    constexpr uint16_t kCardQuestion = 0x0100, kLetters = 0x0200, kScreenFrames = 4;
    constexpr int kRepeatFrom = 24, kRepeatEvery = 6; // (held: again after 24 frames, then each 6)

    void Controls(JvsInputs &in, int feel) {
        const uint16_t held = in.player[0]; // (left as pressed: Panel makes the cabinet's switches of it)
        const bool up = (held & kUp) != 0, down = (held & kDown) != 0, left = (held & kLeft) != 0, right = (held & kRight) != 0;
        uint16_t &screen = in.analog[kScreenAt];
        screen = (screen & 0xFF) ? static_cast<uint16_t>(screen - 1) : 0;
        // A menu's step: the way pressed, and again as it is held
        const int way = (right || down) == (left || up) ? 0 : (right || down) ? 1 : 2;
        const int was = in.analog[kHeldAt] >> 12 & 3;
        int frames = in.analog[kHeldAt] & 0xFFF;
        frames = way && way == was ? std::min(frames + 1, 0xFFE) : 0;
        in.analog[kStepAt] = 0x8000;
        if (way && (frames == 0 || (frames >= kRepeatFrom && (frames - kRepeatFrom) % kRepeatEvery == 0))) {
            in.analog[kStepAt] = way == 1 ? 0x8001 : 0x7FFF;
        }
        in.analog[kHeldAt] = static_cast<uint16_t>(way << 12 | frames);
        // The wheel: the stick or the keys, as the Steering row says (runtime/steering.h)
        in.analog[0] = static_cast<uint16_t>(steering::Wheel(feel, in.analog[0], in.padAxes[0], (held & kLeft) != 0, (held & kRight) != 0));
        // The pedals: the trigger as far as it goes, or all the way with the button
        in.analog[1] = std::max<uint16_t>((held & kGas) ? 0xFF00 : 0, Scaled(in.padAxes[3], kTriggerDeadZone, 0xFF00));
        in.analog[2] = std::max<uint16_t>((held & kBrake) ? 0xFF00 : 0, Scaled(in.padAxes[2], kTriggerDeadZone, 0xFF00));
    }

    // What the game reads of the switches: player 1's are Start and View Change, player 2's the shift lever. The card's
    // question takes View Change for yes and Start for no: there Gas and Brake, every other screen's OK and Go back, are
    // those too. Where letters are put in, the lever changes the row: up and down there
    uint16_t Panel(const JvsInputs &in, int player) {
        const uint16_t held = in.player[0];
        const uint16_t screen = (in.analog[kScreenAt] & 0xFF) ? in.analog[kScreenAt] & 0xFF00 : 0;
        if (player == 0) {
            const bool yes = (held & kView) || (screen == kCardQuestion && in.analog[1] >= 0x8000);
            const bool start = (held & kStart) || (screen == kCardQuestion && in.analog[2] >= 0x8000);
            return static_cast<uint16_t>((start ? kStart : 0) | (yes ? kDown : 0));
        }
        const bool rowDown = screen == kLetters && (held & kDown), rowUp = screen == kLetters && (held & kUp);
        return static_cast<uint16_t>(((held & kShiftUp) || rowDown ? kUp : 0) | ((held & kShiftDown) || rowUp ? kDown : 0));
    }
    constexpr uint32_t kCardRoutine = 0x0C0EC020u;
    constexpr uint32_t kLettersRoutines[2] = {0x0C10D840u, 0x0C1184E0u};
    bool AtCardQuestion(SH4 &, void *naomi) {
        static_cast<Naomi *>(naomi)->mie.inputs.analog[kScreenAt] = kCardQuestion | kScreenFrames;
        return false; // (the game's own routine goes on)
    }
    bool AtLetters(SH4 &, void *naomi) {
        static_cast<Naomi *>(naomi)->mie.inputs.analog[kScreenAt] = kLetters | kScreenFrames;
        return false;
    }

    // A menu's choice from where the wheel is (r4 the menu: its choice at +4, how many at +20; fr4 the wheel; r0 the
    // choice): each choice has its own part of the wheel's turn, so a stick or a d-pad let go came back most of the way,
    // and held ran to the end. All the game's menus but the letters' ask this one routine. Here: one choice on or back for
    // each press (Controls), and again as it is held
    constexpr uint32_t kDial = 0x0C094040u, kDialCode = 0x51412FE6u;
    bool AtDial(SH4 &cpu, void *naomi) {
        if (cpu.Read32(kDial) != kDialCode) {
            return false;
        }
        uint16_t &step = static_cast<Naomi *>(naomi)->mie.inputs.analog[kStepAt];
        const uint32_t menu = cpu.R[4];
        const int count = static_cast<int>(cpu.Read32(menu + 20)), was = static_cast<int>(cpu.Read32(menu + 4));
        const int now = std::clamp(was + (step - 0x8000), 0, std::max(0, count - 1));
        step = 0x8000;
        if (now != was) {
            cpu.Write32(menu + 4, static_cast<uint32_t>(now));
        }
        cpu.R[0] = static_cast<uint32_t>(now);
        cpu.PC = cpu.PR;
        return true;
    }

    // Letting go of a model's textures (r4 the model, r6 where in it to begin, r7 where to say how far it got). A scene's
    // end calls it for every place in its table of models, the empty ones (r4 0) too, and it then takes the BIOS ROM's
    // bytes at 0x40 for a model's header, whose data would be at 0x0583C840: a pixel of the picture (line 193). It goes
    // no further unless that pixel's bits 8-11 are 5; if they are, it reads the picture as a model and stops at its own
    // trapa for ever (seen as the attract mode's second title ends, with the board's picture drawn on the CPU). Here an
    // empty place is always what the routine does with any other pixel there: nothing
    constexpr uint32_t kFreeModel = 0x0C1616E0u, kFreeModelCode = 0x2F962F86u;
    bool AtFreeModel(SH4 &cpu, void *) {
        if (cpu.R[4] != 0 || (cpu.R[6] & 0x0FFFFFFFu) != 0 || cpu.Read32(kFreeModel) != kFreeModelCode) {
            return false;
        }
        cpu.Write32(cpu.R[7], 0);
        cpu.R[0] = 0;
        cpu.PC = cpu.PR;
        return true;
    }
    // The race's clock (TIME on the HUD): an object of the race's at r9 + 0x490 holds the step it takes each frame at +4
    // (-100: 6,000 a second) and the time left at +8 (570,000 at the start: 95 seconds). Each frame the routine's block
    // at 0x0C066142 adds the step to it (0x0C066158), and the HUD's copy is made from it (0x0C063D60). Found by watching
    // the HUD's copy (0x0DDF2744 in a race on Myogi) and then its source (0x0DCB9908) be written. Stop the clock gives
    // the step back just before, so the time stands where it is
    constexpr uint32_t kRaceClock = 0x0C066142u, kRaceClockOf = 0x490;
    bool g_stopClock = false;
    bool AtRaceClock(SH4 &cpu, void *) {
        if (!g_stopClock || cpu.Read16(kRaceClock) != 0x9018 || cpu.Read16(kRaceClock + 2) != 0x039E) {
            return false;
        }
        const uint32_t clock = cpu.Read32(cpu.R[9] + kRaceClockOf);
        if ((clock & 0xFC000000u) != 0x0C000000u) {
            return false; // (not an object in main RAM)
        }
        const int32_t step = static_cast<int32_t>(cpu.Read32(clock + 4)), left = static_cast<int32_t>(cpu.Read32(clock + 8));
        if (step < 0 && left > 0) {
            cpu.Write32(clock + 8, static_cast<uint32_t>(left - step));
        }
        return false; // (the game's code goes on, and takes the step again)
    }

    void OnBoard(Naomi &naomi) {
        JvsBoard::panel = Panel;
        naomi.cpu.SetNativeCall(kDial, AtDial, &naomi);
        naomi.cpu.SetNativeCall(kCardRoutine, AtCardQuestion, &naomi);
        for (uint32_t routine : kLettersRoutines) {
            naomi.cpu.SetNativeCall(routine, AtLetters, &naomi);
        }
        naomi.cpu.SetNativeCall(kFreeModel, AtFreeModel, nullptr);
        naomi.cpu.SetNativeCall(kRaceClock, AtRaceClock, nullptr);
        // (the race's wait for the next frame: a call to an empty routine and a look at two counts, round and round)
        if (!getenv("NAOMICOMP_NO_IDLE_SKIP")) {
            naomi.cpu.SetIdleLoop(0x0C195314);
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        Controls(naomi.mie.inputs, static_cast<size_t>(kSteering) < values.size() ? values[kSteering] : 0);
        g_stopClock = on(kStopClock);
        // Free play: the board's own setting, as an operator would set it in the BIOS's menu (put back when switched off)
        auto word = [&](uint32_t address) -> uint8_t * { return naomi.RamWrite(address, 16); }; // (read or written: its page counted as written, for rollback)
        uint32_t coin = 0;
        std::memcpy(&coin, word(kSettingsCoin), 4);
        if (on(kFreePlay) || coin == kFreePlaySetting) {
            const uint32_t free = on(kFreePlay) ? 1 : 0, setting = on(kFreePlay) ? kFreePlaySetting : 0;
            std::memcpy(word(kSettingsFree), &free, 4);
            std::memcpy(word(kSettingsCoin), &setting, 4);
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the board set to free play.", recomp::kFeatureEnhanced, {}},
            steering::Feature(),
            {"stop_clock", "Cheats", "Infinite time", "The race's TIME stops where it is: no race is lost to the clock.", 0, {}},
        };
        g.wideDescription = "16:9 in a race: more of the road, nothing stretched. The title, story and menus stay 4:3 in the "
                            "middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = true; // (not Draw at once: a wrong picture now and then in a race, docs/LATENCY.md)
        g.controlsWait = 1;
        g.onBoard = OnBoard;
        // (Enhanced draws at 2x on the GPU: the board's 1x, drawn on the CPU, runs the 3D at about half speed for now,
        // a known defect, issue #114)
        g.resolutionEnhanced = true;
        g.pictureByGpu = true;
        return g;
    }();
    return game;
}

} // namespace naomicomp
