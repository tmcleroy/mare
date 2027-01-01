// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Where the AICA sound driver keeps things (aica_driver.h): the header and ring the SH-4 shares, its work RAM (the
// same layout in both builds, from 0xB000 in 1.76 and 0xC000 in 1.78f), and the addresses in each build's program
// that the driver stores or reads tables from. Facts about the program, not its contents: the tables themselves are
// read from sound RAM, where the game has put the program.
#pragma once

#include "aica_driver.h"

#include <cstdint>

namespace naomicomp {

namespace aicadriver {
    // In sound RAM, for both builds
    enum : uint32_t {
        kHeader = 0x40,   // 0x40 the pass count, 0x44 the ring's read place, 0x48/0x4C the last command (both ways round),
                          // 0x58 the checksum, 0x5C "INIT", 0x60-0x7F the SH-4's bank table, 0x88/0x8C room left,
                          // 0xB0/0xB4 the bank-load handshake, 0xA8-0xF8 counts, 0x100-0x3FF the eight streams
        kRing = 0x400,    // the SH-4's commands, 64 words
        kMainLoop = 0x5EC,
    };
    // In work RAM, from its start
    enum : uint32_t {
        kWork = 0x200,             // (the ARM's r12: the driver's variables)
        kBanksRegistered = 0x240,  // the bank table as taken in
        kBanksWanted = 0x260,      // ... as the SH-4 has it now
        kMusicVoices = 0x304,      // three lists of voices (count, first, last)
        kEffectVoices = 0x308,
        kTakenVoices = 0x30C,      // (music voices let go: the first to be taken for a new note)
        kQueue = 0x400,            // the command queue, 256 words
        kChannels = 0x800,         // 64 channels of 0x40 bytes
        kVoices = 0x1800,          // 64 voices' state, 0x40 bytes each
        kSlotChannels = 0x2800,    // each slot's channels: 16 MIDI channels of four
        kOutQueue = 0x2A00,
        kSlots = 0x2B00,           // 8 slots (banks) of 0x20 bytes
        kMisc = 0x2D00,
        kFreeChannels = 0x2D80,    // a ring of 64
        kFreeVoices = 0x2DC0,      // a ring of 64
        kPorts = 0x2E00,           // 16 ports of 0x60 bytes
        kKeyOnList = 0x3400,       // the voices a note on started
        kEffectLevels = 0x3450,    // (1.78f) the effect outputs' levels as loaded, and as sent in mono
        kMonoEffectLevels = 0x3474,
    };
} // namespace aicadriver

enum class AicaDriver::TaskKind : uint8_t {
    Count, Commands, Ring, Banks, Housekeeping, Pause, VoiceEnds, MidiOut, Ticks, Statistics, Tracks
};

struct AicaDriver::Version {
    const char *name;
    uint64_t hash;      // (AicaDriver::Hash)
    bool late;          // 1.78f: a pan law in mono, streams stopped by key off, the out queue's tick in the interrupt
    uint32_t work;      // the work RAM's start
    uint32_t tracks;    // 16 sequencer tracks of 0x30 bytes (in work RAM)
    uint32_t clock;     // the sequencer's clock (and the fade asked for the next sound)
    unsigned taskCount;
    TaskKind tasks[kMaxTasks];
    uint32_t fiqReturn; // the FIQ handler's return
    uint32_t checksumEnd;
    uint32_t silentEffects; // the effect outputs' levels with no program
    uint32_t tables[3];     // copied into work RAM at the start
    uint32_t misc10;
    uint32_t layouts;       // where the delay ring goes, by sound RAM's size
    uint32_t pitchUp, pitchDown; // FNS by the pitch within an octave
    uint32_t panTable;      // pan (0-127) to the chip's places
    uint32_t levelTable;    // stream levels to TL
    uint32_t panCycles;     // the layers' pan cycles
    uint32_t builtInSamples;
    uint32_t fadeRates;
    uint32_t emptySequence;
    uint32_t monoPan;       // (1.78f) the attenuation in mono, by pan
    uint32_t slotLevels;    // (1.78f) A0 1C's level to a slot's level
    // The ARM's time (cycles on the model) over its start, the second half of its interrupt and each task with
    // nothing to do (by TaskKind), measured beside it (NAOMICOMP_SOUND_SHADOW_COSTS): the C++ one keeps the ARM's pace
    uint32_t resetCycles, fiqCycles;
    uint32_t commandLead; // (the time into the command task before a command's effect, found by ear: by the sound)
    uint16_t taskCycles[kMaxTasks];
    uint32_t handlers[static_cast<unsigned>(Handler::Count)];
    // 1.78h: the bank task takes in only the slots whose bank changed (1.78f: every slot from the first that did), and
    // sets the memory's layout again whenever it runs
    bool slotAlone = false;
};

namespace aicadriver {
    // Version 1.76 (Marvel vs. Capcom 2, 1999-09-20)
    inline constexpr AicaDriver::Version kV176 = {
        "1.76",
        0x45D6BAD94356B012ull,
        false,
        0xB000,
        0x3450,
        0x3750,
        11,
        {AicaDriver::TaskKind::Count, AicaDriver::TaskKind::Commands, AicaDriver::TaskKind::Ring, AicaDriver::TaskKind::Banks,
         AicaDriver::TaskKind::Housekeeping, AicaDriver::TaskKind::Pause, AicaDriver::TaskKind::VoiceEnds,
         AicaDriver::TaskKind::MidiOut, AicaDriver::TaskKind::Ticks, AicaDriver::TaskKind::Statistics,
         AicaDriver::TaskKind::Tracks},
        0xCA0,
        0xA898,
        0x5850,
        {0x1A3C, 0x1A5C, 0x1A7C},
        0x63C0,
        0x1820,
        0x7710, 0x7D10,
        0x300C,
        0x750C,
        0x768C,
        0x7D18,
        0x70CC,
        0x74E8,
        0,
        0,
        365201, 420, 1100,
        {20, 39, 33, 20, 20, 20, 439, 26, 300, 34, 214},
        {
            0x190C, 0x32D4, 0x3C50, 0x3B70, 0x4ADC, 0x4710, 0x4720, 0x4730, // voices
            0x3324, 0x34DC, 0x3AF0, 0x3B0C, 0x3B50, 0x4B78, 0x4BCC, 0x4BE8, 0x474C, 0x4788, // channels
            0x47B0, // slots
            0x4B94, 0x4BB0, 0x4C10, 0x4C2C, 0x4B18, 0x4B50, // controllers
            0, 0, 0, 0, 0, // (1.78f's)
            0x47C4, 0x47F0, 0x480C,
        },
    };

