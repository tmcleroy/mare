// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "ops.h"
#include "../ops.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstring>

namespace mare {
namespace {
enum : uint8_t { kAdControl = 0x1E, kAdSweep = 0x1F, kStart = 0x40, kUpDown = 0x44, kTimers = 0x46, kModes = 0x56, kProcessor = 0x5E, kControls = 0x70 };
constexpr uint8_t kRequest = 8;
// Which source each of the control registers from 70 on is of: they are in another order than the vectors
//                                  A-D U0t U0r U1t U1r A0  A1  A2  A3 A4 B0 B1 B2 I0  I1  I2
constexpr uint8_t kSourceOf[16] = {0, 3, 4, 1, 2, 12, 11, 10, 9, 8, 7, 6, 5, 15, 14, 13};
constexpr uint32_t kVectors = 0xFFD6; // (the converter's, and the rest above it in their order)
} // namespace

void M37702::Reset() {
    m_native = kM37702Program.For([this](uint32_t a) { return Peek8(a); });
    m_a = m_b = m_x = m_y = m_dpr = m_pg = m_dt = 0;
    m_s = 0x1FF;
    m_ps = kI;
    m_ipl = 0;
    m_waiting = m_stopped = false;
    m_queue = m_idle = 0;
    m_sampled = 0;
    memset(m_ram, 0, sizeof m_ram);
    memset(m_registers, 0, sizeof m_registers);
    memset(m_control, 0, sizeof m_control);
    m_registers[kAdSweep] = 3;
    for (Timer &t : m_timer) {
        t = {};
    }
    m_adAt = m_next = kNever;
    m_pc = static_cast<uint32_t>(rom[0x3FFE] | rom[0x3FFF] << 8);
}

void M37702::Serialize(Archive &ar) {
    ar.Pod(cycles);
    for (uint32_t *r : {&m_a, &m_b, &m_x, &m_y, &m_s, &m_dpr, &m_pc, &m_pg, &m_dt}) {
        ar.Pod(*r);
    }
    ar.Pod(m_ps);
    ar.Pod(m_ipl);
    ar.Pod(m_waiting);
    ar.Pod(m_stopped);
    ar.Pod(m_queue);
    ar.Pod(m_idle);
    ar.Pod(m_sampled);
    ar.Pod(m_ram);
    ar.Pod(m_registers);
    ar.Pod(m_control);
    for (Timer &t : m_timer) {
        ar.Pod(t.reload);
        ar.Pod(t.count);
        ar.Pod(t.from);
        ar.Pod(t.at);
        ar.Pod(t.fresh);
    }
    ar.Pod(m_adAt);
    ar.Pod(m_next);
}

// --- Its own parts ---

int M37702::Scale(int timer) const {
    static constexpr int kScale[4] = {1, 8, 32, 256}; // (the crystal's over 2, 16, 64 and 512)
    return kScale[m_registers[kModes + timer] >> 6];
}

// (what counts pulses on a pin has none here: nothing turns)
bool M37702::Counts(int timer) const {
    return (m_registers[kStart] >> timer & 1) && (m_registers[kModes + timer] & 3) == 0;
}

void M37702::StartTimer(int timer) {
    Timer &t = m_timer[timer];
    t.at = kNever;
    if (Counts(timer)) {
        const uint64_t scale = static_cast<uint64_t>(Scale(timer));
        t.from = cycles / scale;
        t.at = (t.from + t.count + 1) * scale;
    }
    Next();
}

uint16_t M37702::TimerCount(int timer) const {
    const Timer &t = m_timer[timer];
    if (t.at == kNever) {
        return t.count;
    }
    const uint64_t gone = cycles / static_cast<uint64_t>(Scale(timer)) - t.from;
    if (gone == 0 && !t.fresh) {
        return 0xFFFF; // (as it has just run out)
    }
    return static_cast<uint16_t>(t.count - std::min<uint64_t>(gone, t.count));
}

void M37702::StartAd() {
    const uint8_t control = m_registers[kAdControl];
    m_adAt = control & 0x40 ? cycles + 57 * (control & 0x80 ? 2 : 4) : kNever;
    if ((control & 0x50) == 0x50) { // (a sweep starts at the first)
        m_registers[kAdControl] &= 0xF8;
    }
    Next();
}

void M37702::Next() {
    m_next = m_adAt;
    for (const Timer &t : m_timer) {
        m_next = std::min(m_next, t.at);
    }
}

void M37702::Events() {
    for (int i = 0; i < 8; i++) {
        Timer &t = m_timer[i];
        while (t.at <= cycles) {
            const uint64_t scale = static_cast<uint64_t>(Scale(i));
            m_control[kA0 - i] |= kRequest;
            t.from = t.at / scale;
            t.count = t.reload;
            t.fresh = false;
            t.at += (uint64_t{t.reload} + 1) * scale;
        }
    }
    while (m_adAt <= cycles) {
        uint8_t &control = m_registers[kAdControl];
        const int pin = control & 7;
        const bool repeats = control & 8, sweeps = control & 0x10, last = pin == (m_registers[kAdSweep] & 3) * 2 + 1;
        m_registers[0x20 + pin * 2] = m_bus.Analog(pin);
        if (sweeps) {
            control = static_cast<uint8_t>((control & 0xF8) | (last ? 0 : pin + 1));
        }
        if (repeats || (sweeps && !last)) {
            m_adAt += 57 * (control & 0x80 ? 2 : 4);
        } else {
            m_adAt = kNever;
            control &= 0xBF;
            m_control[kAd] |= kRequest;
        }
    }
    Next();
}

void M37702::Interrupt(Line line) {
    m_control[static_cast<int>(kPin0) - static_cast<int>(line)] |= kRequest;
}

uint8_t M37702::Inside8(uint32_t a) {
    if (a >= 0x80) {
        return m_ram[a - 0x80];
    }
    if (a >= kControls) {
        return m_control[kSourceOf[a - kControls]];
    }
    if (a >= kTimers && a < kModes) {
        return static_cast<uint8_t>(TimerCount(static_cast<int>(a - kTimers) >> 1) >> ((a & 1) * 8));
    }
    if (a >= 2 && a <= 0x14) { // (the ports: what goes out as it was put, and 1s for what comes in)
        static constexpr uint8_t kDirection[0x13] = {4, 5, 0, 0, 8, 9, 0, 0, 12, 13, 0, 0, 16, 17, 0, 0, 20, 0, 0};
        const uint8_t d = kDirection[a - 2];
        return d ? static_cast<uint8_t>((m_registers[a] & m_registers[d]) | ~m_registers[d]) : m_registers[a];
    }
    return m_registers[a];
}

void M37702::SetInside8(uint32_t a, uint8_t v) {
    if (a >= 0x80) {
        m_ram[a - 0x80] = v;
        return;
    }
    if (a >= kControls) {
        m_control[kSourceOf[a - kControls]] = v & (a >= 0x7D ? 0x3F : 0x0F);
        return;
    }
    if (a >= 0x20 && a < 0x30) {
        return;
    }
    if (a >= kTimers && a < kModes) {
        const int i = static_cast<int>(a - kTimers) >> 1;
        Timer &t = m_timer[i];
        t.reload = static_cast<uint16_t>(a & 1 ? (t.reload & 0xFF) | v << 8 : (t.reload & 0xFF00) | v);
        if (t.at == kNever) { // (while it runs, only what it starts at again)
            t.count = t.reload;
            t.fresh = true;
        }
        return;
    }
    uint16_t counts[8];
    for (int i = 0; i < 8; i++) {
        counts[i] = TimerCount(i);
    }
    const bool same = m_registers[a] == v;
    m_registers[a] = v;
    if (a == kStart || (a >= kModes && a < kProcessor)) {
        for (int i = 0; i < 8; i++) {
            const bool ran = m_timer[i].at != kNever, runs = Counts(i);
            if (ran && (!runs || (a == kModes + static_cast<uint32_t>(i) && !same))) { // (it stops, or goes on another way)
                m_timer[i].count = counts[i];
                m_timer[i].fresh = true;
                StartTimer(i);
            } else if (!ran && runs) {
                StartTimer(i);
            }
        }
    } else if (a == kAdControl) {
        StartAd();
    }
}

// --- Memory ---

// Both buses are 16 bits wide and take two cycles for one read; a half word at an odd address takes two of them. Outside it
// is a cycle more, unless the program set that off
void M37702::Time(uint32_t a, bool byte) {
    const int wait = (a >= 0x280 && (a < 0xC000 || a >= 0x10000) && !(m_registers[kProcessor] & 4)) ? 1 : 0;
    const int more = !byte && (a & 1) ? 2 + 2 * wait : wait;
    m_data += 2 + more;
    m_more += more;
}

uint8_t M37702::Peek8(uint32_t a) {
    if (a >= 0xC000 && a < 0x10000) {
        return rom[a & 0x3FFF];
    }
    if (a >= 0x80000 && a < 0x100000) {
        return program[(a - 0x80000) % programSize];
    }
    return a < 0x280 ? Inside8(a) : m_bus.Read8(a);
}

uint32_t M37702::Read(uint32_t a, bool byte) {
    a &= 0xFFFFFF;
    Time(a, byte);
    if (byte) {
        return Peek8(a);
    }
    if (!(a & 1) && ((a >= 0x280 && a < 0xC000) || a >= 0x100000)) {
        return m_bus.Read16(a);
    }
    const uint32_t low = Peek8(a);
    return low | static_cast<uint32_t>(Peek8((a + 1) & 0xFFFFFF)) << 8;
}

void M37702::Write(uint32_t a, uint32_t v, bool byte) {
    a &= 0xFFFFFF;
    Time(a, byte);
    if (a < 0x280) {
        SetInside8(a, static_cast<uint8_t>(v));
        if (!byte) {
            Write(a + 1, v >> 8, true);
            m_data -= 2; // (one access, not two)
        }
    } else if (byte) {
        m_bus.Write8(a, static_cast<uint8_t>(v));
    } else if (a & 1) {
        m_bus.Write8(a, static_cast<uint8_t>(v));
        m_bus.Write8((a + 1) & 0xFFFFFF, static_cast<uint8_t>(v >> 8));
    } else {
        m_bus.Write16(a, static_cast<uint16_t>(v));
    }
}

void M37702::Push8(uint32_t v) {
    Write(m_s, v & 0xFF, true);
    m_s = (m_s - 1) & 0xFFFF;
}

void M37702::Push16(uint32_t v) {
    Write((m_s - 1) & 0xFFFF, v & 0xFFFF, false);
    m_s = (m_s - 2) & 0xFFFF;
}

uint32_t M37702::Pull8() {
    m_s = (m_s + 1) & 0xFFFF;
    return Read(m_s, true);
}

uint32_t M37702::Pull16() {
    const uint32_t v = Read((m_s + 1) & 0xFFFF, false);
    m_s = (m_s + 2) & 0xFFFF;
    return v;
}

// --- Its instructions: each gives back the cycles of the manual's table ---

void M37702::Add(uint32_t &a, uint32_t v, bool byte) {
    const uint32_t mask = byte ? 0xFF : 0xFFFF, top = byte ? 0x80 : 0x8000, was = a & mask;
    uint32_t sum = was + v + (m_ps & kC);
    if (m_ps & kDec) {
        sum = 0;
        uint32_t carry = m_ps & kC;
        for (int shift = 0; shift < (byte ? 8 : 16); shift += 4) {
            uint32_t digit = (was >> shift & 15) + (v >> shift & 15) + carry;
            carry = digit > 9;
            digit += carry ? 6 : 0;
            sum |= (digit & 15) << shift;
        }
        sum |= carry ? mask + 1 : 0;
    }
    Carry(sum > mask);
    m_ps = static_cast<uint8_t>((m_ps & ~kV) | ((sum ^ was) & (sum ^ v) & top ? kV : 0));
    Flags(sum, byte);
    Put(a, sum, byte);
}

void M37702::Subtract(uint32_t &a, uint32_t v, bool byte) {
    const uint32_t mask = byte ? 0xFF : 0xFFFF, top = byte ? 0x80 : 0x8000, was = a & mask;
    const uint32_t borrow = m_ps & kC ? 0 : 1;
    uint32_t left = was - v - borrow;
    const bool under = was < v + borrow;
    m_ps = static_cast<uint8_t>((m_ps & ~kV) | ((was ^ v) & (was ^ left) & top ? kV : 0));
    if (m_ps & kDec) {
        left = 0;
        int take = static_cast<int>(borrow);
        for (int shift = 0; shift < (byte ? 8 : 16); shift += 4) {
            int digit = static_cast<int>(was >> shift & 15) - static_cast<int>(v >> shift & 15) - take;
            take = digit < 0;
            digit += take ? 10 : 0;
            left |= static_cast<uint32_t>(digit & 15) << shift;
        }
    }
    Carry(!under);
    Flags(left, byte);
    Put(a, left, byte);
}

int M37702::Software(uint32_t vector) {
    Push8(m_pg);
    Push16(m_pc);
    Push16(static_cast<uint32_t>(m_ipl) << 8 | m_ps);
    m_ps |= kI;
    m_pg = 0;
    Jump(Read(vector, false));
    return 13;
}

// --- Running ---

// The interrupt that would be taken, or -1. (With the same level the one nearer the start of the list goes first)
int M37702::Wanted() const {
    if (m_ps & kI) {
        return -1;
    }
    uint64_t asked[2]; // (most of the time none is)
    static_assert(sizeof asked == sizeof m_control);
    memcpy(asked, m_control, sizeof asked);
    if (!((asked[0] | asked[1]) & 0x0808080808080808)) {
        return -1;
    }
    int best = -1, level = m_ipl;
    for (int i = 0; i < kSources; i++) {
        if ((m_control[i] & kRequest) && (m_control[i] & 7) > level) {
            best = i;
            level = m_control[i] & 7;
        }
    }
    return best;
}

void M37702::Enter(int source) {
    m_control[source] &= static_cast<uint8_t>(~kRequest);
    m_data = m_more = 0;
    Software(kVectors + static_cast<uint32_t>(source) * 2);
    m_ipl = m_control[source] & 7;
    cycles += static_cast<uint64_t>(13 + m_more);
    m_queue = m_idle = 0;
    m_waiting = false;
}

#ifdef R3000_WATCH
FoundCode m37702Found;
#endif

void M37702::RunTo(uint64_t until) {
    m_until = until;
    while (cycles < until) {
        if (m_next <= cycles) {
            Events();
        }
        // What is asked for is looked at as an instruction starts, and chosen from in 7, 4 or 2 cycles while that runs
        if (const int source = Wanted(); source >= 0) {
            if (!m_sampled && !m_waiting) {
                static constexpr int kChoose[4] = {7, 4, 2, 2};
                m_sampled = cycles + static_cast<uint64_t>(kChoose[m_registers[kProcessor] >> 4 & 3]);
            } else if (cycles >= m_sampled) {
                m_sampled = 0;
                Enter(source);
                continue;
            }
        } else {
            m_sampled = 0;
        }
        if (m_waiting || m_stopped) {
            cycles = std::max(cycles, std::min(until, m_stopped ? until : m_next));
            continue;
        }
        const uint64_t from = cycles;
        if (m_native) {
            kM37702Program.run(*this);
            if (cycles != from) {
                translated += cycles - from;
                continue;
            }
        }
#ifdef R3000_WATCH
        FoundOne one{Pc()};
        One(Watched<M37702>{&one});
        m37702Found.Add(*this, one, Pc());
#else
        One(FromMemory{});
#endif
        interpreted += cycles - from;
    }
}

} // namespace mare
