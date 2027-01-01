// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Facts from MAME's mie.cpp, jvshost.cpp, jvsdev.cpp and jvs13551.cpp (BSD-3-Clause, Olivier Galibert).
#include "mie.h"

#include <algorithm>
#include "mie_native.h"

#include "../runtime/state.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

namespace {
    enum : uint32_t {
        kTxb = 0x000001,  // start transmit
        kCtxb = 0x000002, // continue transmit (a reply in parts)
        kEndp = 0x000004, // add an end pattern
        kEmp = 0x000100,
        kBfov = 0x000800,
        kRxb = 0x001000, // receiving
        kRfb = 0x002000, // received
        kTfb = 0x004000, // transmitted
        kHres = 0x008000, // reset pattern received
    };
    // The MIE answers 20 microseconds after a frame arrives or a reply is started
    constexpr uint64_t kReplyDelay = Mie::kClock / 50000;

    // JVS framing: 0xE0 starts a frame, 0xD0 escapes the next byte (sent less one); a checksum ends it
    void Encode(std::vector<uint8_t> &b) {
        if (b.empty()) {
            return;
        }
        uint8_t sum = 0;
        for (uint8_t v : b) {
            sum += v;
        }
        b.push_back(sum);
        std::vector<uint8_t> out{0xE0};
        for (uint8_t v : b) {
            if (v == 0xD0 || v == 0xE0) {
                out.push_back(0xD0);
                out.push_back(static_cast<uint8_t>(v - 1));
            } else {
                out.push_back(v);
            }
        }
        b = std::move(out);
    }
    void Decode(std::vector<uint8_t> &b) {
        std::vector<uint8_t> out;
        for (size_t i = 0; i < b.size(); i++) {
            uint8_t t = b[i];
            if (i == 0 && t == 0xE0) {
                continue;
            }
            if (t == 0xD0 && i + 1 < b.size()) {
                t = static_cast<uint8_t>(b[++i] + 1);
            }
            out.push_back(t);
        }
        if (!out.empty()) {
            out.pop_back(); // (the checksum)
        }
        b = std::move(out);
    }
} // namespace

// ---------------------------------------------------------------------------------------------------------
// The JVS I/O board (837-13551)

FILE *MapleLog() {
    static FILE *log = [] {
        const char *path = getenv("NAOMICOMP_LOG_MAPLE");
        return path ? fopen(path, "w") : nullptr;
    }();
    return log;
}

void JvsBoard::Message(const uint8_t *send, uint32_t size, std::vector<uint8_t> &reply) {
    reply.clear();
    // (a message: destination, length (the rest with the checksum), commands)
    if (size < 3 || send[0] == 0 || send[1] != size - 1) {
        reply = {0x00, 0x02, 0x03}; // (checksum error)
        return;
    }
    const uint8_t dest = send[0];
    const uint8_t *s = send + 2;
    const uint32_t n = size - 2;
    static const bool trace = getenv("NAOMICOMP_TRACE_JVS");
    if (trace) {
        fprintf(stderr, "jvs: to %02X:", dest);
        for (uint32_t i = 0; i < n; i++) {
            fprintf(stderr, " %02X", s[i]);
        }
        fprintf(stderr, "\n");
    }
    std::vector<uint8_t> body;
    if (n == 2 && s[0] == 0xF1) {
        // Set address
        m_address = s[1];
        body = {0x01, 0x01};
    } else if (dest == 0xFF || dest == m_address) {
        body.push_back(0x01); // (status: fine)
        const uint8_t *p = s;
        while (p < s + n) {
            const int used = Handle(p, static_cast<uint32_t>(s + n - p), body);
            if (used < 0) {
                body = {0x02};
                break;
            }
            if (used == 0) {
                body.push_back(0x02);
                break;
            }
            p += used;
        }
    }
    if (body.empty()) {
        return;
    }
    reply.push_back(0x00);
    reply.push_back(static_cast<uint8_t>(body.size() + 1));
    reply.insert(reply.end(), body.begin(), body.end());
}

