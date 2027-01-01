// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
// satrecomp's own Saturn: just enough of the machine for the game's code to run on, not a model of the
// hardware's timing. Two SH-2s (sh2.h), their memory, the system control unit (interrupts, timers, DMA), the
// system manager (SMPC: CPU on/off, clock change, pads), the video chips' registers and timing (the picture is
// made by video/renderer.h), the sound chip and its CPU (sound/chip.h, sound/m68k.h) and what the game still
// asks of the CD drive.
//
// Time is counted in SH-2 clock cycles. Run() lets the CPUs run up to the next thing due in the hardware
// (the end of a part of a video line, a sound sample, ...) and then does that.
#pragma once

#include "sound_driver.h"
#include "../../chips/sega_5881.h"
#include "../../cpus/sh2/native_code.h"
#include "../../cpus/sh2/sh2.h"

#include "sound_chip.h"
#include "sound_m68k.h"
#include "../../chips/eeprom93c46.h"
#include "sound_native.h"
#include "drawing.h"
#include "video_renderer.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace mare::stv::machine {

// The microwire EEPROM the board keeps its settings in (a 93C46: 64 words of 16 bits), on the SMPC's port 1
using Eeprom = mare::Eeprom93c46;

class Machine final : private sound::M68KBus {
public:
    Machine();
    ~Machine();

    // Power on (hard) or the reset the SMPC does
    void Reset(bool hard);
    // Runs until the picture of a frame is complete
    void RunFrame();

    // The ROM area (512 KiB): the port puts the BIOS's vectors there (runtime/hle_bios.cpp)
    void LoadRom(const uint8 *data, size_t size);
    // The cartridge: 48 MiB, bytes in the order the CPUs see them (shared by every board made from one set)
    void SetCartridge(std::shared_ptr<const std::vector<uint8>> cart) {
        m_cart = std::move(cart);
    }
    // The 315-5881 some cartridges have, at their last 16 bytes (0x04FFFFF0); none without this
    void SetCipher(const Sega5881 &cipher) {
        m_cipher = std::make_unique<Sega5881>(cipher);
        m_cipher->swapped = true;
    }
    Sega5881 *Cipher() {
        return m_cipher.get();
    }
    // The cabinet's inputs as the board's chip gives them, a bit low while held: ports A and B (players 1 and 2), C (coins,
    // test, service, starts), E and F (players 3 and 4, or more buttons), G
    struct {
        uint8 a = 0xFF, b = 0xFF, c = 0xFF, e = 0xFF, f = 0xFF, g = 0xFF;
    } inputs;
    // Called when the game reads the players' ports
    std::function<void()> onInputs;
    Eeprom eeprom;
    // What the board keeps without power, as one block: the 32 KiB of battery RAM, then the EEPROM's 128 bytes
    static constexpr size_t kBackupSize = 0x8000;
    std::vector<uint8> &Kept() {
        return m_kept;
    }
    bool backupChanged = false; // (a byte of the battery RAM is another now; as Eeprom::changed)
    // The times the VDP1's two framebuffers have changed places: a new picture of the sprites on show
    uint32_t swaps = 0;
    bool unseen = false; // (the frames run now are not shown: their pictures are not made. Nothing else changes)
    // The picture shown now is interlaced: its fields are 262.5 lines, not 263
    bool Interlaced() const;
    // The samples made since it was last cleared (stereo)
    std::vector<int16_t> soundOut;
    bool logUnknown = false;
    // Seconds since 1970, for the SMPC's clock (asked when the game reads it)
    std::function<int64_t()> readClock;

