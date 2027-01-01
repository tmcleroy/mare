// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The driver's start, its main loop's tasks, its interrupt, its queues and its voice bookkeeping (aica_driver.h).
// The notes, the channels and the commands are in aica_driver_notes.cpp, the sequencer's tracks in
// aica_driver_tracks.cpp.
#include "aica_driver.h"
#include "aica_driver_layout.h"

#include "../runtime/state.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace naomicomp {

using namespace aicadriver;

// ---- The builds ----

const AicaDriver::Version *AicaDriver::Recognise(const std::vector<uint8_t> &soundRam) {
    const uint64_t hash = Hash(soundRam);
    for (const Version *v : {&kV176, &kV178f, &kV178h}) {
        if (v->hash == hash) {
            return v;
        }
    }
    return nullptr;
}

const bool AicaDriver::kNativeByDefault = true;

// FNV-1a over the uploaded program, from the end of its header to where the first build's work RAM starts (the
// program's code and tables in both builds)
uint64_t AicaDriver::Hash(const std::vector<uint8_t> &ram) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t a = 0x500; a < 0xB000; a++) {
        h = (h ^ ram[a]) * 1099511628211ull;
    }
    return h;
}

AicaDriver::AicaDriver(const Version &v, Arm7Bus &b)
    : version(v)
    , m_bus(&b)
    , work(v.work)
    , ip(v.work + 0x200) {}

unsigned AicaDriver::TaskCount() const {
    return version.taskCount;
}
uint32_t AicaDriver::TaskCall(unsigned task) const {
    return kMainLoop + 12 * task;
}
uint32_t AicaDriver::FiqReturn() const {
    return version.fiqReturn;
}
uint32_t AicaDriver::StackLow() const {
    return work;
}
uint32_t AicaDriver::StackHigh() const {
    return work + 0x200;
}

uint32_t AicaDriver::WRot(uint32_t a) {
    const uint32_t v = m_bus->Read32(a & ~3u);
    const unsigned s = (a & 3) * 8;
    return s ? (v >> s) | (v << (32 - s)) : v;
}

void AicaDriver::Unprovided(const char *what) {
    if (m_trial) {
        if (!m_wanted) {
            m_wanted = what;
        }
        return;
    }
    unprovided++;
    static unsigned told = 0;
    if (told++ < 20) {
        fprintf(stderr, "sound driver: %s (not written in C++ yet)\n", what);
    }
}

void AicaDriver::Dropped(const char *what) {
    if (m_trial) {
        return;
    }
    static unsigned told = 0;
    if (told++ < 20) {
        fprintf(stderr, "sound driver: %s\n", what);
    }
}

// ---- Handing work to the ARM ----

// The driver's accesses kept on the side: sound RAM and the registers as they stand (looked at without what a read
// does), what it writes kept here
class AicaDriver::TrialBus : public Arm7Bus {
public:
    explicit TrialBus(Arm7Bus &real)
        : m_real(real) {}
    uint32_t Read32(uint32_t a) override {
        a &= ~3u;
        if (m_written.empty()) {
            return m_real.Peek32(a);
        }
        uint32_t v = 0;
        bool any = false;
        for (unsigned i = 0; i < 4; i++) {
            any = any || m_written.count(a + i);
        }
        if (!any) {
            return m_real.Peek32(a);
        }
        for (unsigned i = 0; i < 4; i++) {
            v |= static_cast<uint32_t>(Read8(a + i)) << (8 * i);
        }
        return v;
    }
    uint8_t Read8(uint32_t a) override {
        if (const auto it = m_written.find(a); it != m_written.end()) {
            return it->second;
        }
        return m_real.Peek8(a);
    }
    void Write32(uint32_t a, uint32_t v) override {
        a &= ~3u;
        for (unsigned i = 0; i < 4; i++) {
            m_written[a + i] = static_cast<uint8_t>(v >> (8 * i));
        }
    }
    void Write8(uint32_t a, uint8_t v) override {
        m_written[a] = v;
    }

private:
    Arm7Bus &m_real;
    std::unordered_map<uint32_t, uint8_t> m_written;
};

void AicaDriver::SetNextTask(unsigned task) {
    m_nextTask = task % version.taskCount;
}

const char *AicaDriver::Try(unsigned task) {
    task %= version.taskCount;
    // (the tasks that cannot come to anything unwritten, and those with nothing to do: no need to try)
    switch (version.tasks[task]) {
    case TaskKind::Count: case TaskKind::VoiceEnds: case TaskKind::Ticks: case TaskKind::Statistics: case TaskKind::Tracks:
        return nullptr;
    case TaskKind::Commands:
        if (!W(ip + 0x180)) {
            return nullptr;
        }
        break;
    case TaskKind::Ring:
        if (!W(kRing + W(kHeader + 4))) {
            return nullptr;
        }
        break;
    case TaskKind::Banks:
        if (B(ip + 0xA) != 1 && B(ip + 0xA) != 2) {
            return nullptr;
        }
        break;
    default: break;
    }
    TrialBus trial(*m_bus);
    Arm7Bus *real = m_bus;
    const uint32_t spentWas = spent, heavyWas = m_heavy, slotFieldWas = m_slotField;
    const bool pausedWas = m_paused;
    const uint64_t unprovidedWas = unprovided;
    m_bus = &trial;
    m_trial = true;
    m_wanted = nullptr;
    Task(task % version.taskCount);
    m_bus = real;
    m_trial = false;
    spent = spentWas;
    m_heavy = heavyWas;
    m_slotField = slotFieldWas;
    m_paused = pausedWas;
    unprovided = unprovidedWas;
    seen.clear();
    return m_wanted;
}

// From the start (0558, 055C: r12 and the stack from the literal pool, then the main loop entered with interrupts on
// in supervisor mode) and the FIQ handler (0C58: its stack the first time, in the banked r13)
AicaDriver::ArmPlace AicaDriver::ArmAt(unsigned task) const {
    ArmPlace p;
    p.cpsr = 0x13;
    p.pc = TaskCall(task % version.taskCount);
    p.r12 = work + 0x200;
    p.sp = work + 0x100;
    p.fiqSp = work + 0x200;
    return p;
}

