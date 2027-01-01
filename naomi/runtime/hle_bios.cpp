// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The BIOS's part in a running game, in C++ (hle_bios.h). Written from what the BIOS is seen to do (docs/NATIVE.md),
// not from its code.
#include "hle_bios.h"

#include "../machine/naomi.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

void HleBios::Install(SH4 &cpu) {
    cpu.SetNativeCall(kInterruptEntry, Interrupt, this);
    cpu.SetNativeCall(kExceptionEntry, Exception, this);
    cpu.SetNativeCall(kHandlerReturn, HandlerReturned, this);
    cpu.SetNativeCall(kGameEntry, GameStarts, this);
    m_shadow = getenv("NAOMICOMP_BIOS_SHADOW") != nullptr;
    for (const Service &s : kServices) {
        cpu.SetNativeCall(s.address, ServiceCall, this);
    }
    for (uint32_t i = 0; i < 26; i++) {
        cpu.SetNativeCall(kUnprovided + 4 * i, Unprovided, this);
    }
}

bool HleBios::Unprovided(SH4 &cpu, void *self) {
    HleBios &b = *static_cast<HleBios *>(self);
    const uint32_t entry = (cpu.PC & 0x1FFFFFFFu) - kUnprovided;
    if (const std::vector<uint8_t> rom = entry == 0x48 && b.cart ? b.cart->Header() : std::vector<uint8_t>(); !rom.empty()) {
        // The operator's test switch: the BIOS would show its menu; here the cart's own test program (the game's
        // settings) starts at once, loaded as the header lists it (0x3C0: offset, RAM address, length; entry at 0x424)
        auto word = [&](size_t o) {
            uint32_t v = 0;
            std::memcpy(&v, &rom[o], 4);
            return v;
        };
        for (size_t at = 0x3C0; at + 12 <= 0x420 && word(at) != 0xFFFFFFFFu; at += 12) {
            const uint32_t from = word(at), to = word(at + 4), length = word(at + 8);
            std::vector<uint8_t> program(length);
            if (!b.cart->Load(from, program.data(), length)) {
                continue;
            }
            for (uint32_t i = 0; i < length; i++) {
                cpu.Write8(to + i, program[i]);
            }
        }
        fprintf(stderr, "bios: the test switch: the cart's test program at %08X\n", word(0x424));
        cpu.SetSR(0x60000001);
        cpu.R[15] = 0x0CC00000u;
        cpu.PC = word(0x424);
        return true;
    }
    static uint32_t told = 0;
    if (!(told & (1u << (entry / 4)))) {
        told |= 1u << (entry / 4);
        fprintf(stderr, "bios: entry +0x%02X called (pc %08X, pr %08X): not provided, returns 0\n", entry, cpu.PC, cpu.PR);
    }
    cpu.R[0] = 0;
    cpu.PC = cpu.PR;
    return true;
}

bool HleBios::GameStarts(SH4 &, void *self) {
    static_cast<HleBios *>(self)->m_gameStarted = true;
    return false; // (the game's code runs)
}

bool HleBios::Interrupt(SH4 &cpu, void *self) {
    return static_cast<HleBios *>(self)->Dispatch(cpu, cpu.InterruptEvent());
}

// (a trapa or an illegal instruction: the BIOS's entry for these, 0x0C001CB4, reads EXPEVT where the interrupts' reads
// INTEVT, and is the same from there: the same table of handlers, and back to the program where there is none)
bool HleBios::Exception(SH4 &cpu, void *self) {
    return static_cast<HleBios *>(self)->Dispatch(cpu, cpu.ExceptionEvent());
}

bool HleBios::Dispatch(SH4 &cpu, uint32_t event) {
    HleBios &b = *this;
    if (!b.m_gameStarted) {
        return false; // (the BIOS still booting: its own code)
    }
    b.interrupts++;
    // (the interrupted program's whole context, as the BIOS keeps it)
    Context &c = b.m_saved;
    c.R = cpu.R;
    c.bank = cpu.bank;
    c.PR = cpu.PR;
    c.GBR = cpu.GBR;
    c.MACH = cpu.MACH;
    c.MACL = cpu.MACL;
    c.FPSCR = cpu.FPSCR;
    c.FPUL = cpu.FPUL;
    c.fr = cpu.fr;
    c.xf = cpu.xf;
    const uint32_t handler = cpu.Read32(kHandlerTable + (event >> 3));
    if (handler == 0 || (handler & 0x1FFFFFFFu) == kDefaultHandler) {
        b.Restore(cpu);
        return true;
    }
    // The handler is called as the BIOS calls it: on the BIOS's interrupt stack, FPSCR with SZ set and FR clear (as
    // its context saving leaves it), returning to us
    b.m_inHandler = true;
    cpu.SetFPSCR((c.FPSCR | 0x00100000u) & ~0x00200000u);
    cpu.R[15] = cpu.Read32(kInterruptStackWord);
    cpu.PR = kHandlerReturn | 0x80000000u;
    cpu.PC = handler;
    return true;
}