    SH2 masterSH2, slaveSH2;
    uint64 putBack = 0; // (how often a CPU had gone ahead for nothing)
    NativeCode code; // (where the translated code of the two is)
    bool slaveEnabled = false;
    uint8 *ramHigh = nullptr; // 1 MiB at 0x06000000
    uint8 *ramLow = nullptr;  // 1 MiB at 0x00200000
    uint8 *rom = nullptr;     // 512 KiB at 0x00000000
    static constexpr uint32 kWriteAsk = 3, kWriteDot = 0, kWritePlace = 1; // (cycles, measured on the FPGA core)
    static constexpr size_t kRamSize = 0x100000, kRomSize = 0x80000;
    // Where a stretch of program lies, in work RAM, the BIOS or the cartridge; null: nowhere, or not all of it
    const uint8 *Program(uint32 pc, uint32 size) const {
        const uint32 a = pc & 0x07FFFFFF;
        const auto in = [size](const std::vector<uint8> &memory, uint32 at) { return at + size <= memory.size() ? &memory[at] : nullptr; };
        return a >= 0x06000000                       ? in(m_ramHigh, a & 0xFFFFF)
               : a >> 20 == 2                        ? in(m_ramLow, a & 0xFFFFF)
               : a < 0x100000                        ? in(m_rom, a & 0x7FFFF)
               : a >= 0x02000000 && a < 0x04FFFFF0 && m_cart ? in(*m_cart, a - 0x02000000)
                                                     : nullptr;
    }

