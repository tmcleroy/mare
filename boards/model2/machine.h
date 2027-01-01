// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Sega's Model 2A-CRX board: an i960 at 25 MHz, the TGP (an MB86234 at 50 / 3 MHz) that it sends sums to and takes answers from,
// a display list for the geometry processor (video.h), and a sound board of a 68000 and the Saturn's sound chip, spoken to by a
// serial line. docs/MODEL2.md has the memory map and where each fact is from: chiefly MAME's model2.cpp (BSD-3-Clause, copyright
// R. Belmont, Olivier Galibert, ElSemi and Angelo Salese: THIRD_PARTY_NOTICES.md).
#pragma once

#include "../../chips/eeprom93c46.h"
#include "../../cpus/i960/i960.h"
#include "../../cpus/m68k/m68k.h"
#include "../../cpus/mb86233/mb86233.h"
#include "../stv/sound_chip.h"
#include "romset.h"
#include "sound_driver.h"
#include "video.h"

#include <array>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace mare::model2 {

class Machine final : private I960Bus, private Mb86233Bus, private M68KBus {
public:
    explicit Machine(std::shared_ptr<const Roms> roms);

    // Time is counted in the i960's cycles
    static constexpr uint64_t kClock = 25000000;
    static constexpr uint64_t kFrame = 656 * 424 * 25 / 16; // (a line of 656 pixels at 16 MHz, 424 of them: 57.52 Hz)
    static constexpr int kWidth = Video::kWidth, kHeight = Video::kHeight;

    void Reset();
    // From one vertical blank to the next. The game reads `inputs` in its interrupt at the start, and what it had drawn when the
    // frame ends is in `picture`
    void RunFrame();
    void Serialize(Archive &ar);
    // The two lists that wait to be shown: a part of a state, after the rest of it
    void SerializeHeld(Archive &ar) { video.SerializeHeld(ar); }

    struct Inputs { // a 0 is pressed
        uint8_t system = 0xFF; // coin 1, coin 2, test, service, start 1, start 2
        uint8_t player[2] = {0xFF, 0xFF}; // buttons 1-4, down, up, right, left
    } inputs;
    std::function<void()> onInputs; // called when the game reads the players' controls, before it is given them
    std::vector<uint32_t> picture = std::vector<uint32_t>(kWidth * kHeight); // 00BBGGRR
    bool draw = true;
    // The board shows a list's polygons two frames after the frame that ended with it, over the maps as they are when that picture begins
    // (docs/MODEL2.md, From the finished list to the screen). True: at once, over the maps as they are now
    bool atOnce = false;
    // The last frame's picture made from the board as it is: for a frame run without `draw`, and for a moment put back
    void DrawPicture();
    std::vector<int16_t> soundOut; // left and right, 44100 a second (the port empties it)

    std::vector<uint8_t> soundRam = std::vector<uint8_t>(0x80000);
    I960 cpu;
    Mb86233 tgp;
    M68K soundCpu;
    stv::sound::Chip soundChip;
    Video video;
    Eeprom93c46 eeprom;
    std::vector<uint8_t> workRam = std::vector<uint8_t>(0x100000), ram = std::vector<uint8_t>(0x40000);
    // What the board keeps with the power off, as one block: 64 KiB for the 16 of battery RAM (the i960's pages are that large), then the
    // EEPROM's 128 bytes
    static constexpr size_t kBackupSize = 0x10000, kBackupUsed = 0x4000;
    std::vector<uint8_t> kept = std::vector<uint8_t>(kBackupSize + Eeprom93c46::kSize, 0xFF);
    std::vector<uint32_t> bufferRam = std::vector<uint32_t>(0x8000);
    uint64_t frame = 0;

    // A custom soundtrack: the piece of music the game last asked its sound board for (kept with the state: only what the game
    // did) and which of the chip's voices play music now (sound_driver.h). Leaves those out of what is heard while a file plays
    // (they play on, unheard); the effects, and the DSP's echo of them (a second DSP fed only what is heard: stv/sound_chip.h
    // Heard), stay the board's
    naomicomp::MusicAsk music;
    uint32_t musicVoices = 0;
    sound_driver::Midi midiIn;
    uint64_t musicFrame = 0; // (the cabinet's frame running, for the ask's start; set by the cabinet each frame)
    void SerializeMusic(Archive &ar);
    void SilenceMusic(bool on) {
        if (on != soundChip.HeardOn()) {
            soundChip.HeardStart(on); // (the file starting: the heard DSP from the board's as it is)
            m_heardKept = {};
        }
        m_silenceMusic = on;
        soundChip.silenced = on ? musicVoices : 0;
    }
    // The heard DSP a frame at a time (not the state): kept after each frame, put back with the board's state when it is put
    // back to a frame kept (run-ahead, rollback), started again from the board's at any other jump
    void HeardAfterFrame(uint64_t at) {
        if (soundChip.HeardOn()) {
            HeardFrame &kept = m_heardKept[at % m_heardKept.size()];
            kept.frame = at;
            soundChip.HeardSave(kept.heard);
        }
    }
    void HeardAfterLoad(uint64_t at) {
        soundChip.silenced = m_silenceMusic ? musicVoices : 0; // (the music's voices as they were then)
        if (!soundChip.HeardOn()) {
            return;
        }
        const HeardFrame &kept = m_heardKept[at % m_heardKept.size()];
        if (kept.frame == at) {
            soundChip.HeardLoad(kept.heard);
        } else {
            soundChip.HeardStart(true);
        }
    }
    uint32_t lists = 0; // the times the game said where a finished display list is: a new picture (not a part of the state)
    bool logUnknown = false;

private:
    uint32_t ReadIo(uint32_t address, uint32_t lanes) override;
    void WriteIo(uint32_t address, uint32_t value, uint32_t lanes) override;
    uint32_t Read(uint32_t address, uint32_t lanes);
    void Unmapped(const char *what, uint32_t address, uint32_t value);

