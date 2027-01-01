// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The Model 2A sound board's program (a 68000 beside the Saturn's sound chip), watched for a custom soundtrack: which piece of
// music the game asks for, and which of the chip's 32 voices play it. Only read, never changed: the board runs the same with a
// soundtrack on or off, and what is kept here (MusicAsk, the music's voices, where the MIDI message stands) goes with its state.
//
// As Virtua Fighter 2 has it (measured over its attract show and a fight):
//   - The game speaks MIDI to it down the serial line (machine.h, 31250 baud): note-ons on channel 14 (9E) for its effects,
//     controllers on channel 13 (AD): AD 10 nn starts piece of music nn, AD 22 nn the announcer's calls; program changes and
//     all notes off (B? 7B 00) between scenes, and the MIDI clock (F8) between all of it.
//   - The program's voice table at 0x2800, 16 bytes a voice: byte 6 is 0 for a note its own sequencer plays (the music) and
//     1 or 2 for a note the game sent (effects, voices), set before the voice is keyed on.
// No stop was seen: a piece ends by itself (06, the match's end) or another starts.
#pragma once

#include "../../naomi/runtime/soundtrack.h"

#include <cstdint>

namespace mare::model2::sound_driver {

constexpr uint32_t kVoiceTable = 0x2800;
constexpr uint8_t kMusicController = 0x10;

// Where a MIDI message from the game stands (running status: a message's status byte may be left out after the first)
struct Midi {
    uint8_t status = 0, first = 0;
    bool haveFirst = false;
};

// A byte the game sent the sound board
inline void HostByte(uint8_t byte, uint64_t frame, Midi &midi, naomicomp::MusicAsk &ask) {
    if (byte >= 0xF8) {
        return; // (real time: the clock, between the bytes of a message too)
    }
    if (byte & 0x80) {
        midi.status = byte;
        midi.haveFirst = false;
        return;
    }
    const uint8_t kind = midi.status & 0xF0;
    if (kind == 0xC0 || kind == 0xD0 || kind == 0 || kind == 0xF0) {
        return; // (one data byte, or none to look at)
    }
    if (!midi.haveFirst) {
        midi.first = byte;
        midi.haveFirst = true;
        return;
    }
    midi.haveFirst = false;
    if (midi.status == 0xAD && midi.first == kMusicController) {
        ask.song = byte;
        ask.data = 0;
        ask.serial++;
        ask.startFrame = frame;
    }
}

// When the 68000 keys voice `voice` on (KYONB in its first register): whether its own sequencer plays it
inline void KeyedOn(const uint8_t *ram, unsigned voice, uint32_t &musicVoices) {
    const uint32_t bit = 1u << (voice & 31);
    if (ram[kVoiceTable + (voice & 31) * 16 + 6] == 0) {
        musicVoices |= bit;
    } else {
        musicVoices &= ~bit;
    }
}

} // namespace mare::model2::sound_driver