    video::Renderer &Video() {
        return m_drawing->Renderer();
    }
    sound::Chip &Sound() {
        return *m_sound;
    }
    sound::M68K &SoundCpu() {
        return m_soundCpu;
    }
    uint8 *SoundRam() {
        return m_soundRam.data();
    }
    // A custom soundtrack: the song the game last asked its sound driver for (kept with the state: only what the game
    // did), and which of the chip's voices play it now (the driver's own, as the game's sound driver has them)
    naomicomp::MusicAsk music;
    uint32 musicVoices = 0;
    uint32 musicControl = 0; // (the sound control the game's music is on: game.cfg's music_control)
    uint64 musicFrame = 0; // (the cabinet's frame running, for the ask's start; set by the cabinet each frame)
    // Leaves the music's voices out of what is heard (they play on, unheard); the effects, and the DSP's echo of
    // everything, stay the board's
    void SilenceMusic(bool on) {
        if (on != m_sound->HeardOn()) {
            m_sound->HeardStart(on); // (the file starting: the heard DSP from the board's as it is)
            m_heardKept = {};
        }
        silenceMusic = on;
        m_sound->silenced = on ? musicVoices : 0;
    }
    // The heard DSP a frame at a time (not the state): kept after each frame, put back with the board's state when it is
    // put back to a frame kept (run-ahead, rollback: the same frame computed again), started again from the board's
    // at any other jump (a state slot, rewind, the practice point, a reset)
    void HeardAfterFrame(uint64 frame) {
        if (m_sound->HeardOn()) {
            HeardFrame &kept = m_heardKept[frame % m_heardKept.size()];
            kept.frame = frame;
            m_sound->HeardSave(kept.heard);
        }
    }
    void HeardAfterLoad(uint64 frame) {
        m_sound->silenced = silenceMusic ? musicVoices : 0; // (the music's voices as they were then, not as last run)
        if (!m_sound->HeardOn()) {
            return;
        }
        const HeardFrame &kept = m_heardKept[frame % m_heardKept.size()];
        if (kept.frame == frame) {
            m_sound->HeardLoad(kept.heard);
        } else {
            m_sound->HeardStart(true);
        }
    }
    struct HeardFrame {
        uint64 frame = UINT64_MAX;
        sound::Chip::Heard heard;
    };
    std::array<HeardFrame, 32> m_heardKept;
    bool silenceMusic = false;
    void KeyedOn(unsigned voice) {
        sound_driver::KeyedOn(m_soundRam.data(), musicControl, voice, musicVoices);
        if (silenceMusic) {
            m_sound->silenced = musicVoices;
        }
    }
    // For comparing with the core: how long each CPU sat in the game's own waiting loop (master, slave), in CPU clocks
    struct Waits {
        uint32 first = 0, last = 0;
        uint64 cycles = 0;
    } waits[2];
    // ... and how many each instruction took, by its address (one step at a time: slow)
    std::map<uint32, uint64> *profile = nullptr; // (two: the master's, the slave's)
    const std::vector<uint8> &Vdp1Ram() const {
        return m_vram1;
    }
    const std::vector<uint8> &Vdp2Ram() const {
        return m_vram2;
    }
    uint64 Now() const {
        return m_now;
    }
    // ... to the cycle, while a CPU runs
    uint64 ExactNow() const {
        return m_now + (m_running ? m_running->m_cyclesExecuted : 0);
    }
    // When a CPU that wants the bus at this time gets it (`scu`: for something on the SCU's side): a DMA that
    // reads or writes the work RAM keeps the CPUs' bus until it is over, any DMA the SCU's side
    // (a write waits only until one of the SCU's two places for them is free)
    uint64 BusFrom(uint64 at, bool scu, bool behindWrites = true, bool write = false) const {
        if (at >= m_busTimes.dmaStart && at < m_busTimes.dmaEnd && (scu || m_busTimes.dmaOnCpuBus)) {
            at = m_busTimes.dmaEnd;
        }
        return scu && behindWrites ? std::max(at, write ? m_busTimes.scuPlace[0] : m_busTimes.scuFree) : at;
    }
    // The two CPUs have one bus: when a CPU that wants it at this time, for this long, has it
    uint64 BusBetweenCpus(const SH2 &cpu, uint64 at, uint32 length, bool write, bool scu);
    SH2 &Other(const SH2 &cpu) { return &cpu == &masterSH2 ? slaveSH2 : masterSH2; }
    // This CPU went ahead, and the other now does something it ought to have seen: back, and on to where it would be
    void PutBack(SH2 &cpu);
    bool Runs(const SH2 &cpu) const { return m_running == &cpu; }
    bool Cut() const { return m_sliceCut; }
    // Nothing of the other CPU's is on the bus at this time
    bool BusIsFor(const SH2 &cpu, uint64 at) const {
        const CpuBus &other = m_cpuBus[&cpu == &masterSH2];
        return at + kBack <= other.start || at >= other.end + kBack;
    }
    // ... and has it until then
    void BusTaken(const SH2 &cpu, uint64 start, uint64 end, bool write) {
        CpuBus &bus = m_cpuBus[&cpu == &slaveSH2];
        const bool onEnd = bus.writes && start <= bus.end + 2;
        if (!onEnd) {
            const uint64 behind = bus.end - bus.firstEnd;
            bus.behind = behind <= 64 ? static_cast<uint32>(behind) : 0; // (longer: it waited for something in it)
            bus.firstEnd = end;
        }
        bus.writes = !write ? 0 : onEnd ? bus.writes + 1 : 1;
        bus.end = end;
        bus.start = start;
    }
    // ... and keeps it for longer
    void BusKept(const SH2 &cpu, uint64 end) {
        CpuBus &bus = m_cpuBus[&cpu == &slaveSH2];
        bus.end = end;
    }
    // The picture has the VDP2's RAM first: when the CPUs' side next gets to this half of it, from then on
    uint64 VramFrom(uint64 at, uint32 address) const {
        return m_vramTaken[(address >> 18) & 1] ? VramWait(at, (address >> 18) & 1) : at;
    }
    bool VramShared(uint32 address) const { // (an address of the VDP2's: not its colours or registers)
        return !(address & 0x00100000u) && m_vramTaken[(address >> 18) & 1];
    }
    // The waits a program has set for the cartridge's side (the SCU's registers B0 and B4: 02000000, 04000000, 05000000).
    // The BIOS sets the longest, 15; Shienryu and Radiant Silvergun go down to 3
    uint32 CartridgeWaits(uint32 address) const {
        const uint32 a = address & 0x07FFFFFFu;
        const uint32 set = a < 0x04000000u ? m_scu.registers[0xB0 >> 2] >> 20 : m_scu.registers[(a < 0x05000000u ? 0xB0 : 0xB4) >> 2] >> 4;
        return set & 15;
    }
    // A write to the SCU's side, on the CPUs' bus from `at`: the SCU keeps two and brings them over one behind the other,
    // each `length` cycles. The VDP2 takes a write to its RAM in at once but puts it there in a dot the picture
    // leaves, and hears of nothing else until then
    void ScuWriting(uint64 at, uint32 address, uint32 length, bool vdp2, bool vram) {
        auto &times = m_busTimes;
        uint64 over = std::max(at, times.scuWrote) + length;
        if (vdp2) {
            over = std::max(over, times.vramDot + length - kWriteAsk);
        }
        if (vdp2 && vram && VramShared(address)) {
            times.vramDot = VramFrom(over + kWriteDot, address);
        }
        times.scuPlace[0] = times.scuPlace[1];
        times.scuPlace[1] = over - kWritePlace;
        times.scuWrote = times.scuFree = over;
    }
    // The VDP2 answers a read only when the last write is in its RAM
    uint64 Vdp2Free(uint64 at) const {
        return std::max(at, m_busTimes.vramDot);
    }
    // The lines a second the video chips send now (the dot clock's: 15,718 with 320 dots a line, 15,734 with 352),
    // and the lines of a frame: 263, or 262.5 interlaced (its two fields, of 263 and 262). For the frame rate, and an
    // arcade monitor's mode (port/frontend_sdl.cpp)
    double LineRate() const;
    double FrameLines() const;
    // The last picture was made, and is still whole in the renderer: nothing of the next one is drawn (a frame's end can come late, behind a long stop
    // of both CPUs, with lines of the next picture drawn already)
    bool PictureWhole() const;
    // Slowdown: Off. The CPUs' time counted without the board's waits: nothing for work RAM and the caches, a little for the hardware, no
    // turns on the bus, the CPUs' own DMA at once, and the two CPUs by turns of flatTurn clocks, not by the instruction. The sprites
    // are drawn in a part of their time. Set before a frame; nothing of it is in a state
    void SetFlat(bool on) {
        flat = masterSH2.flat = slaveSH2.flat = on;
        moreTime = on ? flatMore : 0;
    }
    bool flat = false;
    uint32 flatTurn = 600, flatSprites = 25, flatMore = 0; // (clocks; hundredths of the time; hundredths of a frame)
    // So many hundredths of a frame more for both SH-2s, behind the picture's last line. The picture, the sound
    // and the clocks that go with them stand still meanwhile, so nothing but the programs gets further. Not the board; 0 is
    uint32 moreTime = 0;
    // Save states: everything of the machine that a later moment depends on (runtime/state.h)
    void Serialize(Archive &ar);
    // The VDP2's registers as last written (for checks)
    const uint16 *Vdp2Registers() const {
        return m_vdp.regs2;
    }
    // What the CPUs have asked of the SMPC (for checks)
    uint64 smpcCommands[256] = {};