bool HleBios::HandlerReturned(SH4 &cpu, void *self) {
    HleBios &b = *static_cast<HleBios *>(self);
    if (!b.m_inHandler) {
        return false; // (not reached otherwise)
    }
    b.m_inHandler = false;
    b.Restore(cpu);
    return true;
}

void HleBios::Restore(SH4 &cpu) {
    const Context &c = m_saved;
    cpu.SetFPSCR(c.FPSCR);
    cpu.fr = c.fr;
    cpu.xf = c.xf;
    cpu.FPUL = c.FPUL;
    cpu.R = c.R;
    cpu.bank = c.bank;
    cpu.PR = c.PR;
    cpu.GBR = c.GBR;
    cpu.MACH = c.MACH;
    cpu.MACL = c.MACL;
    // (the return from the exception)
    cpu.PC = cpu.SPC;
    cpu.SetSR(cpu.SSR);
}

} // namespace naomicomp

// ---------------------------------------------------------------------------------------------------------
// The coin and credit library (docs/BIOS.md has the structs and what each entry does)

namespace naomicomp {

namespace {
    // The structs' fields (byte offsets)
    enum Settings : uint32_t { kLimit = 0x00, kPlayers = 0x04, kChute = 0x08, kFree = 0x0C, kSetting = 0x10, kCost = 0x14,
                               kChute1 = 0x34, kChute2 = 0x38, kBonus = 0x3C, kPerCredit = 0x40, kSettingsSize = 0x44 };
    enum State : uint32_t { kSequence = 0x00, kCredits = 0x10, kCoins = 0x20, kBonusCoins = 0x30, kCoinsIn = 0x40, kServiceCount = 0x50,
                            kServiceHold = 0x54, kMeter = 0x64, kEvents = 0x74, kEventWrite = 0xB4, kEventRead = 0xB8, kCountCopy = 0xBC,
                            kSwitches = 0xCC, kSwitchesBefore = 0xD0, kPressed = 0xD4, kReleased = 0xD8, kStateSize = 0xDC };
    // The BIOS's globals
    constexpr uint32_t kRegionLimits = 0x0C019E34u, kServiceMode = 0x0C019E54u, kServiceGiven = 0x0C019E58u;
    constexpr uint32_t kSettingsCopy = 0x0C01F000u, kBlock20 = 0x0C01F100u, kRecordPointer = 0x0C01FF04u;
    constexpr uint32_t kDisplaySize = 0x14, kRecordSize = 0x40;

    struct Mem {
        SH4 &cpu;
        uint32_t operator()(uint32_t a) const {
            return cpu.Read32(a);
        }
        void set(uint32_t a, uint32_t v) const {
            cpu.Write32(a, v);
        }
        void add(uint32_t a, uint32_t v) const {
            cpu.Write32(a, cpu.Read32(a) + v);
        }
        void byte(uint32_t a, uint32_t v) const {
            cpu.Write8(a, static_cast<uint8_t>(v));
        }
    };

    void Event(Mem m, uint32_t state, uint32_t e) {
        const uint32_t write = m(state + kEventWrite), read = m(state + kEventRead);
        if (((write + 1) & 15) != read) {
            m.set(state + kEvents + 4 * write, e);
            m.set(state + kEventWrite, (write + 1) & 15);
        }
    }

