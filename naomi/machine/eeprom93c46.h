// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A 93C46 serial EEPROM (1 kbit), as 64 words of 16 bits or 128 bytes. The NAOMI has two: one on the main board,
// driven through the SH-4's port A, and one beside the MIE that holds the game's settings.
//
// The protocol, from the part's data sheet: with chip select high, each rising clock edge takes one bit of DI.
// A command is a start bit (1), two opcode bits, and the address (6 bits for words, 7 for bytes); READ then
// shifts the data out on DO (a dummy 0 first), WRITE takes the data in.
#pragma once

#include <array>
#include <cstdint>

namespace naomicomp {

class Eeprom93C46 {
public:
    explicit Eeprom93C46(bool wordMode)
        : m_words(wordMode) {
        data.fill(0xFF);
    }

    std::array<uint8_t, 128> data{}; // as stored: words with their high byte first
    bool changed = false;            // written since this was last cleared (the port saves it then)

    void SetLines(bool cs, bool clk, bool di) {
        if (!cs) {
            if (m_cs && m_state == State::WriteData && m_count == DataBits()) {
                Store();
            }
            m_state = State::Idle;
            m_count = 0;
            m_shift = 0;
            m_do = true; // (ready)
        } else if (clk && !m_clk) {
            Clock(di);
        }
        m_cs = cs;
        m_clk = clk;
    }
    bool DataOut() const {
        return m_do;
    }
    // (save states: all of it is plain values)
    template <typename A>
    void Serialize(A &ar) {
        ar.Pod(*this);
    }

private:
    enum class State { Idle, Command, ReadData, WriteData, WriteAll };
    bool m_words;
    bool m_cs = false, m_clk = false, m_do = true;
    bool m_writeEnabled = false;
    State m_state = State::Idle;
    unsigned m_count = 0;
    uint32_t m_shift = 0;
    unsigned m_address = 0, m_opcode = 0;
    uint32_t m_out = 0;
    unsigned m_outBits = 0;

    unsigned AddressBits() const {
        return m_words ? 6 : 7;
    }
    unsigned DataBits() const {
        return m_words ? 16 : 8;
    }
    unsigned Size() const {
        return m_words ? 64 : 128;
    }
    uint32_t ReadWord(unsigned a) const {
        a %= Size();
        return m_words ? (static_cast<uint32_t>(data[a * 2]) << 8) | data[a * 2 + 1] : data[a];
    }
    void WriteWord(unsigned a, uint32_t v) {
        a %= Size();
        if (m_words) {
            data[a * 2] = static_cast<uint8_t>(v >> 8);
            data[a * 2 + 1] = static_cast<uint8_t>(v);
        } else {
            data[a] = static_cast<uint8_t>(v);
        }
        changed = true;
    }
    void Store() {
        if (!m_writeEnabled) {
            return;
        }
        if (m_opcode == 1) {
            WriteWord(m_address, m_shift);
        } else {
            for (unsigned a = 0; a < Size(); a++) {
                WriteWord(a, m_shift);
            }
        }
    }
    void Clock(bool di) {
        switch (m_state) {
        case State::Idle:
            if (di) {
                m_state = State::Command;
                m_count = 0;
                m_shift = 0;
            }
            return;
        case State::Command:
            m_shift = (m_shift << 1) | di;
            if (++m_count < 2 + AddressBits()) {
                return;
            }
            m_opcode = (m_shift >> AddressBits()) & 3;
            m_address = m_shift & ((1u << AddressBits()) - 1);
            m_count = 0;
            m_shift = 0;
            switch (m_opcode) {
            case 2: // READ
                m_state = State::ReadData;
                m_out = ReadWord(m_address);
                m_outBits = 0;
                m_do = false; // (the dummy bit)
                return;
            case 1: // WRITE
                m_state = State::WriteData;
                return;
            case 3: // ERASE
                if (m_writeEnabled) {
                    WriteWord(m_address, m_words ? 0xFFFF : 0xFF);
                }
                m_state = State::Idle;
                return;
            default: {
                const unsigned sub = m_address >> (AddressBits() - 2);
                if (sub == 3) {
                    m_writeEnabled = true;
                } else if (sub == 0) {
                    m_writeEnabled = false;
                } else if (sub == 2 && m_writeEnabled) {
                    for (unsigned a = 0; a < Size(); a++) {
                        WriteWord(a, m_words ? 0xFFFF : 0xFF);
                    }
                } else if (sub == 1) {
                    m_state = State::WriteAll;
                    m_opcode = 0;
                    return;
                }
                m_state = State::Idle;
                return;
            }
            }
        case State::ReadData:
            m_do = (m_out >> (DataBits() - 1 - m_outBits)) & 1;
            if (++m_outBits == DataBits()) {
                m_outBits = 0;
                m_address = (m_address + 1) % Size();
                m_out = ReadWord(m_address);
            }
            return;
        case State::WriteData:
        case State::WriteAll:
            if (m_count < DataBits()) {
                m_shift = (m_shift << 1) | di;
                m_count++;
            }
            if (m_state == State::WriteAll && m_count == DataBits()) {
                m_state = State::WriteData; // (stored when chip select drops, with m_opcode 0: every word)
            }
            return;
        }
    }
};

} // namespace naomicomp
