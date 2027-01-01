// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A ZN board as the front end, the features and a game's own sources use one (runtime/board.h's Board): the player's
// controls in the form every board is given them, the picture at one size, and moments of the board kept and put back.
#pragma once

#include "../../runtime/free_play.h"
#include "../../runtime/inputs.h"
#include "../../runtime/romset.h"
#include "../../runtime/state.h"
#include "sharp.h"
#include "zn.h"

#include "../../naomi/runtime/soundtrack.h"

#include <memory>
#include <string>
#include <vector>

#ifndef MARE_SCREEN_WIDTH
#define MARE_SCREEN_WIDTH 320
#endif
#ifndef MARE_SCREEN_HEIGHT
#define MARE_SCREEN_HEIGHT 240
#endif

namespace mare::zn {

class Cabinet {
public:
    // Whether the game's code was translated into this program (CMake: work/<id> had translations); false: an interpreter, never to be timed
    static bool Translated();
    // The game's own picture (game.cfg's screen_width, screen_height). The board can change its mode at any time, as the start-up
    // test does: another size is stretched to this one
    static constexpr int kWidth = MARE_SCREEN_WIDTH, kHeight = MARE_SCREEN_HEIGHT;
    static constexpr uint32_t kSoundHz = 44100;
    static constexpr double kFrameRate = zn::Board::kFrameRate; // (263 lines of 3413 clocks at 53.693175 MHz, the crystal's figure)
    // What a kept state begins with, and what else both sides of an online match must have the same of
    static constexpr const char *kStateHeader = "mare zn state 2 ";
    static constexpr bool kCountsCredits = false; // (each game does, at its own place: game.cfg's `credits`)
    static constexpr int kTiming = kBoardTiming;
    // The finished picture can be shown without waiting for the blank it is put on show in (PictureAhead)
    static constexpr bool kHasOneFrameLess = true;
    static constexpr int kSoundChannels = 2;

    // Made with the ROMs; false with `error` when the set is not whole
    bool Load(const std::string &where, const GameConfig &config, std::string &error);

    // A board with a clock (System 12) is started at the player's own date and time, not at the one every test run has. Online
    // it is the host's: a board's state has it
    static inline bool playersClock = false;
    // A G-Net's: where what its flash chips hold is kept, and what is told of the first copying (FillFlashes)
    static inline std::string flashFile;
    static inline std::function<bool(zn::Board &)> filling;

    // What is held (runtime/inputs.h): each player's stick and buttons, and the cabinet's switches
    uint32_t inputs[2] = {0, 0};
    uint32_t system = 0;
    // Free play: Start with no credit puts the coins in too, and is pressed again until the game takes it. The coins go through
    // the cabinet's own coin switch, so the game runs as it does on the board, its attract show too
    bool freePlay = false;
    // Slowdown: Off (the feature slowdown_off, docs/SLOWDOWN.md), set before each frame. A board that does something with it says
    // so with the first, and the row is offered; a game it doesn't suit has slowdown_off = no in its game.cfg
    static constexpr bool kHasSlowdownOff = true;
    bool slowdownOff = false;
    // Called when the game reads the controls: the front end reads the keys and pads then
    void (*onInputRead)(void *context) = nullptr;
    void *onInputReadContext = nullptr;

    void RunFrame();
    uint64_t frame = 0;
    // An interlaced picture's fields are half a line shorter: 59.94 Hz
    double FrameRate() const {
        return z->gpu.Interlaced() ? kFrameRate * 526 / 525 : kFrameRate;
    }
    bool noPicture = false; // (this frame is not going to be shown)
    // The times the game put another picture on show: none in a frame is a late one (Gpu::shown)
    // A custom soundtrack (naomi/port/soundtrack.h): what the game last asked its sound driver for, and the music left
    // out of what is heard while a file plays for it (the maker's sound half's: boards/zn/sound_board.h)
    naomicomp::MusicAsk Music() const {
        return z->Music();
    }
    void SilenceMusic(bool on) {
        z->SilenceMusic(on);
    }
    uint32_t Pictures() const {
        return z->gpu.shown;
    }
    // Each write of the place shown a picture, changed or not (game.cfg's picture_writes)
    void CountWrites(bool on) {
        z->gpu.countWrites = on;
    }
    // Newest controls (Game::controlsWait): the game works each frame on a reading of the controls so many frames old, and is given the
    // newest in its place (Board::controlsLate). 0: off
    int controlsWait = 0;
    // 32 bits a pixel, red in the low byte
    void Picture(uint32_t *out);
    // The picture the board shows a frame from now, when it is drawn already: a frame ends as the vertical blank begins, and
    // the program puts a finished picture on show just after that, in the blank. The board is run on up to there and put back
    // as it was: the game never knows. One still being drawn is not waited for: then it is the picture on the screen, as
    // it is on the board a frame from now too
    // `draw` (Draw at once, Game::drawsNext): run on past that too, with drawing taking no time, while the program sends the
    // picture after it, and that one taken. How many frames sooner than the board's it is: 0, 1 or 2
    int PictureAhead(uint32_t *out, bool draw);
    int drawLines = 90; // (Game::drawLines)
    bool onePicture = false; // (Game::onePicture)
    // The picture with `scale` times the pixels across and down (sharp.h; 1: none made), beside the board's own: that of the last
    // Picture or PictureAhead taken. False: there is none
    void SetSharp(int scale, bool onCard = false);
    std::unique_ptr<SharpList> sharpList;
    // Around frames run only to be compared, the board put back after them: no larger picture is drawn of them
    void Look(bool on);
    bool sharpWanted = false; // (this picture is to be shown: made with the next one taken)
    std::vector<uint32_t> sharpPicture;
    int sharpWidth = 0, sharpHeight = 0;
    uint64_t sharpNs = 0; // (the time all of them took)
    std::vector<int16_t> soundOut; // stereo, since it was last cleared