    // Version 1.78f (Capcom vs. SNK 2, 2000-07-19): ten tasks (no pass count)
    inline constexpr AicaDriver::Version kV178f = {
        "1.78f",
        0x890EF5767AFFB86Full,
        true,
        0xC000,
        0x3498,
        0x3798,
        10,
        {AicaDriver::TaskKind::Commands, AicaDriver::TaskKind::Ring, AicaDriver::TaskKind::Banks,
         AicaDriver::TaskKind::Housekeeping, AicaDriver::TaskKind::Pause, AicaDriver::TaskKind::VoiceEnds,
         AicaDriver::TaskKind::MidiOut, AicaDriver::TaskKind::Ticks, AicaDriver::TaskKind::Statistics,
         AicaDriver::TaskKind::Tracks},
        0xC80,
        0xB1E4,
        0x60B4,
        {0x1AA8, 0x1AC8, 0x1AE8},
        0x63C0,
        0x188C,
        0x805C, 0x865C,
        0x3344,
        0x7E58,
        0x7FD8,
        0x8664,
        0x7A0C,
        0x7E34,
        0x35D8,
        0x4AC8,
        362939, 430, 1100,
        {0, 39, 31, 20, 20, 20, 326, 26, 180, 34, 207},
        {
            0x1978, 0x3684, 0x400C, 0x3F2C, 0x5084, 0x4BFC, 0x4C0C, 0x4C1C, // voices
            0x36D4, 0x3890, 0x3EAC, 0x3EC8, 0x3F0C, 0x5188, 0x51DC, 0x51F8, 0x4C44, 0x4C98, // channels
            0x4CC0, // slots
            0x51A4, 0x51C0, 0x5288, 0x52E8, 0x5128, 0x5160, // controllers
            0x5220, 0x50C0, 0x5254, 0x50F4, 0x52A4,
            0x4CD4, 0x4D00, 0x4D1C,
        },
    };

    // Version 1.78h (Guilty Gear XX, 2000-09-27): 1.78f with a few routines changed (0x1224, 0x363C, 0x45B0, 0x4D40,
    // 0x5588, 0x6568, 0x74E4, 0x7654, 0x76D0, 0x775C in 1.78f's addresses) and everything from 0x125C on 12 bytes
    // lower; the two programs laid side by side instruction by instruction gave each address here from 1.78f's
    inline constexpr AicaDriver::Version kV178h = {
        "1.78h",
        0x0CCC77ABBAA65E84ull,
        true,
        0xC000,
        0x3498,
        0x3798,
        10,
        {AicaDriver::TaskKind::Commands, AicaDriver::TaskKind::Ring, AicaDriver::TaskKind::Banks,
         AicaDriver::TaskKind::Housekeeping, AicaDriver::TaskKind::Pause, AicaDriver::TaskKind::VoiceEnds,
         AicaDriver::TaskKind::MidiOut, AicaDriver::TaskKind::Ticks, AicaDriver::TaskKind::Statistics,
         AicaDriver::TaskKind::Tracks},
        0xC80,
        0xB1D8,
        0x60A8,
        {0x1A9C, 0x1ABC, 0x1ADC},
        0x63C0,
        0x1880,
        0x8050, 0x8650,
        0x3338,
        0x7E4C,
        0x7FCC,
        0x8658,
        0x7A00,
        0x7E28,
        0x35CC,
        0x4ABC,
        362939, 430, 1100,
        {0, 39, 31, 20, 20, 20, 326, 26, 180, 34, 207},
        {
            0x196C, 0x3678, 0x4000, 0x3F20, 0x5078, 0x4BF0, 0x4C00, 0x4C10, // voices
            0x36C8, 0x3884, 0x3EA0, 0x3EBC, 0x3F00, 0x517C, 0x51D0, 0x51EC, 0x4C38, 0x4C8C, // channels
            0x4CB4, // slots
            0x5198, 0x51B4, 0x527C, 0x52DC, 0x511C, 0x5154, // controllers
            0x5214, 0x50B4, 0x5248, 0x50E8, 0x5298,
            0x4CC8, 0x4CF4, 0x4D10,
        },
        true,
    };
} // namespace aicadriver

} // namespace naomicomp
