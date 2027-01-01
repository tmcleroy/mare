// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The PlayStation's sound unit: 24 voices of ADPCM from 512 KB of its own RAM, each with an envelope, noise, modulation by
// the voice before it, and a reverb. One Sample() is 1/44100 s. After psx-spx.
#pragma once

#include <cstdint>
#include <vector>

namespace mare::zn {

class Spu {
public:
    Spu();
    void Reset();
    uint16_t Read(uint32_t offset) const; // offset from 0x1F801C00
    void Write(uint32_t offset, uint16_t value);
    void DmaWrite(uint32_t word);
    uint32_t DmaRead();
    void Sample(int16_t &left, int16_t &right);
    // True once after the address the program watches was reached
    bool TakeInterrupt() {
        const bool was = m_interrupt;
        m_interrupt = false;
        return was;
    }

    // For comparing with the core (tools/reference/zn-spu): what it is sent, as kind << 32 | place << 16 | value; kind 0 is a
    // sample, 1 a register, 2 and up a half word of RAM (kind - 2 is the place's top bits). `StartRecord` puts the registers first
    std::vector<uint64_t> *record = nullptr;
    void StartRecord(std::vector<uint64_t> &log, std::vector<uint8_t> &memory);

    template <typename Ar>
    void Serialize(Ar &ar) {
        ar.Vec(m_ram);
        ar.Pod(m_regs);
        ar.Pod(m_voice);
        ar.Pod(m_mainLeft);
        ar.Pod(m_mainRight);
        ar.Pod(m_fm);
        ar.Pod(m_noiseOn);
        ar.Pod(m_reverbOn);
        ar.Pod(m_end);
        ar.Pod(m_keyOn);
        ar.Pod(m_keyOff);
        ar.Pod(m_control);
        ar.Pod(m_status);
        ar.Pod(m_irqAddress);
        ar.Pod(m_transfer);
        ar.Pod(m_at);
        ar.Pod(m_interrupt);
        ar.Pod(m_noiseTimer);
        ar.Pod(m_noise);
        ar.Pod(m_captureAt);
        ar.Pod(m_rev);
        ar.Pod(m_revBase);
        ar.Pod(m_revLeftVol);
        ar.Pod(m_revRightVol);
        ar.Pod(m_revAt);
        ar.Pod(m_down);
        ar.Pod(m_up);
        ar.Pod(m_revTick);
    }

private:
    struct Envelope {
        uint32_t counter = 0;
        // One step of an envelope; `rate` is shift << 2 | step
        void Step(int32_t &level, uint32_t rate, bool exponential, bool decrease, bool negative = false);
    };
    struct Volume {
        uint16_t reg = 0;
        int32_t now = 0;
        Envelope sweep;
        void Step();
    };
    enum Phase { kOff, kAttack, kDecay, kSustain, kRelease };
    struct Voice {
        Volume left, right;
        uint16_t pitch = 0, start = 0, adsrLow = 0, adsrHigh = 0, repeat = 0;
        bool repeatWritten = false, repeatKept = false, first = false, adsrWritten = false;
        int32_t level = 0;
        Envelope envelope;
        Phase phase = kOff;
        uint32_t address = 0, counter = 0, decoded = 0; // (of the block's 28, four at a time as they are needed)
        int16_t samples[31] = {}; // the block's 28 after the last 3 of the block before
        int16_t old1 = 0, old2 = 0;
        int32_t out = 0;
    };

    // The program's address is watched in units of 8 bytes; once reached, not again until it has been answered
    void Watch(uint32_t address) {
        if ((m_control & 0x8040) == 0x8040 && !(m_status & 0x40) && address >> 3 == m_irqAddress) {
            m_status |= 0x40;
            m_interrupt = true;
        }
    }
    void Record(uint32_t kind, uint32_t at, uint16_t value) {
        if (record) {
            record->push_back(static_cast<uint64_t>(kind) << 32 | at << 16 | value);
        }
    }
    void PutHalf(uint16_t value);
    void RunVoice(int n, int32_t noise);
    void StepAdsr(Voice &v);
    void Noise();
    void Reverb(const int32_t in[2], int32_t out[2]);
    uint32_t RevAt(uint32_t at) const;
    int32_t RevRead(uint32_t at);
    void RevWrite(uint32_t at, int32_t value);

    std::vector<uint8_t> m_ram;
    uint16_t m_regs[0x200] = {}; // as written, for reading back
    Voice m_voice[24];
    Volume m_mainLeft, m_mainRight;
    uint32_t m_fm = 0, m_noiseOn = 0, m_reverbOn = 0, m_end = 0, m_keyOn = 0, m_keyOff = 0;
    uint16_t m_control = 0, m_status = 0, m_irqAddress = 0, m_transfer = 0;
    uint32_t m_at = 0;
    bool m_interrupt = false;
    int32_t m_noiseTimer = 0;
    uint16_t m_noise = 1;
    uint32_t m_captureAt = 0;
    // Reverb: 32 registers, its place in RAM (in half words), and the filters down to 22050 Hz and back
    uint16_t m_rev[32] = {}, m_revBase = 0;
    int16_t m_revLeftVol = 0, m_revRightVol = 0;
    uint32_t m_revAt = 0;
    int32_t m_down[2][64] = {}, m_up[2][32] = {}; // (the left side works on even samples, the right on odd ones)
    uint32_t m_revTick = 0;
};

} // namespace mare::zn
