// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The MIE in C++: the maple requests the BIOS and the games send the I/O board, answered directly (no Z80, no
// firmware), with the JVS I/O board (JvsBoard) behind it. The requests and their replies as logged from the real
// firmware are in docs/NATIVE.md; Mie runs this beside the firmware and compares every reply (checks), or on its own.
#pragma once

#include "eeprom93c46.h"
#include "mie.h"

#include <cstdint>
#include <vector>

namespace naomicomp {

class MieNative {
public:
    // A maple frame for the MIE (whole words, the frame's own header first): the reply words (empty: none)
    void Frame(const uint32_t *data, uint32_t words, JvsInputs &inputs, std::vector<uint32_t> &reply);
    void Reset();
    // A poll's reply the game has not read yet (`reply`: its words as they lie in RAM, `most` of them there), its controls
    // put to what they are now: what the I/O board was asked for it asked again, and its answer in the old one's place. The
    // words it has now, or 0: not such a reply, or a request that does more than read (nothing changed)
    uint32_t Refresh(uint32_t *reply, uint32_t most, JvsInputs &inputs) const;
    // Before a poll: the answer it is about to hand over, made a frame ago, made again from the controls as they are now
    void FreshReply(JvsInputs &inputs);
    // The MIE's 93C46 (the game's settings), as the firmware keeps it
    Eeprom93C46 *eeprom = nullptr;

    template <typename A>
    void Serialize(A &ar) {
        ar.Pod(m_periodic);
        ar.Pod(m_periodicSize);
        ar.Vec(m_lastReply);
        ar.Pod(m_answered);
        ar.Pod(m_lastDest);
        ar.Pod(m_flag);
        ar.Pod(m_coinsSeen);
        ar.Pod(m_flagPolls);
        ar.Pod(m_flagDelay);
        ar.Pod(m_coinsAtSend);
        ar.Pod(m_status);
        ar.Pod(m_patched);
        ar.Pod(m_upload);
        ar.Pod(m_program);
        ar.Pod(m_jvs.m_address);
        ar.Pod(m_jvs.m_resets);
        if (ar.version == 0 || ar.version >= 5) {
            ar.Pod(m_sent);
            ar.Pod(m_polled);
            ar.Pod(m_sentSize);
            ar.Pod(m_polledSize);
        } else if (!ar.Saving()) {
            m_sentSize = m_polledSize = 0; // (known again at the next message)
        }
    }

private:
    // The answer to a message that only reads the board, as it would be now; false for any other
    bool AskAgain(const uint8_t *message, uint32_t size, JvsInputs &inputs, std::vector<uint8_t> &answer) const;
    JvsBoard m_jvs;
    uint8_t m_periodic[32] = {}; // the JVS request 0x13 set (destination, then the request)
    uint32_t m_periodicSize = 0;
    // The message the last JVS reply answers, and the one whose reply the last poll handed over (Refresh)
    uint8_t m_sent[64] = {}, m_polled[64] = {};
    uint32_t m_sentSize = 0, m_polledSize = 0;
    std::vector<uint8_t> m_lastReply; // the last JVS reply, as on the wire (E0 ...)
    bool m_answered = false;          // whether the JVS board answered the last request
    uint8_t m_lastDest = 0xFF;        // the last request's destination
    uint8_t m_flag = 0;
    uint32_t m_coinsSeen = 0;
    int32_t m_flagPolls = 0, m_flagDelay = 0;
    uint32_t m_coinsAtSend = 0;
    uint8_t m_status = 0x8C;          // 0x8E once the board has its address
    bool m_patched = false;           // the BIOS's code for the MIE uploaded and started (it answers a little differently)
    // The code uploaded (a hash of its bytes, as they come) and which program it is once started: the BIOS's, or the
    // older one some games upload themselves (Crazy Taxi's), whose requests have other numbers (mie_native.cpp)
    uint32_t m_upload = 2166136261u;
    uint8_t m_program = 0;
    // (`keep`: its reply is the one the next poll gives)
    void Send(const uint8_t *message, uint32_t size, JvsInputs &inputs, bool keep = true);
    bool OwnProgram(uint8_t sub, const std::vector<uint8_t> &b, uint8_t to, uint8_t from, JvsInputs &inputs, std::vector<uint32_t> &reply);
};

} // namespace naomicomp