// The fill and copy routines (2790, 2760): a word at a time
void AicaDriver::Fill(uint32_t to, uint32_t bytes, uint32_t value) {
    m_heavy += 7 * (bytes / 4); // (the ARM's loop: 7 cycles a word)
    for (uint32_t i = 0; i < bytes; i += 4) {
        SetW(to + i, value);
    }
}
void AicaDriver::Copy(uint32_t from, uint32_t to, uint32_t bytes) {
    m_heavy += 10 * (bytes / 4);
    for (uint32_t i = 0; i < bytes; i += 4) {
        SetW(to + i, WRot(from + i));
    }
}

// ---- The start (0510) ----

void AicaDriver::Reset() {
    spent = 0;
    // Its work RAM cleared
    for (uint32_t a = work; a < 0x10000; a += 4) {
        SetW(a, 0);
    }
    // (0BD0) a checksum of its code, into the header
    uint32_t sum = 0;
    for (uint32_t a = 0x500; a != version.checksumEnd; a += 4) {
        sum += W(a);
    }
    SetW(kHeader + 0x18, 0 - sum);
    ClearEffects();      // 5870
    ClearDelayRing();    // 573C
    SetUpChip();         // 1574
    SetUpWork();         // 1628
    SetMemoryLayout();   // 17B4
    TakeBankTable();     // 0BB4
    RegisterBanks();     // 1140
    if (!holdInit) {
        SayInit();
    }
    spent = version.resetCycles; // (the ARM's time over all that)
}

// The SH-4 waits for this before it goes on
void AicaDriver::SayInit() {
    SetW(kHeader + 0x1C, 0x54494E49); // "INIT"
}

// 5870: the effects DSP's program and its outputs cleared
void AicaDriver::ClearEffects() {
    SetEffectLevels(version.silentEffects); // 583C
    Fill(0x803000, 0xC00, 0);
    Fill(0x804000, 0x5C8, 0);
    if (version.late) {
        Fill(work + kEffectLevels, 0x20, 0);
        Fill(work + kMonoEffectLevels, 0x20, 0);
    }
    SetB(ip + 0x19, 0xFF);
}

// (1.78f, 3584) in mono, a voice's direct level lowered by its pan (a pan law), unless turned off
void AicaDriver::MonoPan(uint32_t r) {
    if (B(ip + 0x1F) != 0x80) {
        return;
    }
    SetB(r + 0x25, MonoLevel(B(r + 0x25), B(r + 0x24)));
}

// 35B8
uint8_t AicaDriver::MonoLevel(uint32_t level, uint32_t pan) {
    if (B(ip + 0x1E) == 0x7F) {
        return static_cast<uint8_t>(level);
    }
    const int32_t l = static_cast<int32_t>(level) - B(version.monoPan + pan);
    return static_cast<uint8_t>(l < 0 ? 0 : l);
}

// (1.78f, 6020 / 6034) the effect outputs' levels as loaded, or lowered by pan for mono
void AicaDriver::StereoEffects() {
    SetEffectLevels(work + kEffectLevels);
}
void AicaDriver::MonoEffects() {
    Copy(work + kEffectLevels, work + kMonoEffectLevels, 0x20);
    for (uint32_t e = work + kMonoEffectLevels, n = 0; n < 16; n++, e += 2) {
        SetB(e + 1, MonoLevel(B(e + 1), B(e)));
    }
    SetEffectLevels(work + kMonoEffectLevels);
}

// 58B8: the 16 effect outputs' levels and pans (and the two external inputs), from a table of halfwords
void AicaDriver::SetEffectLevels(uint32_t table) {
    m_heavy += 16 * 12;
    for (uint32_t i = 0; i < 0x20; i += 2) {
        SetW(0x802000 + i * 2, WRot(table + i) & 0xFFFF);
    }
}

// 573C: the effects' delay ring, the top 128 KB of sound RAM (of 2 or 8 MB, as the SH-4's flags say), silenced
void AicaDriver::ClearDelayRing() {
    const uint32_t top = (B(kHeader + 0x11) & 2) ? 0x800000 : 0x200000;
    Fill(top - 0x20000, 0x20000, 0x60006000);
}

// 1574: the chip as the driver wants it
void AicaDriver::SetUpChip() {
    SetB(0x802800, 0x0F);       // MVOL
    SetW(0x802880, 0);          // DMEA
    SetW(0x802894, 0xD4);       // TIMB: every 44 samples
    SetW(0x80289C, 0x88);       // SCIEB: timer B, MIDI in
    SetW(0x8028A8, 0x80);       // SCILV0-2: timer B level 1, MIDI in level 2
    SetW(0x8028AC, 8);
    SetW(0x8028B0, 0);
    SetW(0x8028B4, 0x20);       // MCIEB
    SetW(0x802D04, 0);
    SetW(0x8028A4, 0x7FF);      // SCIRE: all pending cleared
    for (int i = 0; i < 4; i++) {
        SetB(0x802D04, 1);      // INTCLR
    }
    for (int i = 0; i < 4; i++) {
        W(0x802808);            // (the MIDI input emptied)
    }
    SetB(0x80280C, 0xFF);
    for (uint32_t v = 0; v < 64; v++) {
        ClearVoice(0x800000 + v * 0x80); // 2B20
    }
    SetW(0x802040, 0x1F);       // (1610) the external inputs' levels
    SetW(0x802044, 0x0F);
}

// 2B44: a voice's registers at rest
void AicaDriver::ClearVoice(uint32_t r) {
    SetW(r, 0x8000);
    SetW(r + 0x28, 0xFF04);
    for (uint32_t o = 0x2C; o <= 0x3C; o += 4) {
        SetW(r + o, 0x1FF7);
    }
    for (uint32_t o : {0x04u, 0x08u, 0x0Cu, 0x18u, 0x1Cu, 0x20u, 0x24u, 0x40u, 0x44u, 0x10u, 0x14u}) {
        SetW(r + o, 0);
    }
}