    // --- the TGP ---
    bool Take(uint32_t &value) override;
    void Give(uint32_t value) override;
    void TgpTo(uint64_t cycle);
    void ToTgp(uint32_t value);
    uint32_t FromTgp();
    struct Fifo {
        uint32_t words[16] = {};
        uint32_t first = 0, count = 0;
        void Push(uint32_t v) { words[(first + count++) & 15] = v; }
        uint32_t Pop() {
            const uint32_t v = words[first];
            first = (first + 1) & 15;
            count--;
            return v;
        }
    };
    static constexpr uint32_t kDepth = 8;
    Fifo m_in, m_out;
    enum class Until : uint8_t { Time, Room, Word } m_tgpUntil = Until::Time;
    uint32_t m_tgpControl = 0, m_tgpLoaded = 0;

    // --- interrupts and timers ---
    void Lines();
    void Raise(uint32_t bit);
    uint32_t m_request = 0, m_enable = 0, m_enableNext = 0;
    uint64_t m_enableAt = kNever;
    static constexpr uint64_t kNever = ~0ull;
    struct Timer {
        uint32_t value = 0xFFFFF, from = 0xFFFFF;
        uint64_t start = 0;
        bool running = false;
    } m_timers[4];

    struct HeardFrame {
        uint64_t frame = UINT64_MAX;
        stv::sound::Chip::Heard heard;
    };
    std::array<HeardFrame, 32> m_heardKept;
    bool m_silenceMusic = false;
    void KeyedOn(unsigned voice) {
        sound_driver::KeyedOn(soundRam.data(), voice, musicVoices);
        if (m_silenceMusic) {
            soundChip.silenced = musicVoices;
        }
    }

    // --- the serial line to the sound board: a uPD71051 at 31250 baud ---
    static constexpr uint64_t kByte = kClock * 10 / 31250;
    void SerialControl(uint8_t value);
    void SerialReady();
    struct {
        bool mode = true, transmits = false, receives = false; // (mode: the next control byte says how it runs)
        bool full = false, sending = false, received = false;
        uint8_t next = 0, shift = 0, in = 0;
        uint64_t sentAt = kNever, inAt = kNever;
        uint8_t incoming = 0;
        bool wasReady = false;
    } m_serial;

    // --- the sound board ---
    uint8_t Read8(uint32_t address) override;
    uint16_t Read16(uint32_t address) override;
    void Write8(uint32_t address, uint8_t value) override;
    void Write16(uint32_t address, uint16_t value) override;
    uint16_t Fetch16(uint32_t address) override;
    const uint8_t *SoundMemory(uint32_t address) const;
    void SoundTo(uint64_t cycle);
    uint64_t m_samples = 0;

    // --- the rest ---
    uint32_t ReadPort(uint32_t n);
    void WritePort(uint32_t n, uint8_t value);
    void WriteList(uint32_t address, uint32_t value);
    void PushList(uint32_t value);
    void SetWaits();
    void RunTo(uint64_t end);
    void Events();
    // The blank that comes next, as far as the first line of its picture: run, `see`n, and all of it taken back
    static constexpr uint64_t kBlank = 656 * 40 * 25 / 16; // (40 of the 424 lines)
    void LookAhead(const std::function<void()> &see);
    bool WriteAhead(uint32_t address, uint32_t value, uint32_t lanes);
    bool m_ahead = false;
    uint8_t **m_pagesNow = nullptr; // (what the i960 can write to directly, but for the look)
    struct PageBefore {
        uint8_t *at;
        std::vector<uint8_t> bytes;
    };
    std::vector<PageBefore> m_pagesBefore; // (the pages written ahead, as they were)
    size_t m_pagesUsed = 0;
    std::vector<std::pair<uint32_t *, uint32_t>> m_texturesBefore;
    std::vector<uint8_t> m_before; // (the rest)
    void SerializeAhead(Archive &ar);
    uint64_t NextEvent() const;
    uint8_t m_ports[16] = {};
    bool m_settings = false; // (port B gives the EEPROM's answer)
    uint32_t m_listControl = 0, m_listWrite = 0, m_listRead = 0, m_videoControl = 0, m_renderMode = 0;
    uint32_t m_waits[14] = {};
    uint64_t m_frameEnd = 0;
    std::shared_ptr<const Roms> m_roms;
};

} // namespace mare::model2
