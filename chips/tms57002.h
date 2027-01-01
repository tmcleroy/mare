// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Olivier Galibert
// Texas Instruments' TMS57002 "DASP", a sound processor that runs one short program for each sample. After MAME's
// src/devices/cpu/tms57002/ (tms57002.cpp, tmsinstr.lst, tms57kdec.cpp), whose instructions these are; here each is decoded as
// it is run, or when its program was translated. What MAME has no action for does nothing here either. See THIRD_PARTY_NOTICES.md for the licence.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace mare {

class Archive;
class Tms57002;

// Its programs, translated (translators/tms57002/translate.py): which one there is goes by the words it is made of
struct EffectProgram {
    struct Word {
        uint8_t at;
        uint32_t word;
    };
    void (*run)(Tms57002 &c);
    const Word *words;
    size_t count;
};
struct EffectPrograms {
    const EffectProgram *programs;
    size_t count;
};
extern const EffectPrograms kEffects;
#ifdef R3000_WATCH // (mare-zn-explore: each program there was, and where in it ran)
extern std::map<std::vector<uint32_t>, std::set<uint8_t>> effectsFound;
#endif

class Tms57002 {
public:
    Tms57002();
    void Reset();
    // The host's side: a byte each way, and the two lines that say what it is (active low)
    uint8_t Read();
    void Write(uint8_t data);
    void ProgramLoad(bool line);
    void CoefficientLoad(bool line);
    bool Empty() const { // (no coefficient waits to be taken over)
        return m_updateHead == m_updateTail;
    }
    // One sample: the inputs in, the outputs of the sample before out (16 bits), and the program for up to `budget` instructions
    void Step(const int32_t (&in)[4], int32_t (&out)[4], int budget);
    void Serialize(Archive &ar);
    uint64_t translated = 0, interpreted = 0; // (instructions run by each)

private:
    friend struct TranslatedEffects;
    const EffectProgram *m_translated = nullptr;
    bool m_known = false; // (m_translated is right for the program there is)
    int m_budget = 0;
    struct Operands;
    static constexpr uint32_t kAnyWord = ~0u;
    template <uint32_t WORD> void Instruction(uint32_t word);
    template <uint32_t WORD> void Category1(uint32_t word, Operands &o);
    template <uint32_t WORD> void Category2Before(uint32_t word, Operands &o);
    template <uint32_t WORD> void Category2After(uint32_t word);
    template <uint32_t WORD> void Category3(uint32_t word);
    template <uint32_t WORD> void One(uint32_t word);
    uint32_t &Data(uint32_t opcode, Operands &o);
    uint8_t Coefficient(uint32_t opcode, Operands &o);
    uint32_t ReadCoefficient(uint8_t address);
    uint32_t Accumulator() const;
    void SetAccumulator(int64_t value);
    int64_t MacOut();
    int64_t MacChecked();
    int64_t MacIn() const;
    void StartMemory(uint32_t offset);
    void MemoryStep();

    uint32_t m_program[256] = {}, m_c[256] = {}, m_d0[256] = {}, m_d1[32] = {};
    std::vector<uint8_t> m_memory; // 256 KB outside the chip
    int64_t m_mac = 0, m_macRead = 0, m_macWrite = 0;
    uint32_t m_in[4] = {}, m_out[4] = {};
    uint32_t m_st0 = 0, m_st1 = 0, m_state = 0;
    uint32_t m_a = 0, m_xoa = 0, m_xba = 0, m_xwr = 0, m_xrd = 0, m_txrd = 0, m_creg = 0, m_xm = 0;
    uint32_t m_update[16] = {};
    uint8_t m_updateHead = 0, m_updateTail = 0;
    uint8_t m_pc = 0, m_ca = 0, m_id = 0, m_ba0 = 0, m_ba1 = 0, m_repeat = 0, m_repeatNext = 0, m_sa = 0;
    uint8_t m_host[4] = {}, m_hostAt = 0;
};

} // namespace mare