// 1628: the work area's tables and lists
void AicaDriver::SetUpWork() {
    Copy(version.tables[0], work + 0x280, 0x20);
    Copy(version.tables[1], work + 0x3A0, 0x20);
    Fill(work + kBanksRegistered, 0x20, 0xFFFFFFFF);
    Fill(work + kBanksWanted, 0x20, 0xFFFFFFFF);
    Copy(version.tables[2], work + kFreeVoices, 0x40);   // (0-63 in turn)
    Copy(version.tables[2], work + kFreeChannels, 0x40);
    Fill(work + kSlotChannels, 0x200, 0xFFFFFFFF);
    for (uint32_t v = 0; v < 64; v++) {
        SetB(Voice(v) + 0x16, static_cast<uint8_t>(v));
    }
    for (uint32_t s = 0; s < 8; s++) {
        SetB(Slot(s) + 0x16, 0x40);
        SetB(Slot(s) + 0x17, 0x40);
    }
    for (uint32_t n = 0; n < 8; n++) {
        SetB(Stream(n) + 1, 0x40);
        SetB(Stream(n) + 0x18, static_cast<uint8_t>(n));
    }
    SetB(ip + 0x18, 0);
    SetB(ip + 0x1C, 0);
    SetB(ip + 0x111, 0);
    if (version.late) {
        SetB(ip + 0x1D, 1); // (streams end their voices when stopped)
    }
    SetB(ip + 0x19, 0xFF);
    SetB(ip + 0x1B, 0xFF);
    SetB(ip + 0x09, 0xFF);
    SetB(ip + 0x114, 0x20);
    SetB(ip + 0x05, 0x7F);
    SetB(ip + 0x06, 0x20);
    SetB(ip + 0x30, 0x19);
    SetB(ip + 0x31, 0x0A);
    SetB(ip + 0x1A, 0);
    const uint32_t m = work + kMisc;
    SetW(m, 0);
    SetW(m + 4, 0x803000);
    SetW(m + 8, 0xC00);
    SetW(m + 0xC, 0x20000);
    SetW(m + 0x10, version.misc10);
}

// 17B4: where the banks end and the delay ring starts (a table in the program, by the SH-4's memory flag and the
// first bank's choice), told to the chip and the SH-4
void AicaDriver::SetMemoryLayout() {
    const uint32_t row = version.layouts + ((((B(kHeader + 0x11) & 2) << 1) + B(ip + 0x1A)) << 4);
    const uint32_t end = W(row), ringSize = W(row + 8), ring = W(row + 4);
    SetW(ip + 0x84, end);
    SetW(ip + 0x90, ringSize);
    SetW(0x802804, ring); // RBP, RBL
    SetW(work + kMisc + 0xC, ringSize);
    SetW(work + kMisc + 0x10, ring);
    TellFree(); // 18A0
}

// 18A0: the room left, for the SH-4 (header 0x88 and 0x8C)
void AicaDriver::TellFree() {
    const uint32_t room = W(ip + 0x84) - W(ip + 0x80) - W(ip + 0x90);
    SetW(kHeader + 0x4C, room - W(ip + 0x88));
    SetW(kHeader + 0x48, room - W(ip + 0x8C));
}

// 0BB4: the SH-4's bank table (header 0x60-0x7F) as it is now
void AicaDriver::TakeBankTable() {
    Copy(0x60, work + kBanksWanted, 0x20);
}

// ---- The banks (1140) ----

// The SH-4 has put banks in sound RAM: from the first slot that changed, each slot's bank ("DTPK") is taken in: its
// programs get channels
void AicaDriver::RegisterBanks() {
    uint32_t wanted = work + kBanksWanted, registered = work + kBanksRegistered;
    uint32_t bank = W(ip + 0x80);
    SetW(ip + 0x88, 0);
    uint32_t slot = 0;
    for (; slot < 8; slot++, wanted += 4, registered += 4) {
        const uint32_t a = W(wanted), b = W(registered);
        if (a != b) {
            if (version.slotAlone) {
                TakeBank(slot, wanted, bank);
                continue;
            }
            break;
        }
        if (a != 0xFFFFFFFF) {
            bank = PastBank(bank);
        }
    }
    if (slot == 8 && !version.slotAlone) {
        return;
    }
    for (; slot < 8; slot++, wanted += 4) {
        TakeBank(slot, wanted, bank);
    }
    SetMemoryLayout();
    SetB(ip, 0);
    Copy(0x60, work + kBanksRegistered, 0x20);
}

// (11E8) a slot's bank taken in: the slot cleared, and with a bank there its programs given channels
void AicaDriver::TakeBank(uint32_t slot, uint32_t wanted, uint32_t &bank) {
    {
        const uint32_t s = Slot(slot);
        // (12C0)
        SetW(s, 0);
        SetW(s + 8, 0);
        SetW(s + 0xC, 0);
        SetW(s + 0x10, 0);
        SetB(s + 4, 0xFF);
        SetB(s + 0x14, 0xFF);
        SetB(s + 0x15, 0xFF);
        SetB(s + 6, 0xFF);
        if (W(wanted) == 0xFFFFFFFF || W(bank) != 0x4B505444) { // "DTPK"
            return;
        }
        SetW(s, bank);
        SetW(s + 0x10, work + kSlotChannels + slot * 0x40);
        if (B(ip + 0x1B) == 0xFF) {
            SetB(ip + 0x1B, 0);
            SetB(ip + 0x1A, B(bank + 0x13));
        }
        const uint32_t programs = W(bank + 0x20) + bank;
        uint32_t first = WRot(programs + 2) & 0xFFFF;
        if (first) {
            first += programs;
            SetW(s + 0xC, first);
            if (!version.late || B(first + 1) != 0xFF) {
                SetB(s + 0x15, B(first + 1));
            }
            GiveChannels(s, W(s + 0x10), W(s + 0xC));
        }
        SetB(s + 0x14, 0x7F);
        SetB(ip + 0x114, B(bank + 0x1A));
        bank = PastBank(bank);
    }
}

// 12A8: the next bank in sound RAM (each gives its size at +8)
uint32_t AicaDriver::PastBank(uint32_t bank) {
    const uint32_t size = W(bank + 8);
    SetW(ip + 0x88, W(ip + 0x88) + size);
    return bank + size;
}

