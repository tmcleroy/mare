// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "taito_fx1a.h"

#include "../../runtime/state.h"
#include "../../third_party/ymfm_opn.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace mare::zn {

namespace {
constexpr uint64_t kNever = std::numeric_limits<uint64_t>::max();
constexpr uint64_t kSampleClocks = 144; // the YM2610B's clocks (8 MHz) from one sample to the next
constexpr uint64_t kFirstSample = 104;  // and from its reset to the first (jt10's, by way of neogecomp)
constexpr uint64_t kSlice = 128;        // the Z80 runs at most this many cycles between looks at the chip's timers
constexpr int kOversample = 9, kTaps = 184;
} // namespace

// The YM2610B and its times, in its own clocks: two to each of the Z80's
struct TaitoFx1aSound::Chip : public ymfm::ymfm_interface {
    explicit Chip(const std::vector<uint8_t> &samples)
        : samples(samples) {
        // (its outputs at 500 kHz, where the square waves are made, taken down to a sample's rate: a windowed sinc, 20 kHz.
        // In whole numbers, so that every machine makes the same)
        double taps[kTaps], sum = 0;
        for (int i = 0; i < kTaps; i++) {
            const double cut = 20000.0 / 500000, n = i - (kTaps - 1) / 2.0, x = 2 * M_PI * i / (kTaps - 1);
            taps[i] = std::sin(2 * M_PI * cut * n) / (M_PI * n) * (0.42 - 0.5 * std::cos(x) + 0.08 * std::cos(2 * x));
            sum += taps[i];
        }
        for (int i = 0; i < kTaps; i++) {
            filter[i] = static_cast<int32_t>(std::lround(taps[i] / sum * 65536));
        }
        Reset();
    }
    void Reset() {
        ym = std::make_unique<ymfm::ym2610b>(*this);
        ym->set_fidelity(ymfm::OPN_FIDELITY_MAX); // (one FM sample in 144 clocks, the chip's own)
        t = {};
        ym->reset();
        t.sampleAt = kFirstSample;
    }

    void ymfm_set_timer(uint32_t which, int32_t duration) override { // (they count the chip's samples)
        const uint64_t last = t.sampleAt > t.now ? t.sampleAt - kSampleClocks : t.sampleAt;
        t.timerAt[which] = duration < 0 ? kNever : last + static_cast<uint64_t>(duration);
    }
    void ymfm_set_busy_end(uint32_t clocks) override {
        t.busyUntil = t.now + clocks;
    }
    bool ymfm_is_busy() override {
        return t.now < t.busyUntil;
    }
    void ymfm_update_irq(bool asserted) override {
        t.irq = asserted;
    }
    uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override { // (one ROM for both kinds of samples)
        const bool adpcm = type == ymfm::ACCESS_ADPCM_A || type == ymfm::ACCESS_ADPCM_B;
        return adpcm && !samples.empty() ? samples[address % samples.size()] : 0;
    }

    void Run(uint64_t now) {
        for (;;) {
            const uint64_t at = std::min({t.timerAt[0], t.timerAt[1], t.sampleAt});
            if (at > now) {
                break;
            }
            if (t.timerAt[0] == at || t.timerAt[1] == at) {
                const uint32_t which = t.timerAt[0] == at ? 0 : 1;
                t.now = at;
                t.timerAt[which] = kNever;
                m_engine->engine_timer_expired(which);
            } else {
                Step();
                t.sampleAt += kSampleClocks;
            }
        }
        t.now = now;
    }
    void Step() {
        ymfm::ym2610b::output_data out[kOversample];
        ym->generate(out, kOversample);
        for (const auto &one : out) { // (the square waves to both sides)
            t.line[0][t.at] = one.data[0] + one.data[2];
            t.line[1][t.at] = one.data[1] + one.data[2];
            t.at = (t.at + 1) % kTaps;
        }
        for (int side = 0; side < 2; side++) {
            int64_t sum = 0;
            const int32_t *line = t.line[side];
            const int first = kTaps - t.at;
            for (int i = 0; i < first; i++) {
                sum += static_cast<int64_t>(filter[i]) * line[t.at + i];
            }
            for (int i = first; i < kTaps; i++) {
                sum += static_cast<int64_t>(filter[i]) * line[i - first];
            }
            t.last[side] = t.made[side];
            t.made[side] = static_cast<int32_t>(std::clamp<int64_t>(sum >> 16, -32768, 32767));
        }
    }

    const std::vector<uint8_t> &samples;
    int32_t filter[kTaps] = {};
    std::unique_ptr<ymfm::ym2610b> ym;
    struct Times {
        uint64_t now = 0, timerAt[2] = {kNever, kNever}, busyUntil = 0, sampleAt = 0;
        int32_t line[2][kTaps] = {}, last[2] = {}, made[2] = {};
        int32_t at = 0, irq = 0;
    } t;
};

TaitoFx1aSound::TaitoFx1aSound(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples)
    : m_program(program)
    , m_cpu(*this)
    , m_chip(std::make_unique<Chip>(samples)) {
    Reset();
}

TaitoFx1aSound::~TaitoFx1aSound() = default;

void TaitoFx1aSound::Reset() {
    memset(m_ram, 0, sizeof m_ram);
    m_bank = 1;
    m_link = {};
    m_cpu.cycles = 0;
    m_chip->Reset();
    ResetProcessor();
}