    // --- the bus, as the SH-2s see it (27-bit addresses) ---
    uint8 BusRead8(uint32 address);
    uint16 BusRead16(uint32 address);
    uint32 BusRead32(uint32 address);
    void BusWrite8(uint32 address, uint8 value);
    void BusWrite16(uint32 address, uint16 value);
    void BusWrite32(uint32 address, uint32 value);
    // The sound CPU and chip brought up to `sliceCycles` into the current time slice (a CPU's time), ahead of
    // the rest of the machine, which catches up at the slice's end (SH2::m_syncCalls)
    void SoundCatchUp(uint64 sliceCycles);
    // A CPU has taken the interrupt on its external line
    void AcknowledgeExternalInterrupt(SH2 &cpu);

private:
    std::vector<uint8> m_ramHigh, m_ramLow, m_rom, m_soundRam;
    uint64 m_now = 0;
    uint64 m_masterSpillover = 0, m_slaveSpillover = 0;
    bool m_frameDone = false;
    uint32 m_clock = 26846591; // SH-2 cycles a second (changes with the dot clock: 320 or 352 dots a line)
    bool m_clock352 = false;

    SH2 *m_running = nullptr; // the CPU whose turn it is
    bool m_sliceCut = false;  // something new is due: this stretch ends here
    struct {
        uint64 scuFree = 0;                // the last write on the SCU's side is done
        uint64 scuWrote = 0;               // (the same, for the write behind it)
        uint64 scuPlace[2] = {};           // the last two writes have left the SCU's two places
        uint64 vramDot = 0;                // the last write to the VDP2's RAM is in it
        uint64 dmaStart = 0, dmaEnd = 0;   // the DMA running, or the last one
        bool dmaOnCpuBus = false;
        uint64 dmaDue[3] = {};             // each level's end, to be told to the program (0: not running)
    } m_busTimes;

