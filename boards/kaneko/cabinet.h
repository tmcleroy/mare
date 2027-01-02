// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Kaneko's three-Z80 board as the front end, the features and a game's own sources use one (runtime/board.h's Board): the
// player's controls in the form every board is given them, the picture, and moments of the board kept and put back.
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

namespace mare::kaneko {

class Cabinet {
public:
    // Whether the game's code was translated into this program (CMake: work/<id> had translations); false: an interpreter, never to be timed
    static bool Translated();
    static constexpr int kWidth = Machine::kWidth, kHeight = Machine::kHeight;
    static constexpr uint32_t kSoundHz = SoundChip::kHz;
    static constexpr int kSoundChannels = 2;
    static constexpr double kFrameRate = static_cast<double>(Machine::kClock) / Machine::kFrame;
    static constexpr const char *kStateHeader = "mare kaneko state 1 ";
    static constexpr int kSpritesLate = Machine::kSpritesLate;
    static constexpr bool kCountsCredits = false; // (each game in its own place: game.cfg's `credits`)
    static constexpr int kTiming = 1; // (another when the board's time is counted otherwise: both sides of a match must count alike)
    static constexpr bool kHasOneFrameLess = false;

    // Made with the ROMs; false with `error` when the set is not whole
    bool Load(const std::string &where, const GameConfig &config, std::string &error);

    static inline bool playersClock = false; // (the board has no clock)

    // What is held (runtime/inputs.h): each player's stick and buttons, and the cabinet's switches
    uint32_t inputs[2] = {0, 0};
    uint32_t system = 0;
    bool freePlay = false; // (runtime/free_play.h)
    static constexpr bool kHasSlowdownOff = false;
    bool slowdownOff = false;
    // Called when the game reads the controls: the front end reads the keys and pads then
    void (*onInputRead)(void *context) = nullptr;
    void *onInputReadContext = nullptr;

    // (Internal resolution, boards/zn/cabinet.h: a board of tiles and sprites has no larger picture)
    void SetSharp(int) {}
    bool sharpWanted = false;
    std::vector<uint32_t> sharpPicture;
    int sharpWidth = 0, sharpHeight = 0;
    uint64_t sharpNs = 0;

    void RunFrame();
    uint64_t frame = 0;
    bool noPicture = false; // (this frame is not going to be shown)
    double FrameRate() const { return kFrameRate; }
    // A custom soundtrack (naomi/port/soundtrack.h): Machine::Started, and the music left out of what is heard while a file plays for it
    naomicomp::MusicAsk Music() const { return m->music; }
    void SilenceMusic(bool on) { m->SilenceMusic(on); }
    // (the board shows its sprites' RAM as it is at every blank: no frame is without a picture)
    uint32_t Pictures() const { return static_cast<uint32_t>(frame); }
    // 32 bits a pixel, red in the low byte
    void Picture(uint32_t *out);
    int PictureAhead(uint32_t *out, bool) {
        Picture(out);
        return 0;
    }
    std::vector<int16_t> soundOut; // stereo, since it was last cleared

    // The board's RAM, by Machine::Ram's addresses: a value of 1 to 4 bytes, low byte first (0, or nothing written, anywhere else)
    uint32_t Read(uint32_t at, int bytes) const {
        uint32_t v = 0;
        for (int i = 0; i < bytes; i++) {
            const uint8_t *p = At(at + static_cast<uint32_t>(i));
            v |= static_cast<uint32_t>(p ? *p : 0) << (8 * i);
        }
        return v;
    }
    void Write(uint32_t at, uint32_t v, int bytes) {
        for (int i = 0; i < bytes; i++) {
            if (uint8_t *p = At(at + static_cast<uint32_t>(i))) {
                *p = static_cast<uint8_t>(v >> (8 * i));
            }
        }
    }
    // All of it, for looking at (--ram)
    std::vector<std::pair<const uint8_t *, size_t>> RamParts() const {
        return {{m->spriteRam, sizeof m->spriteRam}, {m->mainRam, sizeof m->mainRam}, {m->shared, sizeof m->shared}, {m->subRam, sizeof m->subRam}, {m->mermaid.Ram(), 0x80}};
    }
    // (the board keeps nothing without power, and has no card. Its two rows of switches are kept as other boards' settings are:
    // game.cfg's board options, `ram 0.b` the first row and `ram 1.b` the second)
    std::vector<uint8_t> &Eeprom() { return m_switches; }
    std::vector<uint8_t> Card() const { return {}; }
    bool PutCard(const std::vector<uint8_t> &) { return false; }
    bool &EepromChanged() { return m_keptChanged; }

    void Serialize(Archive &ar);
    uint64_t StateHash() const { return StateHashPart(0, 1); }
    // A part of the RAM's hash (part 0: the CPUs' registers too): the parts of one moment hashed a frame each
    uint64_t StateHashPart(uint32_t part, uint32_t parts) const;

    static constexpr int kKept = 4;
    void KeepNow(int which) { Save(m_keptMoments[which]); }
    const std::vector<uint8_t> &Kept(int which) const { return m_keptMoments[which]; }
    void PutBack(int which) {
        if (!m_keptMoments[which].empty()) {
            Load(m_keptMoments[which]);
        }
    }
    // (such a moment as Save writes it: empty, none)
    const std::vector<uint8_t> &KeptMoment(int which) const { return m_keptMoments[which]; }
    void Save(std::vector<uint8_t> &into);
    void Load(std::vector<uint8_t> &from);

    std::unique_ptr<Machine> m;

private:
    uint8_t *At(uint32_t at) const { return m->Ram(at); }
    void SetControls();
    FreeStart m_free;
    uint32_t m_credits = 0; // where the game counts them (0: not known), and what a start costs
    int m_startCosts = 1;
    bool m_keptChanged = false;
    bool m_drawn = false; // (the machine's picture is of this moment)
    std::vector<uint8_t> m_switches = {Machine::kSwitches[0], Machine::kSwitches[1]};
    std::vector<uint8_t> m_keptMoments[kKept];
};

} // namespace mare::kaneko

namespace mare {
inline bool LoadSet(const std::string &where, const GameConfig &config, kaneko::Cabinet &board, std::string &error) {
    return board.Load(where, config, error);
}
} // namespace mare
