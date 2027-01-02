// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The NAOMI's CPU: a Hitachi SH-4 (SH7091 at 200 MHz) in little-endian mode, with the parts of its on-chip
// peripherals NAOMI games use (the interrupt controller, the three timers, the store queues, the DMA controller's
// channel 2 as the system bus uses it). The MMU is not modelled: addresses are physical (the low 29 bits) in every
// area but P4.
//
// The instructions themselves are in sh4_ops.h, written once and used by both this interpreter and the translated
// code, so the two cannot disagree about what an instruction does.
#pragma once

#include "sh4_memory.h"
#include "sh4_timing.h"
#include "../runtime/page_track.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <cstring>
#include <unordered_map>
#include <vector>

static_assert(std::endian::native == std::endian::little, "naomicomp runs on little-endian hosts only");

namespace naomicomp {

struct NativeBlock;

using uint8 = uint8_t;
using uint16 = uint16_t;
using uint32 = uint32_t;
using uint64 = uint64_t;
using sint8 = int8_t;
using sint16 = int16_t;
using sint32 = int32_t;
using sint64 = int64_t;

class Archive;

// What the CPU sees outside main RAM: the board (machine/naomi.cpp). Sizes are 1, 2, 4 or 8 bytes.
// A device on the CPU's serial port (SCIF channel 2): bytes the game sends it, and its replies (Initial D's card reader)
class SerialDevice {
public:
    virtual ~SerialDevice() = default;
    virtual void Write(uint8_t byte) = 0;
    virtual unsigned Available() const = 0;
    virtual uint8_t Read() = 0;
};

class Bus {
public:
    virtual ~Bus() = default;
    virtual uint64 Read(uint32 address, unsigned size) = 0;
    virtual void Write(uint32 address, uint64 value, unsigned size) = 0;
    // A store queue's 32 bytes, at an address of as many: eight writes of a word each, one after another
    virtual void WriteLine(uint32 address, const uint32 *words) {
        for (uint32 i = 0; i < 8; i++) {
            Write(address + 4 * i, words[i], 4);
        }
    }
    // An instruction fetched from outside main RAM (the BIOS ROM)
    virtual uint16 Fetch(uint32 address) = 0;
    // The CPU's port A (PDTRA): what the board drives on the pins configured as inputs, and what it is sent
    virtual uint32 PortARead(uint32 written) {
        return written;
    }
    virtual void PortAWrite(uint32 value) {}
};

class SH4;
using OpFn = void (*)(SH4 &, uint16);

// The status register's bits
enum : uint32 {
    kSrT = 1u << 0,
    kSrS = 1u << 1,
    kSrImask = 0xFu << 4,
    kSrQ = 1u << 8,
    kSrM = 1u << 9,
    kSrFD = 1u << 15,
    kSrBL = 1u << 28,
    kSrRB = 1u << 29,
    kSrMD = 1u << 30,
    kSrMask = 0x700083F3u,
};
// The floating point status register's bits
enum : uint32 {
    kFpscrRM = 3u,
    kFpscrDN = 1u << 18,
    kFpscrPR = 1u << 19,
    kFpscrSZ = 1u << 20,
    kFpscrFR = 1u << 21,
    kFpscrMask = 0x003FFFFFu,
};

class SH4 {
public:
    SH4();

    // --- state, as the instructions and the translated code work on it ---
    std::array<uint32, 16> R{};
    std::array<uint32, 8> bank{}; // the other bank of R0-R7 (swapped in and out as SR.MD && SR.RB change)
    uint32 PC = 0, PR = 0, GBR = 0, VBR = 0, SSR = 0, SPC = 0, SGR = 0, DBR = 0;
    uint32 MACH = 0, MACL = 0;
    uint32 sr = 0; // all but T, kept on its own (read and written through GetSR / SetSR)
    uint32 T = 0;
    uint32 FPSCR = 0x00040001u, FPUL = 0;
    std::array<uint32, 16> fr{}; // the front floating point bank (FR0-FR15), as bits
    std::array<uint32, 16> xf{}; // the back bank (XF0-XF15)
    std::array<uint32, 16> sq{}; // the two store queues (SQ0: 0-7, SQ1: 8-15)