// 139C: a program's parts get channels, 16 groups of four places in the slot's map
void AicaDriver::GiveChannels(uint32_t slot, uint32_t map, uint32_t program) {
    if (!program) {
        return;
    }
    for (uint32_t group = 0; group < 16; group++, map += 4) {
        uint32_t place = 0;
        while (place < 4 && B(map + place) != 0xFF) {
            place++;
        }
        if (place == 4) {
            continue;
        }
        uint32_t part = program + 8;
        int32_t parts = B(program);
        if (parts == 0xFF) {
            continue;
        }
        for (; parts >= 0; parts--, part += 0x20) {
            if ((B(part + 1) & 0xF) != group) {
                continue;
            }
            int channel = TakeChannel();
            if (channel < 0) {
                return;
            }
            SetB(map + place, static_cast<uint8_t>(channel));
            place++;
            SetUpChannel(Channel(static_cast<uint32_t>(channel)), part, slot);
        }
    }
}

// 1440: a channel set up from a program's part
void AicaDriver::SetUpChannel(uint32_t channel, uint32_t part, uint32_t slot) {
    Fill(channel, 0x40, 0);
    SetW(channel, WRot(part));
    SetW(channel + 8, WRot(part + 8));
    SetW(channel + 0xC, WRot(part + 0xC));
    SetW(channel + 0x1C, part);
    SetB(channel + 1, 0);
    SetW(channel + 4, FindTone(slot, part));
    SetB(channel + 0x10, ChannelLevel(slot, channel));
    ResetChannel(channel);
    const uint32_t tone = W(channel + 4);
    for (uint32_t i = 0; i < 4; i++) {
        SetB(channel + 0x20 + i, B(tone + 2 + i));
    }
}

// 2CF4: the part's tone set in the bank (a drum part's at +0x30; otherwise by bank and program number), or 0
uint32_t AicaDriver::FindTone(uint32_t slot, uint32_t part) {
    const uint32_t bank = W(slot);
    if (B(part) & 2) {
        const uint32_t at = W(bank + 0x30);
        return at ? at + bank : 0;
    }
    uint32_t table = W(bank + 0x24) + bank;
    uint32_t n = B(part + 2);
    if (n > B(table)) {
        return 0;
    }
    uint32_t off = WRot(table + n * 2 + 2) & 0xFFFF;
    if (!off) {
        return 0;
    }
    table += off;
    n = B(part + 3);
    if (n > B(table)) {
        return 0;
    }
    off = WRot(table + n * 2 + 2) & 0xFFFF;
    if (!off) {
        return 0;
    }
    return off + table;
}

// 3158: a channel's level from the slot's (sound effects and music have their own)
uint32_t AicaDriver::ChannelLevel(uint32_t slot, uint32_t channel) {
    uint32_t level = B(slot + 0x14), scale = B(slot + 0x16);
    if (B(channel) & 1) {
        level = B(slot + 0x15);
        scale = B(slot + 0x17);
    }
    return Scaled(level, scale * 2 - 0x80, 0x7F); // 314C
}

// 3134: a + b, kept within 0..limit
uint32_t AicaDriver::Scaled(uint32_t a, uint32_t b, uint32_t limit) {
    int32_t r = static_cast<int32_t>(a + b);
    if (r < 0) {
        r = 0;
    }
    return static_cast<uint32_t>(r) > limit ? limit : static_cast<uint32_t>(r);
}

// 2E40: a channel's controllers at their defaults; its tones' running values cleared
void AicaDriver::ResetChannel(uint32_t channel) {
    for (uint32_t o : {0x13u, 0x14u, 0x15u, 0x16u, 0x24u, 0x26u}) {
        SetB(channel + o, 0);
    }
    SetB(channel + 0x25, 0xFF);
    SetW(channel + 0x28, 0xFFFFFFFF);
    SetB(channel + 0x12, 0x40);
    SetB(channel + 0x26, 0x3C);
    const uint32_t tone = W(channel + 4);
    if (!tone) {
        return;
    }
    for (uint32_t o : {8u, 0xAu, 0xCu, 0xEu}) {
        const uint32_t at = WRot(tone + o) & 0xFFFF;
        if (at) {
            SetB(tone + at + 0x2A, 0);
            SetB(tone + at + 0x2B, 0);
        }
    }
}

// 14E4: the banks from the first changed slot on are let go (their sequences stopped, their voices ended, their
// channels freed)
void AicaDriver::UnloadBanks() {
    uint32_t registered = work + kBanksRegistered, wanted = work + kBanksWanted;
    uint32_t slot = 0;
    for (; slot < 8; slot++, registered += 4, wanted += 4) {
        if (W(registered) != W(wanted)) {
            break;
        }
    }
    if (version.late) {
        // (1.78f) a slot that changed from one bank to another goes alone; from (or to) none, all from there on
        while (slot < 8 && W(registered) != 0xFFFFFFFF && W(wanted) != 0xFFFFFFFF) {
            UnloadSlot(slot);
            slot++, registered += 4, wanted += 4;
            for (; slot < 8; slot++, registered += 4, wanted += 4) {
                if (W(registered) != W(wanted)) {
                    break;
                }
            }
        }
    }
    for (; slot < 8; slot++, registered += 4) {
        if (W(registered) != 0xFFFFFFFF) {
            UnloadSlot(slot);
        }
    }
}

// (18D4) a slot's tracks stopped, its voices ended, its channels freed, its ports closed
void AicaDriver::UnloadSlot(uint32_t slot) {
    SequencerCommand(0xA0001100u | slot);
    ForEachVoice(Handler::EndSlotVoice, slot);
    FreeChannels(slot, 3);
    CloseSlotPorts(slot);
}

// 1934: the ports playing from the slot closed
void AicaDriver::CloseSlotPorts(uint32_t slot) {
    for (uint32_t p = work + kPorts; p != work + kKeyOnList; p += 0x60) {
        if (W(p + 4) && B(p + 3) == slot) {
            ClosePort(p); // 5CB0
        }
    }
}

// 1980: a slot's channels back to the free list (flags: 1 the music's, 2 the sound effects')
void AicaDriver::FreeChannels(uint32_t slot, uint32_t flags) {
    const uint32_t map = work + kSlotChannels + slot * 0x40;
    for (uint32_t i = 0; i < 0x40; i++) {
        const uint8_t c = B(map + i);
        if (c == 0xFF) {
            continue;
        }
        const bool effect = B(Channel(c)) & 1;
        if (effect ? (flags & 2) : (flags & 1)) {
            GiveBackChannel(c);
            SetB(map + i, 0xFF);
        }
    }
}

