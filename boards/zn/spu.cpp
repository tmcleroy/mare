// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "spu.h"
#include "spu_gauss.h"

#include <algorithm>
#include <cstring>

namespace mare::zn {
namespace {
constexpr uint32_t kRamMask = 0x7FFFF;

// Where MiSTer's core and psx-spx differ we follow psx-spx, whose figures are from tests of a console. Built with ZN_SPU_AS_CORE
// (tools/reference/zn-spu) these few are the core's instead, so that all the rest can be compared
#ifdef ZN_SPU_AS_CORE
constexpr bool kAsCore = true;
#else
constexpr bool kAsCore = false;
#endif
constexpr int32_t kSlow = kAsCore ? 0x5FFF : 0x6000;    // above this a rising exponential envelope slows down
constexpr uint32_t kFastest = kAsCore ? 0x3FFF : 0x4000; // the highest pitch

int32_t Clip(int32_t v) {
    return std::clamp(v, -0x8000, 0x7FFF);
}

// The half-band filter between 44100 and 22050 Hz (39 taps; every other one is 0 but the middle)
constexpr int32_t kFir[39] = {-1, 0, 2, 0, -0xA, 0, 0x23, 0, -0x67, 0, 0x10A, 0, -0x268, 0, 0x534, 0, -0xB90, 0, 0x2806, 0x4000,
                              0x2806, 0, -0xB90, 0, 0x534, 0, -0x268, 0, 0x10A, 0, -0x67, 0, 0x23, 0, -0xA, 0, 2, 0, -1};

// The reverb's registers, from 0x1F801DC0
enum { dAPF1, dAPF2, vIIR, vCOMB1, vCOMB2, vCOMB3, vCOMB4, vWALL, vAPF1, vAPF2, mLSAME, mRSAME, mLCOMB1, mRCOMB1, mLCOMB2,
       mRCOMB2, dLSAME, dRSAME, mLDIFF, mRDIFF, mLCOMB3, mRCOMB3, mLCOMB4, mRCOMB4, dLDIFF, dRDIFF, mLAPF1, mRAPF1, mLAPF2,
       mRAPF2, vLIN, vRIN };
} // namespace

Spu::Spu()
    : m_ram(0x80000) {}

void Spu::Reset() {
    std::vector<uint64_t> *const log = record;
    *this = Spu();
    record = log;
}

void Spu::StartRecord(std::vector<uint64_t> &log, std::vector<uint8_t> &memory) {
    memory = m_ram;
    record = &log;
    for (uint32_t at = 0; at < 0x200; at += 2) {
        if ((at < 0x188 || at > 0x18E) && at != 0x19C && at != 0x19E && at != 0x1A8 && at != 0x1AE && (at < 0x1B8 || at > 0x1BE) &&
            !(at < 0x180 && (at & 0xE) == 0xC)) {
            Record(1, at, m_regs[at / 2]);
        }
    }
}

void Spu::Envelope::Step(int32_t &level, uint32_t rate, bool exponential, bool decrease, bool negative) {
    const int shift = static_cast<int>(rate >> 2), value = static_cast<int>(rate & 3);
    int32_t step = 7 - value;
    if (decrease != negative) {
        step = ~step;
    }
    step *= 1 << std::max(0, 11 - shift);
    uint32_t add = 0x8000u >> std::min(31, std::max(0, shift - 11));
    if (exponential && !decrease && level > kSlow) {
        if (shift < 10) {
            step >>= 2;
        } else if (shift >= 11) {
            add >>= 2;
        } else {
            step >>= 1;
            add >>= 1;
        }
    } else if (exponential && decrease) {
        step = step * level >> 15;
    }
    if (rate != 0x7F) {
        add = std::max(add, 1u);
    }
    counter += add;
    if (!(counter & 0x8000)) {
        return;
    }
    counter = 0;
    level += step;
    if (!decrease) {
        level = Clip(level);
    } else if (negative) {
        level = std::clamp(level, -0x8000, 0);
    } else {
        level = std::max(level, 0);
    }
}

// A volume written takes effect when the voice's turn has passed: heard from the next sample on
void Spu::Volume::Step() {
    if (reg & 0x8000) {
        sweep.Step(now, reg & 0x7F, reg & 0x4000, reg & 0x2000, reg & 0x1000);
    } else {
        now = static_cast<int16_t>(reg << 1);
        sweep.counter = 0;
    }
}

uint16_t Spu::Read(uint32_t offset) const {
    offset &= 0x3FE;
    if (offset < 0x180) {
        const Voice &v = m_voice[offset >> 4];
        switch (offset & 0xE) {
        case 0xC: return static_cast<uint16_t>(v.level);
        case 0xE: return v.repeat;
        default: return m_regs[offset / 2];
        }
    }
    if (offset >= 0x200 && offset < 0x260) {
        const Voice &v = m_voice[(offset - 0x200) / 4];
        return static_cast<uint16_t>(offset & 2 ? v.right.now : v.left.now);
    }
    switch (offset) {
    case 0x19C: return static_cast<uint16_t>(m_end);
    case 0x19E: return static_cast<uint16_t>(m_end >> 16);
    case 0x1AE: return static_cast<uint16_t>((m_status & 0x7C0) | (m_control & 0x3F) | (m_control & 0x20) << 2 | (m_captureAt & 0x200 ? 0x800 : 0));
    case 0x1B8: return static_cast<uint16_t>(m_mainLeft.now);
    case 0x1BA: return static_cast<uint16_t>(m_mainRight.now);
    default: return m_regs[offset / 2];
    }
}

void Spu::Write(uint32_t offset, uint16_t value) {
    offset &= 0x3FE;
    m_regs[offset / 2] = value;
    if (offset != 0x1A8) {
        Record(1, offset, value);
    }
    auto low = [value](uint32_t &r) { r = (r & 0xFFFF0000) | value; };
    auto high = [value](uint32_t &r) { r = (r & 0xFFFF) | static_cast<uint32_t>(value & 0xFF) << 16; };
    if (offset < 0x180) {
        Voice &v = m_voice[offset >> 4];
        switch (offset & 0xE) {
        case 0x0: v.left.reg = value; break;
        case 0x2: v.right.reg = value; break;
        case 0x4: v.pitch = value; break;
        case 0x6: v.start = value; break;
        case 0x8:
        case 0xA:
            (offset & 2 ? v.adsrHigh : v.adsrLow) = value;
            v.adsrWritten = true;
            break;
        case 0xC: v.level = static_cast<int16_t>(value); break;
        default:
            v.repeat = value;
            v.repeatWritten = true;
            break;
        }
        return;
    }
    if (offset >= 0x1C0 && offset < 0x200) {
        m_rev[(offset - 0x1C0) / 2] = value;
        return;
    }
    switch (offset) {
    case 0x180: m_mainLeft.reg = value; break;
    case 0x182: m_mainRight.reg = value; break;
    case 0x184: m_revLeftVol = static_cast<int16_t>(value); break;
    case 0x186: m_revRightVol = static_cast<int16_t>(value); break;
    case 0x188: m_keyOn |= value; break;
    case 0x18A: m_keyOn |= static_cast<uint32_t>(value & 0xFF) << 16; break;
    case 0x18C: m_keyOff |= value; break;
    case 0x18E: m_keyOff |= static_cast<uint32_t>(value & 0xFF) << 16; break;
    case 0x190: low(m_fm); break;
    case 0x192: high(m_fm); break;
    case 0x194: low(m_noiseOn); break;
    case 0x196: high(m_noiseOn); break;
    case 0x198: low(m_reverbOn); break;
    case 0x19A: high(m_reverbOn); break;
    case 0x1A2:
        m_revBase = value;
        m_revAt = static_cast<uint32_t>(value) * 4;
        break;
    case 0x1A4: m_irqAddress = value; break;
    case 0x1A6:
        m_transfer = value;
        m_at = static_cast<uint32_t>(value) * 8;
        break;
    case 0x1A8: PutHalf(value); break;
    case 0x1AA:
        m_control = value;
        if (!(value & 0x40)) {
            m_status &= ~0x40;
        }
        break;
    default: break;
    }
}

void Spu::PutHalf(uint16_t value) {
    Record(2 + (m_at >> 16), m_at & 0xFFFF, value);
    Watch(m_at);
    memcpy(&m_ram[m_at], &value, 2);
    m_at = (m_at + 2) & kRamMask;
}

void Spu::DmaWrite(uint32_t word) {
    PutHalf(static_cast<uint16_t>(word));
    PutHalf(static_cast<uint16_t>(word >> 16));
}

uint32_t Spu::DmaRead() {
    uint16_t half[2];
    for (uint16_t &h : half) {
        Watch(m_at);
        memcpy(&h, &m_ram[m_at], 2);
        m_at = (m_at + 2) & kRamMask;
    }
    return half[0] | static_cast<uint32_t>(half[1]) << 16;
}

void Spu::StepAdsr(Voice &v) {
    const uint32_t adsr = v.adsrLow | static_cast<uint32_t>(v.adsrHigh) << 16;
    switch (v.phase) {
    case kAttack:
        v.envelope.Step(v.level, adsr >> 8 & 0x7F, adsr >> 15 & 1, false);
        if (v.level >= 0x7FFF) {
            v.phase = kDecay;
            v.envelope.counter = 0;
        }
        break;
    case kDecay:
        v.envelope.Step(v.level, (adsr >> 4 & 0xF) << 2, true, true);
        if (v.level <= static_cast<int32_t>(((adsr & 0xF) + 1) * 0x800)) {
            v.phase = kSustain;
            v.envelope.counter = 0;
        }
        break;
    case kSustain:
        v.envelope.Step(v.level, adsr >> 22 & 0x7F, adsr >> 31 & 1, adsr >> 30 & 1);
        break;
    case kRelease:
        v.envelope.Step(v.level, (adsr >> 16 & 0x1F) << 2, adsr >> 21 & 1, true);
        if (v.level == 0) {
            v.phase = kOff;
        }
        break;
    default:
        break;
    }
}

// One voice's turn. Each sample it reads its block's first half word and the one with the sample it is at; keys are looked at
// last, so a voice keyed on is heard from the next sample
void Spu::RunVoice(int n, int32_t noise) {
    static constexpr int32_t kPos[5] = {0, 60, 115, 98, 122}, kNeg[5] = {0, 0, -52, -55, -60};
    Voice &v = m_voice[n];
    const uint32_t bit = 1u << n;
    if (v.repeatWritten) {
        v.repeatWritten = false;
        v.repeatKept = v.repeatKept || !v.first;
    }
    if (v.adsrWritten) {
        v.adsrWritten = false;
        v.envelope.counter = 0;
    }
    const uint32_t at = v.counter >> 12;
    const uint8_t *block = &m_ram[v.address], flags = block[1];
    const bool start = v.decoded == 0;
    if (v.decoded <= at) {
        Watch(v.address);
        Watch(v.address + 2 + v.decoded / 2);
        const int shift = (block[0] & 15) > 12 ? 9 : block[0] & 15, filter = std::min(block[0] >> 4 & 7, 4);
        for (int i = 0; i < 4; i++, v.decoded++) {
            const int nibble = block[2 + v.decoded / 2] >> (v.decoded & 1 ? 4 : 0) & 15;
            const int32_t s = Clip((static_cast<int16_t>(nibble << 12) >> shift) + (v.old1 * kPos[filter] >> 6) + (v.old2 * kNeg[filter] >> 6));
            v.old2 = v.old1;
            v.old1 = static_cast<int16_t>(s);
            v.samples[3 + v.decoded] = static_cast<int16_t>(s);
        }
    }
    int32_t sample;
    if (m_noiseOn & bit) {
        sample = noise;
    } else {
        const int i = static_cast<int>(v.counter >> 4 & 0xFF);
        const int16_t *s = v.samples + at; // (s[3] is the newest)
        const int32_t a = kGauss[0xFF - i] * s[0], b = kGauss[0x1FF - i] * s[1], c = kGauss[0x100 + i] * s[2], d = kGauss[i] * s[3];
        sample = kAsCore ? (a + b + c + d) >> 15 : (a >> 15) + (b >> 15) + (c >> 15) + (d >> 15);
    }
    v.out = sample * v.level >> 15;
    StepAdsr(v);

    uint32_t step = v.pitch;
    if (n > 0 && (m_fm & bit)) {
        const int32_t factor = m_voice[n - 1].out + 0x8000;
        step = static_cast<uint32_t>(static_cast<int16_t>(v.pitch) * factor >> 15) & 0xFFFF;
    }
    v.counter += std::min(step, kFastest);
    if (start && (flags & 4) && !v.repeatKept) {
        v.repeat = static_cast<uint16_t>(v.address / 8);
    }
    if (v.counter >> 12 >= 28) {
        v.first = false;
        v.counter -= 28 << 12;
        v.decoded = 0;
        std::copy(v.samples + 28, v.samples + 31, v.samples);
        if (flags & 1) {
            m_end |= bit;
            v.address = static_cast<uint32_t>(v.repeat & ~1) * 8;
            if (!(flags & 2) && !(m_noiseOn & bit)) {
                v.phase = kOff;
                v.level = 0;
            }
        } else {
            v.address = (v.address + 16) & kRamMask;
        }
    }

    if ((m_keyOff & bit) && v.phase != kOff && v.phase != kRelease) {
        v.phase = kRelease;
        v.envelope.counter = 0;
    }
    if (m_keyOn & bit) {
        m_end &= ~bit;
        v.phase = kAttack;
        v.level = kAsCore ? v.level : 0;
        v.envelope.counter = 0;
        v.address = static_cast<uint32_t>(v.start & ~1) * 8;
        v.counter = v.decoded = 0;
        v.old1 = v.old2 = 0;
        v.samples[0] = v.samples[1] = v.samples[2] = 0;
        v.first = true;
        v.repeatKept = v.adsrWritten = false;
    }
}

void Spu::Noise() {
    const int shift = m_control >> 10 & 15, step = (m_control >> 8 & 3) + 4;
    m_noiseTimer -= step;
    const int parity = (m_noise >> 15 ^ m_noise >> 12 ^ m_noise >> 11 ^ m_noise >> 10 ^ 1) & 1;
    if (kAsCore) { // (another account of the steps between two shifts: 1, 1.4, 1.67, 1.86 times as fast, not 1, 1.25, 1.5, 1.75)
        static constexpr uint32_t kMore[4] = {0, 84, 140, 180};
        uint32_t count = static_cast<uint32_t>(m_noiseTimer + step) + kMore[m_control >> 8 & 3];
        count += (count & 0xFFFF) >= 210 ? 0x20000 - 210 : 0x10000;
        if (count >= 0x80000000u >> shift) {
            count &= (0x80000000u >> shift) - 1;
            m_noise = static_cast<uint16_t>(m_noise << 1 | parity);
        }
        m_noiseTimer = static_cast<int32_t>(count);
        return;
    }
    if (m_noiseTimer < 0) {
        m_noise = static_cast<uint16_t>(m_noise << 1 | parity);
        m_noiseTimer += 0x20000 >> shift;
        if (m_noiseTimer < 0) {
            m_noiseTimer += 0x20000 >> shift;
        }
    }
}

uint32_t Spu::RevAt(uint32_t at) const {
    at = (at & 0x3FFFF) + m_revAt;
    return (at > 0x3FFFF ? at + m_revBase * 4u : at) & 0x3FFFF;
}

int32_t Spu::RevRead(uint32_t at) {
    int16_t v;
    at = RevAt(at) * 2;
    Watch(at);
    memcpy(&v, &m_ram[at], 2);
    return v;
}

// (with the reverb off the writes become reads: seen on the RAM's pins)
void Spu::RevWrite(uint32_t at, int32_t value) {
    const int16_t v = static_cast<int16_t>(value);
    at = RevAt(at) * 2;
    Watch(at);
    if (m_control & 0x80) {
        memcpy(&m_ram[at], &v, 2);
    }
}

// One side a sample, at 22050 Hz each. The arithmetic (products kept one bit longer, then halved) is the core's
void Spu::Reverb(const int32_t in[2], int32_t out[2]) {
    const uint32_t t = m_revTick++, side = t & 1;
    m_down[0][t & 63] = in[0];
    m_down[1][t & 63] = in[1];
    auto vol = [this](uint32_t reg) { return static_cast<int32_t>(static_cast<int16_t>(m_rev[reg])); };
    auto place = [this](uint32_t reg) { return static_cast<uint32_t>(m_rev[reg]) * 4; };
    auto times = [](int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<int64_t>(a) * b >> 14); };

