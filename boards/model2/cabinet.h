// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A Model 2 board as the front end, the features and a game's own sources use one (runtime/board.h's Board): the player's controls
// in the form every board is given them, the picture, and moments of the board kept and put back.
#pragma once

#include "../../runtime/free_play.h"
#include "../../runtime/inputs.h"
#include "../../runtime/romset.h"
#include "../../runtime/state.h"
#include "machine.h"

#include "../../naomi/runtime/soundtrack.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace mare::model2 {

class Cabinet {
public:
    // Whether the game's code was translated into this program (CMake: work/<id> had translations); false: an interpreter, never to be timed
    static bool Translated();
    static constexpr int kWidth = Machine::kWidth, kHeight = Machine::kHeight;
    static constexpr uint32_t kSoundHz = 44100;
    static constexpr int kSoundChannels = 2;
    static constexpr double kFrameRate = static_cast<double>(Machine::kClock) / Machine::kFrame;
    static constexpr const char *kStateHeader = "mare model2 state 1 ";
    static constexpr bool kCountsCredits = false; // (each game in its own place: game.cfg's `credits`)
    static constexpr int kTiming = 1; // (another when the board's time is counted otherwise: both sides of a match must count alike)
    // (two pictures wait to be shown, and Draw at once takes both off: docs/MODEL2.md's Input lag)
    static constexpr bool kHasOneFrameLess = false;

    // Made with the ROMs; false with `error` when the set is not whole
    bool Load(const std::string &where, const GameConfig &config, std::string &error);

    static inline bool playersClock = false; // (the board has no clock)

    // What is held (runtime/inputs.h): each player's stick and buttons, and the cabinet's switches
    uint32_t inputs[2] = {0, 0};
    uint32_t system = 0;
    bool freePlay = false; // (runtime/free_play.h)
    // Slowdown: Off (the feature slowdown_off, docs/SLOWDOWN.md), set before each frame. A board that does something with it says
    // so with the first, and the row is offered; a game it doesn't suit has slowdown_off = no in its game.cfg
    static constexpr bool kHasSlowdownOff = false;
    bool slowdownOff = false;
    // Called when the game reads the controls: the front end reads the keys and pads then
    void (*onInputRead)(void *context) = nullptr;
    void *onInputReadContext = nullptr;

    // The picture with `scale` times the pixels across and down (Video::SetSharp; 1: none made), beside the board's own: that of the last
    // Picture taken with `sharpWanted`. Empty: there is none
    void SetSharp(int scale, bool onCard = false);
    bool cardSharp = false;
    const SharpList *CardList() const { return m_sharpFrame == m->frame ? m->video.CardList() : nullptr; }
    bool sharpWanted = false;
    std::vector<uint32_t> sharpPicture;
    int sharpWidth = 0, sharpHeight = 0;
    uint64_t sharpNs = 0; // (the time all of them took)

    void RunFrame();
    uint64_t frame = 0;
    bool noPicture = false; // (this frame is not going to be shown)
    double FrameRate() const { return kFrameRate; }
    // The times the game sent another picture: none in a frame is a late one
    // A custom soundtrack (naomi/port/soundtrack.h): what the game last asked its sound board for, and the music's voices
    // left out of what is heard while a file plays for it (machine.h, sound_driver.h)
    naomicomp::MusicAsk Music() const {
        return m->music;
    }
    void SilenceMusic(bool on) {
        m->SilenceMusic(on);
    }
    uint32_t Pictures() const { return m->lists; }
    // 32 bits a pixel, red in the low byte
    void Picture(uint32_t *out);
    // (Draw at once: the polygons sent last, two frames before the board shows them. How many frames sooner it is)
    int PictureAhead(uint32_t *out, bool);
    std::vector<int16_t> soundOut; // stereo, since it was last cleared

    // The i960's RAM: a value of 1 to 4 bytes, low byte first, in the 1 MiB at 00500000 or the 256 KiB at 00200000, or read from the
    // 128 KiB at 00900000 that the TGP shares (0, or nothing written, anywhere else)
    uint32_t Read(uint32_t at, int bytes) const {
        const uint8_t *p = at >> 17 == 0x00900000 >> 17 && (at & 0x1FFFF) + static_cast<uint32_t>(bytes) <= 0x20000 ? reinterpret_cast<const uint8_t *>(m->bufferRam.data()) + (at & 0x1FFFF) : At(at, bytes);
        uint32_t v = 0;
        for (int i = 0; p && i < bytes; i++) {
            v |= static_cast<uint32_t>(p[i]) << (8 * i);
        }
        return v;
    }
    void Write(uint32_t at, uint32_t v, int bytes) {
        uint8_t *p = At(at, bytes);
        for (int i = 0; p && i < bytes; i++) {
            p[i] = static_cast<uint8_t>(v >> (8 * i));
        }
    }
    // All of it, for looking at (--ram)
    std::vector<std::pair<const uint8_t *, size_t>> RamParts() const {
        return {{m->workRam.data(), m->workRam.size()}, {m->ram.data(), m->ram.size()}};
    }
    // What the board keeps without power (Machine::kept)
    std::vector<uint8_t> &Eeprom() { return m->kept; }
    // (no card that can be written to, as a G-Net has)
    std::vector<uint8_t> Card() const { return {}; }
    bool PutCard(const std::vector<uint8_t> &) { return false; }
    bool &EepromChanged() { return m_keptChanged; }

    void Serialize(Archive &ar);
    uint64_t StateHash() const { return StateHashPart(0, 1); }
    // A part of the RAM's hash (part 0: the CPUs' registers too): the parts of one moment hashed a frame each
    uint64_t StateHashPart(uint32_t part, uint32_t parts) const;

    static constexpr int kKept = 4;
    void KeepNow(int which) { Save(m_keptMoments[which]); }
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

    std::unique_ptr<Machine> m;

private:
    uint8_t *At(uint32_t at, int bytes) const {
        std::vector<uint8_t> *const ram = at >> 20 == 0x005 ? &m->workRam : at >> 18 == 0x00200000 >> 18 ? &m->ram : nullptr;
        const size_t in = ram ? at & (ram->size() - 1) : 0;
        return ram && in + static_cast<size_t>(bytes) <= ram->size() ? ram->data() + in : nullptr;
    }
    void SetControls();
    void Take(uint32_t *out, bool atOnce);
    FreeStart m_free;
    uint32_t m_credits = 0; // where the game counts them (0: not known), and what a start costs
    int m_startCosts = 1;
    bool m_keptChanged = false;
    bool m_notDrawn = false; // (the machine's picture is of another moment: the last frame ran without one, or a state was put back)
    uint64_t m_sharpTaken = UINT64_MAX; // (the frame `sharpPicture` was taken at)
    uint64_t m_sharpFrame = UINT64_MAX; // (the frame the larger picture is of: a state put back has none until the next)
    std::vector<uint8_t> m_keptBefore; // (the battery RAM is written as any other: seen by comparing)
    std::vector<uint8_t> m_keptMoments[kKept];
};

} // namespace mare::model2

namespace mare {
inline bool LoadSet(const std::string &where, const GameConfig &config, model2::Cabinet &board, std::string &error) {
    return board.Load(where, config, error);
}
} // namespace mare
