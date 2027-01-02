// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// An ST-V board as the front end, the features and a game's own sources use one (runtime/board.h's Board): the player's
// controls in the form every board is given them, the picture at one size, and moments of the board kept and put back.
#pragma once

#include "../../runtime/free_play.h"
#include "../../runtime/inputs.h"
#include "../../runtime/romset.h"
#include "../../runtime/state.h"
#include "machine.h"

#include "../../naomi/runtime/soundtrack.h"

#include <memory>
#include <string>
#include <vector>

#ifndef MARE_SCREEN_WIDTH
#define MARE_SCREEN_WIDTH 320
#endif
#ifndef MARE_SCREEN_HEIGHT
#define MARE_SCREEN_HEIGHT 224
#endif

namespace mare::stv {

class Cabinet {
public:
    // Whether the game's code was translated into this program (CMake: work/<id> had translations); false: an interpreter, never to be timed
    static bool Translated();
    // The game's own picture (game.cfg's screen_width, screen_height). The board can change its mode at any time, as the start-up
    // test does: another size is stretched to this one
    static constexpr int kWidth = MARE_SCREEN_WIDTH, kHeight = MARE_SCREEN_HEIGHT;
    static constexpr uint32_t kSoundHz = 44100;
    static constexpr int kSoundChannels = 2;
    static constexpr double kFrameRate = 26846591.0 / (1708 * 263); // (320 dots a line)
    static constexpr const char *kStateHeader = "mare stv state 1 ";
    static constexpr bool kCountsCredits = true; // (the BIOS does)
    static constexpr int kTiming = 1;
    static constexpr bool kHasOneFrameLess = false;

    // Made with the ROMs; false with `error` when the set is not whole
    bool Load(const std::string &where, const GameConfig &config, std::string &error);

    // The board's clock begins at the player's own date and time, not at the one every test run has. Online it is the host's
    static inline bool playersClock = false;

    // What is held (runtime/inputs.h): each player's stick and buttons, and the cabinet's switches
    uint32_t inputs[2] = {0, 0};
    uint32_t system = 0;
    bool freePlay = false; // (runtime/free_play.h)
    // Slowdown: Off (the feature slowdown_off, docs/SLOWDOWN.md), set before each frame. A board that does something with it says
    // so with the first, and the row is offered; a game it doesn't suit has slowdown_off = no in its game.cfg
    static constexpr bool kHasSlowdownOff = true;
    bool slowdownOff = false;
    // Called when the game reads the controls: the front end reads the keys and pads then
    void (*onInputRead)(void *context) = nullptr;
    void *onInputReadContext = nullptr;

    // Newest controls (Game::controlsWait), set before each frame: not 0, and the game works it on what is held now. Only for a game whose
    // game.cfg says where its readings wait (controls_kept: FreshControls)
    int controlsWait = 0;

    // (Internal resolution, boards/zn/cabinet.h: not made for this board; its picture is always the board's own)
    void SetSharp(int) {}
    bool sharpWanted = false;
    std::vector<uint32_t> sharpPicture;
    int sharpWidth = 0, sharpHeight = 0;
    uint64_t sharpNs = 0; // (the time all of them took)

    void RunFrame();
    uint64_t frame = 0;
    bool noPicture = false; // (this frame is not going to be shown)
    // Where the time went since it was last looked at, in nanoseconds (frontend/main.cpp, MARE_FRAME_LOG)
    struct Parts {
        uint64_t run = 0, save = 0, load = 0, runs = 0;
    } parts;
    double FrameRate() const {
        return m->LineRate() / m->FrameLines();
    }
    // The times the game put another picture on show: none in a frame is a late one
    // A custom soundtrack (naomi/port/soundtrack.h): what the game last asked its sound driver for (the machine's, kept with
    // its state), and the music's voices left out of what is heard while a file plays for it (they play on unheard)
    naomicomp::MusicAsk Music() const {
        return m->music;
    }
    void SilenceMusic(bool on) {
        m->SilenceMusic(on);
    }
    uint32_t Pictures() const {
        return m->swaps;
    }
    // 32 bits a pixel, red in the low byte
    void Picture(uint32_t *out) const;
    int PictureAhead(uint32_t *out, bool) {
        Picture(out);
        return 0;
    }
    std::vector<int16_t> soundOut; // stereo, since it was last cleared