    // One coin for player p from chute c: the credits it makes
    uint32_t CountCoin(Mem m, uint32_t settings, uint32_t state, uint32_t p, uint32_t c, bool individual) {
        m.set(state + kServiceCount, 0);
        if (individual && m(kServiceMode)) {
            m.set(kServiceGiven + 4 * p, 0);
        }
        uint32_t added = 0;
        const uint32_t limit = m(settings + kLimit);
        if (m(state + kCredits + 4 * p) < limit && !m(settings + kFree)) {
            const uint32_t multiplier = m(settings + (c == 0 ? kChute1 : kChute2));
            m.add(state + kCoins + 4 * p, multiplier);
            if (const uint32_t adder = m(settings + kBonus)) {
                m.add(state + kBonusCoins + 4 * p, multiplier);
                while (m(state + kBonusCoins + 4 * p) >= adder) {
                    m.set(state + kBonusCoins + 4 * p, m(state + kBonusCoins + 4 * p) - adder);
                    m.add(state + kCoins + 4 * p, 1);
                }
            }
            const uint32_t perCredit = m(settings + kPerCredit);
            while (perCredit && m(state + kCoins + 4 * p) >= perCredit) {
                m.add(state + kCredits + 4 * p, 1);
                added++;
                if (m(state + kCredits + 4 * p) >= limit) {
                    m.set(state + kCoins + 4 * p, 0);
                    m.set(state + kBonusCoins + 4 * p, 0);
                    break;
                }
                m.set(state + kCoins + 4 * p, m(state + kCoins + 4 * p) - perCredit);
            }
        }
        Event(m, state, added ? 2 : 1);
        const uint32_t meter = individual ? 0 : (m(settings + kChute1) == m(settings + kChute2) ? 0 : c);
        m.add(state + kMeter + 4 * meter, 1);
        return added;
    }

    // +0x20: the credit display
    void Display(Mem m, uint32_t settings, uint32_t state, uint32_t display) {
        const uint32_t players = m(settings + kPlayers) + 1;
        const bool common = m(settings + kChute) == 0, free = m(settings + kFree) != 0;
        const uint32_t perCredit = m(settings + kPerCredit) & 0xFF;
        if (common) {
            m.byte(display + 0, m(state + kCredits));
            m.byte(display + 1, m(state + kCoins));
            m.byte(display + 2, perCredit);
        }
        for (uint32_t p = 0; p < players && p < 4; p++) {
            const uint32_t pool = common ? 0 : p;
            if (!common) {
                m.byte(display + 4 * p + 0, m(state + kCredits + 4 * p));
                m.byte(display + 4 * p + 1, m(state + kCoins + 4 * p));
                m.byte(display + 4 * p + 2, perCredit);
            }
            const uint32_t credits = m(state + kCredits + 4 * pool), coins = m(state + kCoins + 4 * pool);
            const uint32_t cost = m(settings + kCost + 4 * (m(state + kSequence + 4 * p) & 7));
            const uint32_t status = free ? 2 : (credits == 0 && coins == 0) ? 0 : credits >= cost ? 2 : 1;
            m.byte(display + 4 * p + 3, status);
        }
    }

    // The common and individual coin code: whether anything was counted
    bool Coins(Mem m, uint32_t settings, uint32_t state, uint32_t service, uint32_t record, bool individual) {
        bool counted = false;
        uint32_t fromCoins = 0, fromService = 0;
        const uint32_t players = individual ? std::min<uint32_t>(m(settings + kPlayers) + 1, 4) : 4;
        for (uint32_t n = 0; n < players; n++) {
            if (static_cast<int32_t>(m(state + kCoinsIn + 4 * n)) > 0) {
                m.set(state + kCoinsIn + 4 * n, m(state + kCoinsIn + 4 * n) - 1);
                if (!individual) {
                    m.set(kServiceGiven + 4 * n, 0);
                }
                fromCoins += CountCoin(m, settings, state, individual ? n : 0, individual ? 0 : (n & 1), individual);
                m.add(record + 0x30, 1);
                m.add(record + 0x20 + 4 * n, 1);
                counted = true;
            }
        }
        const uint32_t limit = m(settings + kLimit);
        const bool free = m(settings + kFree) != 0;
        if (service) {
            if (individual && m(kServiceMode)) {
                for (uint32_t p = 0; p < players; p++) {
                    if ((service >> p) & 1 && m(kServiceGiven + 4 * p) < 9 && m(state + kCredits + 4 * p) < limit && !free) {
                        m.add(kServiceGiven + 4 * p, 1);
                        m.add(state + kCredits + 4 * p, 1);
                        if (m(state + kCredits + 4 * p) >= limit) {
                            m.set(state + kCoins + 4 * p, 0);
                        }
                        m.set(state + kBonusCoins + 4 * p, 0);
                        Event(m, state, 2);
                        fromService++;
                        counted = true;
                    }
                }
            } else if (m(state + kServiceCount) < 9) {
                const uint32_t to = individual ? players : 1;
                bool any = false;
                for (uint32_t p = 0; p < to; p++) {
                    if (m(state + kCredits + 4 * p) < limit && !free) {
                        m.add(state + kCredits + 4 * p, 1);
                        if (m(state + kCredits + 4 * p) >= limit) {
                            m.set(state + kCoins + 4 * p, 0);
                        }
                        m.set(state + kBonusCoins + 4 * p, 0);
                        Event(m, state, 2);
                        fromService++;
                        any = true;
                    }
                }
                if (any || m(state + kCredits) < limit) {
                    m.add(state + kServiceCount, 1);
                }
                counted = counted || any;
            }
        }
        m.add(record + 0x38, fromService);
        m.add(record + 0x34, fromCoins);
        m.add(record + 0x3C, fromService + fromCoins);
        return counted;
    }
} // namespace

namespace {
    bool Return(SH4 &cpu) {
        cpu.PC = cpu.PR;
        return true;
    }

