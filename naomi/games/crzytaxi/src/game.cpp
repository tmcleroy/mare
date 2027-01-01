// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Crazy Taxi: the game's features, and its cabinet's controls made from a pad's or a keyboard's (games/crzytaxi/PROGRESS.md)
#include "../../../machine/naomi.h"
#include "../../../runtime/game.h"
#include "../../../runtime/steering.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

namespace {
    // The credits shown (32 bits): found from dumps with 0, 1 and 3 coins in; set to 7, the attract showed CREDIT(S) 7
    constexpr uint32_t kCredits = 0x0C2BDDC8u;

    // The game's settings (GAME ASSIGNMENTS in its test menu) as the game holds them while it runs, read from the board's
    // memory at the start after the game's name ("...CRAZY TAXI AM3"): +0 TIME DIFFICULTY and +1 GAME DIFFICULTY (0-7:
    // 1/8 to 8/8; a new board 3, 4/8), +2 START TIME (0-7: 70, 65, 60 ... 35 seconds; a new board 4, 50). Found by
    // stepping each in the test menu (the test program's copy at 0x0C0D5078) and the same bytes in the game's; holding
    // START TIME at 0 started a game with 70 seconds where 50 was set (the other copies, at 0x0C2BCDD1 and 0x0C2BCDED,
    // changed nothing)
    constexpr uint32_t kSettings = 0x0C22C00Du;
    constexpr uint32_t kSettingsName = kSettings - 3; // ("AM3": the block is read)

    enum Feature { kFreePlay, kBoardStartTime, kBoardTimeDifficulty, kBoardGameDifficulty, kSteering, kInfiniteTime, kPatientFares, kFarePay, kLongStart };

    // The cabinet: a wheel (analog channel 0: 0x8000 straight ahead, more to the right), the accelerator and the brake
    // (channels 1 and 2: 0 let go, 0xFF00 to the floor), and a two-way gear shift read as the stick's up (Drive) and down
    // (Reverse) bits, which the game keeps the last of. The player's: button 1 is Gas, 2 Brake / reverse, 3 Change gear
    // (game.cfg), the left stick or left and right steer, the triggers are the pedals as far as they are pressed.
    // No button itself reaches the game (OnBoard): the cabinet has none, and the game takes JVS's fourth (0x0040) for a pause of
    // its makers' left in it, the clock and all stopped for as long as it is held
    constexpr uint16_t kStart = 0x8000, kUp = 0x2000, kDown = 0x1000, kLeft = 0x0800, kRight = 0x0400;
    constexpr uint16_t kGas = 0x0200, kBrake = 0x0100, kGear = 0x0080;
    // The gear the game has the taxi in (1 Drive, 0 Reverse) and its speed along itself (a float, below 0 going backward;
    // about 4.5 at full speed): found from dumps of a drive with the lever pulled and of one braked to a stop
    constexpr uint32_t kGearNow = 0x0C2A5EECu, kSpeedNow = 0x0C22C8BCu;
    // What Controls keeps from frame to frame is in an analog channel the cabinet has nothing on, so that a saved state and
    // rollback have it: Change gear held, the pedal backing the taxi up, the lever's way and how many frames more, and how
    // long the taxi has stood with the pedal down
    constexpr int kKept = 7;
    constexpr uint16_t kKeptGear = 0x8000, kKeptBacking = 0x4000, kKeptDown = 0x2000;
    constexpr int kLeverFrames = 4;   // (the lever held over this long)
    constexpr int kStandFrames = 30;  // (braked to a stop, the taxi stands half a second before it backs up: a fare gets in)
    constexpr int kTriggerDeadZone = 1500;

    uint16_t Scaled(int value, int deadZone, int full) {
        // (past the dead zone, 0 to `full`)
        const int beyond = std::max(0, std::abs(value) - deadZone);
        return static_cast<uint16_t>(std::min(full, beyond * full / (32767 - deadZone)));
    }

    uint32_t Read32(Naomi &naomi, uint32_t address) {
        uint32_t v = 0;
        std::memcpy(&v, &naomi.ram[address & (SH4::kRamSize - 1)], 4);
        return v;
    }

