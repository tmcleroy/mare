// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The sound itself (the 64 voices, their envelopes, filters and LFOs, the effects DSP, the timers and both interrupt
// controllers) is caique's model of the AICA (third_party/caique_aica_model.cpp, MIT, Stefanos Kornilios Mitsis
// Poiitidis), every rule of which was measured on a Dreamcast; docs/SOUND.md says how it is checked. What is here: the
// ARM and its reset, the C++ sound driver in its place, the AICA's DMA, sound RAM as each CPU sees it, and the samples
// out.
#include "aica.h"

#include "aica_driver.h"
#include "aica_driver_check.h"
#include "aica_driver_layout.h"

#include "../runtime/state.h"
#include "../third_party/caique_aica_model.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <utility>

namespace naomicomp {

namespace {
    // Registers not in the core: the ARM's reset, its interrupt level and its interrupt clear, and the DMA's four
    constexpr uint32_t kArmReset = 0x2C00, kIntreq = 0x2D00, kIntclr = 0x2D04;
    constexpr uint32_t kDmeaHigh = 0x2880, kDmeaLow = 0x2884, kDrga = 0x2888, kDlg = 0x288C;
    constexpr uint32_t kMcipd = 0x28B8, kMcire = 0x28BC, kScipd = 0x28A0, kScire = 0x28A4;
    constexpr unsigned kDmaEnd = 4;
} // namespace

namespace {
    // NAOMICOMP_ARM_RECORD=file: the driver's code as the interpreter meets it, "address word" lines (hex) written at
    // exit: with a translated driver, what it lacks (tools/translate_arm.py's seeds)
    struct Record {
        std::set<std::pair<uint32_t, uint32_t>> seen;
        std::vector<uint32_t> last = std::vector<uint32_t>(0x40000);
        std::string file;
        void Write() const {
            if (FILE *out = fopen(file.c_str(), "w")) {
                for (const auto &[pc, word] : seen) {
                    fprintf(out, "%05X %08X\n", pc, word);
                }
                fclose(out);
            }
        }
    };
    Record *g_record = nullptr;
} // namespace

Aica::Aica(std::vector<uint8_t> &soundRam)
    : m_ram(soundRam), m_core(std::make_unique<caique::AicaModel>()) {
    m_core->use_ram(m_ram.data(), static_cast<uint32_t>(m_ram.size()));
    m_core->ram_written = ramPages.Bytes();
    if (const char *path = getenv("NAOMICOMP_ARM_RECORD")) {
        if (!g_record) {
            g_record = new Record;
            g_record->file = path;
            atexit([] { g_record->Write(); });
        }
        m_arm.record = [](uint32_t pc, uint32_t word) {
            uint32_t &last = g_record->last[(pc >> 2) & 0x3FFFF];
            if (last != word) {
                last = word;
                g_record->seen.insert({pc, word});
            }
        };
    }
    // NAOMICOMP_ARM_COVERAGE=file: how many times each ARM instruction ran, written at exit ("address count" lines)
    if (const char *path = getenv("NAOMICOMP_ARM_COVERAGE")) {
        static uint32_t *counts = new uint32_t[0x40000]();
        static std::string file = path;
        m_arm.coverage = counts;
        atexit([] {
            if (FILE *out = fopen(file.c_str(), "w")) {
                for (uint32_t i = 0; i < 0x40000; i++) {
                    if (counts[i]) {
                        fprintf(out, "%05X %u\n", i * 4, counts[i]);
                    }
                }
                fclose(out);
            }
        });
    }
}

Aica::~Aica() = default;

void Aica::Reset() {
    m_armRunning = false;
    m_armReset = 0;
    m_arm.Reset();
    m_driver.reset();
    m_check.reset();
    m_arm.hooks = nullptr;
    m_version = nullptr;
    m_armPiece = false;
    m_core->reset();
    m_intclr = 0;
    samples = 0;
    audio.clear();
    UpdateArmInterrupt();
}

bool Aica::MainInterrupt() const {
    return m_core->sh4_irq();
}

// ---- Registers ----

uint32_t Aica::ReadRegister(uint32_t offset, unsigned size) {
    offset &= 0x7FFF;
    if (offset & 2) {
        return 0; // (each register is the low half of a 32-bit word)
    }
    const uint32_t word = offset & ~3u;
    if (size == 1) {
        // (the high byte without the read's effects: an ARM halfword read is two byte reads)
        return (offset & 1) ? Peek16(word) >> 8 : R16(word) & 0xFF;
    }
    return R16(word);
}

void Aica::WriteRegister(uint32_t offset, uint32_t value, unsigned size) {
    offset &= 0x7FFF;
    if (offset & 2) {
        return;
    }
    const uint32_t word = offset & ~3u;
    uint16_t v = static_cast<uint16_t>(value);
    if (size == 1) {
        // A byte changes its half of the register; the strobes (pending, reset and clear) take only that byte
        const bool strobe = word == kScipd || word == kScire || word == kMcipd || word == kMcire || word == kIntclr;
        // (the other byte as last written: write-only fields such as MVOL read back otherwise)
        const uint16_t current = strobe ? 0 : word == kArmReset ? m_armReset : m_core->reg[word >> 2];
        const unsigned shift = (offset & 1) * 8;
        v = static_cast<uint16_t>((current & ~(0xFFu << shift)) | ((value & 0xFF) << shift));
    }
    W16(word, v);
}

uint16_t Aica::R16(uint32_t addr) {
    addr &= 0x7FFC;
    if (addr == kIntreq) {
        // (the ARM reads the level of the interrupt it is given, and its FIQ line drops)
        const uint16_t level = m_core->arm_l_read();
        UpdateArmInterrupt();
        return level;
    }
    if (addr == kArmReset || addr == kIntclr) {
        return Peek16(addr);
    }
    return static_cast<uint16_t>(m_core->read(addr));
}

uint16_t Aica::Peek16(uint32_t addr) const {
    addr &= 0x7FFC;
    if (addr == kArmReset) {
        return m_armReset;
    }
    if (addr == kIntreq) {
        return m_core->irq.fq_l;
    }
    if (addr == kIntclr) {
        return m_intclr;
    }
    caique::AicaModel &c = *m_core;
    if (addr == 0x2810) {
        // (the one read that changes something: the monitored voice's loop flag, kept as it was)
        caique::Slot &slot = c.slot[(c.r(0x280C) >> 8) & 0x3F];
        const bool looped = slot.looped;
        const uint16_t v = static_cast<uint16_t>(c.read(addr));
        slot.looped = looped;
        return v;
    }
    return static_cast<uint16_t>(c.read(addr));
}

void Aica::W16(uint32_t addr, uint16_t val) {
    addr &= 0x7FFC;
    if (addr == kArmReset) {
        // Bit 0 holds the ARM in reset; clearing it starts the ARM from its reset vector
        m_armReset = val;
        const bool run = !(val & 1);
        if (!run) {
            m_driver.reset();
            m_check.reset();
            m_arm.hooks = nullptr;
            m_version = nullptr;
            m_armPiece = false;
        }
        if (run && !m_armRunning && !m_driver) {
            m_arm.Reset();
            m_arm.cycles = samples * kArmCyclesPerSample;
            UpdateArmInterrupt();
            StartDriver();
        }
        m_armRunning = run && !m_driver;
        return;
    }
    if (addr == kIntclr) {
        // The ARM is done with its interrupt: the next one pending can be given
        m_intclr = val;
        m_core->arm_m_write(val);
        UpdateArmInterrupt();
        return;
    }
    if (addr == kIntreq) {
        return;
    }
    m_core->write(addr, val);
    if (addr == kDlg && (val & 1)) { // (DEXE)
        ExecDma();
    }
    UpdateArmInterrupt();
}

void Aica::UpdateArmInterrupt() {
    m_arm.SetFiq(m_core->arm_fiq());
}

// ---- The AICA's DMA: between sound RAM and its registers (not in the core) ----

void Aica::ExecDma() {
    caique::AicaModel &c = *m_core;
    auto reg = [&](uint32_t a) { return c.reg[a >> 2]; };
    uint32_t dmea = ((reg(kDmeaHigh) & 0xFE00u) << 7) | (reg(kDmeaLow) & 0xFFFCu);
    uint32_t drga = reg(kDrga) & 0x7FFC;
    const bool dgate = reg(kDrga) & 0x8000, ddir = reg(kDlg) & 0x8000;
    const uint32_t dlg = reg(kDlg) & 0x7FFC;
    const uint32_t mask = static_cast<uint32_t>(m_ram.size() - 1) & ~1u;
    uint16_t saved[4];
    for (unsigned i = 0; i < 4; i++) {
        saved[i] = reg(kDmeaHigh + i * 4);
    }
    if (ddir) {
        // (registers to sound RAM)
        for (uint32_t i = 0; i < dlg; i += 2) {
            const uint16_t v = dgate ? 0 : R16(drga);
            const uint32_t a = dmea & mask;
            m_ram[a] = static_cast<uint8_t>(v);
            m_ram[a + 1] = static_cast<uint8_t>(v >> 8);
            ramPages.Mark(a);
            dmea += dgate ? 2 : 4;
            drga += 4;
        }
    } else {
        for (uint32_t i = 0; i < dlg; i += 2) {
            const uint32_t a = dmea & mask;
            W16(drga, dgate ? 0 : static_cast<uint16_t>(m_ram[a] | (m_ram[a + 1] << 8)));
            dmea += 4;
            drga += 4;
        }
        // (to the registers: the transfer's own registers come back as they were)
        for (unsigned i = 0; i < 4; i++) {
            c.reg[(kDmeaHigh + i * 4) >> 2] = saved[i];
        }
    }
    c.reg[kDlg >> 2] &= ~1; // (DEXE clears when done)
    c.irq.mcipd |= 1u << kDmaEnd;
}

// ---- Time ----

// One sample of the core, and what it gives the DAC
void Aica::Sample() {
    m_core->step();
    audio.push_back(m_core->outL);
    audio.push_back(m_core->outR);
    if (audio.size() > 4 * kSampleRate) {
        audio.erase(audio.begin(), audio.begin() + 2 * kSampleRate);
    }
    UpdateArmInterrupt();
}

void Aica::CpuRead(uint32_t address, unsigned size) {
    // (a 32-bit read is two halves, the upper last: caique's tests/sh4_latch)
    const uint32_t last = (size >= 4 ? address + size - 2 : address) & static_cast<uint32_t>(m_ram.size() - 2);
    m_core->latch = static_cast<uint16_t>(m_ram[last] | (m_ram[last + 1] << 8));
}

caique::AicaModel &Aica::Core() {
    return *m_core;
}

// The game has uploaded its sound driver and lets the ARM go: a build the C++ driver knows runs in C++ (unless
// NAOMICOMP_SOUND_ARM=1), or beside the ARM to be checked (NAOMICOMP_SOUND_SHADOW=1); anything else on the ARM
//
// NAOMICOMP_SOUND_SHADOW=1 with NAOMICOMP_SOUND_NATIVE=1: the C++ driver runs, and the work it hands to the ARM is
// checked against it (with NAOMICOMP_SOUND_HANDBACK_AT=N[,N...] or NAOMICOMP_SOUND_HANDBACK_EVERY=N forcing hand-backs
// at the tasks it comes to: the ARM, placed at a main-loop call with the registers the C++ gives it, must do what the
// C++ would). With the ARM alone, NAOMICOMP_SOUND_TRANSPLANT=N replaces its registers with those (and every other
// register with rubbish) at every Nth main-loop call: the sound and the game must be the same as without.
void Aica::StartDriver() {
    programHash = AicaDriver::Hash(m_ram);
    if (keepProgram) {
        program.assign(m_ram.begin(), m_ram.begin() + 0x100000);
    }
    const AicaDriver::Version *version = AicaDriver::Recognise(m_ram);
    static const bool shadow = getenv("NAOMICOMP_SOUND_SHADOW") != nullptr;
    static const bool arm = getenv("NAOMICOMP_SOUND_ARM") != nullptr || !AicaDriver::kNativeByDefault;
    static const bool native = getenv("NAOMICOMP_SOUND_NATIVE") != nullptr;
    if (!version) {
        size_t programs = 0;
        ArmPrograms(programs);
        fprintf(stderr, "sound: the game's driver (%016llX) is not one the C++ driver knows; %s\n",
                static_cast<unsigned long long>(programHash),
                programs ? "its translation runs" : "the ARM runs it");
        return;
    }
    m_version = version;
    SetHooks();
    if (shadow && !native) {
        m_check = std::make_unique<AicaDriverCheck>(*version, m_ram, m_arm);
        return;
    }
    if (arm && !native) {
        return;
    }
    if (shadow) {
        m_check = std::make_unique<AicaDriverCheck>(*version, m_ram, m_arm, false);
    }
    m_driver = std::make_unique<AicaDriver>(*version, *this);
    m_driver->nestedFiq = DriverFiq;
    m_driver->nestedFiqContext = this;
    m_driverCycles = samples * kArmCyclesPerSample;
    m_driver->holdInit = true;
    m_driver->Reset();
    m_driverCycles += m_driver->spent;
    m_driverInit = true;
}

// The FIQ line, as the ARM would see it
bool Aica::DriverFiq(void *self) {
    const Aica &a = *static_cast<Aica *>(self);
    return a.m_core->arm_fiq();
}

// The C++ driver over the ARM's time: its interrupt when the line is up, otherwise the main loop's tasks in turn,
// each taking about the time the ARM takes over it. The interrupt as the ARM takes it on the model: timer B is
// reloaded in the sample the line rose; the handler turns interrupts back on about 70 cycles later, in the next
// sample, where it is taken again (reloading timer B again) and then does its work: so the ARM's ticks come every 45
// samples, two at a time, and so do these.
void Aica::RunDriver(uint64_t until) {
    while (m_driverCycles < until) {
        if (m_driverInit) {
            m_driverInit = false;
            m_driver->SayInit();
        }
        m_driver->spent = 0;
        if (m_fiqRest) {
            m_fiqRest = false;
            m_driver->FiqEnd();
        } else if (DriverFiq(this)) {
            if (HandBackHere(true)) {
                return;
            }
            if (m_driver->FiqBegin()) {
                m_fiqRest = true;
                m_driverCycles = until; // (the rest of this sample in the handler)
                continue;
            }
        } else if (m_taskLeft) {
            // A task's time runs on (the interrupt can come in it, as it does on the ARM; what the task did, it did
            // at its start)
            const uint64_t step = std::min<uint64_t>(m_taskLeft, until - m_driverCycles);
            m_taskLeft -= step;
            m_driverCycles += step;
            continue;
        } else if (!m_taskLed && HandBackHere(false)) {
            return;
        } else if (!m_taskLed && (m_taskLed = m_driver->Lead()) != 0) {
            m_taskLeft = m_taskLed; // (the ARM's time into the task before its work shows: waited first)
            continue;
        } else {
            m_driver->Next();
            const uint32_t spent = m_driver->spent ? m_driver->spent : 1;
            m_taskLeft = spent > m_taskLed ? spent - m_taskLed : 1;
            m_taskLed = 0;
            continue;
        }
        m_driverCycles += m_driver->spent ? m_driver->spent : 1;
    }
}

// The C++ driver, and the ARM when it has been handed work
void Aica::RunNative(uint64_t until) {
    for (;;) {
        if (m_armPiece) {
            m_arm.Run(until);
            if (m_armPiece) {
                return;
            }
            continue; // (the ARM's main loop calls the next task: the C++ goes on from there)
        }
        RunDriver(until);
        if (!m_armPiece) {
            return;
        }
    }
}

// The main loop's call of a task at this address, or -1
int Aica::TaskAt(uint32_t pc) const {
    if (!m_version) {
        return -1;
    }
    const uint32_t first = 0x5EC; // (aicadriver::kMainLoop)
    if (pc < first || (pc - first) % 12) {
        return -1;
    }
    const unsigned task = (pc - first) / 12;
    return task < m_version->taskCount ? static_cast<int>(task) : -1;
}

void Aica::SetHooks() {
    m_hooks.assign(0x4000, 0);
    for (unsigned t = 0; t < m_version->taskCount; t++) {
        m_hooks[(0x5EC + 12 * t) >> 2] = 1;
    }
    m_hooks[m_version->fiqReturn >> 2] = 1;
    m_arm.hooks = m_hooks.data();
}

// Before a task (or the interrupt) the C++ would do: does it need something not written in C++? Then the ARM does it.
// (Also forced, for the checks.)
bool Aica::HandBackHere(bool fiq) {
    static const char *at = getenv("NAOMICOMP_SOUND_HANDBACK_AT");
    static const uint64_t every = getenv("NAOMICOMP_SOUND_HANDBACK_EVERY") ? strtoull(getenv("NAOMICOMP_SOUND_HANDBACK_EVERY"), nullptr, 0) : 0;
    if (fiq) {
        // (level 2: a MIDI input byte, not written in C++)
        if ((m_core->irq.fq_l & 7) != 2) {
            return false;
        }
        HandBack("the MIDI input interrupt (0D64)");
        return true;
    }
    const uint64_t piece = ++m_driverPieces;
    bool forced = every && piece % every == 0;
    if (at && !forced) {
        for (const char *p = at; *p;) {
            char *end;
            const uint64_t n = strtoull(p, &end, 0);
            if (end == p) {
                break;
            }
            forced = forced || n == piece;
            p = *end ? end + 1 : end;
        }
    }
    const char *why = forced ? "forced (NAOMICOMP_SOUND_HANDBACK_AT / _EVERY)" : m_driver->Try(m_driver->NextTask());
    if (!why) {
        return false;
    }
    HandBack(why);
    return true;
}

void Aica::HandBack(const char *why) {
    handbacks++;
    static unsigned told = 0;
    if (told++ < 20) {
        fprintf(stderr, "sound driver: task %u handed to the ARM at sample %llu: %s\n", m_driver->NextTask(),
                static_cast<unsigned long long>(samples), why);
    }
    m_arm.cycles = m_driverCycles;
    PlaceArm(m_driver->NextTask(), false);
    m_armFrom = m_arm.cycles;
    m_armPiece = true;
    UpdateArmInterrupt();
}

// The ARM at its main loop's call of a task, its registers as they are there (the rest cleared, or for the checks
// filled with rubbish)
void Aica::PlaceArm(unsigned task, bool poison) {
    const AicaDriver::ArmPlace place = AicaDriver(*m_version, *this).ArmAt(task);
    static uint32_t seed = 0x2545F491u;
    auto junk = [&]() -> uint32_t {
        if (!poison) {
            return 0;
        }
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed;
    };
    for (uint32_t mode : {0x10u, 0x11u, 0x12u, 0x17u, 0x1Bu}) {
        m_arm.SetBanked(mode, junk(), junk(), junk());
    }
    uint32_t regs[16];
    for (uint32_t &r : regs) {
        r = junk();
    }
    regs[12] = place.r12;
    regs[13] = place.sp;
    regs[15] = place.pc;
    m_arm.Place(place.cpsr | (junk() & 0xF0000000u), regs);
    m_arm.SetBanked(0x13, place.sp, regs[14], junk());
    m_arm.SetBanked(0x11, place.fiqSp, junk(), junk());
    const uint32_t high[5] = {junk(), junk(), junk(), junk(), junk()};
    m_arm.SetFiqHigh(high);
}

void Aica::TakeOverFromArm() {
    if (!m_armRunning || m_driver || m_check) {
        return;
    }
    const AicaDriver::Version *version = AicaDriver::Recognise(m_ram);
    if (!version) {
        return;
    }
    m_version = version;
    SetHooks();
    if (getenv("NAOMICOMP_SOUND_SHADOW")) {
        m_check = std::make_unique<AicaDriverCheck>(*version, m_ram, m_arm, false);
        return;
    }
    m_driver = std::make_unique<AicaDriver>(*version, *this);
    m_driver->nestedFiq = DriverFiq;
    m_driver->nestedFiqContext = this;
    m_armRunning = false;
    m_armPiece = true;
    m_armFrom = m_arm.cycles;
    m_driverCycles = m_arm.cycles;
    m_fiqRest = false;
    m_driverInit = false;
    m_taskLeft = m_taskLed = 0;
}

void Aica::Run(uint64_t until) {
    m_arm.memory = m_ram.data();
    m_arm.nativeHooks = !m_check;
    while (samples < until) {
        if (m_armRunning) {
            m_arm.Run((samples + 1) * kArmCyclesPerSample);
        } else if (m_driver) {
            RunNative((samples + 1) * kArmCyclesPerSample);
        }
        if (m_check) {
            m_check->Report(samples);
        }
        samples++;
        Sample();
        static const bool trace = getenv("NAOMICOMP_TRACE_ARM");
        if (trace && samples % 44100 == 0) {
            fprintf(stderr, "arm: %llus pc %08X fiqs %llu running %d scieb %04X scipd %04X\n", static_cast<unsigned long long>(samples / 44100),
                    m_arm.r[15], static_cast<unsigned long long>(m_arm.fiqs), m_armRunning, m_core->irq.scieb, m_core->irq.scipd);
        }
    }
}

// ---- The ARM's view: sound RAM (8 MB), then the registers ----

uint32_t Aica::Read32(uint32_t a) {
    a &= 0x00FFFFFFu;
    uint32_t v;
    if (a < 0x00800000u) {
        std::memcpy(&v, &m_ram[a & 0x7FFFFC], 4);
    } else {
        v = ReadRegister(a, 4);
    }
    if (m_check && ArmActive()) {
        m_check->ArmRead(a & ~3u, v, 4);
    }
    return v;
}

uint8_t Aica::Read8(uint32_t a) {
    a &= 0x00FFFFFFu;
    const uint8_t v = a < 0x00800000u ? m_ram[a & 0x7FFFFF] : static_cast<uint8_t>(ReadRegister(a, 1));
    if (m_check && ArmActive()) {
        m_check->ArmRead(a, v, 1);
    }
    return v;
}

uint32_t Aica::Fetch32(uint32_t a) {
    uint32_t v;
    std::memcpy(&v, &m_ram[a & 0x7FFFFC], 4);
    return v;
}

uint32_t Aica::Peek32(uint32_t a) {
    a &= 0x00FFFFFCu;
    if (a < 0x00800000u) {
        uint32_t v;
        std::memcpy(&v, &m_ram[a & 0x7FFFFC], 4);
        return v;
    }
    return Peek16(a & 0x7FFF);
}

uint8_t Aica::Peek8(uint32_t a) {
    a &= 0x00FFFFFFu;
    if (a < 0x00800000u) {
        return m_ram[a & 0x7FFFFF];
    }
    return (a & 2) ? 0 : static_cast<uint8_t>(Peek16(a & 0x7FFC) >> ((a & 1) * 8));
}

void Aica::Hook(uint32_t pc) {
    if (m_check) {
        m_check->ArmHook(pc);
    }
    if (m_arm.InFiq()) {
        return;
    }
    const int task = TaskAt(pc);
    if (task < 0) {
        return;
    }
    if (m_armPiece && m_arm.cycles != m_armFrom) {
        // The work handed to the ARM is done: the C++ goes on from this call
        m_armPiece = false;
        m_arm.stop = true;
        m_driver->SetNextTask(static_cast<unsigned>(task));
        m_driverCycles = m_arm.cycles;
        m_taskLeft = m_taskLed = 0;
        m_fiqRest = false;
        if (m_check) {
            m_check->Pause();
        }
        return;
    }
    static const uint64_t transplant = getenv("NAOMICOMP_SOUND_TRANSPLANT") ? strtoull(getenv("NAOMICOMP_SOUND_TRANSPLANT"), nullptr, 0) : 0;
    if (transplant && m_armRunning && ++m_transplants % transplant == 0) {
        PlaceArm(static_cast<unsigned>(task), true);
    }
}

void Aica::FiqTaken() {
    if (m_check) {
        m_check->ArmFiq();
    }
}

void Aica::Write32(uint32_t a, uint32_t v) {
    a &= 0x00FFFFFFu;
    if (m_check && ArmActive()) {
        m_check->ArmWrite(a & ~3u, v, 4);
    }
    static const bool traceRing = getenv("NAOMICOMP_TRACE_RING") != nullptr;
    if (traceRing && (a == 0xB4 || a == 0x5C || a == 0x88)) {
        fprintf(stderr, "driver %llu %03X = %08X\n", static_cast<unsigned long long>(samples), a, v);
    }
    {
        static const bool hist = getenv("NAOMICOMP_SOUND_HIST");
        if (hist) {
            static uint64_t counts[129] = {};
            static bool registered = false;
            if (!registered) {
                registered = true;
                atexit([] {
                    for (int i = 0; i < 129; i++) {
                        if (counts[i]) {
                            fprintf(stderr, "arm writes %06X-: %llu\n", i << 16, static_cast<unsigned long long>(counts[i]));
                        }
                    }
                });
            }
            counts[std::min<uint32_t>(a >> 16, 128)]++;
        }
    }
    static const char *watch = getenv("NAOMICOMP_WATCH_SOUND");
    if (watch) {
        static uint32_t lo = 0, hi = 0;
        if (!hi) {
            sscanf(watch, "%x-%x", &lo, &hi);
        }
        if (a >= lo && a < hi) {
            static unsigned n = 0;
            if (n++ < 40) {
                fprintf(stderr, "arm write %06X = %08X (pc %08X)\n", a, v, m_arm.r[15]);
            }
        }
    }
    if (a < 0x00800000u) {
        std::memcpy(&m_ram[a & 0x7FFFFC], &v, 4);
        ramPages.Mark(a & 0x7FFFFC);
        return;
    }
    WriteRegister(a, v, 4);
}

void Aica::Write8(uint32_t a, uint8_t v) {
    a &= 0x00FFFFFFu;
    if (m_check && ArmActive()) {
        m_check->ArmWrite(a, v, 1);
    }
    {
        static const bool hist = getenv("NAOMICOMP_SOUND_HIST");
        if (hist) {
            static uint64_t counts[129] = {};
            static bool registered = false;
            if (!registered) {
                registered = true;
                atexit([] {
                    for (int i = 0; i < 129; i++) {
                        if (counts[i]) {
                            fprintf(stderr, "arm writes %06X-: %llu\n", i << 16, static_cast<unsigned long long>(counts[i]));
                        }
                    }
                });
            }
            counts[std::min<uint32_t>(a >> 16, 128)]++;
        }
    }
    static const char *watch = getenv("NAOMICOMP_WATCH_SOUND");
    if (watch && a >= 0x7D0000u && a < 0x7E0000u) {
        static unsigned n = 0;
        if (n++ < 10) {
            fprintf(stderr, "arm write8 %06X = %02X (pc %08X)\n", a, v, m_arm.r[15]);
        }
    }
    if (a < 0x00800000u) {
        m_ram[a & 0x7FFFFF] = v;
        ramPages.Mark(a & 0x7FFFFF);
        return;
    }
    WriteRegister(a, v, 1);
}

void Aica::Serialize(Archive &ar) {
    m_arm.Serialize(ar);
    ar.Pod(m_armRunning);
    ar.Pod(m_armReset);
    ar.Pod(m_intclr);
    {
        // (the core: its state as it is, but for where its RAM and the RAM's written pages are, which are written as
        // nothing: the addresses differ from one run of the program to the next, and two states of the same moment are the
        // same bytes)
        caique::AicaModel &c = *m_core;
        uint8_t *const ram = c.ram;
        const uint32_t size = c.ram_size;
        uint8_t *const written = c.ram_written;
        c.ram = nullptr, c.ram_written = nullptr;
        ar.Bytes(&c, sizeof c);
        c.ram_written = written;
        c.ram = ram, c.ram_size = size, c.own_ram = false;
    }
    ar.Pod(samples);
    // The C++ driver: which build it is running (its state is in sound RAM, but for its place in the main loop and
    // its time)
    uint8_t driver = 0;
    if (m_driver) {
        driver = &m_driver->version == AicaDriver::Recognise(m_ram) ? 1 : 2;
    }
    ar.Pod(driver);
    if (!ar.Saving()) {
        m_check.reset();
        m_arm.hooks = nullptr;
        m_driver.reset();
        if (driver == 1) {
            if (const AicaDriver::Version *version = AicaDriver::Recognise(m_ram)) {
                m_driver = std::make_unique<AicaDriver>(*version, *this);
                m_driver->nestedFiq = DriverFiq;
                m_driver->nestedFiqContext = this;
            }
        }
    }
    if (m_driver) {
        m_driver->Serialize(ar);
        ar.Pod(m_driverCycles);
        ar.Pod(m_fiqRest);
        ar.Pod(m_driverInit);
        ar.Pod(m_taskLeft);
        ar.Pod(m_taskLed);
        ar.Pod(m_armPiece);
        ar.Pod(m_armFrom);
        ar.Pod(m_driverPieces); // (for the forced hand-backs of the checks)
        if (!ar.Saving()) {
            m_version = &m_driver->version;
            SetHooks();
        }
    } else if (!ar.Saving()) {
        m_armPiece = false;
        m_version = nullptr;
    }
    if (!ar.Saving()) {
        UpdateArmInterrupt();
    }
}

} // namespace naomicomp