    uint64 cycles = 0; // CPU cycles run since reset (one per instruction, plus what memory adds)
    bool branched = false; // the instruction just run set PC itself
    bool sleeping = false;
    bool inSlot = false; // running a delay slot instruction

    uint32 GetSR() const {
        return sr | T;
    }
    void SetSR(uint32 value);
    void SetFPSCR(uint32 value);
    // The code of the exception last taken (EXPEVT: a trapa, an illegal instruction)
    uint32 ExceptionEvent() const {
        return EXPEVT;
    }
    // The code of the interrupt or exception last taken (INTEVT)
    uint32 InterruptEvent() const {
        return INTEVT;
    }

    // The interrupt the controller would take now: its INTEVT code and level (0: none). Worked out by
    // RecalcInterrupts from the on-chip sources and the IRL level the board drives.
    uint32 pendingCode = 0, pendingLevel = 0;
    bool interruptReady = false; // pendingLevel above the mask, and SR.BL clear
    void SetIrl(uint32 code, uint32 level) {
        irlCode = code;
        irlLevel = level;
        RecalcInterrupts();
    }
    void RecalcInterrupts();
    // Takes the pending interrupt (the caller has checked interruptReady)
    void TakeInterrupt();
    // A general exception (TRAPA, illegal instruction): EXPEVT code, entered at VBR + 0x100
    void TakeException(uint32 code, uint32 returnPc);

    // Runs instructions until `cycles` reaches `until`, taking interrupts between instructions
    void Run(uint64 until);
    // One instruction at PC (or one taken interrupt)
    void Step();

    // --- memory ---
    uint8 *ram = nullptr; // main RAM, 32 MB at 0x0C000000 (mirrored at 0x0E000000)
    static constexpr uint32 kRamSize = 0x02000000u;
    Bus *bus = nullptr;
    static bool IsRam(uint32 a) {
        return (a & 0x1C000000u) == 0x0C000000u && a < 0xE0000000u;
    }
    uint8 Read8(uint32 a) {
        if (IsRam(a)) [[likely]] {
            return ram[a & (kRamSize - 1)];
        }
        return static_cast<uint8>(ReadSlow(a, 1));
    }
    uint16 Read16(uint32 a) {
        if (IsRam(a)) [[likely]] {
            uint16 v;
            std::memcpy(&v, ram + (a & (kRamSize - 2)), 2);
            return v;
        }
        return static_cast<uint16>(ReadSlow(a & ~1u, 2));
    }
    uint32 Read32(uint32 a) {
        if (IsRam(a)) [[likely]] {
            uint32 v;
            std::memcpy(&v, ram + (a & (kRamSize - 4)), 4);
            return v;
        }
        return static_cast<uint32>(ReadSlow(a & ~3u, 4));
    }
    void Write8(uint32 a, uint8 v) {
        if (watching) [[unlikely]] {
            Watch(a, v, 1);
        }
        if (IsRam(a)) [[likely]] {
            NoteCodeWrite(a);
            ram[a & (kRamSize - 1)] = v;
            return;
        }
        WriteSlow(a, v, 1);
    }
    void Write16(uint32 a, uint16 v) {
        if (watching) [[unlikely]] {
            Watch(a, v, 2);
        }
        if (IsRam(a)) [[likely]] {
            NoteCodeWrite(a);
            std::memcpy(ram + (a & (kRamSize - 2)), &v, 2);
            return;
        }
        WriteSlow(a & ~1u, v, 2);
    }
    void Write32(uint32 a, uint32 v) {
        if (watching) [[unlikely]] {
            Watch(a, v, 4);
        }
        if (IsRam(a)) [[likely]] {
            NoteCodeWrite(a);
            std::memcpy(ram + (a & (kRamSize - 4)), &v, 4);
            return;
        }
        WriteSlow(a & ~3u, v, 4);
    }
    uint16 Fetch(uint32 a) {
        if (IsRam(a)) [[likely]] {
            uint16 v;
            std::memcpy(&v, ram + (a & (kRamSize - 2)), 2);
            return v;
        }
        return bus->Fetch(a & 0x1FFFFFFEu);
    }