    // Work RAM as the SH-2s see it: a value of 1 to 4 bytes, high byte first, in the 1 MiB at 0x06000000 or the 1 MiB at
    // 0x00200000 (0, or nothing written, anywhere else).
    uint32_t Read(uint32_t at, int bytes) const {
        const uint8_t *p = At(at, bytes);
        uint32_t v = 0;
        for (int i = 0; p && i < bytes; i++) {
            v = v << 8 | p[i];
        }
        return v;
    }
    void Write(uint32_t at, uint32_t v, int bytes) {
        uint8_t *p = At(at, bytes);
        for (int i = 0; p && i < bytes; i++) {
            p[i] = static_cast<uint8_t>(v >> (8 * (bytes - 1 - i)));
        }
    }
    // All of it, the high first, for looking at (--ram)
    std::vector<std::pair<const uint8_t *, size_t>> RamParts() const {
        return {{m->ramHigh, machine::Machine::kRamSize}, {m->ramLow, machine::Machine::kRamSize}};
    }
    // What the board keeps without power (machine::Machine::Kept)
    // (no card that can be written to, as a G-Net has)
    std::vector<uint8_t> Card() const {
        return {};
    }
    bool PutCard(const std::vector<uint8_t> &) {
        return false;
    }
    std::vector<uint8_t> &Eeprom() {
        return m->Kept();
    }
    bool &EepromChanged() {
        return m->backupChanged;
    }

    void Serialize(Archive &ar);
    uint64_t StateHash() const {
        return StateHashPart(0, 1);
    }
    // A part of the RAM's hash (part 0: the CPUs' registers too): the parts of one moment hashed a frame each
    uint64_t StateHashPart(uint32_t part, uint32_t parts) const;

    static constexpr int kKept = 4;
    void KeepNow(int which) {
        Save(m_keptMoments[which]);
    }
    const std::vector<uint8_t> &Kept(int which) const {
        return m_keptMoments[which];
    }
    void PutBack(int which) {
        if (!m_keptMoments[which].empty()) {
            Load(m_keptMoments[which]);
        }
    }
    // (such a moment as Save writes it: empty, none)
    const std::vector<uint8_t> &KeptMoment(int which) const {
        return m_keptMoments[which];
    }
    void Save(std::vector<uint8_t> &into);
    void Load(std::vector<uint8_t> &from);

    std::unique_ptr<machine::Machine> m;

private:
    uint8_t *At(uint32_t at, int bytes) const {
        at &= 0x07FFFFFF;
        const uint32_t in = at & 0xFFFFF;
        uint8_t *ram = at >> 20 == 0x60 ? m->ramHigh : at >> 20 == 0x02 ? m->ramLow : nullptr;
        return ram && in + static_cast<uint32_t>(bytes) <= machine::Machine::kRamSize ? ram + in : nullptr;
    }
    void FreshControls();
    uint32_t m_controlsRead = 0, m_controlsNext = 0; // (controls_kept: player 1's in each; 0: none)
    void SetControls();
    FreeStart m_free;
    // Where the credits are counted: by the BIOS, for every game that leaves its coins to it; game.cfg's `credits` says another
    // place, and what a start costs
    uint32_t m_credits = 0x06000740;
    int m_startCosts = 1;
    bool m_sixButtons = false;
    int64_t m_clockStart = 0;
    std::vector<uint8_t> m_keptMoments[kKept];
    std::vector<uint32_t> m_picture;
    uint32_t m_pictureWidth = 0, m_pictureHeight = 0;
};

} // namespace mare::stv

namespace mare {
inline bool LoadSet(const std::string &where, const GameConfig &config, stv::Cabinet &board, std::string &error) {
    return board.Load(where, config, error);
}
} // namespace mare