    std::vector<uint8_t> &Ram() {
        return z->ram;
    }
    const std::vector<uint8_t> &Ram() const {
        return z->ram;
    }
    // All of it, for looking at (--ram)
    std::vector<std::pair<const uint8_t *, size_t>> RamParts() const {
        return {{z->ram.data(), z->ram.size()}};
    }
    // A value of 1 to 4 bytes there, low byte first
    uint32_t Read(uint32_t at, int bytes) const {
        uint32_t v = 0;
        for (int i = 0; i < bytes && at + static_cast<uint32_t>(bytes) <= z->ram.size(); i++) {
            v |= static_cast<uint32_t>(z->ram[at + static_cast<uint32_t>(i)]) << (8 * i);
        }
        return v;
    }
    void Write(uint32_t at, uint32_t v, int bytes) {
        for (int i = 0; i < bytes && at + static_cast<uint32_t>(bytes) <= z->ram.size(); i++) {
            z->ram[at + static_cast<uint32_t>(i)] = static_cast<uint8_t>(v >> (8 * i));
        }
    }
    // The CPU's own 1 KB (at 0x1F800000)
    uint8_t *Scratch() {
        return z->cpu.scratch;
    }
    const uint8_t *Scratch() const {
        return z->cpu.scratch;
    }
    std::vector<uint8_t> &Eeprom() {
        return z->eeprom;
    }
    // What a G-Net's game has written to its card (GNet::Written; another board: nothing)
    std::vector<uint8_t> Card() const {
        return z->Card();
    }
    bool PutCard(const std::vector<uint8_t> &kept) {
        return z->PutCard(kept);
    }
    bool &EepromChanged() {
        return z->eepromChanged;
    }

    void Serialize(Archive &ar);
    uint64_t StateHash() const {
        return z->StateHash();
    }
    // A part of the RAM's hash (part 0: the CPU's registers too): the parts of one moment hashed a frame each
    uint64_t StateHashPart(uint32_t part, uint32_t parts) const;

    static constexpr int kKept = 4;
    void KeepNow(int which) {
        Save(m_kept[which]);
    }
    const std::vector<uint8_t> &Kept(int which) const {
        return m_kept[which];
    }
    void PutBack(int which) {
        if (!m_kept[which].empty()) {
            Load(m_kept[which]);
        }
    }
    // (such a moment as Save writes it: empty, none)
    const std::vector<uint8_t> &KeptMoment(int which) const {
        return m_kept[which];
    }
    void Save(std::vector<uint8_t> &into);
    void Load(std::vector<uint8_t> &from);

    std::unique_ptr<zn::Board> z;

private:
    void SetControls();
    void FreePlay();
    FreeStart m_free;
    void TakeSharp();
    std::unique_ptr<SharpPicture> m_sharp;
    bool m_looking = false;
    SharpPicture *Sharp() const {
        return m_looking ? nullptr : m_sharp.get();
    }
    std::vector<uint8_t> m_kept[kKept], m_before;
    Archive::Aside m_beforeMemory; // (PictureAhead's: its large memories, traded back)
    mutable std::vector<uint32_t> m_shown;
};

} // namespace mare::zn

namespace mare {
inline bool LoadSet(const std::string &where, const GameConfig &config, zn::Cabinet &board, std::string &error) {
    return board.Load(where, config, error);
}
} // namespace mare