    // --- the CPU's time (docs/TIMING.md) ---
    // The game's own loads and stores: as above, and what they cost. (C++ that only looks at memory uses Read and Write)
    MemoryTime memory;
    bool boardTime = true; // (off: an instruction a cycle or so and memory for nothing, as it was: NAOMICOMP_CPU_FIXED=1)
    void TouchRead(uint32 a) {
        if (!memory.ReadHit(a)) [[unlikely]] {
            ReadMissed(a);
        }
    }
    void TouchWrite(uint32 a) {
        if (!memory.WriteHit(a)) [[unlikely]] {
            WriteMissed(a);
        }
    }
    uint8 Load8(uint32 a) {
        if (IsRam(a)) [[likely]] {
            TouchRead(a);
            return ram[a & (kRamSize - 1)];
        }
        DeviceTime(a, 1, false);
        return static_cast<uint8>(ReadSlow(a, 1));
    }
    uint16 Load16(uint32 a) {
        if (IsRam(a)) [[likely]] {
            TouchRead(a);
            return Read16(a);
        }
        DeviceTime(a, 2, false);
        return static_cast<uint16>(ReadSlow(a & ~1u, 2));
    }
    // (the game's commonest: RAM, in the cache, done here in the game's code; everything else as Load32Rest)
    [[gnu::always_inline]] uint32 Load32(uint32 a) {
        if (IsRam(a) && memory.ReadHit(a)) [[likely]] {
            uint32 v;
            std::memcpy(&v, ram + (a & (kRamSize - 4)), 4);
            return v;
        }
        return Load32Rest(a);
    }
    [[gnu::noinline]] uint32 Load32Rest(uint32 a) {
        if (IsRam(a)) [[likely]] {
            TouchRead(a);
            return Read32(a);
        }
        DeviceTime(a, 4, false);
        return static_cast<uint32>(ReadSlow(a & ~3u, 4));
    }
    void Store8(uint32 a, uint8 v) {
        TouchStore(a, 1);
        Write8(a, v);
    }
    void Store16(uint32 a, uint16 v) {
        TouchStore(a, 2);
        Write16(a, v);
    }
    // (as Load32: RAM, its line in the cache and dirty, nothing watched, no translated code in its page)
    [[gnu::always_inline]] void Store32(uint32 a, uint32 v) {
        if (IsRam(a) && memory.WriteHit(a) && !watching && !codeMark[(a & (kRamSize - 1)) >> 12]) [[likely]] {
            ramDirty[(a & (kRamSize - 1)) >> 12] = 1;
            std::memcpy(ram + (a & (kRamSize - 4)), &v, 4);
            return;
        }
        Store32Rest(a, v);
    }
    [[gnu::noinline]] void Store32Rest(uint32 a, uint32 v) {
        TouchStore(a, 4);
        Write32(a, v);
    }
    void TouchStore(uint32 a, unsigned size) {
        if (IsRam(a)) [[likely]] {
            TouchWrite(a);
        } else {
            DeviceTime(a, size, true);
        }
    }
    void ReadMissed(uint32 a);
    void WriteMissed(uint32 a);
    void DeviceTime(uint32 a, unsigned size, bool write);
    void CacheOperation(uint32 a, uint16 op);

