// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "c352.h"

#include "../runtime/state.h"

#include <cstring>

namespace mare {
namespace {
constexpr uint16_t kBusy = 0x8000, kKeyOn = 0x4000, kKeyOff = 0x2000, kLooped = 0x0800, kRearLeft = 0x0200, kFrontLeft = 0x0100, kRight = 0x0080, kBack = 0x0040,
                   kLink = 0x0020, kNoise = 0x0010, kMuLaw = 0x0008, kPlain = 0x0004, kLoops = 0x0002, kReverse = 0x0001;
} // namespace

C352::C352() {
    int level = 0;
    for (int i = 0; i < 128; i++) {
        m_law[i] = static_cast<int16_t>(level << 5);
        m_law[i + 128] = static_cast<int16_t>(~(level << 5) & 0xFFE0);
        level += i < 16 ? 1 : i < 24 ? 2 : i < 48 ? 4 : i < 100 ? 8 : 16;
    }
    Reset();
}

void C352::Reset() {
    memset(m_voice, 0, sizeof m_voice);
    m_noise = 0x1234;
    m_control = 0;
}

uint16_t C352::Read(uint32_t offset) const {
    return offset < 0x100 ? m_voice[offset / 8].reg[offset & 7] : offset == 0x200 ? m_control : 0;
}

void C352::Write(uint32_t offset, uint16_t data, uint16_t mask) {
    if (offset < 0x100) {
        uint16_t &r = m_voice[offset / 8].reg[offset & 7];
        r = static_cast<uint16_t>((r & ~mask) | (data & mask));
    } else if (offset == 0x200) {
        m_control = static_cast<uint16_t>((m_control & ~mask) | (data & mask));
    } else if (offset == 0x202 && mask == 0xFFFF) { // (all the voices marked start or stop now)
        for (Voice &v : m_voice) {
            uint16_t &flags = v.reg[kFlags];
            if (flags & kKeyOn) {
                v.at = static_cast<uint32_t>(v.reg[kBank]) << 16 | v.reg[kStart];
                v.now = v.last = 0;
                v.step = 0xFFFF;
                flags = static_cast<uint16_t>((flags | kBusy) & ~(kKeyOn | kLooped));
                memset(v.volume, 0, sizeof v.volume);
            }
            if (flags & kKeyOff) {
                flags &= static_cast<uint16_t>(~(kBusy | kKeyOff));
                v.step = 0xFFFF;
            }
        }
    }
}

void C352::Next(Voice &v) {
    uint16_t &flags = v.reg[kFlags];
    v.last = v.now;
    if (flags & kNoise) {
        m_noise = static_cast<uint16_t>(m_noise >> 1 ^ (m_noise & 1 ? 0xFFF6 : 0));
        v.now = static_cast<int16_t>(m_noise);
        return;
    }
    const uint32_t at = v.at & 0xFFFFFF;
    const uint8_t s = at < romSize ? rom[at] : 0;
    v.now = flags & kMuLaw ? m_law[s] : static_cast<int16_t>(static_cast<int8_t>(s) * 256);
    const uint16_t low = static_cast<uint16_t>(v.at);
    if ((flags & kLoops) && (flags & kReverse)) { // (there and back)
        if ((flags & kBack) && low == v.reg[kLoop]) {
            flags &= static_cast<uint16_t>(~kBack);
        } else if (!(flags & kBack) && low == v.reg[kEnd]) {
            flags |= kBack;
        }
        v.at += flags & kBack ? -1u : 1u;
    } else if (low == v.reg[kEnd]) {
        if ((flags & kLink) && (flags & kLoops)) { // (longer than a bank: on to the next)
            v.at = static_cast<uint32_t>(v.reg[kStart]) << 16 | v.reg[kLoop];
            flags |= kLooped;
        } else if (flags & kLoops) {
            v.at = (v.at & 0xFF0000) | v.reg[kLoop];
            flags |= kLooped;
        } else {
            flags = static_cast<uint16_t>((flags | kKeyOff) & ~kBusy);
            v.now = 0;
        }
    } else {
        v.at += flags & kReverse ? -1u : 1u;
    }
}

void C352::Step(int32_t out[4]) {
    out[0] = out[1] = out[2] = out[3] = 0;
    for (Voice &v : m_voice) {
        if (!(v.reg[kFlags] & kBusy)) {
            continue;
        }
        const uint32_t next = v.step + v.reg[kPitch];
        if (next & 0x10000) {
            Next(v);
        }
        if ((next ^ v.step) & 0x18000) {
            const uint8_t want[4] = {static_cast<uint8_t>(v.reg[kFront] >> 8), static_cast<uint8_t>(v.reg[kFront]), static_cast<uint8_t>(v.reg[kRear] >> 8),
                                     static_cast<uint8_t>(v.reg[kRear])};
            for (int i = 0; i < 4; i++) {
                v.volume[i] = static_cast<uint8_t>(v.volume[i] + (v.volume[i] < want[i]) - (v.volume[i] > want[i]));
            }
        }
        v.step = next & 0xFFFF;
        int32_t s = v.now;
        const uint16_t flags = v.reg[kFlags];
        if (!(flags & kPlain)) { // (between the two)
            s = static_cast<int16_t>(v.last + static_cast<int32_t>((static_cast<int64_t>(v.step) * (v.now - v.last)) >> 16));
        }
        out[0] += ((flags & kFrontLeft ? -s : s) * v.volume[0]) >> 8;
        out[1] += ((flags & kRight ? -s : s) * v.volume[1]) >> 8;
        out[2] += ((flags & kRearLeft ? -s : s) * v.volume[2]) >> 8;
        out[3] += ((flags & kRight ? -s : s) * v.volume[3]) >> 8;
    }
    for (int i = 0; i < 4; i++) {
        out[i] = static_cast<int16_t>(out[i] >> 3);
    }
}

void C352::Serialize(Archive &ar) {
    ar.Pod(m_voice);
    ar.Pod(m_noise);
    ar.Pod(m_control);
}

} // namespace mare