    int64_t sum = 0;
    for (uint32_t i = 0; i < 39; i++) {
        sum += static_cast<int64_t>(kFir[i]) * m_down[side][(t - i) & 63];
    }
    const int32_t input = times(kAsCore ? in[side] : Clip(static_cast<int32_t>(sum >> 15)), vol(vLIN + side));
    if (m_control & 0x80) {
        const uint32_t same = place(mLSAME + side), other = place(mLDIFF + side);
        const int32_t fromSame = RevRead(place(dLSAME + side)), fromOther = RevRead(place(dRDIFF - side));
        const int32_t oldSame = RevRead(same - 1), oldOther = RevRead(other - 1), iir = vol(vIIR);
        auto reflect = [&](int32_t from, int32_t old) {
            const int32_t a = Clip((times(from, vol(vWALL)) + input) >> 1);
            const int32_t keep = iir != -0x8000 ? 0x8000 - iir : old == -0x8000 ? 0 : -0x10000; // (the chip's own oddity)
            return Clip((times(a, iir) + times(keep, old)) >> 1);
        };
        const int32_t a = reflect(fromSame, oldSame), b = reflect(fromOther, oldOther);
        RevWrite(same, a);
        RevWrite(other, b);
    }
    const uint32_t apf1 = place(mLAPF1 + side), apf2 = place(mLAPF2 + side);
    const int32_t comb = times(RevRead(place(mLCOMB1 + side)), vol(vCOMB1)) + times(RevRead(place(mLCOMB2 + side)), vol(vCOMB2)) +
                         times(RevRead(place(mLCOMB3 + side)), vol(vCOMB3)) + times(RevRead(place(mLCOMB4 + side)), vol(vCOMB4));
    const int32_t back1 = RevRead(apf1 - place(dAPF1)), back2 = RevRead(apf2 - place(dAPF2));
    const int32_t a = Clip((comb + times(back1, std::min(-vol(vAPF1), 0x7FFF))) >> 1);
    const int32_t b = Clip(back1 + ((times(a, vol(vAPF1)) + times(back2, std::min(-vol(vAPF2), 0x7FFF))) >> 1));
    RevWrite(apf1, a);
    RevWrite(apf2, b);
    m_up[side][t >> 1 & 31] = Clip(back2 + (b * vol(vAPF2) >> 15));
    if (side) {
        m_revAt = m_revAt == 0x3FFFF ? m_revBase * 4u : m_revAt + 1;
    }