    // A block's time with everything in the caches, less what its instructions count as they run (kPatterns in sh4.cpp:
    // the count moves on inside a block too). Worked out when first needed for each way into the block and FPU mode
    struct BlockTiming {
        uint32 address = 0;
        uint32 count = 0; // (instructions)
        // (its lines all found in the instruction cache, by this cache, when MemoryTime::codeChanges was this)
        uint64 codeSeen = UINT64_MAX;
        const MemoryTime *codeIn = nullptr;
        const uint8 *code = nullptr;
        struct Row {
            int16_t adjust[2] = {}; // (not taken or run on, taken)
            BlockEntry next[2] = {};
            bool ready = false;
        } rows[3][4];
    };
    BlockTiming *blockTiming = nullptr;
    const BlockTiming::Row *blockRow = nullptr;
    BlockEntry blockEntry = BlockEntry::Jump; // how the next block is come to
    void PickRow() {
        BlockTiming::Row &row = blockTiming->rows[static_cast<int>(blockEntry)][(FPSCR >> 19) & 3];
        if (!row.ready) [[unlikely]] {
            WorkOutRow(*blockTiming, row);
        }
        blockRow = &row;
    }
    void WorkOutRow(const BlockTiming &t, BlockTiming::Row &row);
    // A block starts: its code fetched, its row picked
    void BeginBlock(BlockTiming &t) {
        blockTiming = &t;
        PickRow();
        if ((t.address & 0x20000000u) || !(CCR & 0x100)) [[unlikely]] {
            UncachedCode(t);
            return;
        }
        if (t.codeSeen == MemoryTime::codeChanges && t.codeIn == &memory) [[likely]] {
            return; // (no code line has changed since they were all there)
        }
        const uint32 last = (t.address + 2 * t.count - 1) | 31;
        for (uint32 a = t.address; a <= last; a += 32) {
            if (!memory.CodeHit(a)) [[unlikely]] {
                CodeMissed(a);
            }
        }
        if (boardTime && last - t.address < MemoryTime::kCodeLines * 32 - 32) { // (no two of its lines in one place)
            t.codeSeen = MemoryTime::codeChanges, t.codeIn = &memory;
        }
    }
    void CodeMissed(uint32 a);
    void UncachedCode(const BlockTiming &t);
    // It starts again at once (a translation that loops to itself)
    void BeginAgain() {
        if (memory.CodeHit(blockTiming->address)) [[likely]] {
            PickRow();
        } else {
            BeginBlock(*blockTiming);
        }
    }
    // It ends (what the translations call, and the interpreter)
    void EndBlock(bool taken) {
        cycles += static_cast<sint64>(blockRow->adjust[taken]);
        blockEntry = blockRow->next[taken];
    }

    // --- blocks and translations (runtime/blocks.h, runtime/dispatch.cpp) ---
    struct Translation;
    Translation *m_anchor = nullptr; // (the block a wait is looked for from)
    void IdleVisit(uint64 stop, Translation *t);
    void IdleLook(uint64 stop, Translation *t);
    void IdleOver(uint64 stop);
    bool CountedWait(unsigned kind, uint32 &counter) const;
    enum class Mode { Interpreter, Blocks, Native };
    Mode mode = Mode::Interpreter;
    static constexpr uint32 kPages = kRamSize >> 12;
    uint8 codeMark[kPages] = {};   // pages of RAM that hold translated code
    uint32 pageEpoch[kPages] = {}; // moved on by each write to such a page
    // Moved on, never back, by whatever can make a block other than it was found: a page's epoch changed (a state put back too),
    // a line in or out of the code cache, CCR, a native call added or taken away. A translation with this as its `seen` needs no look
    uint64 codeNow = 1;
    // Main RAM's pages written (rollback's states copy only those: runtime/page_track.h). Every write to RAM sets its
    // page's byte: the CPU's here, DMA through NoteRamWrite, C++ through Naomi::RamWrite
    DirtyPages ramPages{kRamSize};
    uint8 *const ramDirty = ramPages.Bytes();
    void NoteCodeWrite(uint32 a) {
        const uint32 page = (a & (kRamSize - 1)) >> 12;
        ramDirty[page] = 1;
        if (codeMark[page]) [[unlikely]] {
            ++pageEpoch[page], ++codeNow;
        }
    }
    // Writes to RAM from outside the CPU (DMA)
    void NoteRamWrite(uint32 a, uint32 length);
    void InstallTranslations();
    // One block by the interpreter (the reference the translations are checked against)
    void InterpretBlock();
    // Blocks seen (for the translator): written out by SaveRecording
    // (each version of a block's bytes at an address is recorded once). With `recordStatic`, blocks the recorded ones
    // can go to that never ran are found in RAM as they are recorded (branch and call targets, the way on past a
    // conditional branch or a call): `recordStatic` steps of that from each, written out marked as found that way
    bool recording = false;
    unsigned recordStatic = 0;
    void SaveRecording(const char *path) const;
    // The blocks the interpreter ran in native mode, by address, with how often (NAOMICOMP_INTERPRETED=FILE on the
    // runners: what is left for the translator)
    bool countInterpreted = false;
    void SaveInterpreted(const char *path);
    uint64 nativeBlocks = 0, interpretedBlocks = 0;