void TaitoFx1aSound::ResetProcessor() {
    const uint64_t cycles = m_cpu.cycles;
    m_cpu.Reset();
    m_cpu.cycles = cycles;
    m_cpu.SetInterruptLine(m_chip->t.irq);
}

void TaitoFx1aSound::RunTo(uint64_t cycles) {
    while (m_cpu.cycles < cycles) {
        if (m_link.held) {
            m_cpu.cycles = cycles;
        } else {
            const uint64_t timer = std::min(m_chip->t.timerAt[0], m_chip->t.timerAt[1]);
            const uint64_t until = std::min({cycles, m_cpu.cycles + kSlice, timer == kNever ? kNever : (timer + 1) / 2});
            m_cpu.Run(until);
        }
        m_chip->Run(m_cpu.cycles * 2);
        m_cpu.SetInterruptLine(m_chip->t.irq);
    }
}

void TaitoFx1aSound::Sample(uint64_t cycles, int32_t &left, int32_t &right) const {
    const Chip::Times &t = m_chip->t;
    const int64_t at = std::clamp<int64_t>(static_cast<int64_t>(cycles * 2 + kSampleClocks - t.sampleAt), 0, kSampleClocks);
    left = static_cast<int32_t>(t.last[0] + (t.made[0] - t.last[0]) * at / static_cast<int64_t>(kSampleClocks));
    right = static_cast<int32_t>(t.last[1] + (t.made[1] - t.last[1]) * at / static_cast<int64_t>(kSampleClocks));
}

// --- The TC0140SYT ---

void TaitoFx1aSound::UpdateNmi() {
    const bool up = m_link.nmiOn && (m_link.status & 3);
    if (up && !m_link.nmiLine) {
        m_cpu.RaiseNmi();
    }
    m_link.nmiLine = up;
}

bool TaitoFx1aSound::GameWrite(uint32_t address, uint32_t value, int size) {
    if ((address & ~3u) != 0x1FB80000) {
        return false;
    }
    if (!(address & 2)) {
        m_link.gamePlace = value & 15;
        if (size < 4) {
            return true;
        }
        value >>= 16;
    }
    value &= 15;
    const uint8_t place = m_link.gamePlace;
    if (place < 4) {
        m_link.toSound[place] = static_cast<uint8_t>(value);
        m_link.gamePlace++;
        if (place & 1) { // (a whole byte)
            m_link.status |= place == 1 ? 1 : 2;
            UpdateNmi();
        }
    } else if (place == 4) {
        if (m_link.held && !value) {
            ResetProcessor();
        }
        m_link.held = value != 0;
    }
    return true;
}

bool TaitoFx1aSound::GameRead(uint32_t address, uint32_t &value, int size) {
    if ((address & ~3u) != 0x1FB80000) {
        return false;
    }
    value = 0;
    if (!(address & 2) && size < 4) {
        return true;
    }
    const uint8_t place = m_link.gamePlace;
    if (place < 4) {
        value = m_link.toGame[place];
        m_link.gamePlace++;
        if (place & 1) {
            m_link.status &= place == 1 ? ~4 : ~8;
        }
    } else if (place == 4) {
        value = m_link.status;
    }
    if (!(address & 2)) {
        value <<= 16;
    }
    return true;
}

// --- The Z80's side ---

uint8_t TaitoFx1aSound::Read(uint16_t address) {
    if (address < 0x8000) {
        const size_t at = address < 0x4000 ? address : m_bank * 0x4000u + (address & 0x3FFF);
        return at < m_program.size() ? m_program[at] : 0xFF;
    }
    if (address >= 0xC000 && address < 0xE000) {
        return m_ram[address & 0x1FFF];
    }
    if (address >= 0xE000 && address < 0xE004) {
        m_chip->Run(m_cpu.cycles * 2);
        const uint8_t value = m_chip->ym->read(address & 3);
        m_cpu.SetInterruptLine(m_chip->t.irq);
        return value;
    }
    if (address == 0xE201) {
        const uint8_t place = m_link.soundPlace;
        if (place < 4) {
            m_link.soundPlace++;
            if (place & 1) {
                m_link.status &= place == 1 ? ~1 : ~2;
                UpdateNmi();
            }
            return m_link.toSound[place];
        }
        return place == 4 ? m_link.status : 0;
    }
    return 0xFF;
}

void TaitoFx1aSound::Write(uint16_t address, uint8_t value) {
    if (address >= 0xC000 && address < 0xE000) {
        m_ram[address & 0x1FFF] = value;
    } else if (address >= 0xE000 && address < 0xE004) {
        m_chip->Run(m_cpu.cycles * 2);
        m_chip->ym->write(address & 3, value);
        m_cpu.SetInterruptLine(m_chip->t.irq);
    } else if (address == 0xE200) {
        m_link.soundPlace = value & 15;
    } else if (address == 0xE201) {
        const uint8_t place = m_link.soundPlace;
        if (place < 4) {
            m_link.toGame[place] = value & 15;
            m_link.soundPlace++;
            if (place & 1) {
                m_link.status |= place == 1 ? 4 : 8;
            }
        } else if (place == 5 || place == 6) {
            m_link.nmiOn = place == 6;
            UpdateNmi();
        }
    } else if (address == 0xF200) {
        m_bank = value & 7;
    }
}

void TaitoFx1aSound::Serialize(Archive &ar) {
    m_cpu.Serialize(ar);
    ar.Pod(m_ram);
    ar.Pod(m_bank);
    ar.Pod(m_link);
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

} // namespace mare::zn
