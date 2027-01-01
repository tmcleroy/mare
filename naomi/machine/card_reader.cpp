// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Sanwa's card reader (machine/card_reader.h)
#include "card_reader.h"

#include "../runtime/state.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

namespace {
    constexpr uint8_t kStx = 0x02, kEtx = 0x03, kEnq = 0x05, kAck = 0x06;

    // The commands answered (others are answered as done, changing nothing)
    enum : uint8_t {
        kInit = 0x10,
        kState = 0x20,
        kCancel = 0x40,
        kEject = 0x80,
        kClean = 0xA0,
        kNewCard = 0xB0,  // (a new card from the stocker, into the reader)
        kRead = 0x33,
        kWrite = 0x53,
        kPrintSettings = 0x78,
        kFont = 0x7A,
        kPrint = 0x7C,
        kShutter = 0xD0,
    };

    // Where each track choice ('0' to '6') starts and how many tracks it is
    bool Tracks(uint8_t choice, uint32_t &first, uint32_t &count, bool &oneAndThree) {
        oneAndThree = false;
        switch (choice) {
        case '0': first = 0, count = 1; return true;
        case '1': first = 1, count = 1; return true;
        case '2': first = 2, count = 1; return true;
        case '3': first = 0, count = 2; return true;
        case '4': first = 0, count = 2, oneAndThree = true; return true;
        case '5': first = 1, count = 2; return true;
        case '6': first = 0, count = 3; return true;
        default: return false;
        }
    }
} // namespace

uint8_t CardReader::Sensors() const {
    // the shutter (01 closed, 10 open), the stocker full, the card inside the reader (0x18) or none
    return static_cast<uint8_t>(((m_shutterOpen ? 2 : 1) << 6) | 0x20 | (cardIn ? 0x18 : 0));
}

void CardReader::Write(uint8_t byte) {
    if (m_in.empty() && byte == kEnq) {
        Reply();
        return;
    }
    m_in.push_back(byte);
    if (m_in.size() < 3) {
        return;
    }
    if (m_in[0] != kStx) {
        m_in.clear();
        return;
    }
    const size_t length = m_in[1];
    if (m_in.size() < length + 2) {
        if (m_in.size() >= 256) {
            m_in.clear();
        }
        return;
    }
    uint8_t sum = 0;
    for (size_t i = 1; i + 1 < m_in.size(); i++) {
        sum ^= m_in[i];
    }
    if (sum == m_in.back()) {
        m_command.assign(m_in.begin() + 2, m_in.end() - 1); // (the command to ETX)
        m_out.push_back(kAck);
    }
    m_in.clear();
}

uint8_t CardReader::Read() {
    if (m_outAt >= m_out.size()) {
        return 0;
    }
    const uint8_t b = m_out[m_outAt++];
    if (m_outAt == m_out.size()) {
        m_out.clear();
        m_outAt = 0;
    }
    return b;
}

void CardReader::Reply() {
    if (m_command.empty()) {
        return;
    }
    auto at = [&](size_t i) -> uint8_t { return i < m_command.size() ? m_command[i] : 0; };
    const uint8_t command = at(0);
    static const bool trace = std::getenv("NAOMICOMP_TRACE_CARD");
    if (trace) {
        fprintf(stderr, "card: command %02X (%zu bytes:", command, m_command.size());
        for (size_t i = 1; i < m_command.size() && i < 8; i++) {
            fprintf(stderr, " %02X", m_command[i]);
        }
        fprintf(stderr, ") card %s, shutter %s\n", cardIn ? "in" : "out", m_shutterOpen ? "open" : "shut");
    }
    uint8_t error = '0', state = '0';
    std::vector<uint8_t> data;
    switch (command) {
    case kShutter:
        m_shutterOpen = at(4) == '1';
        break;
    case kNewCard:
        // (a card from the stocker: blank until the game writes it)
        std::memset(m_card, 0, sizeof m_card);
        cardIn = true;
        m_shutterOpen = false;
        break;
    case kEject: cardIn = false; break;
    case kWrite: {
        uint32_t first = 0, count = 0;
        bool oneAndThree = false;
        if (cardIn && Tracks(at(6), first, count, oneAndThree)) {
            for (uint32_t t = 0; t < count; t++) {
                const uint32_t track = oneAndThree && t == 1 ? 2 : first + t;
                for (uint32_t i = 0; i < kTrack; i++) {
                    m_card[track * kTrack + i] = at(7 + t * kTrack + i);
                }
            }
            SaveCard();
        }
        break;
    }
    case kRead: {
        uint32_t first = 0, count = 0;
        bool oneAndThree = false;
        // (a read in capture mode, '2', with the shutter open: the game waiting for a card to be fed in, as it does
        // while it asks whether the player has one. The kept card is fed in then. The game opens the shutter at boot
        // too, and a card in then is one left behind)
        if (!cardIn && m_shutterOpen && at(4) == '2' && CardKept()) {
            InsertCard();
        }
        if (!cardIn || m_shutterOpen) {
            state = cardIn ? '0' : '4';
        } else if (at(4) != '2' && Tracks(at(6), first, count, oneAndThree)) {
            for (uint32_t t = 0; t < count; t++) {
                const uint32_t track = oneAndThree && t == 1 ? 2 : first + t;
                data.insert(data.end(), &m_card[track * kTrack], &m_card[track * kTrack] + kTrack);
            }
        }
        break;
    }
    default: break; // (initialise, state, cancel, clean, the printer's: done)
    }
    m_out.push_back(kStx);
    const size_t from = m_out.size();
    m_out.push_back(static_cast<uint8_t>(6 + data.size()));
    m_out.push_back(command);
    m_out.push_back(Sensors());
    m_out.push_back(error);
    m_out.push_back(state);
    m_out.insert(m_out.end(), data.begin(), data.end());
    m_out.push_back(kEtx);
    uint8_t sum = 0;
    for (size_t i = from; i < m_out.size(); i++) {
        sum ^= m_out[i];
    }
    m_out.push_back(sum);
}

void CardReader::InsertCard() {
    LoadCard();
    cardIn = true;
}

void CardReader::EjectCard() {
    cardIn = false;
}

void CardReader::LoadCard() {
    std::memset(m_card, 0, sizeof m_card);
    if (cardPath.empty()) {
        return;
    }
    if (FILE *f = fopen(cardPath.c_str(), "rb")) {
        if (fread(m_card, 1, sizeof m_card, f) != sizeof m_card) {
            std::memset(m_card, 0, sizeof m_card); // (a short file: a blank card)
        }
        fclose(f);
    }
}

bool CardReader::CardKept() const {
    if (cardPath.empty()) {
        return false;
    }
    FILE *f = fopen(cardPath.c_str(), "rb");
    if (!f) {
        return false;
    }
    fclose(f);
    return true;
}

void CardReader::SaveCard() const {
    if (cardPath.empty()) {
        return;
    }
    if (FILE *f = fopen(cardPath.c_str(), "wb")) {
        fwrite(m_card, 1, sizeof m_card, f);
        fclose(f);
    }
}

void CardReader::Serialize(Archive &ar) {
    ar.Mark(0x43415244);
    ar.Vec(m_in);
    ar.Vec(m_command);
    ar.Vec(m_out);
    ar.Pod(m_outAt);
    ar.Pod(m_card);
    ar.Pod(m_shutterOpen);
    ar.Pod(cardIn);
}

} // namespace naomicomp
