// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "ops.h"
#include "../ops.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstring>

namespace mare {
namespace {
constexpr uint32_t kRam = 0xFFFD10, kRamEnd = 0xFFFF10, kRegisters = 0xFFFF20;
// Its own registers, by the last byte of their address
enum : uint8_t {
    kTstr = 0x60, kWatchdog = 0xA8, kRefresh = 0xAD, kSci0 = 0xB0, kSci1 = 0xB8, kAdData = 0xE0, kAdcsr = 0xE8, kAdcr = 0xE9,
    kAbwcr = 0xEC, kAstcr = 0xED, kWcr = 0xEE, kWcer = 0xEF, kSyscr = 0xF2, kIscr = 0xF4, kIer = 0xF5, kIsr = 0xF6, kIpra = 0xF8, kIprb = 0xF9
};
constexpr uint8_t kTimers[5] = {0x64, 0x6E, 0x78, 0x82, 0x92};
constexpr uint8_t kTdre = 0x80, kRdrf = 0x40, kOrer = 0x20, kErrors = 0x38, kTend = 0x04;
constexpr uint8_t kTie = 0x80, kRie = 0x40, kTe = 0x20, kRe = 0x10, kTeie = 0x04, kExternalClock = 0x02;
constexpr uint8_t kAdf = 0x80, kAdie = 0x40, kAdst = 0x20, kScan = 0x10, kFast = 0x08;

struct Port {
    uint8_t number, direction, data, fixed; // (fixed: the bits it has not got, always 1)
};
constexpr Port kPorts[] = {{4, 0xC5, 0xC7, 0}, {6, 0xC9, 0xCB, 0x80}, {7, 0, 0xCE, 0}, {8, 0xCD, 0xCF, 0xE0}, {9, 0xD0, 0xD2, 0xC0}, {10, 0xD1, 0xD3, 0}, {11, 0xD4, 0xD6, 0}};

} // namespace

void H83002::Reset() {
    m_native = kH83002Program.For([this](uint32_t a) { return a < romSize ? rom[a] : uint8_t{0}; });
    memset(er, 0, sizeof er);
    memset(m_registers, 0, sizeof m_registers);
    memset(m_ram, 0, sizeof m_ram);
    m_registers[kTstr] = 0xE0;
    m_registers[0xC9] = 0x80; // (the ports' directions in this mode)
    m_registers[0xCD] = 0xF0;
    m_registers[0xD0] = 0xC0;
    m_registers[0xD1] = 0x80;
    m_registers[kAbwcr] = 0; // (a 16-bit bus)
    m_registers[kAstcr] = m_registers[kWcer] = 0xFF;
    m_registers[kWcr] = 0xF3;
    m_registers[kSyscr] = 0x0B;
    SetStates();
    for (Timer &t : m_timer) {
        t = {};
        t.at = Tick(t);
    }
    m_sci[0] = m_sci[1] = {};
    m_irqStatus = m_irqSeen = 0;
    memset(m_adResult, 0, sizeof m_adResult);
    m_adStatus = m_adSeen = 0;
    m_adDone = kNever;
    m_ccr = kI;
    m_asleep = m_hold = false;
    m_check = true;
    m_pc = Load32(0) & 0xFFFFFF;
    Plan();
}

void H83002::Serialize(Archive &ar) {
    ar.Pod(er);
    ar.Pod(cycles);
    ar.Pod(m_pc);
    ar.Pod(m_ccr);
    ar.Pod(m_asleep);
    ar.Pod(m_hold);
    ar.Pod(m_ram);
    ar.Pod(m_registers);
    for (Timer &t : m_timer) {
        ar.Pod(t.tcr);
        ar.Pod(t.tior);
        ar.Pod(t.tier);
        ar.Pod(t.tsr);
        ar.Pod(t.seen);
        ar.Pod(t.count);
        ar.Pod(t.general);
        ar.Pod(t.buffer);
        ar.Pod(t.at);
    }
    for (Sci &s : m_sci) {
        ar.Pod(s.smr);
        ar.Pod(s.brr);
        ar.Pod(s.scr);
        ar.Pod(s.tdr);
        ar.Pod(s.ssr);
        ar.Pod(s.rdr);
        ar.Pod(s.seen);
        ar.Pod(s.out);
        ar.Pod(s.in);
        ar.Pod(s.bits);
        ar.Pod(s.sends);
        ar.Pod(s.next);
    }
    ar.Pod(m_irqLines);
    ar.Pod(m_irqStatus);
    ar.Pod(m_irqSeen);
    ar.Pod(m_adResult);
    ar.Pod(m_adStatus);
    ar.Pod(m_adSeen);
    ar.Pod(m_adChannel);
    ar.Pod(m_adDone);
    ar.Pod(m_trigger);
    ar.Pod(m_event);
    ar.Pod(m_check);
    SetStates();
}

// --- The bus ---

// How long an access to each eighth of the address space takes, as the bus controller is set
void H83002::SetStates() {
    const uint8_t wcr = m_registers[kWcr];
    for (int area = 0; area < 8; area++) {
        int states = 2;
        if (m_registers[kAstcr] >> area & 1) {
            states = 3 + (m_registers[kWcer] >> area & 1 && (wcr & 0x0C) != 0x04 ? wcr & 3 : 0);
        }
        m_states[area][0] = static_cast<uint8_t>(states);
        m_states[area][1] = static_cast<uint8_t>(m_registers[kAbwcr] >> area & 1 ? states * 2 : states);
    }
}

uint8_t H83002::Load8(uint32_t address) {
    const uint32_t a = address & 0xFFFFFF;
    cycles += static_cast<uint64_t>(States(a, false));
    if (a < romSize) {
        return rom[a];
    }
    if (a >= kRam) {
        return a < kRamEnd ? m_ram[a - kRam] : a >= kRegisters ? ReadRegister(a) : 0xFF;
    }
    return m_bus.Read8(a);
}

uint16_t H83002::Load16(uint32_t address) {
    const uint32_t a = address & 0xFFFFFE;
    cycles += static_cast<uint64_t>(States(a, true));
    if (a < romSize) {
        return static_cast<uint16_t>(rom[a] << 8 | rom[a + 1]);
    }
    if (a >= kRam) {
        if (a < kRamEnd) {
            return static_cast<uint16_t>(m_ram[a - kRam] << 8 | m_ram[a - kRam + 1]);
        }
        if (a < kRegisters) {
            return 0xFFFF;
        }
        const uint8_t high = ReadRegister(a);
        return static_cast<uint16_t>(high << 8 | ReadRegister(a + 1));
    }
    return m_bus.Read16(a);
}

uint32_t H83002::Load32(uint32_t address) {
    const uint32_t high = Load16(address);
    return high << 16 | Load16(address + 2);
}

void H83002::Store8(uint32_t address, uint8_t v) {
    const uint32_t a = address & 0xFFFFFF;
    cycles += static_cast<uint64_t>(States(a, false));
    if (a >= kRam) {
        if (a < kRamEnd) {
            m_ram[a - kRam] = v;
        } else if (a >= kRegisters) {
            WriteRegister(a, v);
        }
        return;
    }
    m_bus.Write8(a, v);
}

void H83002::Store16(uint32_t address, uint16_t v) {
    const uint32_t a = address & 0xFFFFFE;
    cycles += static_cast<uint64_t>(States(a, true));
    if (a >= kRam) {
        if (a < kRamEnd) {
            m_ram[a - kRam] = static_cast<uint8_t>(v >> 8);
            m_ram[a - kRam + 1] = static_cast<uint8_t>(v);
        } else if (a >= kRegisters) {
            WriteRegister(a, static_cast<uint8_t>(v >> 8));
            WriteRegister(a + 1, static_cast<uint8_t>(v));
        }
        return;
    }
    m_bus.Write16(a, v);
}

void H83002::Store32(uint32_t address, uint32_t v) {
    Store16(address, static_cast<uint16_t>(v >> 16));
    Store16(address + 2, static_cast<uint16_t>(v));
}

void H83002::Push32(uint32_t v) {
    er[7] -= 4;
    Store32(er[7], v);
}

// --- Arithmetic ---

// --- Exceptions ---

void H83002::Illegal(uint16_t op) {
    if (unknown) {
        unknown(m_pc - 2, op);
    }
}

void H83002::Exception(int vector) {
    er[7] -= 4;
    Store16(er[7] + 2, static_cast<uint16_t>(m_pc));
    Store16(er[7], static_cast<uint16_t>(m_ccr << 8 | m_pc >> 16));
    m_ccr |= m_registers[kSyscr] & 0x08 ? kI : kI | kUI;
    m_pc = Load32(static_cast<uint32_t>(vector) * 4) & 0xFFFFFF;
    m_check = true;
}

// The interrupt to take now, of those that ask: the program puts each group before or after the others (0: none)
int H83002::Pending() const {
    int found[2] = {};
    auto ask = [&](bool on, int vector, int place) {
        if (on) {
            const bool first = (m_registers[place < 8 ? kIpra : kIprb] >> (7 - (place & 7))) & 1;
            if (!found[first]) {
                found[first] = vector;
            }
        }
    };
    static constexpr int kIrqPlace[6] = {0, 1, 2, 2, 3, 3};
    const uint8_t irqs = m_irqStatus & m_registers[kIer];
    for (int i = 0; i < 6; i++) {
        ask((irqs >> i & 1) != 0, 12 + i, kIrqPlace[i]);
    }
    for (int i = 0; i < 5; i++) {
        const uint8_t on = m_timer[i].tsr & m_timer[i].tier & 7;
        for (int j = 0; on && j < 3; j++) {
            ask(on >> j & 1, 24 + i * 4 + j, 5 + i);
        }
    }
    for (int i = 0; i < 2; i++) {
        const Sci &s = m_sci[i];
        const int vector = 52 + i * 4;
        ask((s.scr & kRie) && (s.ssr & kErrors), vector, 12 + i);
        ask((s.scr & kRie) && (s.ssr & kRdrf), vector + 1, 12 + i);
        ask((s.scr & kTie) && (s.ssr & kTdre), vector + 2, 12 + i);
        ask((s.scr & kTeie) && (s.ssr & kTend), vector + 3, 12 + i);
    }
    ask((m_adStatus & kAdf) && (m_adStatus & kAdie), 60, 14);
    if (m_ccr & kI) { // (all held back, or only those put after)
        const bool all = (m_registers[kSyscr] & 0x08) || (m_ccr & kUI);
        return all ? 0 : found[1];
    }
    return found[1] ? found[1] : found[0];
}

bool H83002::TakeInterrupt() {
    const int vector = Pending();
    if (!vector) {
        m_check = false;
        return false;
    }
    m_asleep = false;
    if (vector >= 12 && vector < 18 && (m_registers[kIscr] >> (vector - 12) & 1)) {
        m_irqStatus &= static_cast<uint8_t>(~(1 << (vector - 12)));
    }
    Waste();
    Inner(4);
    Exception(vector);
    return true;
}

#ifdef R3000_WATCH
FoundCode h83002Found;
#endif

void H83002::RunTo(uint64_t until) {
    m_until = until;
    while (cycles < until) {
        if (cycles >= m_event) {
            Update();
        }
        if (m_check) {
            if (m_hold) {
                m_hold = false;
            } else if (TakeInterrupt()) {
                continue;
            }
        }
        if (m_asleep) {
            cycles = std::max(cycles, std::min(until, m_event));
            continue;
        }
        const uint64_t from = cycles;
        if (m_native) {
            kH83002Program.run(*this);
            if (cycles != from) {
                translated += cycles - from;
                continue;
            }
        }
#ifdef R3000_WATCH
        FoundOne one{m_pc};
        One(Watched<H83002>{&one});
        h83002Found.Add(*this, one, m_pc);
#else
        One(FromMemory{});
#endif
        interpreted += cycles - from;
    }
}

// --- Instructions ---

// --- The parts beside it ---

void H83002::SetIrq(int line, bool on) {
    const uint8_t mask = static_cast<uint8_t>(1 << line);
    const bool was = m_irqLines & mask;
    m_irqLines = static_cast<uint8_t>((m_irqLines & ~mask) | (on ? mask : 0));
    if (m_registers[kIscr] & mask) { // (as it falls)
        m_irqStatus |= on && !was ? mask : 0;
    } else {
        m_irqStatus = static_cast<uint8_t>((m_irqStatus & ~mask) | (on ? mask : 0));
    }
    m_check = true;
}

void H83002::SetTrigger(bool high) {
    const bool falls = m_trigger && !high;
    m_trigger = high;
    if (falls && (m_registers[kAdcr] & 0x80) && !(m_adStatus & kAdst)) {
        m_adStatus |= kAdst;
        m_adChannel = m_adStatus & kScan ? m_adStatus & 4 : m_adStatus & 7;
        m_adDone = cycles + (m_adStatus & kFast ? 134 : 266);
        Plan();
    }
}

// Counts a timer up to now. It gives its signal as it goes on from the value it was to match, and may start again from 0 there
void H83002::Advance(int n) {
    Timer &t = m_timer[n];
    const uint64_t now = Tick(t);
    if (!(m_registers[kTstr] >> n & 1) || (t.tcr & 4)) { // (stopped, or counting a pin nothing is on)
        t.at = now;
        return;
    }
    uint64_t left = now - t.at;
    t.at = now;
    const int clear = t.tcr >> 5 & 3;
    while (left) {
        const uint32_t a = t.count <= t.general[0] ? t.general[0] - t.count + 1u : ~0u;
        const uint32_t b = t.count <= t.general[1] ? t.general[1] - t.count + 1u : ~0u;
        const uint32_t step = std::min({a, b, 0x10000u - t.count});
        if (left < step) {
            t.count = static_cast<uint16_t>(t.count + left);
            return;
        }
        left -= step;
        const bool over = t.count + step == 0x10000;
        t.count = static_cast<uint16_t>(t.count + step);
        const bool restarts = (a == step && clear == 1) || (b == step && clear == 2);
        t.tsr |= (a == step ? 1 : 0) | (b == step ? 2 : 0) | (over && !restarts ? 4 : 0);
        if (restarts) {
            t.count = 0;
        }
    }
}

uint64_t H83002::TimerEvent(int n) const {
    const Timer &t = m_timer[n];
    if (!(m_registers[kTstr] >> n & 1) || (t.tcr & 4) || !(t.tier & 7 & ~t.tsr)) {
        return kNever;
    }
    uint32_t step = 0x10000u - t.count;
    for (const uint16_t g : t.general) {
        step = t.count <= g ? std::min(step, g - t.count + 1u) : step;
    }
    return (t.at + step) << (t.tcr & 3);
}

void H83002::Plan() {
    uint64_t next = std::min({m_sci[0].next, m_sci[1].next, m_adDone});
    for (int i = 0; i < 5; i++) {
        next = std::min(next, TimerEvent(i));
    }
    m_event = next;
}

void H83002::Update() {
    for (int i = 0; i < 5; i++) {
        Advance(i);
    }
    for (int i = 0; i < 2; i++) {
        while (m_sci[i].next <= cycles) {
            SciBit(i);
        }
    }
    while (m_adDone <= cycles) {
        m_adResult[m_adChannel & 3] = m_bus.Analog(m_adChannel);
        const int step = m_adStatus & kFast ? 128 : 256;
        if ((m_adStatus & kScan) && m_adChannel != (m_adStatus & 7)) {
            m_adChannel = (m_adChannel + 1) & 7;
            m_adDone += static_cast<uint64_t>(step);
            continue;
        }
        m_adStatus |= kAdf;
        m_adSeen &= static_cast<uint8_t>(~kAdf);
        if (m_adStatus & kScan) { // (over and over)
            m_adChannel = m_adStatus & 4;
            m_adDone += static_cast<uint64_t>(step);
        } else {
            m_adStatus &= static_cast<uint8_t>(~kAdst);
            m_adDone = kNever;
        }
    }
    Plan();
    m_check = true;
}

uint64_t H83002::BitTime(const Sci &s) const {
    if (s.scr & kExternalClock) {
        return 147; // (the clock on the pin, 1.8432 MHz: a sixteenth of a bit each)
    }
    return ((s.smr & 0x80 ? 4u : 32u) << ((s.smr & 3) * 2)) * (s.brr + 1u);
}

// A byte's way out, or in: in step with the clock (eight bits, both ways at once), or on its own with a start and a stop bit
void H83002::SciStart(int n) {
    Sci &s = m_sci[n];
    if (s.bits) {
        return;
    }
    const bool step = s.smr & 0x80, sends = (s.scr & kTe) && !(s.ssr & kTdre);
    if (sends) {
        s.out = s.tdr;
        s.ssr |= kTdre;
        s.seen &= static_cast<uint8_t>(~kTdre);
    } else if (!(step && (s.scr & (kTe | kRe)) == kRe && !(s.ssr & kErrors))) {
        return;
    }
    s.sends = sends;
    s.bits = step ? 8 : 10;
    s.in = 0;
    s.next = (s.next == kNever ? cycles : s.next) + BitTime(s);
}

void H83002::SciBit(int n) {
    Sci &s = m_sci[n];
    if (s.smr & 0x80) {
        const bool in = m_bus.SerialPulse(n, s.sends ? s.out & 1 : true);
        s.out >>= 1;
        s.in = static_cast<uint8_t>(s.in >> 1 | (in ? 0x80 : 0));
    }
    if (--s.bits) {
        s.next += BitTime(s);
        return;
    }
    if ((s.smr & 0x80) && (s.scr & kRe)) {
        if (s.ssr & kRdrf) {
            s.ssr |= kOrer;
        } else {
            s.rdr = s.in;
            s.ssr |= kRdrf;
            s.seen &= static_cast<uint8_t>(~kRdrf);
        }
    }
    const bool sent = s.sends;
    SciStart(n);
    if (!s.bits) {
        s.next = kNever;
        s.sends = false;
        if (sent) {
            s.ssr |= kTend;
        }
    }
    m_check = true;
}

uint8_t H83002::ReadRegister(uint32_t address) {
    const uint8_t at = static_cast<uint8_t>(address);
    if (cycles >= m_event) {
        Update();
    }
    for (int i = 0; i < 5; i++) {
        const int o = at - kTimers[i];
        if (o < 0 || o >= (i < 3 ? 10 : 14)) {
            continue;
        }
        Timer &t = m_timer[i];
        Advance(i);
        Plan();
        switch (o) {
        case 0: return t.tcr | 0x80;
        case 1: return t.tior | 0x88;
        case 2: return t.tier | 0xF8;
        case 3: t.seen |= t.tsr; return t.tsr | 0xF8;
        default: break;
        }
        const uint16_t v = o < 6 ? t.count : o < 10 ? t.general[(o - 6) / 2] : t.buffer[(o - 10) / 2];
        return static_cast<uint8_t>(o & 1 ? v : v >> 8);
    }
    if ((at >= kSci0 && at < kSci0 + 6) || (at >= kSci1 && at < kSci1 + 6)) {
        Sci &s = m_sci[at >= kSci1];
        switch (at & 7) {
        case 0: return s.smr;
        case 1: return s.brr;
        case 2: return s.scr;
        case 3: return s.tdr;
        case 4: s.seen |= s.ssr; return s.ssr;
        default: return s.rdr;
        }
    }
    for (const Port &p : kPorts) {
        if (at == p.data) {
            const uint8_t out = p.direction ? m_registers[p.direction] : 0;
            return static_cast<uint8_t>(p.fixed | (m_registers[at] & out) | (m_bus.PortRead(p.number) & ~out));
        }
        if (p.direction && at == p.direction) {
            return 0xFF;
        }
    }
    if (at >= kAdData && at < kAdData + 8) {
        const uint16_t v = m_adResult[(at - kAdData) / 2];
        return static_cast<uint8_t>(at & 1 ? v << 6 : v >> 2);
    }
    switch (at) {
    case kAdcsr: m_adSeen |= m_adStatus; return m_adStatus;
    case kAdcr: return m_registers[at] | 0x7F;
    case kIsr: m_irqSeen |= m_irqStatus; return m_irqStatus;
    default: break;
    }
    if (unknown && at < 0xA0 && at != kTstr) {
        unknown(address, -1);
    }
    return m_registers[at];
}

void H83002::WriteRegister(uint32_t address, uint8_t v) {
    const uint8_t at = static_cast<uint8_t>(address);
    if (cycles >= m_event) {
        Update();
    }
    m_check = true;
    for (int i = 0; i < 5; i++) {
        const int o = at - kTimers[i];
        if (o < 0 || o >= (i < 3 ? 10 : 14)) {
            continue;
        }
        Timer &t = m_timer[i];
        Advance(i);
        auto half = [&](uint16_t &r) { r = static_cast<uint16_t>(o & 1 ? (r & 0xFF00) | v : (r & 0xFF) | v << 8); };
        switch (o) {
        case 0:
            t.tcr = v;
            t.at = Tick(t);
            break;
        case 1: t.tior = v; break;
        case 2: t.tier = v; break;
        case 3: // (a flag goes away if it was seen set and is written 0)
            t.tsr &= static_cast<uint8_t>(v | ~t.seen);
            t.seen &= t.tsr;
            break;
        case 4: case 5: half(t.count); break;
        case 6: case 7: case 8: case 9: half(t.general[(o - 6) / 2]); break;
        default: half(t.buffer[(o - 10) / 2]); break;
        }
        Plan();
        return;
    }
    if ((at >= kSci0 && at < kSci0 + 6) || (at >= kSci1 && at < kSci1 + 6)) {
        const int n = at >= kSci1;
        Sci &s = m_sci[n];
        switch (at & 7) {
        case 0: s.smr = v; break;
        case 1: s.brr = v; break;
        case 2:
            s.scr = v;
            if (!(v & kTe)) {
                s.ssr |= kTdre | kTend;
            }
            if (s.bits && !(v & (s.sends ? kTe : kRe))) { // (cut off)
                s.bits = 0;
                s.next = kNever;
            }
            break;
        case 3: s.tdr = v; break;
        case 4: {
            const uint8_t cleared = static_cast<uint8_t>(s.seen & ~v & (kTdre | kRdrf | kErrors));
            s.ssr &= static_cast<uint8_t>(~cleared);
            if (cleared & kTdre) {
                s.ssr &= static_cast<uint8_t>(~kTend);
            }
            s.ssr = static_cast<uint8_t>((s.ssr & ~1) | (v & 1));
            s.seen &= s.ssr;
            break;
        }
        default: break;
        }
        SciStart(n);
        Plan();
        return;
    }
    m_registers[at] = v;
    for (const Port &p : kPorts) {
        if (p.direction && (at == p.data || at == p.direction)) {
            m_bus.PortWrite(p.number, static_cast<uint8_t>(m_registers[p.data] | ~m_registers[p.direction]));
            return;
        }
    }
    switch (at) {
    case kTstr:
        m_registers[at] = static_cast<uint8_t>(~v); // (each is counted up to now as it was: those that change)
        for (int i = 0; i < 5; i++) {
            m_registers[at] = v >> i & 1 ? 0 : 0xFF;
            Advance(i);
        }
        m_registers[at] = v | 0xE0;
        Plan();
        return;
    case kAdcsr: {
        const uint8_t was = m_adStatus;
        const uint8_t done = was & kAdf & (v | ~m_adSeen);
        m_adStatus = static_cast<uint8_t>((v & 0x7F) | done);
        m_adSeen &= m_adStatus;
        if (!(v & kAdst)) {
            m_adDone = kNever;
        } else if (!(was & kAdst)) {
            m_adChannel = v & kScan ? v & 4 : v & 7;
            m_adDone = cycles + (v & kFast ? 134 : 266);
        }
        Plan();
        return;
    }
    case kAbwcr:
    case kAstcr:
    case kWcr:
    case kWcer: SetStates(); return;
    case kIscr:
    case kIer:
        for (int i = 0; i < 6; i++) {
            if (!(m_registers[kIscr] >> i & 1)) {
                m_irqStatus = static_cast<uint8_t>((m_irqStatus & ~(1 << i)) | (m_irqLines & 1 << i));
            }
        }
        return;
    case kIsr: {
        const uint8_t edges = m_registers[kIscr];
        m_irqStatus &= static_cast<uint8_t>(v | ~m_irqSeen | ~edges);
        m_irqSeen &= m_irqStatus;
        return;
    }
    default: break;
    }
    // (the watchdog, the refresh counter and the DMA controller are not here: said so if a program starts one)
    if (unknown && ((at >= 0x20 && at < 0x40 && (at & 7) == 7 && (v & 0x80)) || (at >= 0x61 && at < 0x64 && (v & 0x7F & ~0x60)) || at == kWatchdog || at == kRefresh)) {
        unknown(address, v);
    }
}

} // namespace mare