    void Controls(Naomi &naomi, int feel) {
        JvsInputs &in = naomi.mie.inputs;
        const uint16_t held = in.player[0];
        // The wheel: the stick or the keys, as the Steering row says (runtime/steering.h)
        in.analog[0] = static_cast<uint16_t>(steering::Wheel(feel, in.analog[0], in.padAxes[0], (held & kLeft) != 0, (held & kRight) != 0));
        // The pedals: the trigger as far as it goes, or all the way with the button
        const uint16_t gas = std::max<uint16_t>((held & kGas) ? 0xFF00 : 0, Scaled(in.padAxes[3], kTriggerDeadZone, 0xFF00));
        const uint16_t brake = std::max<uint16_t>((held & kBrake) ? 0xFF00 : 0, Scaled(in.padAxes[2], kTriggerDeadZone, 0xFF00));
        uint16_t &kept = in.analog[kKept];
        bool backing = (kept & kKeptBacking) != 0, down = (kept & kKeptDown) != 0;
        int lever = std::max(0, ((kept >> 8) & 0x1F) - 1), stood = kept & 0xFF;
        const bool drive = Read32(naomi, kGearNow) != 0;
        const auto shift = [&](bool toReverse) {
            down = toReverse;
            lever = kLeverFrames;
        };
        if ((held & kGear) && !(kept & kKeptGear)) {
            shift(lever ? !down : drive);
            backing = false;
        }
        if (backing && (!brake || gas)) {
            backing = false;
            shift(false);
        }
        // Brake / reverse: the brake; the taxi stopped by it and the pedal still down (or pressed as it stands), backward
        float speed = 0;
        const uint32_t speedBits = Read32(naomi, kSpeedNow);
        std::memcpy(&speed, &speedBits, 4);
        if (brake && !gas && !backing && drive && !lever && std::fabs(speed) < 0.05f) {
            if (++stood >= kStandFrames) {
                backing = true;
                shift(true);
            }
        } else {
            stood = 0;
        }
        in.analog[1] = backing ? brake : gas;
        in.analog[2] = backing ? 0 : brake;
        kept = static_cast<uint16_t>(((held & kGear) ? kKeptGear : 0) | (backing ? kKeptBacking : 0) | (down ? kKeptDown : 0) | (lever << 8) | stood);
    }

    void Write32(Naomi &naomi, uint32_t address, uint32_t v) {
        std::memcpy(naomi.RamWrite(address, 4), &v, 4);
    }