    // Waits passed over. A game waits for the next event (an interrupt, a DMA's end) by going round a loop. Once the CPU is back at a
    // block with everything as it was (registers, caches, how the block is come to), the round between having read no device and left
    // RAM as it found it, and the round before having taken the same cycles, nothing can change before that event: whole rounds are
    // passed over at once, stopping one short of it. The same cycle the event is met at, every frame as it was. This looks for such
    // rounds itself, in any game (runtime/dispatch.cpp, IdleVisit). Two of the library's loops that count a word down as they go are
    // known by their code, and passed over with the count moved on (CountedWait)
    uint64 idleLoopsSkipped = 0;
    uint64 deviceTouches = 0; // (every access outside RAM, and store queues sent: a round with one is no such wait)
    uint64 blockStop = 0; // (where RunBlocks stops: a translated block that loops to itself checks it as the dispatcher would)

    // PREF: a store queue flushed to memory when the address is in the store queue area
    void Prefetch(uint32 a);
    void TlbLoad(); // (LDTLB: the MMU's table, below)
    // Checks and the video's level 2 (video/native_video.h): while `sqWatch` is set, each store-queue flush into main
    // RAM is handed to it (the 32 bytes' physical address)
    void (*sqWatch)(void *context, uint32 address) = nullptr;
    void *sqWatchContext = nullptr;

    // The device on the serial port (none: what the game sends is debugging text, NAOMICOMP_SERIAL prints it)
    SerialDevice *serial = nullptr;

    // --- on-chip peripherals (P4 and area 7 registers) ---
    uint64 ReadRegister(uint32 a, unsigned size);
    void WriteRegister(uint32 a, uint64 value, unsigned size);
    // Timers: brought up to the CPU's time (their counters are worked out lazily); the cycle of the next underflow
    void SyncTimers();
    uint64 NextTimerEvent() const;

