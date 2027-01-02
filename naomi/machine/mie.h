// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The MIE (Sega 315-6146): a Z80-based microcontroller between the maple bus and the JVS I/O board, running its
// own firmware (315-6146.bin from the BIOS set). Behind it: the JVS I/O board (Sega 837-13551, the usual one for
// two players with a stick and six buttons) and the 93C46 that keeps the game's settings.
//
// Facts from MAME's mie.cpp, jvshost.cpp, jvsdev.cpp and jvs13551.cpp (BSD-3-Clause, Olivier Galibert;
// THIRD_PARTY_NOTICES.md).
#pragma once

#include <cstdio>
#include <memory>

#include "eeprom93c46.h"
#include "z80.h"

#include <array>
#include <cstdint>
#include <vector>

namespace naomicomp {

class Archive;

// (checks: every maple request and reply, and every JVS message, whole, to the file NAOMICOMP_LOG_MAPLE names)
FILE *MapleLog();

// The controls the I/O board reads (bits as the 837-13551 sends them)
struct JvsInputs {
    uint8_t system = 0;             // 0x80 test
    uint16_t player[2] = {};        // 0x8000 start, 0x4000 service, 0x2000 up, 0x1000 down, 0x0800 left,
                                    // 0x0400 right, 0x0200..0x0010 buttons 1-6
    uint16_t coins[2] = {};         // the coin counters
    bool testSwitch = false, serviceSwitch = false; // (on the board itself: read through the MIE's port 5)
    // The keyboards on the maple bus, when the game has them (machine/maple_keyboard.h): each player's modifier keys
    // (bits as USB's: 0x01 left Ctrl, 0x02 left Shift...) and up to six keys held, as USB HID usage codes
    uint8_t keyModifiers[2] = {};
    uint8_t keys[2][6] = {};
    // The I/O board's analog channels (16 bits, of which a board's converter gives the top 8 or 10): 0x8000, the
    // middle, unless the game's own code sets them each frame (a driving game's wheel and pedals, from the bits above
    // and the pad's axes below)
    uint16_t analog[8] = {0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000};
    // Player 1's gamepad's analog controls this frame, for those games: the left stick's X and Y (-32768..32767) and
    // the left and right triggers (0..32767). All 0 with no pad (a keyboard, the checks, online play, a replay)
    int16_t padAxes[4] = {};
    // A light-gun game's guns (game.cfg's light_guns): where each player's gun points, in the board's picture's pixels
    // (0-639 across, 0-479 down; outside them, as a gun pointed away from the screen), set each frame by the port (the
    // mouse or a touch for player 1, each player's pad's stick or direction keys moving a sight: port/light_gun.h) or a
    // check's --aim. The game's own code turns them into what its I/O board sends (games/hotd2, games/lupinsho)
    int16_t aim[2][2] = {{320, 240}, {320, 240}};
    // (aim's x for a gun pointing at the world shown past the board's picture, widescreen: no shot there, and not off
    // the screen either)
    static constexpr int16_t kAimNoShot = -32768;
};

class JvsBoard {
public:
    JvsInputs *inputs = nullptr;
    // What a player's switches are on this game's own panel, worked out from the inputs as the game asks for them (a
    // game's own code sets it once, OnBoard; none: JvsInputs::player as it is). So a button that is only the port's (a
    // pedal's, a gear change's) never reaches the game, and the inputs themselves stay as pressed
    static inline uint16_t (*panel)(const JvsInputs &in, int player) = nullptr;
    void Reset() {
        m_address = 0xFF;
        m_resets = 0;
    }
    bool AddressSet() const {
        return m_address != 0xFF;
    }
    // A whole message (decoded): the reply (decoded), empty if none
    void Message(const uint8_t *send, uint32_t size, std::vector<uint8_t> &reply);
    uint8_t m_address = 0xFF;
    uint8_t m_resets = 0;

private:
    int Handle(const uint8_t *s, uint32_t size, std::vector<uint8_t> &out);
};

class Mie {
public:
    Mie();
    ~Mie();
    // The firmware (2 KB)
    bool Load(const std::vector<uint8_t> &firmware);
    void Reset();
    JvsInputs inputs;
    Eeprom93C46 eeprom{false};
    // The C++ MIE (mie_native.h) answers the maple frames, and the Z80 and its firmware do not run (the default; the
    // firmware is kept for checks: NAOMICOMP_MIE_FIRMWARE=1, and NAOMICOMP_MIE_SHADOW compares the two)
    bool native = true;
    bool monitor31k = true;

    // --- the maple side ---
    // A frame for the MIE (whole words); its reply comes later, through `onReply`
    void MapleWrite(const uint32_t *data, uint32_t words);
    void MapleReset();
    // A poll's reply in RAM, its controls put to what they are now (MieNative::Refresh; 0 with the firmware)
    uint32_t Refresh(uint32_t *reply, uint32_t most);
    void FreshReply(); // (MieNative::FreshReply; nothing with the firmware)
    // The reply: words, and whether more follows
    void (*onReply)(void *context, const uint32_t *data, uint32_t words, bool partial) = nullptr;
    void *replyContext = nullptr;

    // Runs the MIE up to `cycles` of its own clock (16 MHz)
    void Run(uint64_t until);
    uint64_t Cycles() const {
        return native ? m_clock : m_cpu.cycles;
    }
    static constexpr uint64_t kClock = 16000000;

    void Serialize(Archive &ar);

    // Checks (NAOMICOMP_MIE_SHADOW): the C++ MIE (mie_native.h) run beside the firmware on the same frames, every
    // reply compared; what differs is printed
    void ShadowCheck(const uint32_t *reply, uint32_t words, bool partial);

private:
    struct Bus : Z80Bus {
        Mie &mie;
        explicit Bus(Mie &m)
            : mie(m) {}
        uint8_t Read(uint16_t address) override;
        void Write(uint16_t address, uint8_t value) override;
        uint8_t In(uint16_t port) override;
        void Out(uint16_t port, uint8_t value) override;
    };
    Bus m_bus{*this};
    Z80 m_cpu{m_bus};
    std::array<uint8_t, 0x800> m_rom{};
    std::array<uint8_t, 0x8800> m_ram{}; // 0x7800-0xFFFF
    std::array<uint32_t, 8> m_tbuf{};
    std::array<uint32_t, 8> m_reply{};
    uint32_t m_replySize = 0;
    bool m_replyPartial = false;
    uint32_t m_control = 0;
    uint8_t m_lreg = 0;
    // (the C++ MIE: its own clock, and a reply waiting to be sent)
    std::unique_ptr<class MieNative> m_native;
    uint64_t m_clock = 0, m_nativeDue = UINT64_MAX;
    std::vector<uint32_t> m_nativeReply;
    uint8_t m_gpio[8] = {}, m_gpioDir = 0xFF;
    uint8_t m_irqEnable = 0, m_irqPending = 0, m_mapleIrqLevel = 0xFF;
    uint8_t m_jvsControl = 0, m_jvsDest = 0, m_jvsLcr = 0;
    uint64_t m_timer = UINT64_MAX; // when the reply timer fires (in MIE cycles)
    JvsBoard m_jvs;
    std::vector<uint8_t> m_jvsSend, m_jvsReply; // (the reply kept encoded, as the UART reads it)
    uint32_t m_jvsRead = 0;

    void ControlWrite(unsigned offset, uint8_t value);
    void TimerFired();
    void RaiseIrq(int level);
    void RecalcIrq();
    static uint8_t Acknowledge(void *self);
    uint8_t GpioRead(unsigned port);
    void GpioWrite(unsigned port, uint8_t value);
};

} // namespace naomicomp