int JvsBoard::Handle(const uint8_t *s, uint32_t size, std::vector<uint8_t> &out) {
    const uint8_t resets = m_resets;
    m_resets = 0;
    const JvsInputs &in = *inputs;
    switch (s[0]) {
    case 0xF0:
        if (size < 2 || s[1] != 0xD9) {
            return 0;
        }
        m_resets = resets + 1;
        if (m_resets == 2) {
            Reset();
        }
        return 2;
    case 0x10: {
        static const char kId[] = "SEGA ENTERPRISES,LTD.;I/O BD JVS;837-13551";
        out.push_back(0x01);
        out.insert(out.end(), kId, kId + sizeof(kId));
        return 1;
    }
    case 0x11: out.insert(out.end(), {0x01, 0x11}); return 1;
    case 0x12: out.insert(out.end(), {0x01, 0x20}); return 1;
    case 0x13: out.insert(out.end(), {0x01, 0x10}); return 1;
    case 0x14:
        out.push_back(0x01);
        out.insert(out.end(), {0x01, 2, 13, 0, 0x02, 2, 0, 0, 0x03, 8, 16, 0, 0x12, 6, 0, 0, 0x00});
        return 1;
    case 0x20: {
        if (size < 3 || s[1] > 2 || s[2] > 2) {
            return 0;
        }
        out.push_back(0x01);
        out.push_back(in.system);
        for (int i = 0; i < s[1]; i++) {
            const uint16_t switches = panel ? panel(in, i) : in.player[i];
            for (int j = 0; j < s[2]; j++) {
                out.push_back(static_cast<uint8_t>(switches >> ((1 - j) * 8)));
            }
        }
        return 3;
    }
    case 0x21:
        if (size < 2 || s[1] > 2) {
            return 0;
        }
        out.push_back(0x01);
        for (int i = 0; i < s[1]; i++) {
            out.push_back(static_cast<uint8_t>(in.coins[i] >> 8));
            out.push_back(static_cast<uint8_t>(in.coins[i]));
        }
        return 2;
    case 0x22:
        if (size < 2 || s[1] > 8) {
            return 0;
        }
        out.push_back(0x01);
        for (int i = 0; i < s[1]; i++) {
            out.push_back(static_cast<uint8_t>(in.analog[i] >> 8));
            out.push_back(static_cast<uint8_t>(in.analog[i]));
        }
        return 2;
    case 0x30: case 0x31: {
        if (size < 4 || s[1] < 1 || s[1] > 2) {
            return 0;
        }
        out.push_back(0x01);
        const int delta = (s[2] << 8) | s[3];
        uint16_t &c = inputs->coins[s[1] - 1];
        c = static_cast<uint16_t>(s[0] == 0x30 ? c - delta : c + delta);
        return 4;
    }
    case 0x32:
        if (size < 2 || size < 2u + s[1] || s[1] > 1) {
            return 0;
        }
        out.push_back(0x01);
        return 2 + s[1];
    case 0x38:
        if (size < 3) {
            return 0;
        }
        out.push_back(0x01);
        return 3;
    default:
        fprintf(stderr, "jvs: command %02X not handled\n", s[0]);
        return 0;
    }
}

// ---------------------------------------------------------------------------------------------------------
// The MIE

Mie::Mie() {
    m_jvs.inputs = &inputs;
    m_cpu.acknowledge = Acknowledge;
    m_cpu.acknowledgeContext = this;
}

Mie::~Mie() = default;

bool Mie::Load(const std::vector<uint8_t> &firmware) {
    if (firmware.size() != m_rom.size()) {
        return false;
    }
    std::memcpy(m_rom.data(), firmware.data(), m_rom.size());
    // The firmware tests its RAM after a reset for longer than the SH-4 side waits for it (as MAME, which skips
    // the test by a jump at 0x144; how the real board fits the two together is not known)
    const uint8_t patch[4] = {0xC3, 0xD8, 0x01, 0x00};
    std::memcpy(&m_rom[0x144], patch, 4);
    return true;
}