    uint8_t &Byte(Naomi &naomi, uint32_t address) {
        return *naomi.RamWrite(address, 1);
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy; the
    // board's own memory and what its test menu shows are not changed, and the board's own is put back when "As the
    // board is set" is chosen again (as Ikaruga's)
    struct BoardSetting {
        Feature feature;
        uint32_t at;
    };
    constexpr BoardSetting kBoardSettings[3] = {
        {kBoardStartTime, kSettings + 2}, {kBoardTimeDifficulty, kSettings}, {kBoardGameDifficulty, kSettings + 1}};
    int16_t g_boardOwn[3] = {-1, -1, -1};
    void BoardFrame(Naomi &naomi, const std::vector<int> &values) {
        if (std::memcmp(&naomi.ram[kSettingsName & (SH4::kRamSize - 1)], "AM3", 3) != 0) {
            return;
        }
        for (int n = 0; n < 3; n++) {
            const size_t index = static_cast<size_t>(kBoardSettings[n].feature);
            const int choice = index < values.size() ? values[index] : 0;
            uint8_t &now = Byte(naomi, kBoardSettings[n].at);
            if (choice > 0 && choice <= 8) {
                if (g_boardOwn[n] < 0) {
                    g_boardOwn[n] = now;
                }
                now = static_cast<uint8_t>(choice - 1);
            } else if (g_boardOwn[n] >= 0) {
                now = static_cast<uint8_t>(g_boardOwn[n]);
                g_boardOwn[n] = -1;
            }
        }
    }

    // What the game reads of the switches: Start, left and right, and the lever as Controls has it
    uint16_t Panel(const JvsInputs &in, int player) {
        if (player != 0) {
            return 0;
        }
        const uint16_t kept = in.analog[kKept];
        const bool lever = ((kept >> 8) & 0x1F) != 0;
        return static_cast<uint16_t>((in.player[0] & (kStart | kLeft | kRight)) | (lever ? ((kept & kKeptDown) ? kDown : kUp) : 0));
    }

    // The clock: the game's record of the drive at 0x0C288C38 has its state at +0 (1 while it is driven) and the time left
    // at +12, in frames (60 a second: the Start time's seconds from the table at 0x0C094F50 times 60, at 0x0C02D37A). The
    // routine at 0x0C02CF2A, called once a frame, takes a frame off while the state at 0x0C288C9C is 1, the drive's is 1
    // and the time is above 0 (0x0C02CF7A); at 0 the game is over (0x0C02CF86). Infinite time gives that frame back just
    // before, on the same conditions, so the clock stands where it is; the seconds a fare adds still add.
    // A fare's own clock is in the same record: +4 is 1 while a fare is in the taxi, +68 the frames the fare gives you
    // (set at 0x0C02D1EE as they get in, from the distance and TIME DIFFICULTY), taken off by the same routine
    // (0x0C02CF32) while +4 is 1. At the drop-off (0x0C02D250) more than +80's frames left (25 seconds) is a Speedy,
    // more than +76's (5) a Normal, else Slow; at 0 the fare jumps out. Patient fares gives that frame back the same way
    constexpr uint32_t kDrive = 0x0C288C38u, kClock = kDrive + 12, kClockState = 0x0C288C9Cu;
    constexpr uint32_t kFareIn = kDrive + 4, kFareClock = kDrive + 68;
    // The money: at a drop-off the fare's meter at 0x0C2A5F98 (the cents of the fare, its tips and, from 0x0C02D2C6,
    // ten cents a frame the fare had left) is the drop-off's pay. It goes into +36 of the record (a few frames on, while
    // the meter still shows it) and from there into +32, the TOTAL EARNED (the result's ranking is by it). Found from a
    // drop-off driven headless: the meter 16640 -> 44270 as the Speedy came, +36 44270 at 4617, +32 44270 at 4629.
    // Fare pay multiplies the pay as it reaches +36, the frame it is still the meter's
    constexpr uint32_t kTotal = kDrive + 32, kPay = kDrive + 36, kMeter = 0x0C2A5F98u;
    constexpr int kFarePays[] = {1, 2, 5, 10};
    // +8 counts the frames of the drive from 0 (0x0C02CF66); it is 0 from the record's start (0x0C02D36C, where the clock
    // is set) until the drive begins. Start with 99 seconds sets the clock then
    constexpr uint32_t kDriveFrames = kDrive + 8;
    constexpr int32_t kLongStartClock = 99 * 60 + 59; // (99 shown from the first frame: the HUD shows whole seconds left)
    constexpr uint32_t kClockRoutine = 0x0C02CF2Au; // (mov.l r14,@-r15; mov.l @(...),r14: the drive's record)
    bool g_infiniteTime = false, g_patientFares = false;
    void GiveBack(SH4 &cpu, uint32_t at) {
        const int32_t left = static_cast<int32_t>(cpu.Read32(at));
        if (left > 0) {
            cpu.Write32(at, static_cast<uint32_t>(left + 1));
        }
    }
    bool AtClockRoutine(SH4 &cpu, void *) {
        if ((!g_infiniteTime && !g_patientFares) || cpu.Read16(kClockRoutine) != 0x2FE6 || cpu.Read16(kClockRoutine + 2) != 0xDE33) {
            return false;
        }
        if (g_patientFares && cpu.Read32(kFareIn) == 1) {
            GiveBack(cpu, kFareClock);
        }
        if (g_infiniteTime && cpu.Read32(kClockState) == 1 && cpu.Read32(kDrive) == 1) {
            GiveBack(cpu, kClock);
        }
        return false; // (the game's routine goes on, and takes the frames off again)
    }

    void OnBoard(Naomi &naomi) {
        JvsBoard::panel = Panel;
        naomi.cpu.SetNativeCall(kClockRoutine, AtClockRoutine, nullptr);
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &values) {
        FreshControls(naomi, values);
        auto on = [&](Feature f) { return static_cast<size_t>(f) < values.size() && values[f] != 0; };
        BoardFrame(naomi, values);
        Controls(naomi, static_cast<size_t>(kSteering) < values.size() ? values[kSteering] : 0);
        g_infiniteTime = on(kInfiniteTime);
        g_patientFares = on(kPatientFares);
        const int pay = static_cast<size_t>(kFarePay) < values.size() ? values[kFarePay] : 0;
        if (pay > 0 && pay < 4) {
            const uint32_t paid = Read32(naomi, kPay);
            if (paid != 0 && paid == Read32(naomi, kMeter) && paid < 100000000u) {
                Write32(naomi, kPay, paid * static_cast<uint32_t>(kFarePays[pay]));
            }
        }
        if (on(kLongStart) && Read32(naomi, kDriveFrames) == 0) {
            const int32_t clock = static_cast<int32_t>(Read32(naomi, kClock));
            if (clock > 0 && clock < kLongStartClock) {
                Write32(naomi, kClock, static_cast<uint32_t>(kLongStartClock));
            }
        }
        // Free play: the credits kept up
        if (on(kFreePlay) && Read32(naomi, kCredits) < 2) {
            Write32(naomi, kCredits, 9);
        }
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"board_start_time", "Board", "Start time",
             "START TIME in the game's test menu: the seconds on the clock as a game begins. Default: 50.", 0,
             {"As the board is set", "70", "65", "60", "55", "50", "45", "40", "35"}},
            {"board_time_difficulty", "Board", "Time difficulty",
             "TIME DIFFICULTY in the game's test menu, 1/8 to 8/8. Default: 4/8.", 0,
             {"As the board is set", "1/8", "2/8", "3/8", "4/8", "5/8", "6/8", "7/8", "8/8"}},
            {"board_game_difficulty", "Board", "Game difficulty",
             "GAME DIFFICULTY in the game's test menu, 1/8 to 8/8. Default: 4/8.", 0,
             {"As the board is set", "1/8", "2/8", "3/8", "4/8", "5/8", "6/8", "7/8", "8/8"}},
            steering::Feature(),
            {"infinite_time", "Cheats", "Infinite time",
             "The clock stands still. Fares still add seconds.", 0, {}},
            {"patient_fares", "Cheats", "Patient fares",
             "Fares never jump out, and every drop-off counts as Speedy.", 0, {}},
            {"fare_pay", "Cheats", "Fare pay",
             "Multiplies what each fare pays, tips and bonus included.", 0, {"As the board pays", "Double", "5 times", "10 times"}},
            {"long_start", "Cheats", "Start with 99 seconds",
             "The clock starts at 99 seconds in place of the board's Start time.", 0, {}},
        };
        g.wideDescription = "16:9 while you drive: more of the city, nothing stretched. Menus and results stay 4:3 in the middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        g.onBoard = OnBoard;
        return g;
    }();
    return game;
}

} // namespace naomicomp
