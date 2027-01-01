// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The sound half of a maker's ZN game board: a processor and a chip of its own beside the PlayStation's. It is run only up to
// the time it is looked at: when the game writes to it or reads it, and at each sound sample.
#pragma once

#include "../../naomi/runtime/soundtrack.h"

#include <cstdint>

namespace mare {
class Archive;
}

namespace mare::zn {

class SoundBoard {
public:
    virtual ~SoundBoard() = default;
    virtual void Reset() = 0;
    // Its clock, and running it to `cycles` of that since the start
    virtual uint64_t Hz() const = 0;
    virtual void RunTo(uint64_t cycles) = 0;
    // The game's accesses (it has been run to the time of them): false for an address that is not this half's
    virtual bool GameWrite(uint32_t address, uint32_t value, int size) = 0;
    virtual bool GameRead(uint32_t address, uint32_t &value, int size) {
        return false;
    }
    // What is heard at `cycles` (which has been run to)
    virtual void Sample(uint64_t cycles, int32_t &left, int32_t &right) const = 0;
    // How loud the PlayStation's sound is beside it, in hundredths (as MAME has it, not measured)
    virtual int PlayStationLevel() const {
        return 35;
    }
    // The picture's end, and its start (it has been run to the time of them)
    virtual void VBlank(bool on) {}
    virtual void Serialize(Archive &ar) = 0;
    // Its processor's clocks spent in translated code and in the interpreter (docs/RECOMPILER.md)
    virtual void Shares(uint64_t &translated, uint64_t &interpreted) const {}
    // ... and its effects processor's instructions
    virtual void EffectShares(uint64_t &translated, uint64_t &interpreted) const {}

    // A custom soundtrack (naomi/port/soundtrack.h): what the game last asked its sound driver for, and the music left out
    // of what is heard while a file plays for it (none on a sound half that does not know its driver). The ask is kept by
    // SerializeMusic: with the state's end (old states have none) and wherever the half's own state is kept and put back
    virtual naomicomp::MusicAsk Music() const {
        return {};
    }
    virtual void SilenceMusic(bool) {}
    virtual void SerializeMusic(Archive &) {}
    virtual void ClearMusic() {}
    uint64_t frameNow = 0; // (the board's frame running, for the ask's start: set by the board each frame)
};

} // namespace mare::zn