void Mie::Reset() {
    if (!m_native) {
        m_native = std::make_unique<MieNative>();
        native = !getenv("NAOMICOMP_MIE_FIRMWARE") && !getenv("NAOMICOMP_MIE_SHADOW");
    }
    m_native->Reset();
    m_clock = 0;
    m_nativeDue = UINT64_MAX;
    m_nativeReply.clear();
    m_cpu.Reset();
    m_lreg = 0;
    m_control = 0;
    m_jvsControl = m_jvsDest = 0;
    m_jvsRead = 0;
    std::memset(m_gpio, 0, sizeof(m_gpio));
    m_gpioDir = 0xFF;
    m_mapleIrqLevel = 0xFF;
    m_irqEnable = m_irqPending = 0;
    m_timer = UINT64_MAX;
    m_tbuf.fill(0);
    m_jvs.Reset();
    m_jvsSend.clear();
    m_jvsReply.clear();
}

void Mie::Run(uint64_t until) {
    if (native) {
        // (the C++ MIE: a reply is sent when its time comes, as the firmware's would be)
        m_clock = std::max(m_clock, until);
        if (m_nativeDue <= m_clock) {
            m_nativeDue = UINT64_MAX;
            if (onReply) {
                onReply(replyContext, m_nativeReply.data(), static_cast<uint32_t>(m_nativeReply.size()), false);
            }
        }
        return;
    }
    while (m_cpu.cycles < until) {
        const uint64_t stop = std::min(until, m_timer);
        if (m_cpu.halted && !(m_irqEnable & m_irqPending & 0x7F)) {
            m_cpu.cycles = stop;
        } else {
            m_cpu.Run(stop);
        }
        if (m_cpu.cycles >= m_timer) {
            m_timer = UINT64_MAX;
            TimerFired();
        }
    }
}

namespace {
    struct Shadow {
        MieNative native;
        Eeprom93C46 eeprom{false};
        bool started = false;
        std::vector<uint32_t> request, expected, got;
        uint64_t compared = 0, differed = 0;
    };
    Shadow *ShadowOf() {
        static Shadow *s = getenv("NAOMICOMP_MIE_SHADOW") ? new Shadow : nullptr;
        return s;
    }
} // namespace

void Mie::MapleWrite(const uint32_t *data, uint32_t words) {
    if (native) {
        m_native->eeprom = &eeprom;
        m_native->Frame(data, words, inputs, m_nativeReply);
        m_nativeDue = m_nativeReply.empty() ? UINT64_MAX : m_clock + kReplyDelay;
        return;
    }
    if (Shadow *sh = ShadowOf()) {
        if (!sh->started) {
            sh->started = true;
            sh->eeprom.data = eeprom.data;
            sh->native.eeprom = &sh->eeprom;
            sh->native.Reset();
        }
        JvsInputs copy = inputs;
        sh->request.assign(data, data + words);
        sh->native.Frame(data, words, copy, sh->expected);
        sh->got.clear();
    }
    words = std::min<uint32_t>(words, static_cast<uint32_t>(m_tbuf.size()));
    std::memcpy(m_tbuf.data(), data, words * 4);
    m_lreg = static_cast<uint8_t>(words - 1);
    m_control &= ~(kHres | kTxb | kTfb | kRfb | kBfov);
    m_control |= kRxb;
    m_timer = m_cpu.cycles + kReplyDelay;
}

void Mie::FreshReply() {
    if (native && m_native) {
        m_native->FreshReply(inputs);
    }
}

uint32_t Mie::Refresh(uint32_t *reply, uint32_t most) {
    return native && m_native ? m_native->Refresh(reply, most, inputs) : 0;
}