// 29CC / 29FC: the free channels, a ring of 64
int AicaDriver::TakeChannel() {
    const uint32_t ring = work + kFreeChannels;
    const uint8_t used = B(ip + 0xC), at = B(ip + 0xE);
    const uint8_t c = B(ring + at);
    if (used == 0x40) {
        return -1;
    }
    SetB(ip + 0xE, (at + 1) & 0x3F);
    SetB(ip + 0xC, used + 1);
    return c;
}
void AicaDriver::GiveBackChannel(uint32_t c) {
    const uint32_t ring = work + kFreeChannels;
    const uint8_t used = B(ip + 0xC), at = B(ip + 0xF);
    SetB(ring + at, static_cast<uint8_t>(c));
    SetB(ip + 0xF, (at + 1) & 0x3F);
    SetB(ip + 0xC, used - 1);
}

// 2BA0 / 2BDC: the free voices, a ring of 64
int AicaDriver::TakeVoice() {
    const uint8_t used = B(ip + 0x100);
    if (used == 0x40) {
        return -1;
    }
    SetB(ip + 0x100, used + 1);
    const uint32_t ring = work + kFreeVoices;
    const uint8_t at = B(ip + 0x102);
    const uint8_t v = B(ring + at);
    SetB(ring + at, 0xFF);
    SetB(ip + 0x102, (at + 1) & 0x3F);
    return v;
}
void AicaDriver::GiveBackVoice(uint32_t v) {
    const uint32_t ring = work + kFreeVoices;
    const uint8_t at = B(ip + 0x101);
    SetB(ring + at, static_cast<uint8_t>(v));
    SetB(ip + 0x101, (at + 1) & 0x3F);
    SetB(ip + 0x100, B(ip + 0x100) - 1);
}

// 22D8 / 2348: the voices in use, in three lists (count, first, last; each voice links its neighbours at +0x10 and
// +0x11): music, sound effects, and those taken from others
void AicaDriver::Append(uint32_t list, uint32_t v) {
    const uint32_t state = Voice(v);
    const uint8_t count = B(list);
    SetB(list, count + 1);
    if (count == 0) {
        SetB(state + 0x10, 0xFF);
        SetB(state + 0x11, 0xFF);
        SetB(list + 1, static_cast<uint8_t>(v));
        SetB(list + 2, static_cast<uint8_t>(v));
        return;
    }
    const uint8_t last = B(list + 2);
    SetB(state + 0x11, 0xFF);
    SetB(state + 0x10, last);
    SetB(Voice(last) + 0x11, static_cast<uint8_t>(v));
    SetB(list + 2, static_cast<uint8_t>(v));
}
void AicaDriver::Unlink(uint32_t list, uint32_t v) {
    const uint8_t count = B(list) - 1;
    SetB(list, count);
    if (count == 0) {
        return;
    }
    const uint8_t before = B(Voice(v) + 0x10), after = B(Voice(v) + 0x11);
    const uint32_t b = Voice(before), a = Voice(after);
    if (B(list + 1) == v) {
        SetB(a + 0x10, 0xFF);
        SetB(list + 1, after);
    } else if (B(list + 2) == v) {
        SetB(b + 0x11, 0xFF);
        SetB(list + 2, before);
    } else {
        SetB(b + 0x11, after);
        SetB(a + 0x10, before);
    }
}

// 2CC8: the list a voice is in
uint32_t AicaDriver::ListOf(uint32_t state) {
    const uint8_t f = B(state);
    if (f & 0x40) {
        return work + kEffectVoices;
    }
    return (f & 0x20) ? work + kTakenVoices : work + kMusicVoices;
}

// 1B74: a voice ended: its registers silenced, out of its list, back to the free ones
void AicaDriver::EndVoice(uint32_t v) {
    const uint32_t state = Voice(v), regs = Regs(v);
    const uint8_t f = B(state);
    if (!(f & 0x80)) {
        return;
    }
    if (version.late && (f & 0x10)) {
        // (1.78f) a stream's voice: the right one forgotten, or the stream closed
        const uint32_t stream = W(state + 0x3C);
        const uint8_t right = B(stream + 3);
        if (right != 0xFF && right == v) {
            SetB(stream + 3, 0xFF);
        } else {
            if (right != 0xFF) {
                SetB(stream + 3, right);
            }
            SetB(stream + 2, 0);
            SetB(stream, 0);
            SetW(stream + 0x14, 0);
        }
    } else if ((f & 0xC) == 0xC) {
        const uint32_t to = W(state + 0x3C);
        if (to) {
            SetW(to, 0xFFFF0000);
        }
    }
    SilenceVoice(regs);
    Unlink(ListOf(state), v);
    SetB(state, 0);
    GiveBackVoice(v);
}

// 2A94: a voice's registers silenced and keyed off
void AicaDriver::SilenceVoice(uint32_t r) {
    SetB(r + 0x29, 0xFF);
    SetB(r + 0x28, 0x20);
    SetW(r + 0x40, 0x1F1F);
    SetW(r + 0x44, 0x1F1F);
    SetW(r + 0x14, 0x3C1F);
    SetB(r + 1, 0x80);
    for (uint32_t o : {0x00u, 0x04u, 0x08u, 0x0Cu, 0x18u, 0x1Cu, 0x20u, 0x24u}) {
        SetW(r + o, 0);
    }
}

// 2A64: a voice's loop stops (LPCTL off, KYONEX)
void AicaDriver::EndLoop(uint32_t r) {
    SetB(r + 1, (B(r + 1) & 7) | 0x80);
}

// 26D0 / 2664: a handler for every voice playing (and not being let go), or those whose port matches
void AicaDriver::ForEachVoice(Handler h, uint32_t arg) {
    for (uint32_t v = 0; v < 64; v++) {
        const uint8_t f = B(Voice(v));
        if ((f & 0x80) && !(f & 0x14)) {
            Call(h, v, arg);
        }
    }
}

// ---- The main loop (05EC) ----

