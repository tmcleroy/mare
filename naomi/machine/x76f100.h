// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The cartridge's X76F100: a serial flash of 112 bytes behind a read and a write password, which holds the board's
// identity. The BIOS reads it through the ROM board's BOARDID registers. Its contents come from the player's BIOS
// set (x76f100_eeprom.bin): 4 bytes answered to a reset, the two passwords, the data.
//
// Follows MAME's x76f100.cpp (BSD-3-Clause, smf; THIRD_PARTY_NOTICES.md).
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace naomicomp {

class X76F100 {
public:
    X76F100() {
        const uint8_t reset[4] = {0x19, 0x00, 0xAA, 0x55};
        std::memcpy(m_resetAnswer, reset, 4);
    }
    // The 132-byte image: reset answer, write password, read password, data
    bool Load(const std::vector<uint8_t> &image) {
        if (image.size() != 132) {
            return false;
        }
        std::memcpy(m_resetAnswer, &image[0], 4);
        std::memcpy(m_writePassword, &image[4], 8);
        std::memcpy(m_readPassword, &image[12], 8);
        std::memcpy(m_data, &image[20], 112);
        return true;
    }

    void SetCs(int state) {
        if (m_cs != state) {
            m_state = State::Stop;
            if (state) {
                m_sdaRead = 0;
            }
        }
        m_cs = state;
    }
    void SetRst(int state) {
        if (!m_rst && state && !m_cs) {
            m_state = State::ResetAnswer;
            m_bit = 0;
            m_byte = 0;
        }
        m_rst = state;
    }
    void SetScl(int state) {
        if (!m_cs) {
            Clock(state);
        }
        m_scl = state;
    }
    void SetSda(int state) {
        if (!m_cs && m_scl) {
            if (!m_sdaWrite && state) {
                m_state = State::Stop;
                m_sdaRead = 0;
            }
            if (m_sdaWrite && !state) {
                if (m_state == State::Stop) {
                    m_state = State::LoadCommand;
                }
                m_bit = 0;
                m_byte = 0;
                m_shift = 0;
                m_sdaRead = 0;
            }
        }
        m_sdaWrite = state;
    }
    template <typename A>
    void Serialize(A &ar) {
        ar.Pod(*this);
    }
    int ReadSda() const {
        return m_cs ? 1 : m_sdaRead;
    }

private:
    enum class State { Stop, ResetAnswer, LoadCommand, LoadPassword, VerifyPassword, ReadData, WriteData };
    enum : uint8_t { kWrite = 0x80, kRead = 0x81, kChangeWrite = 0xFC, kChangeRead = 0xFE, kAckPassword = 0x55 };
    uint8_t m_resetAnswer[4] = {};
    uint8_t m_writePassword[8] = {}, m_readPassword[8] = {};
    uint8_t m_data[112] = {};
    uint8_t m_buffer[8] = {};
    int m_cs = 0, m_rst = 0, m_scl = 0, m_sdaWrite = 0, m_sdaRead = 0;
    State m_state = State::Stop;
    uint8_t m_shift = 0, m_command = 0;
    unsigned m_bit = 0, m_byte = 0, m_retries = 0;
    bool m_accepted = false;

    const uint8_t *Password() const {
        return (m_command & 0xE1) == kRead ? m_readPassword : m_writePassword;
    }
    int DataOffset() const {
        const unsigned offset = ((m_command >> 1) & 0x0F) * 8 + m_byte;
        return offset < sizeof(m_data) ? static_cast<int>(offset) : -1;
    }
    void Clock(int state) {
        switch (m_state) {
        case State::Stop: break;
        case State::ResetAnswer:
            if (m_scl && !state) {
                if (m_bit == 0) {
                    m_shift = m_resetAnswer[m_byte];
                }
                m_sdaRead = m_shift & 1;
                m_shift >>= 1;
                if (++m_bit == 8) {
                    m_bit = 0;
                    m_byte = (m_byte + 1) % 4;
                }
            }
            break;
        case State::LoadCommand:
        case State::LoadPassword:
        case State::VerifyPassword:
        case State::WriteData:
            if (!m_scl && state) {
                if (m_bit < 8) {
                    m_shift = static_cast<uint8_t>((m_shift << 1) | (m_sdaWrite ? 1 : 0));
                    m_bit++;
                    break;
                }
                m_sdaRead = 0;
                switch (m_state) {
                case State::LoadCommand:
                    m_command = m_shift;
                    if (getenv("NAOMICOMP_TRACE_CART")) {
                        fprintf(stderr, "x76f100: command %02X\n", m_command);
                    }
                    m_state = State::LoadPassword;
                    break;
                case State::LoadPassword:
                    m_buffer[m_byte++] = m_shift;
                    if (m_byte == sizeof(m_buffer)) {
                        m_state = State::VerifyPassword;
                        m_accepted = std::memcmp(Password(), m_buffer, 8) == 0;
                        if (getenv("NAOMICOMP_TRACE_CART")) {
                            fprintf(stderr, "x76f100: password %s\n", m_accepted ? "accepted" : "refused");
                        }
                        if (!m_accepted && ++m_retries >= 8) {
                            std::memset(m_readPassword, 0, 8);
                            std::memset(m_writePassword, 0, 8);
                            std::memset(m_data, 0, sizeof(m_data));
                            m_retries = 0;
                        }
                    }
                    break;
                case State::VerifyPassword:
                    if (m_shift == kAckPassword) {
                        if (m_accepted) {
                            m_retries = 0;
                            if ((m_command & 0x81) == kRead) {
                                m_state = State::ReadData;
                            } else if ((m_command & 0x81) == kWrite) {
                                m_state = State::WriteData;
                            }
                        } else {
                            m_sdaRead = 1;
                        }
                    }
                    break;
                case State::WriteData:
                    m_buffer[m_byte++] = m_shift;
                    if (m_byte == sizeof(m_buffer)) {
                        if (m_command == kChangeWrite) {
                            std::memcpy(m_writePassword, m_buffer, 8);
                        } else if (m_command == kChangeRead) {
                            std::memcpy(m_readPassword, m_buffer, 8);
                        } else {
                            for (m_byte = 0; m_byte < 8; m_byte++) {
                                const int at = DataOffset();
                                if (at < 0) {
                                    break;
                                }
                                m_data[at] = m_buffer[m_byte];
                            }
                        }
                        m_byte = 0;
                    }
                    break;
                default: break;
                }
                m_bit = 0;
                m_shift = 0;
            }
            break;
        case State::ReadData:
            if (!m_scl && state) {
                if (m_bit < 8) {
                    if (m_bit == 0) {
                        const int at = DataOffset();
                        m_shift = at >= 0 ? m_data[at] : 0;
                    }
                    m_sdaRead = (m_shift >> 7) & 1;
                    m_shift = static_cast<uint8_t>(m_shift << 1);
                    m_bit++;
                } else {
                    m_bit = 0;
                    m_sdaRead = 0;
                    if (!m_sdaWrite) {
                        m_byte++;
                    }
                }
            }
            break;
        }
    }
};

} // namespace naomicomp