    // Debugging: addresses where the registers are printed when reached (NAOMICOMP_BREAK=addr,addr...)
    std::vector<uint32> breakpoints;
    // Debugging: writes to main RAM in [watchLo, watchHi) are reported (NAOMICOMP_WATCH=lo-hi, physical)
    uint32 watchLo = 0, watchHi = 0;
    // Every write the CPU makes while `journal` is set is noted there first, with what it wrote over (the rewrites'
    // checks and their stepping aside: runtime/rewrite.h). A write outside main RAM is noted with `hardware` set
    struct Written {
        uint32 address;
        uint8 size;
        bool hardware;
        uint64 old;
        uint64 value;
    };
    std::vector<Written> *journal = nullptr;
    bool watching = false; // (either of the two: a write goes through Watch)
    void SetJournal(std::vector<Written> *j) {
        journal = j;
        watching = journal || watchHi;
    }
    // (a wait being looked at: IdleVisit)
    struct IdleSeen {
        unsigned times = 0; // (visits to the anchor with all the same)
        unsigned others = 0; // (and those with something not, since it was chosen)
        bool visited = false, journaled = false;
        unsigned failed = 0, rest = 0; // (looks in a row that found none, and how many are left out now: kept from stop to stop)
        uint64 cycles = 0, delta = 0, blocks = 0, interpreted = 0, touches = 0, changes = 0;
        BlockEntry entry = BlockEntry::Jump;
        uint32 regs[(sizeof(uint32) * (16 + 8 + 8 + 2 + 1 + 1 + 2 + 48)) / 4] = {};
        std::vector<Written> written; // (the last round's stores)
    };
    std::unique_ptr<IdleSeen> m_idle;
    // One block from PC, as the dispatcher runs it: C++ at the address first (unless `native` is false), then its
    // translation, else the interpreter (the rewrites' calls of the game's own routines: runtime/rewrite.h)
    void RunOneBlock(bool native = true);
    // C++ at an address (the BIOS's services and interrupt entry in C++: runtime/hle_bios.h): when PC reaches it (as a
    // block starts), `fn` runs instead of guest code, and sets PC itself (to PR, for a call); or it returns false and
    // the guest code there runs after all
    using NativeCall = bool (*)(SH4 &cpu, void *context);
    void SetNativeCall(uint32 address, NativeCall fn, void *context) {
        const uint32 phys = address & 0x1FFFFFFFu;
        m_nativeCalls[phys] = {fn, context};
        if (m_nativePages.empty()) {
            m_nativePages.assign(kPages, 0);
        }
        m_nativePages[(phys & (kRamSize - 1)) >> 12] = 1;
        ++codeNow;
    }
    bool HasNativeCall(uint32 address) const {
        return m_nativeCalls.count(address & 0x1FFFFFFFu) != 0;
    }
    // (the page stays marked: a lookup that finds nothing there)
    void ClearNativeCall(uint32 address) {
        m_nativeCalls.erase(address & 0x1FFFFFFFu);
    }
    // (true if one ran: the caller goes on from the PC it set)
    bool RunNativeCall() {
        if (m_nativePages.empty() || !IsRam(PC) || !m_nativePages[(PC & (kRamSize - 1)) >> 12]) [[likely]] {
            return false;
        }
        const auto it = m_nativeCalls.find(PC & 0x1FFFFFFFu);
        if (it == m_nativeCalls.end()) {
            return false;
        }
        if (!it->second.first(*this, it->second.second)) {
            return false;
        }
        cycles += 4;
        blockEntry = BlockEntry::Jump;
        nativeCallsRun++;
        return true;
    }
    uint64 nativeCallsRun = 0;
    // Debugging and checks: called once when PC first reaches `stopPc` (a block's start; physical compare)
    uint32 stopPc = 0xFFFFFFFFu;
    std::function<void()> onStopPc;
    void Watch(uint32 a, uint32 v, unsigned size);
    void Report(const char *why) const;

    // The decoding table: one function per opcode (sh4_ops.h)
    static OpFn s_ops[0x10000];
    static uint8 s_cycles[0x10000];

    void Serialize(Archive &ar);
    // Every register as text, one per line (checks: two boots compared by name)
    void Describe(FILE *out) const;