    // Back up to 44100 Hz: each side's samples with zeros between them, through the same filter at twice its gain
    for (uint32_t s = 0; s < 2; s++) {
        const uint32_t since = (t - s) & 1, newest = (t - s - since) >> 1;
        sum = 0;
        for (uint32_t i = since; i < 39; i += 2) {
            sum += static_cast<int64_t>(kFir[i]) * m_up[s][(newest - (i >> 1)) & 31];
        }
        out[s] = (kAsCore ? m_up[s][newest & 31] : Clip(static_cast<int32_t>(sum >> 14))) * (s ? m_revRightVol : m_revLeftVol) >> 15;
    }
}

void Spu::Sample(int16_t &left, int16_t &right) {
    Record(0, 0, 0);
    int32_t dry[2] = {}, wet[2] = {};
    for (int n = 0; n < 24; n++) {
        Voice &v = m_voice[n];
        const int32_t leftVolume = v.left.now, rightVolume = v.right.now;
        RunVoice(n, static_cast<int16_t>(m_noise));
        const int32_t l = v.out * leftVolume >> 15, r = v.out * rightVolume >> 15;
        v.left.Step();
        v.right.Step();
        dry[0] += l;
        dry[1] += r;
        if (m_reverbOn >> n & 1) {
            wet[0] += l;
            wet[1] += r;
        }
    }
    m_keyOn = m_keyOff = 0;
    Watch(m_at); // (looked at even when nothing is being sent)
    if (!(m_control & 0x4000)) { // (silences the voices, not their echo)
        dry[0] = dry[1] = 0;
    }
    int32_t back[2];
    if (!kAsCore) {
        wet[0] = Clip(wet[0]);
        wet[1] = Clip(wet[1]);
    }
    Reverb(wet, back);

    // The last output of voices 1 and 3 is kept in RAM (the CD's part is silent here: there is no drive)
    auto capture = [this](uint32_t base, int32_t value) {
        const int16_t s = static_cast<int16_t>(Clip(value));
        Watch(base + m_captureAt);
        memcpy(&m_ram[base + m_captureAt], &s, 2);
    };
    capture(0x000, 0);
    capture(0x400, 0);
    capture(0x800, m_voice[1].out);
    capture(0xC00, m_voice[3].out);
    m_captureAt = (m_captureAt + 2) & 0x3FF;
    Noise();

    m_mainLeft.Step();
    m_mainRight.Step();
    const bool on = kAsCore || (m_control & 0x8000);
    left = static_cast<int16_t>(on ? Clip(static_cast<int32_t>(static_cast<int64_t>(dry[0] + back[0]) * m_mainLeft.now >> 15)) : 0);
    right = static_cast<int16_t>(on ? Clip(static_cast<int32_t>(static_cast<int64_t>(dry[1] + back[1]) * m_mainRight.now >> 15)) : 0);
}

} // namespace mare::zn