void AicaDriver::Task(unsigned task) {
    spent = 0;
    m_heavy = 0;
    seen.clear();
    switch (version.tasks[task]) {
    case TaskKind::Count: SetW(kHeader, W(kHeader) + 1); spent = 6; break;
    case TaskKind::Commands: RunCommands(); break;
    case TaskKind::Ring: ReadRing(); break;
    case TaskKind::Banks: BankTask(); break;
    case TaskKind::Housekeeping: Housekeeping(); break;
    case TaskKind::Pause: PauseTask(); break;
    case TaskKind::VoiceEnds: ScanVoiceEnds(); break;
    case TaskKind::MidiOut: MidiOut(); break;
    case TaskKind::Ticks: Ticks(); break;
    case TaskKind::Statistics: Statistics(); break;
    case TaskKind::Tracks: StepTracks(); break;
    }
    // Its time on the ARM: the measured average (NAOMICOMP_SOUND_SHADOW_COSTS), and for each command it took
    const uint8_t kind = static_cast<uint8_t>(version.tasks[task]);
    unsigned dispatched = 0, sequenced = 0;
    for (const auto &[where, command] : seen) {
        dispatched += where == 'D';
        sequenced += where == 'S';
    }
    spent = version.taskCycles[kind] + dispatched * 800 + sequenced * 500 + m_heavy;
}

void AicaDriver::Next() {
    Task(m_nextTask);
    if (!m_paused) {
        m_nextTask = (m_nextTask + 1) % version.taskCount;
    }
}

// The ARM's time into the next task before what it does shows (the C++ does a task at once): for the commands, the
// time to the first one's effect (a note keys on at the end of its command's work)
uint32_t AicaDriver::Lead() {
    switch (version.tasks[m_nextTask]) {
    case TaskKind::Commands: return W(ip + 0x180) ? version.commandLead : 0;
    default: return 0;
    }
}

// 0688: up to [+2]+1 queued commands
void AicaDriver::RunCommands() {
    int32_t left = B(ip + 2);
    spent += 8;
    do {
        uint32_t command;
        if (!Dequeue(command)) {
            return;
        }
        Dispatch(command);
        spent += 60;
    } while (--left >= 0);
}

// 27B8 / 27F0: the queue of commands, 256 words
bool AicaDriver::Dequeue(uint32_t &command) {
    const uint32_t count = W(ip + 0x180);
    if (!count) {
        return false;
    }
    const uint32_t at = W(ip + 0x14);
    command = W(work + kQueue + at);
    SetW(ip + 0x180, count - 1);
    SetW(ip + 0x14, (at + 4) == 0x400 ? 0 : at + 4);
    return true;
}
void AicaDriver::Enqueue(uint32_t command) {
    const uint32_t count = W(ip + 0x180);
    if (count == 0x100) {
        return;
    }
    const uint32_t at = W(ip + 0x10);
    SetW(work + kQueue + at, command);
    SetW(ip + 0x180, count + 1);
    SetW(ip + 0x10, (at + 4) == 0x400 ? 0 : at + 4);
}
// 2880 / 28C8: the out queue (63 words), for the MIDI output and the debugging echo
void AicaDriver::OutPush(uint32_t word) {
    const uint8_t at = B(ip + 0xC8), count = B(ip + 0xCA);
    if (count == 0xFC) {
        return;
    }
    SetW(work + kOutQueue + at, word);
    SetB(ip + 0xCA, count + 4);
    SetB(ip + 0xC8, at + 4);
}

// 0710: the SH-4's ring (64 words at 0x400): each word taken (its slot zeroed), kept in the header both ways round,
// and queued; the sequencer's own commands (A8-AD) are done at once
void AicaDriver::ReadRing() {
    uint32_t at = W(kHeader + 4);
    spent += 6;
    for (;;) {
        if (W(ip + 0x180) == 0x100) {
            return;
        }
        if (!W(kRing + at)) {
            spent += 6;
            return;
        }
        const uint32_t word = W(kRing + at);
        SetW(kHeader + 8, word);
        SetW(kRing + at, 0);
        at += 4;
        if (at == 0x100) {
            at = 0;
        }
        SetW(kHeader + 4, at);
        SetB(kHeader + 0xF, B(kHeader + 8));
        SetB(kHeader + 0xE, B(kHeader + 9));
        SetB(kHeader + 0xD, B(kHeader + 0xA));
        SetB(kHeader + 0xC, B(kHeader + 0xB));
        uint32_t command = W(kHeader + 0xC);
        const uint8_t status = B(kHeader + 0xF);
        if (status == 0xA0) {
            // A system command: queued (marked as done for the sequencer) and given to the sequencer now
            Enqueue(command | 0x40);
            SequencerCommand(W(kHeader + 0xC));
        } else if (status < 0xA8 || status > 0xAD) {
            Enqueue(command);
        } else {
            SequencerCommand(W(kHeader + 0xC));
        }
        Echo();
        spent += 40;
    }
}

// 07E0: (when debugging) each command echoed to the out queue
void AicaDriver::Echo() {
    if (B(ip + 1) != 1) {
        return;
    }
    const uint8_t status = B(kHeader + 0xF), port = B(kHeader + 0xC);
    if (status == 0xA0 && port != B(ip + 9)) {
        SetB(ip + 9, port);
        OutPush(0xA01A0000u | (port << 8));
    }
    OutPush(W(kHeader + 0xC));
}

// 0838: the SH-4's bank loads: it asks (1), the old banks go and it is told to go on (header 0xB4); it says it has
// loaded (2), the new ones are taken in
void AicaDriver::BankTask() {
    const uint8_t state = B(ip + 0xA);
    spent += 6;
    if (state == 1) {
        if (W(kHeader + 0x70)) {
            return;
        }
        TakeBankTable();
        UnloadBanks();
        SetW(kHeader + 0x74, 1);
        SetB(ip + 0xA, 2);
        m_heavy += 1500;
    } else if (state == 2) {
        if (!W(kHeader + 0x70)) {
            return;
        }
        RegisterBanks();
        SetW(kHeader + 0x74, 0);
        SetB(ip + 0xA, 0);
        m_heavy += 1700;
    }
}

