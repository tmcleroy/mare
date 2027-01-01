// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The AICA (Yamaha's sound chip, the SCSP's successor): its sound RAM, its ARM7, the registers both CPUs see and
// the sound itself. The sound (64 voices, their envelopes, filters and LFOs, the effects DSP, the timers and the
// interrupt controllers) is caique's model (third_party/caique_aica_model.h), measured on a Dreamcast; here are the ARM,
// the C++ sound driver in its place, the AICA's DMA and the ARM's reset.
#pragma once

#include "../runtime/page_track.h"
#include "aica_driver.h"
#include "arm7.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace caique {
struct AicaModel;
}

namespace naomicomp {

class Archive;
class AicaDriver;
class AicaDriverCheck;

class Aica : public Arm7Bus {
public:
    explicit Aica(std::vector<uint8_t> &soundRam);
    ~Aica() override;
    void Reset();

    // The registers (0x0000 - 0x7FFF): as the SH-4 sees them at 0x00700000, the ARM at 0x00800000
    uint32_t ReadRegister(uint32_t offset, unsigned size);
    void WriteRegister(uint32_t offset, uint32_t value, unsigned size);

    // Runs the ARM, the timers and the voices up to `samples` (44100 a second)
    void Run(uint64_t samples);
    uint64_t samples = 0;
    static constexpr uint64_t kSampleRate = 44100;
    static constexpr uint64_t kArmCyclesPerSample = 64; // (the ARM gets one bus cycle in eight: 2.8224 MHz)

    // The sound made by Run: 44.1 kHz, left then right. The frontend takes them (and clears it); if nobody does,
    // only the last second or so is kept.
    std::vector<int16_t> audio;

    // The AICA's line to Holly (ISTEXT bit 1)
    bool MainInterrupt() const;
    // The SH-4 read sound RAM (`size` bytes at `address`): the 16-bit memory bus's read latch keeps the last half read
    void CpuRead(uint32_t address, unsigned size);
    // The sound itself (checks: tests/aica)
    caique::AicaModel &Core();

    void Serialize(Archive &ar);

    // Arm7Bus
    uint32_t Read32(uint32_t address) override;
    uint8_t Read8(uint32_t address) override;
    void Write32(uint32_t address, uint32_t value) override;
    void Write8(uint32_t address, uint8_t value) override;
    uint32_t Fetch32(uint32_t address) override;
    void Hook(uint32_t pc) override;
    void FiqTaken() override;

    // The sound driver in C++ (aica_driver.h) in place of the ARM, when the game uploads a build it knows; and the
    // check of it beside the ARM (NAOMICOMP_SOUND_SHADOW=1)
    bool NativeDriver() const {
        return m_driver != nullptr;
    }
    // (checks, after a saved state is loaded with the ARM running: from here, the C++ driver takes over at the ARM's
    // next main-loop call, or with NAOMICOMP_SOUND_SHADOW=1 is checked beside it)
    void TakeOverFromArm();
    // The driver the game last let the ARM go with (AicaDriver::Hash; not part of the board's state), and with keepProgram
    // sound RAM's first megabyte as it was then: the player's own driver, for tools/translate_arm.py
    uint64_t programHash = 0;
    bool keepProgram = false;
    std::vector<uint8_t> program;
    // The ARM's instructions run by the driver's translation, and by the interpreter
    uint64_t ArmTranslated() const {
        return m_arm.translated;
    }
    uint64_t ArmInterpreted() const {
        return m_arm.interpreted;
    }
    uint64_t ArmEmpty() const {
        return m_arm.empty;
    }
    // Pieces of work the C++ driver handed to the ARM (aica_driver.h: Try), and why (the first few said)
    uint64_t handbacks = 0;
    // The C++ driver's time and its place in the main loop, kept whether or not a driver runs: a save state keeps
    // them only while one does, and the next driver the game starts takes them as they were left (the board's save
    // state keeps them as well: Naomi::Serialize, state version 4)
    template <typename A>
    void SerializeDriverTime(A &ar) {
        ar.Pod(m_driverCycles);
        ar.Pod(m_fiqRest);
        ar.Pod(m_driverInit);
        ar.Pod(m_taskLeft);
        ar.Pod(m_taskLed);
        ar.Pod(m_armPiece);
        ar.Pod(m_armFrom);
        ar.Pod(m_driverPieces);
    }
    uint32_t Peek32(uint32_t address) override;
    uint8_t Peek8(uint32_t address) override;

private:
    std::vector<uint8_t> &m_ram;
public:
    // Sound RAM's pages written (rollback's states: runtime/page_track.h): the ARM's and the C++ driver's writes, the
    // SH-4's (Naomi), the DMA's and the DSP's
    DirtyPages ramPages{m_ram.size()};
private:
    Arm7 m_arm{*this};
    bool m_armRunning = false;
    uint16_t m_armReset = 0;
    std::unique_ptr<AicaDriver> m_driver;
    std::unique_ptr<AicaDriverCheck> m_check;
    uint64_t m_driverCycles = 0; // (the native driver's time, in the ARM's cycles)
    bool m_fiqRest = false;      // (its interrupt handler's second half is due)
    bool m_driverInit = false;   // (its start is done but not yet told)
    uint64_t m_taskLeft = 0;     // (the time the task it last did has still to take)
    uint32_t m_taskLed = 0;      // (the time waited before the next task, as the ARM works up to its effects)
    void StartDriver();
    void RunDriver(uint64_t until);
    void RunNative(uint64_t until);
    static bool DriverFiq(void *self);
    // Work handed to the ARM: it runs from the main loop's call of a task until its main loop calls another
    const AicaDriver::Version *m_version = nullptr; // (the build, while one known runs)
    std::vector<uint8_t> m_hooks;                   // (Arm7::hooks: the main loop's calls, the FIQ's return)
    bool m_armPiece = false;
    uint64_t m_armFrom = 0;    // (the ARM's cycles when it was given the work)
    uint64_t m_driverPieces = 0; // (the tasks the C++ has come to: for the forced hand-backs of the checks)
    uint64_t m_transplants = 0;
    bool ArmActive() const {
        return m_armRunning || m_armPiece;
    }
    int TaskAt(uint32_t pc) const;
    void SetHooks();
    bool HandBackHere(bool fiq);
    void HandBack(const char *why);
    void PlaceArm(unsigned task, bool poison);

    std::unique_ptr<caique::AicaModel> m_core; // (the sound: third_party/caique_aica_model.h)
    uint16_t m_intclr = 0;

    // The 16-bit registers, at even byte offsets: what the CPUs reach
    uint16_t R16(uint32_t address);
    uint16_t Peek16(uint32_t address) const; // (the same, without what a read does)
    void W16(uint32_t address, uint16_t value);
    void UpdateArmInterrupt();
    void ExecDma();
    void Sample();
};

} // namespace naomicomp
