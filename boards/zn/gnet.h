// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Taito's G-Net (1998): a ZN-2 whose game comes on a PC card, a 40 MB flash disk that opens only to its own five-byte key. The
// board copies the part of the card that must be quick to hand into flash chips of its own, once, and starts from those after:
//
//   0x1F000000  bank 0: the start-up's flash (2 MB), the card's own registers (0x1F200000), the sound processor's flash (512 KB)
//               bank 1: the samples' three flashes (6 MB)
//   0x1FA30000  a register of a byte, whose use is not known
//   0x1FB00000  the card's disk registers, by way of a Ricoh RF5C296 (at 3E0 and 3E1)
//   0x1FB40000  the bank (bit 2), the sound half's reset (bit 4), the watchdog (bit 5)
//   0x1FB80000  the sound half: the same Zoom board as the FX-1B's (taito.h), playing from the flashes
//
// After MAME's taitogn.cpp, rf5c296.cpp, ataflash.cpp, atastorage.cpp and intelfsh.cpp (BSD-3-Clause; Olivier Galibert, smf, Aaron
// Giles): see THIRD_PARTY_NOTICES.md.
#pragma once

#include "taito.h"

#include "../../runtime/state.h"

#include <memory>
#include <vector>

namespace mare::zn {

// A flash chip of 16 bits: read as it is until told otherwise
class Flash {
public:
    enum class Kind { k16Mbit, k4Mbit }; // (the TE28F160 and the E28F400B)
    void Set(uint8_t *data, uint32_t size, Kind kind) {
        m_data = data;
        m_size = size;
        m_kind = kind;
    }
    const uint8_t *Data() const {
        return m_data;
    }
    uint32_t Size() const {
        return m_size;
    }
    bool Plain() const {
        return m_mode == Mode::kRead;
    }
    void Reset() {
        m_mode = Mode::kRead;
        m_status = 0x80;
        m_busy = 0;
    }
    uint16_t Read(uint32_t at, uint64_t now) const; // (at: bytes)
    // True: its contents have changed
    bool Write(uint32_t at, uint16_t data, uint64_t now, uint64_t second);
    void Serialize(Archive &ar);

private:
    enum class Mode : uint8_t { kRead, kId, kStatus, kProgram, kErase, kLock, kCount, kBuffer, kConfirm };
    uint8_t *m_data = nullptr;
    uint32_t m_size = 0;
    Kind m_kind = Kind::k16Mbit;
    Mode m_mode = Mode::kRead;
    uint8_t m_status = 0x80;
    uint16_t m_left = 0;
    uint64_t m_busy = 0; // when what it was told is done
};

// The card: an ATA disk of 512-byte sectors behind a lock
class GNetCard {
public:
    std::vector<uint8_t> data, key, about, identity; // (the disk; its key; what the card says of itself, CIS; and as a disk)
    void Reset(uint64_t now);
    uint16_t Read(uint32_t reg, int size, uint64_t now);
    void Write(uint32_t reg, uint16_t value, int size, uint64_t now);
    uint8_t Attribute(uint32_t reg) const;
    void WriteAttribute(uint32_t reg, uint8_t value);
    void Serialize(Archive &ar);
    bool log = false;
    // The sectors the game has written (its settings, scores and replays): each its number, four bytes, and its 512, over what the
    // card came with
    std::vector<uint8_t> written;
    static constexpr size_t kWritten = 4 + 512;
    uint32_t mark = 0; // (which card it is)

private:
    // How long it takes over a command and over each sector more: fitted to footage of real boards, RayCrisis' and Psyvariar:
    // Revision's shows between them (docs/ZN.md). 0.25 ms, and 0.235 ms (some 2 MB a second)
    static constexpr uint64_t kCommandTime = 1563, kSectorTime = 1469;
    static constexpr uint8_t kBusy = 0x80, kReady = 0x40, kSeek = 0x10, kData = 0x08, kError = 0x01;
    void Command(uint8_t command, uint64_t now);
    void Sector();
    void Keep();
    const uint8_t *Written(uint32_t sector) const; // (null: as it came)
    bool Writing() const {
        return m.command == 0x30 || m.command == 0x31 || m.command == 0x3C || m.command == 0xC5;
    }
    uint32_t Where() const;
    void Onward();
    uint16_t Word(size_t n) const {
        return static_cast<uint16_t>(identity[n * 2] | identity[n * 2 + 1] << 8);
    }
    struct {
        uint16_t locked, at, count, left; // (left: the sectors still to come)
        uint8_t feature, sector, low, high, head, status, error, command, control, option, configuration;
        uint8_t buffer[512];
        uint64_t busy;
    } m = {};
};

class GNet final : public SoundBoard {
public:
    // All are the caller's, and must outlast this: the start-up's flash, the sound processor's, the samples'
    GNet(std::vector<uint8_t> &first, std::vector<uint8_t> &program, std::vector<uint8_t> &samples, GNetCard card, bool zoom);
    void Reset() override;
    uint64_t Hz() const override {
        return kHz;
    }
    void RunTo(uint64_t cycles) override;
    bool GameWrite(uint32_t address, uint32_t value, int size) override;
    bool GameRead(uint32_t address, uint32_t &value, int size) override;
    void Sample(uint64_t cycles, int32_t &left, int32_t &right) const override;
    int PlayStationLevel() const override {
        return 150; // (a recording of Ray Crisis: 135 to 160)
    }
    void Serialize(Archive &ar) override;
    void Shares(uint64_t &translated, uint64_t &interpreted) const override {
        m_sound.Shares(translated, interpreted);
    }
    void EffectShares(uint64_t &translated, uint64_t &interpreted) const override {
        m_sound.EffectShares(translated, interpreted);
    }
    // What has been written to the card, for a file of its own, and that put back (false: not this card's)
    std::vector<uint8_t> Written() const;
    bool PutWritten(const std::vector<uint8_t> &file);
    void SerializeWritten(Archive &ar) {
        ar.Vec(m_card.written);
    }
    const std::vector<uint8_t> &WrittenSectors() const {
        return m_card.written;
    }
    // The window at 0x1F000000, 8 MB: null where it has to be asked for (GameRead)
    const uint8_t *At(uint32_t offset, uint32_t &room) const;
    uint8_t Control() const {
        return m_control;
    }
    // The card has been copied into the flashes since the start: the note of what is in them (at 0x50000 of the first) is wiped
    // before anything else is, and written after it
    bool Filled() const;
    bool quick = false;   // (a flash is erased at once: for the first copy, where nothing is timed)
    bool log = false;

private:
    static constexpr uint64_t kHz = 6250000; // (the sound processor's: TaitoSound's)
    Flash *Chip(uint32_t &offset);
    uint16_t ReadWindow(uint32_t offset);
    Flash m_first, m_program, m_wave[3];
    GNetCard m_card;
    TaitoSound m_sound;
    bool m_zoom;
    uint8_t m_control = 0x10, m_control3 = 0, m_ricoh = 0;
    uint64_t m_now = 0, m_from = 0; // (from: when the sound half was let go)
    uint64_t m_changed = 0;         // (when a flash was last written to; not in a state, which never holds the copying)
};

} // namespace mare::zn
