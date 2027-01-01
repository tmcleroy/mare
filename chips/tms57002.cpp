// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Olivier Galibert
// See tms57002.h.
#include "tms57002_ops.h"

#include "../runtime/state.h"

#include <algorithm>
#include <cstring>

namespace mare {

#ifdef R3000_WATCH
std::map<std::vector<uint32_t>, std::set<uint8_t>> effectsFound;
#endif

Tms57002::Tms57002()
    : m_memory(0x40000) {
    Reset();
}

void Tms57002::Reset() {
    m_state = (m_state & (kInProgram | kInCoefficients | kHaveAddress)) | kIdle;
    m_pc = m_ca = m_id = m_ba0 = m_ba1 = m_sa = m_repeat = m_repeatNext = m_hostAt = 0;
    m_updateHead = m_updateTail = 0;
    m_st0 &= ~kSt0Reset;
    m_st1 &= ~(kAov | kSfai | kSfao | kAovm | kMovm | kMov | kSfma | kSfmo | kRnd | kCrm | kDbp);
    m_xba = m_xoa = 0;
}

void Tms57002::ProgramLoad(bool line) {
    const uint32_t was = m_state;
    m_state = line ? m_state & ~kInProgram : m_state | kInProgram;
    if ((was ^ m_state) && (m_state & kInProgram)) {
        m_hostAt = m_pc = m_ca = 0;
        m_state &= ~kLoading;
    }
}

void Tms57002::CoefficientLoad(bool line) {
    const uint32_t was = m_state;
    m_state = line ? m_state & ~kInCoefficients : m_state | kInCoefficients;
    if ((was ^ m_state) && (m_state & kInCoefficients)) {
        m_hostAt = 0;
    }
}

void Tms57002::Write(uint8_t data) {
    auto word = [this] { return static_cast<uint32_t>(m_host[0]) << 24 | m_host[1] << 16 | m_host[2] << 8 | m_host[3]; };
    switch (m_state & (kInProgram | kInCoefficients)) {
    case 0:
        m_hostAt = 0;
        m_state &= ~kHaveAddress;
        break;
    case kInProgram:
        m_host[m_hostAt++] = data;
        if (m_hostAt >= 3) {
            const uint32_t value = word() >> 8;
            m_hostAt = 0;
            switch (m_state & kLoading) {
            case 0:
                m_st0 = value;
                m_state |= kLoadSt1;
                break;
            case kLoadSt1:
                m_st1 = value;
                m_state = (m_state & ~kLoading) | kLoadProgram;
                break;
            case kLoadProgram:
                m_program[m_pc++] = value;
                m_known = false;
                break;
            }
        }
        break;
    case kInCoefficients:
        if (m_state & kHaveAddress) {
            m_host[m_hostAt++] = data;
            if (m_hostAt >= 4) {
                m_state &= ~kHaveAddress;
                m_update[m_updateHead] = word();
                m_updateHead = (m_updateHead + 1) & 15;
                m_hostAt = 1;
            }
        } else {
            m_sa = data;
            m_hostAt = 0;
            m_state |= kHaveAddress;
        }
        break;
    default:
        m_host[m_hostAt++] = data;
        if (m_hostAt >= 4) {
            m_hostAt = 0;
            m_c[m_ca++] = word();
        }
        break;
    }
}

uint8_t Tms57002::Read() {
    if (!(m_state & kHost)) {
        return 0xFF;
    }
    const uint8_t data = m_host[m_hostAt++ & 3];
    if (m_hostAt == 4) {
        m_hostAt = 0;
        m_state &= ~kHost;
    }
    return data;
}

// --- The memory outside: a byte (or half of one) with each instruction ---

void Tms57002::StartMemory(uint32_t offset) {
    m_xoa = offset;
    const uint32_t size = m_st0 & kMemory;
    const uint32_t mask = size == 0 ? 0xFFFF : size == 0x10000 ? 0x3FFFF : size == 0x20000 ? 0xFFFFF : 0;
    m_xm = ((m_xoa + m_xba) << ((m_st0 & kWord ? 2 : 1) + (m_st0 & kSel ? 0 : 1))) & mask;
}

// --- What instructions work on ---

// --- The instructions ---

void Tms57002::Step(const int32_t (&in)[4], int32_t (&out)[4], int budget) {
    for (int i = 0; i < 4; i++) {
        m_in[i] = static_cast<uint32_t>(in[i] * (m_st0 & kSim ? 256 : 1)) & 0xFFFFFF;
        out[i] = static_cast<int32_t>(m_out[i] << 8) >> 16;
    }
    if (!(m_state & kInProgram)) { // (the sample's clock)
        m_pc = m_ca = m_id = 0;
        if (!(m_st0 & kIncs)) {
            m_ba0--;
            m_ba1++;
        }
        m_xba = (m_xba - 1) & 0x7FFFF;
        m_st1 &= ~(kAov | kMov);
        m_state &= ~kIdle;
    }
    if (!m_known) { // (another program than the last time)
        m_known = true;
        m_translated = nullptr;
        for (size_t i = 0; i < kEffects.count; i++) {
            const EffectProgram &p = kEffects.programs[i];
            if ((!m_translated || p.count > m_translated->count) &&
                std::all_of(p.words, p.words + p.count, [this](const EffectProgram::Word &w) { return m_program[w.at] == w.word; })) {
                m_translated = &p;
            }
        }
    }
    m_budget = budget;
    while (m_budget > 0 && !(m_state & (kIdle | kInProgram))) {
        if (m_translated) {
            const int before = m_budget;
            m_translated->run(*this);
            if (m_budget != before) {
                translated += static_cast<uint64_t>(before - m_budget);
                continue;
            }
        }
#ifdef R3000_WATCH
        // (the program is nearly always the one of the instruction before)
        static std::pair<const std::vector<uint32_t>, std::set<uint8_t>> *last = nullptr;
        if (!last || memcmp(last->first.data(), m_program, 256 * sizeof m_program[0])) {
            last = &*effectsFound.try_emplace(std::vector<uint32_t>(m_program, m_program + 256)).first;
        }
        last->second.insert(m_pc);
#endif
        m_budget--;
        interpreted++;
        One<kAnyWord>(m_program[m_pc]);
    }
}

void Tms57002::Serialize(Archive &ar) {
    m_known = false;
    ar.Pod(m_program);
    ar.Pod(m_c);
    ar.Pod(m_d0);
    ar.Pod(m_d1);
    ar.Vec(m_memory);
    ar.Pod(m_mac);
    ar.Pod(m_macRead);
    ar.Pod(m_macWrite);
    ar.Pod(m_in);
    ar.Pod(m_out);
    ar.Pod(m_st0);
    ar.Pod(m_st1);
    ar.Pod(m_state);
    ar.Pod(m_a);
    ar.Pod(m_xoa);
    ar.Pod(m_xba);
    ar.Pod(m_xwr);
    ar.Pod(m_xrd);
    ar.Pod(m_txrd);
    ar.Pod(m_creg);
    ar.Pod(m_xm);
    ar.Pod(m_update);
    ar.Pod(m_updateHead);
    ar.Pod(m_updateTail);
    ar.Pod(m_pc);
    ar.Pod(m_ca);
    ar.Pod(m_id);
    ar.Pod(m_ba0);
    ar.Pod(m_ba1);
    ar.Pod(m_repeat);
    ar.Pod(m_repeatNext);
    ar.Pod(m_sa);
    ar.Pod(m_host);
    ar.Pod(m_hostAt);
}

} // namespace mare
