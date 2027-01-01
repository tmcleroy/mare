// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The NAOMI BIOS's part in a running game, in C++ (docs/NATIVE.md, docs/BIOS.md): what the games use of it after it
// hands over to them. So far: its interrupt entry (VBR + 0x600), which saves the CPU's context, calls the handler the
// game put in the BIOS's table for that interrupt, and returns from the exception.
#pragma once

#include "../machine/sh4.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace naomicomp {

class HleBios {
public:
    // Puts the C++ in place of the BIOS's code at its addresses (the BIOS's own stays in RAM, unused). While the real
    // BIOS boots the board, its own code runs; the C++ takes over when the game's code starts (0x0C021000)
    void Install(SH4 &cpu);
    static constexpr uint32_t kGameEntry = 0x0C021000u;

    // The BIOS's interrupt handler table: a handler per interrupt code (INTEVT / 8 bytes in), the BIOS's default (which
    // does nothing) where the game set none
    static constexpr uint32_t kHandlerTable = 0x0C0001C0u;
    static constexpr uint32_t kDefaultHandler = 0x0C001000u;
    // Where its interrupt entry is (VBR, as the BIOS sets it, + 0x600), the stack the handlers run on (a word the BIOS
    // keeps), and a place for the handler to return to (in the BIOS's area, which is not run)
    static constexpr uint32_t kInterruptEntry = 0x0C000600u;
    static constexpr uint32_t kExceptionEntry = 0x0C000100u;
    static constexpr uint32_t kInterruptStackWord = 0x0C00019Cu;
    static constexpr uint32_t kHandlerReturn = 0x0C000700u;
    // The function table's other entries (the C++ boot points them here, a word apart: entry n at kUnprovided + 4n)
    static constexpr uint32_t kUnprovided = 0x0C018800u;
    // The cart (for +0x48: its test program, loaded as its header lists it)
    const struct Cartridge *cart = nullptr;
    // What the board does to start the game again (the C++ boot), when the test program is left
    std::function<void()> reboot;

    uint64_t interrupts = 0; // (checks: how many were taken)
    // The game runs from now on (the C++ boot: no BIOS ran)
    void GameRunning() {
        m_gameStarted = true;
    }

    // The BIOS's coin and credit library (docs/BIOS.md), the eight entries the games call, in C++; at the BIOS's own
    // addresses (its function table at 0x0C018000 points there). With NAOMICOMP_BIOS_SHADOW each runs on the side and
    // the BIOS's own code runs too, and what they leave is compared.
    struct Service {
        uint32_t address;
        bool (*run)(HleBios &bios, SH4 &cpu); // (false: let the BIOS's code run)
        const char *name;
    };
    static const Service kServices[8];
    uint64_t serviceCalls = 0, shadowCompared = 0, shadowDiffered = 0;

    // What it keeps between calls: the registers an interrupt's handler was entered with (a frame can end inside the
    // handler), and whether the game has started. Part of the board's save state (Naomi::Serialize, state version 4)
    template <typename A>
    void Serialize(A &ar) {
        ar.Pod(m_saved);
        ar.Pod(m_inHandler);
        ar.Pod(m_gameStarted);
    }

private:
    struct Context {
        std::array<uint32_t, 16> R{};
        std::array<uint32_t, 8> bank{};
        uint32_t PR = 0, GBR = 0, MACH = 0, MACL = 0, FPSCR = 0, FPUL = 0;
        std::array<uint32_t, 16> fr{}, xf{};
    } m_saved;
    bool m_inHandler = false;

    bool m_gameStarted = false;
    bool m_shadow = false;
    // (a shadow comparison waiting for the BIOS's code to return to `returnTo`)
    struct Pending {
        bool waiting = false;
        uint32_t returnTo = 0;
        const char *name = "";
        bool checkResult = false;
        uint32_t result = 0;
        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> after; // (address, bytes the C++ left there)
    } m_pending;
    static bool ServiceCall(SH4 &cpu, void *self);
    static bool ServiceReturned(SH4 &cpu, void *self);
    static bool Interrupt(SH4 &cpu, void *self);
    static bool Exception(SH4 &cpu, void *self);
    bool Dispatch(SH4 &cpu, uint32_t event);
    static bool HandlerReturned(SH4 &cpu, void *self);
    static bool GameStarts(SH4 &cpu, void *self);
    static bool Unprovided(SH4 &cpu, void *self);
    void Restore(SH4 &cpu);
};

} // namespace naomicomp