void Mie::ShadowCheck(const uint32_t *reply, uint32_t words, bool partial) {
    Shadow *sh = ShadowOf();
    if (!sh || sh->request.empty()) {
        return;
    }
    sh->got.insert(sh->got.end(), reply, reply + words);
    if (partial) {
        return;
    }
    sh->compared++;
    // (the firmware's "send again" while it works is a timing difference, not a wrong answer: mie_native.cpp)
    const bool busy = sh->got.size() == 1 && sh->expected.size() == 1 && (sh->got[0] & 0xFF) == 0xFC && (sh->expected[0] & 0xFF) == 0xFD;
    // (nor the name's last word, which is whatever the firmware's buffer held, nor 0x31's changing word, nor a poll the
    // firmware answers before its JVS exchange is done: the C++ MIE's are done at once)
    const bool name = sh->got.size() == 16 && sh->expected.size() == 16 && std::equal(sh->got.begin(), sh->got.end() - 1, sh->expected.begin());
    const bool status31 = sh->request.size() > 1 && (sh->request[1] & 0xFF) == 0x31;
    const bool early = sh->request.size() > 1 && ((sh->request[1] & 0xFF) == 0x15 || (sh->request[1] & 0xFF) == 0x33) && sh->got.size() == 6 && sh->expected.size() > 6;
    if (sh->got != sh->expected && !busy && !name && !status31 && !early) {
        if (sh->differed++ < 40) {
            fprintf(stderr, "mie shadow: request");
            for (size_t i = 0; i < sh->request.size() && i < 8; i++) {
                fprintf(stderr, " %08X", sh->request[i]);
            }
            fprintf(stderr, "\n  firmware:");
            for (size_t i = 0; i < sh->got.size() && i < 20; i++) {
                fprintf(stderr, " %08X", sh->got[i]);
            }
            fprintf(stderr, "\n  native:  ");
            for (size_t i = 0; i < sh->expected.size() && i < 20; i++) {
                fprintf(stderr, " %08X", sh->expected[i]);
            }
            fprintf(stderr, "\n");
        }
    }
    if ((sh->compared % 2000) == 0) {
        fprintf(stderr, "mie shadow: %llu replies compared, %llu differed\n", static_cast<unsigned long long>(sh->compared),
                static_cast<unsigned long long>(sh->differed));
    }
    sh->request.clear();
}

void Mie::MapleReset() {
    if (native) {
        m_nativeDue = UINT64_MAX;
        return;
    }
    m_control &= ~(kRxb | kTxb | kTfb | kRfb | kBfov);
    m_control |= kHres;
    m_timer = m_cpu.cycles + kReplyDelay;
}

void Mie::TimerFired() {
    if (m_control & kRxb) {
        m_control &= ~kRxb;
        m_control |= kRfb;
        RaiseIrq(m_mapleIrqLevel);
    }
    if (m_control & (kTxb | kCtxb)) {
        ShadowCheck(m_reply.data(), m_replySize, m_replyPartial);
        if (onReply) {
            onReply(replyContext, m_reply.data(), m_replySize, m_replyPartial);
        }
        m_lreg = static_cast<uint8_t>(m_lreg - m_replySize);
        if (m_replyPartial) {
            m_control &= ~kCtxb;
            m_control |= kEmp;
        } else {
            m_control &= ~(kTxb | kCtxb);
            m_control |= kTfb | kEmp;
        }
    }
    if (m_control & kHres) {
        RaiseIrq(m_mapleIrqLevel);
    }
}

void Mie::ControlWrite(unsigned offset, uint8_t value) {
    const uint32_t before = m_control;
    const unsigned shift = offset * 8;
    m_control = (m_control & ~(0xFFu << shift)) | (static_cast<uint32_t>(value) << shift);
    if ((!(before & kTxb) && (m_control & kTxb)) || (!(before & kCtxb) && (m_control & kCtxb))) {
        m_control &= ~(kTfb | kRxb | kRfb | kBfov | kEmp);
        m_replySize = std::min<uint32_t>(m_lreg + 1u, static_cast<uint32_t>(m_tbuf.size()));
        std::memcpy(m_reply.data(), m_tbuf.data(), m_replySize * 4);
        m_replyPartial = !(m_control & kEndp);
        m_timer = m_cpu.cycles + kReplyDelay;
    }
}

void Mie::RaiseIrq(int level) {
    if (level >= 0 && level < 7) {
        m_irqPending |= 1 << level;
        RecalcIrq();
    }
}

void Mie::RecalcIrq() {
    if (m_irqEnable & m_irqPending & 0x7F) {
        m_cpu.RaiseInterrupt();
    } else {
        m_cpu.ClearInterrupt();
    }
}

