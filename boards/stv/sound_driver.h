// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Sega's standard sound driver for the SCSP (the 68000's program in sound RAM), watched for a custom soundtrack: which
// song the game asks for, and which of the chip's 32 voices play it. Only read, never changed: the board runs the same
// with a soundtrack on or off, and what it keeps (MusicAsk, the music's voices) is kept with its state.
//
// The driver, as Radiant Silvergun, Shienryu, Cotton 2 and Final Fight Revenge have it (driver 2.x, its strings at
// 0x400; Groove on Fight's 1.33 is older and not checked):
//   - Eight host commands of 16 bytes at 0x700: the command at +0, its parameters after it. 01 starts a sequence:
//     +2 the sound control (0-7) it plays on, +3 its bank, +4 the song in the bank. 02 stops the control at +2.
//     The driver clears the command when it takes it. Only then is all of it sure to be there: Soukyugurentai writes some
//     command first and some parameters first.
//   - The sound area map in use at 0x500 (the driver's own copy; command 08 picks it from those at 0xA000), 8 bytes an area until
//     a first byte of FF: the area's type (1: a sequence bank) and number in the first byte, its address in the next three, its size
//     in the last three.
//   - A bank begins with its number of songs (a word), then each song's offset in it (a long word each).
//   - Each voice's work at 0x8000, 0x40 bytes a voice; byte 6 is twice the control playing it, set before the voice is
//     keyed on.
// The games put their music on control 0 and their effects on 1-7 (measured: control 0 plays all through attract and
// play, 1-7 only with what happens on the screen). Soukyugurentai has it the other way: the music on 7, the effects on 0-6;
// a game like it says so in its game.cfg (music_control). Final Fight Revenge has every key-on on control 0, effects too:
// muting it would take the effects as well, so it gets no soundtrack this way.
//
// A song is named by its data (a hash of its first bytes in its bank), not only by its number: Radiant Silvergun
// copies each tune into bank 0 before playing it, always as song 0 of bank 0.
#pragma once

#include "../../naomi/runtime/soundtrack.h"

#include <algorithm>
#include <cstdint>

namespace mare::stv::sound_driver {

constexpr uint32_t kCommands = 0x700, kMap = 0x500, kMapSize = 0x100, kVoiceWork = 0x8000;

// A hash of a song's first bytes in its bank (FNV-1a): the same tune, the same hash, wherever it was loaded from
inline uint32_t SongHash(const uint8_t *ram, uint32_t ramSize, uint8_t bankNumber, uint8_t song) {
    for (uint32_t at = kMap; at + 8 <= kMap + kMapSize && ram[at] != 0xFF; at += 8) {
        if (ram[at] >> 4 != 1 || (ram[at] & 15) != bankNumber) {
            continue;
        }
        const uint32_t bank = (ram[at + 1] << 16 | ram[at + 2] << 8 | ram[at + 3]) & (ramSize - 1);
        const uint32_t size = ram[at + 5] << 16 | ram[at + 6] << 8 | ram[at + 7];
        const uint32_t songs = ram[bank] << 8 | ram[bank + 1];
        if (song >= songs || bank + 2 + 4 * (song + 1u) > ramSize) {
            return 0;
        }
        const uint8_t *entry = &ram[bank + 2 + 4 * song];
        const uint32_t start = static_cast<uint32_t>(entry[0] << 24 | entry[1] << 16 | entry[2] << 8 | entry[3]);
        if (start >= size) {
            return 0;
        }
        const uint32_t length = std::min<uint32_t>({0x200, size - start, ramSize - (bank + start)});
        uint32_t hash = 2166136261u;
        for (uint32_t i = 0; i < length; i++) {
            hash = (hash ^ ram[bank + start + i]) * 16777619u;
        }
        return hash;
    }
    return 0;
}

// Before the 68000 writes `first` to sound RAM at `address`: if that clears a host command, the driver has taken it, and one that starts
// or stops the music (on sound control `control`) is what was asked
inline void Taken(const uint8_t *ram, uint32_t ramSize, uint32_t control, uint32_t address, uint8_t first, uint64_t frame, naomicomp::MusicAsk &ask) {
    if (address < kCommands || address >= kCommands + 0x80 || (address & 15) || first) {
        return;
    }
    const uint8_t *command = &ram[address];
    if (command[0] == 0x01 && command[2] == control) {
        ask.song = command[3] << 8 | command[4];
        ask.data = SongHash(ram, ramSize, command[3], command[4]);
        ask.serial++;
        ask.startFrame = frame;
    } else if (command[0] == 0x02 && command[2] == control) {
        ask.song = -1;
        ask.data = 0;
        ask.serial++;
        ask.startFrame = frame;
    }
}

// When the 68000 keys voice `voice` on (KYONB in its first register): whether the music's control plays it
inline void KeyedOn(const uint8_t *ram, uint32_t control, unsigned voice, uint32_t &musicVoices) {
    const uint32_t bit = 1u << (voice & 31);
    if (ram[kVoiceWork + (voice & 31) * 0x40 + 6] == 2 * control) {
        musicVoices |= bit;
    } else {
        musicVoices &= ~bit;
    }
}

} // namespace mare::stv::sound_driver