    static constexpr uint64 kAsk = 2, kGrant = 2, kBack = 2; // (measured: docs/ST-V-TIMING.md)
    static constexpr uint32 kMostWrites = 3; // (on end, while the other CPU waits)
    struct CpuBus {
        uint64 start = 0, end = 0; // the last access
        uint32 writes = 0;         // how many writes on end that was
        uint32 behind = 0;         // how long the accesses behind the first took, the last time there was a run
        uint64 firstEnd = 0;       // the end of the first of those now
    } m_cpuBus[2];                 // (the first CPU's, the second's)
    uint64 m_secondAsked = 0;      // when the second CPU last asked for the bus
    // The stretch being run: how far each CPU is in it, how long it is, and what the first waits to have the bus for while
    // the second is run on (0: it does not wait)
    uint64 m_reached[2] = {}, m_stretch = 0;
    uint32 m_secondWaits = 0;  // ... and the same for the second, while the first is run on
    uint64 m_secondTurn = 0;
    uint32 m_firstWaits = 0;
    uint64 m_firstTurn = 0; // the second has asked again since: the first is next, from here on
    void SecondUntil(uint64 time);
    void FirstUntil(uint64 time);
    bool SecondFirst(uint32 i, uint32 j) const;
    bool Steady() const { return masterSH2.Steady() && slaveSH2.Steady(); }

    void Run();
    uint64 Turn(SH2 &cpu, uint64 cycles, uint64 spillover, uint64 inside = 0);
    uint64 DmaCycles(uint32 source, uint32 target, uint32 bytes, uint64 at) const;
    void SetClock(bool dots352);

    // --- system control unit (0x05FE0000) ---
    struct DmaLevel {
        uint32 source = 0, target = 0, count = 0;
        uint32 sourceAdd = 4, targetAdd = 2;
        bool enabled = false, indirect = false, updateSource = false, updateTarget = false;
        uint8 trigger = 7; // 0 VBlank in, 1 VBlank out, 2 HBlank in, 3 timer 0, 4 timer 1, 5 sound, 6 sprites drawn, 7 at once
        uint32 raw[6] = {};
    };
    struct {
        uint32 status = 0;    // interrupts raised and not yet taken (bit n: vector 0x40 + n)
        uint32 mask = 0xBFFF; // ... and those held back
        uint8 pendingLevel = 0;
        DmaLevel dma[3];
        bool timerEnable = false, timer1Mode = false;
        uint16 timer0Counter = 0, timer0Compare = 0, timer1Reload = 0;
        uint64 timer1Due = 0; // (0: not running)
        uint32 registers[0x40] = {};
    } m_scu;
    void ScuReset();
    uint32 ScuRead(uint32 address);
    void ScuWrite(uint32 address, uint32 value);
    void ScuRaise(unsigned interrupt);
    void ScuUpdateInterrupt();
    void ScuTriggerDma(uint8 trigger);
    void ScuRunDma(unsigned level);

    // --- system manager and peripherals (0x00100000) ---
    struct {
        uint8 IREG[7] = {}, OREG[32] = {}, command = 0, SR = 0x80;
        bool SF = false;
        uint8 PDR[2] = {}, DDR[2] = {}, IOSEL = 0, EXLE = 0;
        uint64 commandDue = 0; // (0: none running)
        bool chipsHeld = false; // a clock change has the SCU and the video chips in reset (the picture's lines go on
                                // here, dark, so that frames keep coming)
        bool intbackInProgress = false, optimize = false, getPeripheralData = false, resetDisable = true;
        uint8 portMode[2] = {};
        uint8 report[32] = {}; // the peripherals' data being handed out
        uint32 reportSize = 0, reportOffset = 0;
        uint8 SMEM[4] = {};
    } m_smpc;
    uint8 SmpcRead(uint32 address);
    void SmpcWrite(uint32 address, uint8 value);
    void SmpcCommand();
    void SmpcStatusReport();
    void SmpcPeripheralReport();