    // +0x10: check the coin settings
    bool CheckSettings(HleBios &, SH4 &cpu) {
        Mem m{cpu};
        const uint32_t s = cpu.R[4];
        uint32_t bad = 0;
        m.set(s + kFree, m(s + kSetting) == 26 ? 1 : 0);
        if (m(s + kSetting) >= 28) {
            bad |= 1;
        }
        const uint32_t region = m(kBlock20);
        if (region < 8) {
            m.set(s + kLimit, m(kRegionLimits + 4 * region));
        }
        auto range = [&](uint32_t off, uint32_t lo, uint32_t hi, unsigned bit) {
            const uint32_t v = m(s + off);
            if (v < lo || v > hi) {
                bad |= 1u << bit;
            }
        };
        range(kLimit, 9, 24, 1);
        range(kPlayers, 0, 3, 2);
        range(kChute, 0, 1, 3);
        range(kFree, 0, 1, 4);
        range(kChute1, 1, 9, 5);
        range(kChute2, 1, 9, 6);
        range(kBonus, 0, 9, 7);
        range(kPerCredit, 1, 9, 8);
        for (unsigned i = 0; i < 8; i++) {
            range(kCost + 4 * i, 1, 5, 9 + i);
        }
        if (bad) {
            const uint32_t defaults[17] = {9, 1, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1};
            for (unsigned i = 0; i < 17; i++) {
                m.set(s + 4 * i, defaults[i]);
            }
        }
        cpu.R[0] = bad;
        return Return(cpu);
    }

    // +0x18: start the credit state
    bool StartCredits(HleBios &, SH4 &cpu) {
        Mem m{cpu};
        const uint32_t state = cpu.R[5], record = cpu.R[6], display = cpu.R[7];
        m.set(kRecordPointer, record);
        m.set(kServiceMode, (m(0xA020000Cu) == 1 && m(0xA0200104u) == 1) ? 1 : 0);
        for (uint32_t off : {kServiceCount, kEventWrite, kEventRead, kSwitches, kSwitchesBefore, kPressed, kReleased}) {
            m.set(state + off, 0);
        }
        for (uint32_t p = 0; p < 4; p++) {
            m.set(state + kCredits + 4 * p, m(record + 4 * p));
            for (uint32_t off : {kSequence, kCoins, kBonusCoins, kCoinsIn, kMeter, kServiceHold, kCountCopy}) {
                m.set(state + off + 4 * p, 0);
            }
            m.set(kServiceGiven + 4 * p, 0);
        }
        const uint32_t settings = cpu.R[4];
        m.byte(display + 0x10, m(settings + kPlayers) | (m(settings + kChute) ? 0x80 : 0));
        m.byte(display + 0x11, m(settings + kFree));
        m.byte(display + 0x12, 2);
        m.byte(display + 0x13, 1);
        cpu.R[0] = 1;
        return Return(cpu);
    }

    // +0x1C: clamp four words to a limit
    bool Clamp(HleBios &, SH4 &cpu) {
        Mem m{cpu};
        uint32_t changed = 0;
        for (uint32_t i = 0; i < 4; i++) {
            if (m(cpu.R[5] + 4 * i) > cpu.R[4]) {
                m.set(cpu.R[5] + 4 * i, cpu.R[4]);
                changed++;
            }
        }
        cpu.R[0] = changed;
        return Return(cpu);
    }

    // +0x20: the credit display
    bool FillDisplay(HleBios &, SH4 &cpu) {
        Display(Mem{cpu}, cpu.R[4], cpu.R[5], cpu.R[6]);
        return Return(cpu);
    }