    // (what going from one block to the next reads first, in the first cache line: block->run copied here)
    struct alignas(64) Translation {
        void (*run)(SH4 &) = nullptr;
        // The last two blocks run after this one (each the only one at its address, as Lookup found it): taken from here
        // while their pages are as they were, without looking through the pages
        Translation *after[2] = {};
        uint32 nextPc[2] = {1, 1};
        uint32 epoch = UINT32_MAX, epoch2 = UINT32_MAX;
        uint32 page = 0, lastPage = 0; // (of its first and last bytes, for the epochs)
        bool valid = false;
        // (the only translation listed at its address: the blocks run after it are kept, above)
        bool alone = false;
        uint8 nextSlot = 0;
        // (0, or a wait was passed over from here before: looked at each time it is come to; or one of the two loops that count)
        enum : uint8 { kNoWait, kWaited, kCountedWait, kCountedWaitTwo, kCountedDelay };
        uint8 wait = kNoWait;
        uint64 seen = 0; // (codeNow when it was last found good: valid, its lines in the code cache, no native call in its page)
        BlockTiming timing;
        const struct NativeBlock *block = nullptr;
        Translation *next = nullptr; // (the same RAM run at another segment's address)
    };

private:
    // (the interpreter's blocks: by address, each version of the code there)
    struct InterpretedTiming {
        std::vector<uint8> code;
        BlockTiming timing;
    };
    std::unordered_map<uint32, std::vector<std::unique_ptr<InterpretedTiming>>> m_interpretedTiming;
    BlockTiming &TimingAt(uint32 pc);
    std::unordered_map<uint32, std::pair<NativeCall, void *>> m_nativeCalls;
    std::vector<uint8> m_nativePages;
    std::vector<Translation *> m_pages[kPages]; // (per page, one slot per halfword once the page has any)
    std::vector<Translation> m_translations;
    // (the translations last found by Lookup, by address: those alone at their address, as `after` holds them)
    static constexpr uint32 kQuick = 8192;
    std::vector<Translation *> m_quick = std::vector<Translation *>(kQuick);
    struct Recorded {
        uint32 pc;
        bool found; // (found by following the code, not run)
        std::vector<uint8> bytes;
    };
    std::vector<Recorded> m_recorded;
    std::unordered_map<uint32, std::vector<uint32>> m_recordedAt; // (each address's versions: indexes into m_recorded)
    std::unordered_map<uint32, uint64> m_interpretedAt;
    // The block at `pc` as RAM holds it now (by the shared rule), recorded unless this version already is; true if new
    bool RecordBlock(uint32 pc, bool found);
    void FollowBlock(uint32 pc, unsigned steps);
    Translation *Lookup(uint32 pc);
    void RunBlocks(uint64 stop);

    uint64 ReadSlow(uint32 a, unsigned size);
    void WriteSlow(uint32 a, uint64 v, unsigned size);
    void SwapBanks();

    uint32 irlCode = 0, irlLevel = 0;

    // Interrupt controller
    uint16 ICR = 0, IPRA = 0, IPRB = 0, IPRC = 0, IPRD = 0;
    uint32 INTEVT = 0, EXPEVT = 0, TRA = 0;
    // Timer unit
    struct Timer {
        uint32 TCOR = 0xFFFFFFFFu, TCNT = 0xFFFFFFFFu;
        uint16 TCR = 0;
        uint64 base = 0; // the cycle TCNT was last worked out at
    } tmu[3];
    uint8 TOCR = 0, TSTR = 0;
    // Bus state controller, cache, store queue address registers and the rest kept as plain values
    // The MMU's translation table (64 entries; machine/sh4.cpp, Translate). Only the store queues go through it: the games
    // that turn it on keep everything else in P1 and P2, which are never translated. Not a part of a state with it off
    struct TlbEntry {
        uint32 address = 0; // (as the address array has it: page number, D, V, ASID)
        uint32 data = 0;    // (as data array 1 has it: page number, V, size, protection, C, D, SH, WT)
    };
    TlbEntry utlb[64] = {};
    unsigned tlbLast = 0; // (the entry that matched last: tried first)
    bool Translate(uint32 a, uint32 &physical);
    void TlbWrite(uint32 a, uint32 v);
    uint32 TlbRead(uint32 a) const;
    uint32 QACR[2] = {};
    uint32 RFCR = 0, CCR = 0, MMUCR = 0, PTEH = 0, PTEL = 0, TTB = 0, TEA = 0, PCTRA = 0, PDTRA = 0;
    std::array<uint32, 64> misc{}; // other registers games write and read back (by a small hash)
    std::array<uint8, 0x2000> m_ocram{}; // (the operand cache used as RAM)

public:
    // DMA controller (the board runs channel 2 for the system bus's "Ch2 DMA": machine/holly.cpp)
    uint32 SAR[4] = {}, DAR[4] = {}, DMATCR[4] = {}, CHCR[4] = {}, DMAOR = 0;
};

} // namespace naomicomp