    // --- video chips (0x05C00000 VDP1, 0x05E00000 VDP2) ---
    std::vector<uint8> m_vram1, m_fb[2], m_vram2, m_cram;
    std::unique_ptr<Drawing> m_drawing;
    // The framebuffer being drawn to, with everything drawn that was asked for
    const uint8 *Drawn() {
        m_drawing->Wait();
        return m_fb[m_drawing->Shown() ^ 1].data();
    }
    struct {
        uint16 regs2[0x100] = {}; // the VDP2's registers as written
        uint16 TVSTAT = 0, VCNT = 0;
        bool hblank = false, vblank = false, odd = true;
        uint8 hPhase = 0, vPhase = 0; // where in the line and in the frame
        uint32 hTimings[4] = {1280, 216, 104, 108};
        uint32 vTimings[2][6] = {{224, 232, 237, 255, 262, 263}, {224, 232, 237, 255, 261, 262}};
        uint32 field = 0; // which of the two rows of vTimings
        uint32 width = 320, height = 224;
        bool resolutionDirty = true;
        uint64 phaseDue = 0;
        // VDP1
        uint16 TVMR = 0, FBCR = 0, PTMR = 0, EWDR = 0, EWLR = 0, EWRR = 0;
        uint16 EDSR = 0, LOPR = 0, COPR = 0;
        bool swapMode = false, swapTrigger = false, paramsChanged = false, vblankErase = false;
        bool doVBlankErase = false, doDisplayErase = false;
        bool frameEnded = false, previousFrameEnded = false;
        uint32 commandAddress = 0, previousCommandAddress = 0;
        uint64 drawEndDue = 0;
    } m_vdp;
    void VdpReset();
    uint16 Vdp1ReadRegister(uint32 address);
    void Vdp1WriteRegister(uint32 address, uint16 value);
    uint16 Vdp2ReadRegister(uint32 address);
    void Vdp2WriteRegister(uint32 address, uint16 value);
    void VdpUpdateResolution();
    bool m_vramTaken[2] = {};                // for each half of the RAM: the picture keeps the CPUs' side waiting
    std::array<uint64, 8> m_vramLine[2] = {}; // ... in these dots of a line, a bit each
    void VdpUpdateVramTimes();
    uint64 VramWait(uint64 at, unsigned half) const;
    void VdpPhase();
    void GiveMoreTime();
    void VdpLineEnd();
    void Vdp1Swap();
    void Vdp1Draw();

    // --- sound (0x05A00000 sound RAM, 0x05B00000 the chip) ---
    std::unique_ptr<sound::Chip> m_sound;
    sound::SoundCode m_soundCode{m_soundRam.data()};
    sound::M68K m_soundCpu{*this, m_soundCode};
    bool m_soundCpuEnabled = false;
    uint64 m_soundCpuSpillover = 0;
    uint64 m_sampleDue = 0, m_sampleFraction = 0;
    void SoundSample();
    uint8 Read8(uint32 address) override; // (the sound CPU's bus)
    uint16 Read16(uint32 address) override;
    void Write8(uint32 address, uint8 value) override;
    void Write16(uint32 address, uint16 value) override;

    // --- the board's own: the cartridge (0x02000000), the inputs' chip (0x00400000), the kept RAM (0x00180000)
    std::shared_ptr<const std::vector<uint8>> m_cart;
    std::vector<uint8> m_kept;
    void BackupWrite(uint32 address, uint8 value) {
        uint8 &at = m_kept[(address & 0xFFFF) >> 1];
        backupChanged |= at != value;
        at = value;
    }
    std::unique_ptr<Sega5881> m_cipher;
    uint16 m_cipherRegisters[8] = {};
    uint16 CipherRead(uint32 address);
    void CipherWrite(uint32 address, uint16 value);
    struct {
        uint8 output = 0, mode = 0, direction = 0, counter = 0;
    } m_io;
    uint8 IoRead(uint32 address);
    void IoWrite(uint32 address, uint8 value);
    void PortOutput(int port);
};

} // namespace mare::stv::machine