    // +0x24: the coin and credit update (every frame)
    bool Update(HleBios &, SH4 &cpu) {
        Mem m{cpu};
        const uint32_t settings = cpu.R[4], state = cpu.R[5], display = cpu.R[6], switches = cpu.R[7];
        const uint32_t counts = m(cpu.R[15]), record = m(cpu.R[15] + 4);
        uint32_t before[4];
        for (uint32_t p = 0; p < 4; p++) {
            before[p] = m(state + kCredits + 4 * p);
        }
        const uint32_t was = m(state + kSwitches);
        m.set(state + kSwitchesBefore, was);
        m.set(state + kSwitches, switches);
        m.set(state + kPressed, switches & ~was);
        m.set(state + kReleased, was & ~switches);
        uint32_t service = 0;
        for (uint32_t n = 0; n < 4; n++) {
            m.set(state + kCoinsIn + 4 * n, 0);
            m.set(state + kCountCopy + 4 * n, m(counts + 4 * n));
            uint32_t hold = m(state + kServiceHold + 4 * n);
            const uint32_t bit = 1u << (4 + n);
            if (hold == 0) {
                hold = (switches & ~was & bit) ? 1 : 0;
            } else if (switches & bit) {
                if (++hold >= 7) {
                    hold = 0;
                    service |= 1u << n;
                }
            } else {
                hold = 0;
            }
            m.set(state + kServiceHold + 4 * n, hold);
        }
        const bool individual = m(settings + kChute) != 0;
        const uint32_t chutes = individual ? std::min<uint32_t>(m(settings + kPlayers) + 1, 4) : 4;
        for (uint32_t n = 0; n < chutes; n++) {
            m.set(state + kCoinsIn + 4 * n, (((was & ~switches) >> n) & 1) + m(counts + 4 * n));
        }
        const bool counted = Coins(m, settings, state, service, record, individual);
        if (counted) {
            for (uint32_t p = 0; p < 4; p++) {
                const uint32_t now = m(state + kCredits + 4 * p);
                m.set(record + 4 * p, now);
                m.add(record + 0x10 + 4 * p, now - before[p]);
            }
        }
        Display(m, settings, state, display);
        for (uint32_t n = 0; n < 4; n++) {
            m.set(state + kCountCopy + 4 * n, 0);
        }
        cpu.R[0] = counted ? 1 : 0;
        return Return(cpu);
    }

    // +0x28, +0x2C: copy the BIOS's blocks out
    bool CopyBlock20(HleBios &, SH4 &cpu) {
        for (uint32_t i = 0; i < 20; i++) {
            cpu.Write8(cpu.R[4] + i, cpu.Read8(kBlock20 + i));
        }
        return Return(cpu);
    }
    bool CopySettings(HleBios &, SH4 &cpu) {
        for (uint32_t i = 0; i < kSettingsSize; i++) {
            cpu.Write8(cpu.R[4] + i, cpu.Read8(kSettingsCopy + i));
        }
        return Return(cpu);
    }
    // +0x34: the per-player service credit mode
    bool ServiceMode(HleBios &, SH4 &cpu) {
        cpu.Write32(kServiceMode, cpu.R[4] == 1 ? 1 : 0);
        return Return(cpu);
    }
} // namespace

const HleBios::Service HleBios::kServices[8] = {
    {0x0C018436u, CheckSettings, "+0x10 check settings"}, {0x0C01862Cu, StartCredits, "+0x18 start credits"},
    {0x0C0185DCu, Clamp, "+0x1C clamp"},                  {0x0C01874Eu, FillDisplay, "+0x20 display"},
    {0x0C018E4Cu, Update, "+0x24 update"},                {0x0C0183A4u, CopyBlock20, "+0x28 copy block"},
    {0x0C0183BCu, CopySettings, "+0x2C copy settings"},   {0x0C01840Au, ServiceMode, "+0x34 service mode"},
};

} // namespace naomicomp

