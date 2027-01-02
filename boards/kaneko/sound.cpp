// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "sound.h"

#include "../../runtime/state.h"
#include "../../third_party/ymfm_opn.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mare::kaneko {

namespace {
constexpr uint64_t kNever = std::numeric_limits<uint64_t>::max();
constexpr uint64_t kSampleClocks = 60; // from one sample heard to the next
constexpr uint64_t kFmClocks = 72;     // the chip's own, which its timers count (its divider as every game here leaves it)
constexpr int kMade = 15;              // (its outputs come every 4 clocks, where the square waves are made)
constexpr int kTaps = 288;
} // namespace

struct SoundChip::Chip : public ymfm::ymfm_interface {
    explicit Chip(std::vector<int16_t> &heard)
        : heard(heard) {
        // (from 750 kHz to 50 kHz: a windowed sinc, 20 kHz. In whole numbers, so that every machine makes the same)
        double taps[kTaps], sum = 0;
        for (int i = 0; i < kTaps; i++) {
            const double cut = 20000.0 / 750000, n = i - (kTaps - 1) / 2.0, x = 2 * M_PI * i / (kTaps - 1);
            taps[i] = std::sin(2 * M_PI * cut * n) / (M_PI * n) * (0.42 - 0.5 * std::cos(x) + 0.08 * std::cos(2 * x));
            sum += taps[i];
        }
        for (int i = 0; i < kTaps; i++) {
            filter[i] = static_cast<int32_t>(std::lround(taps[i] / sum * 65536));
        }
        Reset();
    }
    void Reset() {
        ym = std::make_unique<ymfm::ym2203>(*this);
        ym->set_fidelity(ymfm::OPN_FIDELITY_MAX);
        t = {};
        ym->reset();
    }
    void ymfm_set_timer(uint32_t which, int32_t duration) override { // (they count the chip's own samples)
        t.timerAt[which] = duration < 0 ? kNever : t.now - t.now % kFmClocks + static_cast<uint64_t>(duration);
    }
    void ymfm_set_busy_end(uint32_t clocks) override { t.busyUntil = t.now + clocks; }
    bool ymfm_is_busy() override { return t.now < t.busyUntil; }
    void ymfm_update_irq(bool asserted) override { t.irq = asserted; }

    void Run(uint64_t now) {
        for (;;) {
            const uint64_t at = std::min({t.timerAt[0], t.timerAt[1], t.sampleAt});
            if (at > now) {
                break;
            }
            t.now = std::max(t.now, at);
            if (t.timerAt[0] == at || t.timerAt[1] == at) {
                const uint32_t which = t.timerAt[0] == at ? 0 : 1;
                t.timerAt[which] = kNever;
                m_engine->engine_timer_expired(which);
            } else {
                Step();
                t.sampleAt += kSampleClocks;
            }
        }
        t.now = std::max(t.now, now);
    }
    void Step() {
        ymfm::ym2203::output_data out[kMade];
        if (!leftOut) {
            ym->generate(out, kMade);
        } else {
            for (auto &one : out) {
                ym->generate(&one, 1);
                one.data[0] = ym->fm_of(~leftOut & 7);
                if (leftOut & 8) {
                    one.data[1] = one.data[2] = one.data[3] = 0;
                }
            }
        }
        for (const auto &one : out) {
            // (the three squares never go below nothing: what is left of them in the speaker is their change, as behind the
            // board's capacitors)
            t.line[t.at] = one.data[0] + one.data[1] + one.data[2] + one.data[3];
            t.at = (t.at + 1) % kTaps;
        }
        int64_t sum = 0;
        for (int i = 0; i < kTaps; i++) {
            sum += static_cast<int64_t>(filter[i]) * t.line[t.at + i < kTaps ? t.at + i : t.at + i - kTaps];
        }
        const int64_t now = sum * 4 / 5; // (16 more bits than the sample)
        t.middle += (now - t.middle) >> 10; // (8 Hz)
        heard.push_back(static_cast<int16_t>(std::clamp<int64_t>((now - t.middle) >> 16, -32768, 32767)));
    }

    std::vector<int16_t> &heard;
    int32_t filter[kTaps] = {};
    std::unique_ptr<ymfm::ym2203> ym;
    uint32_t leftOut = 0;
    struct Times {
        uint64_t now = 0, timerAt[2] = {kNever, kNever}, busyUntil = 0, sampleAt = kSampleClocks;
        int64_t middle = 0;
        int32_t line[kTaps] = {};
        int32_t at = 0, irq = 0;
    } t;
};

SoundChip::SoundChip()
    : m_chip(std::make_unique<Chip>(out)) {}
SoundChip::~SoundChip() = default;
void SoundChip::Reset() { m_chip->Reset(); }
void SoundChip::Run(uint64_t now) { m_chip->Run(now); }
uint8_t SoundChip::Read(int address) { return m_chip->ym->read(static_cast<uint32_t>(address)); }
void SoundChip::Write(int address, uint8_t value) { m_chip->ym->write(static_cast<uint32_t>(address), value); }
bool SoundChip::Interrupt() const { return m_chip->t.irq; }
void SoundChip::LeaveOut(uint32_t voices) { m_chip->leftOut = voices; }
uint64_t SoundChip::NextTimer() const { return std::min(m_chip->t.timerAt[0], m_chip->t.timerAt[1]); }

void SoundChip::Serialize(Archive &ar) {
    std::vector<uint8_t> chip;
    if (ar.Saving()) {
        ymfm::ymfm_saved_state state(chip, true);
        m_chip->ym->save_restore(state);
    }
    ar.Vec(chip);
    if (!ar.Saving() && ar.Ok()) {
        ymfm::ymfm_saved_state state(chip, false);
        m_chip->ym->save_restore(state);
    }
    ar.Pod(m_chip->t); // (after the chip, whose reading back may set its timers)
}

} // namespace mare::kaneko