uint8_t Mie::Acknowledge(void *self) {
    Mie &m = *static_cast<Mie *>(self);
    int level = 0;
    for (; level < 7; level++) {
        if ((m.m_irqEnable & m.m_irqPending) & (1 << level)) {
            break;
        }
    }
    m.m_irqPending &= ~(1 << level);
    m.RecalcIrq();
    return static_cast<uint8_t>(0xF2 + 2 * level);
}

uint8_t Mie::GpioRead(unsigned port) {
    if (!(m_gpioDir & (1 << port))) {
        return m_gpio[port];
    }
    if (port == 5) {
        // (the board's DIP switches, its test and service buttons, the settings EEPROM's data line)
        uint8_t v = 0x0E | (monitor31k ? 0x01 : 0x00);
        v |= inputs.testSwitch ? 0 : 0x10;
        v |= inputs.serviceSwitch ? 0 : 0x20;
        v |= 0x40;
        v |= eeprom.DataOut() ? 0x80 : 0;
        return v;
    }
    return 0xFF;
}

void Mie::GpioWrite(unsigned port, uint8_t value) {
    m_gpio[port] = value;
    if (port == 3 && !(m_gpioDir & (1 << 3))) {
        eeprom.SetLines(value & 0x20, value & 0x40, value & 0x10);
    }
}

uint8_t Mie::Bus::Read(uint16_t a) {
    if (a < 0x0800) {
        return mie.m_rom[a];
    }
    if (a >= 0x7800) {
        return mie.m_ram[a - 0x7800];
    }
    if (a >= 0x7000) {
        const unsigned r = a & 0x3F;
        if (r < 3) {
            return static_cast<uint8_t>(mie.m_control >> (8 * r));
        }
        if (r == 3) {
            return mie.m_lreg;
        }
        if (r < 0x24) {
            const unsigned o = r - 4;
            return static_cast<uint8_t>(mie.m_tbuf[o >> 2] >> (8 * (o & 3)));
        }
        return 0;
    }
    return 0xFF;
}

void Mie::Bus::Write(uint16_t a, uint8_t v) {
    if (a >= 0x7800) {
        mie.m_ram[a - 0x7800] = v;
        return;
    }
    if (a >= 0x7000) {
        const unsigned r = a & 0x3F;
        if (r < 3) {
            mie.ControlWrite(r, v);
        } else if (r == 3) {
            mie.m_lreg = v;
        } else if (r < 0x24) {
            const unsigned o = r - 4, shift = (o & 3) * 8;
            mie.m_tbuf[o >> 2] = (mie.m_tbuf[o >> 2] & ~(0xFFu << shift)) | (static_cast<uint32_t>(v) << shift);
        }
    }
}

uint8_t Mie::Bus::In(uint16_t port) {
    static const bool trace = getenv("NAOMICOMP_TRACE_MIE");
    if (trace && (port & 0xFF) != 0x15 && (port & 0xFF) != 0x70) {
        fprintf(stderr, "mie: in %02X (pc %04X)\n", port & 0xFF, mie.m_cpu.pc);
    }
    switch (port & 0xFF) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
        return mie.GpioRead(port & 7);
    case 0x08: return mie.m_gpioDir;
    case 0x0F: return 0;
    case 0x10:
        if (mie.m_jvsLcr & 0x80) {
            return 0;
        }
        return mie.m_jvsRead < mie.m_jvsReply.size() ? mie.m_jvsReply[mie.m_jvsRead++] : 0;
    case 0x15: return static_cast<uint8_t>(0x60 | (mie.m_jvsRead < mie.m_jvsReply.size() ? 1 : 0));
    case 0x30: return mie.m_irqEnable;
    case 0x50: return mie.m_mapleIrqLevel;
    case 0x70: return mie.m_irqPending;
    case 0x91: return static_cast<uint8_t>(0x8C | (mie.m_jvs.AddressSet() ? 2 : 0)); // (a board is present)
    default: return 0xFF;
    }
}