namespace naomicomp {

namespace {
    // The memory each entry may change (address, bytes) and whether its r0 matters, for the shadow comparison
    std::vector<std::pair<uint32_t, uint32_t>> Touched(uint32_t entry, SH4 &cpu, bool &result) {
        result = false;
        switch (entry) {
        case 0x0C018436u: result = true; return {{cpu.R[4], 0x44}};
        case 0x0C01862Cu: result = true; return {{cpu.R[5], 0xDC}, {cpu.R[7] + 0x10, 4}, {0x0C01FF04u, 4}, {0x0C019E54u, 4}, {0x0C019E58u, 16}};
        case 0x0C0185DCu: result = true; return {{cpu.R[5], 16}};
        case 0x0C01874Eu: return {{cpu.R[6], 0x14}};
        case 0x0C018E4Cu: result = true; return {{cpu.R[5], 0xDC}, {cpu.R[6], 0x14}, {cpu.Read32(cpu.R[15] + 4), 0x40}, {0x0C019E58u, 16}};
        case 0x0C0183A4u: return {{cpu.R[4], 20}};
        case 0x0C0183BCu: return {{cpu.R[4], 0x44}};
        case 0x0C01840Au: return {{0x0C019E54u, 4}};
        default: return {};
        }
    }
    std::vector<uint8_t> Bytes(SH4 &cpu, uint32_t a, uint32_t n) {
        std::vector<uint8_t> b(n);
        for (uint32_t i = 0; i < n; i++) {
            b[i] = cpu.Read8(a + i);
        }
        return b;
    }
    void Put(SH4 &cpu, uint32_t a, const std::vector<uint8_t> &b) {
        for (uint32_t i = 0; i < b.size(); i++) {
            cpu.Write8(a + i, b[i]);
        }
    }
} // namespace

bool HleBios::ServiceCall(SH4 &cpu, void *self) {
    HleBios &b = *static_cast<HleBios *>(self);
    if (!b.m_gameStarted) {
        return false; // (the BIOS's own boot program calls these too: its code)
    }
    const uint32_t entry = cpu.PC & 0x1FFFFFFFu;
    const Service *service = nullptr;
    for (const Service &s : kServices) {
        if (s.address == entry) {
            service = &s;
        }
    }
    if (!service) {
        return false;
    }
    b.serviceCalls++;
    if (!b.m_shadow) {
        return service->run(b, cpu);
    }
    // Shadow: the C++ runs, what it leaves is kept, everything is put back, and the BIOS's code runs to be compared
    bool result = false;
    const auto touched = Touched(entry, cpu, result);
    std::vector<std::vector<uint8_t>> saved;
    for (const auto &[a, n] : touched) {
        saved.push_back(Bytes(cpu, a, n));
    }
    const std::array<uint32_t, 16> regs = cpu.R;
    const uint32_t pc = cpu.PC, pr = cpu.PR;
    service->run(b, cpu);
    Pending &p = b.m_pending;
    p.after.clear();
    for (const auto &[a, n] : touched) {
        p.after.emplace_back(a, Bytes(cpu, a, n));
    }
    p.result = cpu.R[0];
    p.checkResult = result;
    p.name = service->name;
    p.returnTo = pr & 0x1FFFFFFFu;
    p.waiting = true;
    for (size_t i = 0; i < touched.size(); i++) {
        Put(cpu, touched[i].first, saved[i]);
    }
    cpu.R = regs;
    cpu.PC = pc;
    cpu.PR = pr;
    cpu.SetNativeCall(pr, ServiceReturned, &b);
    return false;
}

bool HleBios::ServiceReturned(SH4 &cpu, void *self) {
    HleBios &b = *static_cast<HleBios *>(self);
    Pending &p = b.m_pending;
    if (!p.waiting || (cpu.PC & 0x1FFFFFFFu) != p.returnTo) {
        return false;
    }
    p.waiting = false;
    b.shadowCompared++;
    bool same = !p.checkResult || cpu.R[0] == p.result;
    for (const auto &[a, bytes] : p.after) {
        same = same && Bytes(cpu, a, static_cast<uint32_t>(bytes.size())) == bytes;
    }
    if (!same && b.shadowDiffered++ < 30) {
        fprintf(stderr, "bios shadow: %s differs (r0 BIOS %08X, C++ %08X)\n", p.name, cpu.R[0], p.result);
        for (const auto &[a, bytes] : p.after) {
            const std::vector<uint8_t> real = Bytes(cpu, a, static_cast<uint32_t>(bytes.size()));
            for (size_t i = 0; i < bytes.size(); i++) {
                if (real[i] != bytes[i]) {
                    fprintf(stderr, "   %08X: BIOS %02X, C++ %02X\n", static_cast<unsigned>(a + i), real[i], bytes[i]);
                }
            }
        }
    }
    if (b.shadowCompared % 1000 == 0) {
        fprintf(stderr, "bios shadow: %llu calls compared, %llu differed\n", static_cast<unsigned long long>(b.shadowCompared),
                static_cast<unsigned long long>(b.shadowDiffered));
    }
    return false;
}

} // namespace naomicomp
