// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Sanwa's CRP-1231BR-10 magnetic card reader and writer, on the SH-4's serial port: Initial D's (game.cfg's
// card_reader = sanwa). The player's card is three magnetic tracks of 0x45 bytes each, kept in a file.
//
// The game sends a command: STX, its length (the bytes after this one, to the checksum), the command and three zeros,
// its data, ETX, and the XOR of the bytes from the length to ETX. The reader answers ACK, and when the game then
// sends ENQ, the reply: STX, the length, the command, three status bytes (the sensors: shutter and stocker and card;
// an error, '0' none; the command's state, '0' done, '4' no card), any data read, ETX, the checksum.
//
// The protocol as Flycast's card_reader.cpp describes it (GPL-2, reference only: no code taken; its notes credit
// Metallic, and YACardEmu by wutno and tugpoat).
#pragma once

#include "sh4.h"

#include <cstdint>
#include <string>
#include <vector>

namespace naomicomp {

class Archive;

class CardReader final : public SerialDevice {
public:
    static constexpr uint32_t kTrack = 0x45;

    // The card's file (empty: none kept; a card is then new each time it is put in). When the file is there, the card is
    // fed in each time the game waits for one (the card question), as the player would put theirs in
    std::string cardPath;
    // Whether a card is in the reader (the player's: put in, or the one the game issued)
    bool cardIn = false;

    void Write(uint8_t byte) override;
    unsigned Available() const override {
        return static_cast<unsigned>(m_out.size() - m_outAt);
    }
    uint8_t Read() override;

    // A card put in (the file's, if there is one), and taken out
    void InsertCard();
    void EjectCard();

    void Serialize(Archive &ar);

private:
    std::vector<uint8_t> m_in;  // (the command coming in)
    std::vector<uint8_t> m_command; // (the last command acknowledged: its command byte on)
    std::vector<uint8_t> m_out; // (what the reader sends, from m_outAt)
    uint32_t m_outAt = 0;
    uint8_t m_card[kTrack * 3] = {};
    bool m_shutterOpen = false;

    uint8_t Sensors() const;
    void Reply();
    void LoadCard();
    void SaveCard() const;
    bool CardKept() const;
};

} // namespace naomicomp