void Mie::Bus::Out(uint16_t port, uint8_t v) {
    static const bool trace = getenv("NAOMICOMP_TRACE_MIE");
    if (trace) {
        fprintf(stderr, "mie: out %02X = %02X (pc %04X)\n", port & 0xFF, v, mie.m_cpu.pc);
    }
    switch (port & 0xFF) {
    case 0x00: case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
        mie.GpioWrite(port & 7, v);
        return;
    case 0x08: {
        const uint8_t nowOut = (v ^ mie.m_gpioDir) & ~v;
        mie.m_gpioDir = v;
        if (nowOut & (1 << 3)) {
            mie.GpioWrite(3, mie.m_gpio[3]);
        }
        return;
    }
    case 0x10:
        if (!(mie.m_jvsLcr & 0x80)) {
            mie.m_jvsSend.push_back(v);
        }
        return;
    case 0x12: mie.m_jvsDest = v; return;
    case 0x13: mie.m_jvsLcr = v; return;
    case 0x30: mie.m_irqEnable = v; mie.RecalcIrq(); return;
    case 0x50: mie.m_mapleIrqLevel = v; return;
    case 0x70: mie.m_irqPending = v; mie.RecalcIrq(); return;
    case 0x90:
        if ((mie.m_jvsControl & 1) && !(v & 1)) {
            // (the message is complete: decode it, hand it to the board, keep the reply encoded for the UART)
            std::vector<uint8_t> message = std::move(mie.m_jvsSend);
            mie.m_jvsSend.clear();
            Decode(message);
            static const bool trace = getenv("NAOMICOMP_TRACE_MAPLE");
            if (trace) {
                fprintf(stderr, "jvs:");
                for (uint8_t b : message) {
                    fprintf(stderr, " %02X", b);
                }
                fprintf(stderr, "\n");
            }
            mie.m_jvs.Message(message.data(), static_cast<uint32_t>(message.size()), mie.m_jvsReply);
            if (FILE *log = MapleLog()) {
                fprintf(log, "J");
                for (uint8_t b : message) {
                    fprintf(log, " %02X", b);
                }
                fprintf(log, " |");
                for (uint8_t b : mie.m_jvsReply) {
                    fprintf(log, " %02X", b);
                }
                fprintf(log, "\n");
            }
            if (trace) {
                fprintf(stderr, "jvs reply:");
                for (uint8_t b : mie.m_jvsReply) {
                    fprintf(stderr, " %02X", b);
                }
                fprintf(stderr, "\n");
            }
            Encode(mie.m_jvsReply);
            mie.m_jvsRead = 0;
        }
        mie.m_jvsControl = v;
        return;
    default: return;
    }
}

void Mie::Serialize(Archive &ar) {
    ar.Pod(native);
    if (native) {
        m_native->Serialize(ar);
        ar.Pod(m_clock);
        ar.Pod(m_nativeDue);
        ar.Vec(m_nativeReply);
        ar.Pod(m_jvs.m_address);
        ar.Pod(eeprom.data); // (the game's settings: Crazy Taxi writes them while it starts)
        return;
    }
    m_cpu.Serialize(ar);
    ar.Pod(m_ram);
    ar.Pod(m_tbuf);
    ar.Pod(m_reply);
    ar.Pod(m_replySize);
    ar.Pod(m_replyPartial);
    ar.Pod(m_control);
    ar.Pod(m_lreg);
    ar.Pod(m_gpio);
    ar.Pod(m_gpioDir);
    ar.Pod(m_irqEnable);
    ar.Pod(m_irqPending);
    ar.Pod(m_mapleIrqLevel);
    ar.Pod(m_jvsControl);
    ar.Pod(m_jvsDest);
    ar.Pod(m_jvsLcr);
    ar.Pod(m_timer);
    ar.Pod(m_jvs.m_address);
    ar.Pod(m_jvs.m_resets);
    ar.Vec(m_jvsSend);
    ar.Vec(m_jvsReply);
    ar.Pod(m_jvsRead);
    ar.Pod(eeprom.data);
}

} // namespace naomicomp