// 08BC: a copy within sound RAM the SH-4 asks for (A0 00 20; from header 0x90 to 0x94, 0x98 bytes), 1 KB a pass: from
// the end when it moves up, so that it may overlap
void AicaDriver::Housekeeping() {
    uint8_t state = B(ip + 0xB);
    spent += 6;
    if (state == 1) {
        uint32_t from = W(kHeader + 0x50), to = W(kHeader + 0x54);
        const uint32_t bytes = W(kHeader + 0x58) & ~3u;
        if (from <= to) {
            from += bytes - 4;
            to += bytes - 4;
        }
        SetW(ip + 0x140, from);
        SetW(ip + 0x144, to);
        SetW(ip + 0x148, bytes);
        SetB(ip + 0xB, 2);
        state = 2;
    }
    if (state != 2) {
        return;
    }
    // (5934) a word at a time, down when the source is below
    uint32_t from = W(ip + 0x140), to = W(ip + 0x144), bytes = W(ip + 0x148);
    const uint32_t piece = bytes > 0x400 ? 0x400 : bytes;
    const bool down = from < to;
    m_heavy += 10 * (piece / 4);
    for (uint32_t n = 0; n < piece; n += 4) {
        SetW(to, W(from));
        from += down ? 0u - 4u : 4u;
        to += down ? 0u - 4u : 4u;
    }
    if (bytes > 0x400) {
        SetW(ip + 0x140, from);
        SetW(ip + 0x144, to);
        SetW(ip + 0x148, bytes - 0x400);
        return;
    }
    SetW(kHeader + 0x58, 0);
    SetB(ip + 0xB, 0);
}

// 0974: the SH-4 can hold the driver (a flag in work RAM): it says it is held (the next byte 0xFF) and waits for the
// flag to clear (its interrupt goes on meanwhile)
void AicaDriver::PauseTask() {
    spent += 4;
    const uint32_t flag = work + kMisc;
    if (!m_paused) {
        if (!B(flag)) {
            return;
        }
        SetB(flag + 1, 0xFF);
        m_paused = true;
    }
    do {
        if (!B(flag)) {
            SetB(flag + 1, 0);
            m_paused = false;
            return;
        }
        spent += 6;
    } while (waitsInPlace);
}

// 28F8: the MIDI output (SCIPD bit 9; not used on the board)
void AicaDriver::MidiOut() {
    spent += 6;
    if (W(0x8028A0) & 0x200) {
        Unprovided("the MIDI output (28F8)");
    }
}

// 06D4: the commands counted by the interrupt this period, the most kept in the header
void AicaDriver::Statistics() {
    const uint32_t n = W(ip + 0x2C);
    SetW(ip + 0x28, n);
    SetW(ip + 0x2C, 0);
    if (n > W(kHeader + 0xA8)) {
        SetW(kHeader + 0xA8, n);
    }
    spent += 14;
}

// 09A4: one step of the look at the voices, through the monitor registers: the open stream's play position for the
// SH-4 (state 1), then the next playing voice: has it ended? (state 2)
void AicaDriver::ScanVoiceEnds() {
    const uint8_t state = B(ip + 0x110);
    spent += 10;
    if (state == 1) {
        // (09E4) the stream voice selected last time: its position
        const uint32_t stream = Stream(B(ip + 0x112));
        SetW(stream + 0x14, W(0x802814) & 0xFFFF);
        NextStream(stream);
        return;
    }
    if (state == 2) {
        CheckVoiceEnd();
    }
    StreamOrVoice();
}

// 09B8: a stream to look at, or the next voice
void AicaDriver::StreamOrVoice() {
    const uint32_t stream = Stream(B(ip + 0x112));
    if (B(stream) & 0x80) {
        SetB(0x80280D, B(stream + 2)); // MSLC
        SetB(ip + 0x110, 1);
        return;
    }
    NextStream(stream);
}

// 0A00: the next open stream after this one, then the next playing voice selected
void AicaDriver::NextStream(uint32_t stream) {
    uint8_t next = 0;
    for (;;) {
        stream += 0x60;
        if (stream == kHeader + 0x3C0) { // (0x400: past the eighth)
            next = 0;
            break;
        }
        if (B(stream) & 0x80) {
            next = B(stream + 0x18);
            break;
        }
    }
    SetB(ip + 0x112, next);
    uint32_t v = B(ip + 0x111);
    for (; v < 0x40; v++) {
        if (B(Voice(v)) & 0x80) {
            SetB(ip + 0x111, static_cast<uint8_t>(v));
            SetB(0x80280D, static_cast<uint8_t>(v)); // MSLC
            SetB(ip + 0x110, 2);
            spent += 10;
            return;
        }
    }
    SetB(ip + 0x111, 0);
    SetB(ip + 0x110, 0);
    spent += 64;
}

// 0A78: the selected voice: a looping one ends when it has gone quiet enough (or reached its loop, for those that
// stop there); a one-shot one when it has played out
void AicaDriver::CheckVoiceEnd() {
    const uint32_t v = B(ip + 0x111);
    const uint32_t state = Voice(v), regs = Regs(v);
    bool end = false;
    auto quiet = [&]() {
        const uint32_t eg = W(0x802810);
        if (((eg >> 13) & 3) == 0) {
            return false; // (still in its attack)
        }
        return (eg & 0x1FFF) > static_cast<uint32_t>(B(ip + 6)) << 4;
    };
    if (W(regs) & 0x200) {
        if (!(B(state) & 8) || B(state + 0x13) == 1) {
            end = quiet();
        } else {
            const uint32_t ca = W(0x802814);
            if (!ca) {
                if (((W(0x802810) >> 13) & 3) != 0) {
                    end = quiet();
                }
            } else if (ca >= W(regs + 8)) {
                EndLoop(regs);
                SetB(state + 0x13, 1);
            }
        }
    } else if (!(W(0x802814) & 0xFFFF)) {
        end = ((W(0x802810) >> 13) & 3) != 0;
    }
    if (end) {
        EndVoice(v);
        spent += 60;
    }
    SetB(ip + 0x111, (v + 1) & 0x3F);
}

// 0F14: a timer tick's work: eight voices' pitch slides (all 64 every eight ticks), and the slower counters
void AicaDriver::Ticks() {
    const uint32_t ticks = W(ip + 0x20);
    spent += 8;
    if (!ticks) {
        return;
    }
    SetW(ip + 0x20, ticks - 1);
    const uint8_t first = B(ip + 0x25);
    SetB(ip + 0x25, first + 8);
    for (uint32_t v = first & 0x3F, n = 0; n < 8; n++, v++) {
        const uint32_t state = Voice(v);
        if (!(B(state) & 0x80)) {
            continue;
        }
        // (10D8) the slide comes nearer by the channel's rate
        const uint32_t channel = Channel(B(state + 9));
        const uint32_t was = W(state + 0x30);
        uint32_t now = was - W(channel + 0x18);
        if ((now ^ was) & 0x80000000u) {
            now = 0;
        }
        SetW(state + 0x30, now);
        Slide(state, Regs(v));
        spent += 30;
    }
    spent += 120;
    if (!version.late) {
        OutTick();
    }
    const uint8_t n = B(ip + 0x30) - 1;
    SetB(ip + 0x30, n);
    if (n) {
        return;
    }
    SetB(ip + 0x30, 0x19);
    const uint8_t m = B(ip + 0x31) - 1;
    SetB(ip + 0x31, m);
    if (m) {
        const uint8_t used = B(ip + 0x100);
        if (used > B(ip + 7)) {
            SetB(ip + 7, used);
        }
        return;
    }
    SetB(ip + 0x31, 0x0A);
    SetW(kHeader + 0xB8, B(ip + 7));
    SetB(ip + 7, 0);
}

// (0F58) with the SH-4's flag (header 0x78), a word in the out queue every 250 ticks (1.78f: in the interrupt)
void AicaDriver::OutTick() {
    if (B(kHeader + 0x78) == 1) {
        const uint8_t n = B(ip + 0x24) - 1;
        SetB(ip + 0x24, n);
        if (!n) {
            SetB(ip + 0x24, 0xFA);
            OutPushQuiet(0xFE000000u);
        }
    }
}

// 28C8: (the out queue, from where interrupts are off already)
void AicaDriver::OutPushQuiet(uint32_t word) {
    OutPush(word);
}

// 2280: a voice's pitch with its slide, while one is under way
void AicaDriver::Slide(uint32_t state, uint32_t regs) {
    uint8_t flags = B(state + 0x20);
    if (!(flags & 1)) {
        return;
    }
    SetW(regs + 0x18, PitchRegister((W(state + 0x18) + W(state + 0x30)) & ~3u));
    if (!W(state + 0x30)) {
        SetB(state + 0x20, flags & 0xFE);
    }
}

// 30B0: a pitch (semitones in 256ths, from the sample's own) as the chip's OCT and FNS
uint32_t AicaDriver::PitchRegister(uint32_t pitch) {
    int32_t octave = 0;
    uint32_t p = pitch;
    uint32_t table;
    if (static_cast<int32_t>(p) < 0) {
        octave = -1;
        const int32_t step = -0xC00;
        int32_t q = static_cast<int32_t>(p);
        for (;;) {
            const bool le = q <= step, lt = q < step;
            if (le) {
                q -= step;
                octave--;
            }
            if (!lt) {
                break;
            }
        }
        p = static_cast<uint32_t>(q >> 1);
        table = version.pitchDown;
    } else {
        const uint32_t step = 0xC00;
        for (;;) {
            const bool hs = p >= step, hi = p > step;
            if (hs) {
                p -= step;
                octave++;
            }
            if (!hi) {
                break;
            }
        }
        p >>= 1;
        table = version.pitchUp;
    }
    const uint32_t fns = WRot(table + p) & 0xFFFF;
    return fns + ((static_cast<uint32_t>(octave) & 0xF) << 11);
}

// ---- The interrupt (0C40) ----

void AicaDriver::Fiq() {
    spent = 0;
    seen.clear();
    if (FiqBegin()) {
        FiqEnd();
    }
}

// The handler up to where it turns interrupts on again (timer B reloaded, the tick counted); true: the rest is to do
bool AicaDriver::FiqBegin() {
    if (B(ip + 8) != 1) {
        SetB(ip + 8, 1); // (its stack set up, the first time)
    }
    const uint8_t level = B(0x802D00); // INTREQ
    spent += 30;
    if (level == 2) {
        Unprovided("the MIDI input interrupt (0D64)");
    } else if (level == 1) {
        SetW(0x802894, 0xD4); // TIMB
        SetW(ip + 0x20, W(ip + 0x20) + 1);
        SetW(ip + 0x38, W(ip + 0x38) + 1);
        spent += 40;
        if (B(ip + 3) != 1) {
            SetB(ip + 3, 1);
            return true;
        }
        SetW(0x8028A4, 0x80); // SCIRE
    }
    for (int i = 0; i < 4; i++) {
        SetB(0x802D04, 1); // INTCLR
    }
    spent += 30;
    return false;
}

// The rest: with interrupts on again and timer B still pending, on the model the FIQ comes again at once (the
// handler is written for that: the nested entry counts a second tick and acknowledges it), then the sequencer's
// clock and the counts
void AicaDriver::FiqEnd() {
    while (nestedFiq && nestedFiq(nestedFiqContext)) {
        FiqBegin(); // (busy: it acknowledges and returns)
    }
    if (!version.late) {
        ClockTracks();   // 6810
        FiqStatistics(); // 0D1C
    } else {
        FiqStatistics(); // 0D08
        OutTick();       // 0D50
        ClockTracks();   // 7114
    }
    SetB(ip + 3, 0);
    SetW(0x8028A4, 0x80); // SCIRE
    for (int i = 0; i < 4; i++) {
        SetB(0x802D04, 1); // INTCLR
    }
    spent = version.fiqCycles;
}

// 0D1C: the interrupt's counts for the SH-4 (header 0xE8, 0xEC), every 50 ticks
void AicaDriver::FiqStatistics() {
    SetW(ip + 0x2C, W(ip + 0x2C) + 1);
    const uint32_t queued = W(ip + 0x180);
    if (queued > W(kHeader + 0xAC)) {
        SetW(kHeader + 0xAC, queued);
    }
    const uint8_t n = B(ip + 0x26) - 1;
    SetB(ip + 0x26, n);
    if (!n) {
        SetB(ip + 0x26, 0x32);
        SetW(kHeader + 0xA8, W(ip + 0x28));
        SetW(kHeader + 0xAC, W(ip + 0x180));
    }
    spent += 20;
}

void AicaDriver::Serialize(Archive &ar) {
    ar.Pod(m_nextTask);
    ar.Pod(m_paused);
}

} // namespace naomicomp
