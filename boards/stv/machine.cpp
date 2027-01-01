// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
#include "machine.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace mare::stv::machine {

namespace {
    uint16 Get16(const uint8 *p) {
        return static_cast<uint16>((p[0] << 8) | p[1]);
    }
    void Put16(uint8 *p, uint16 v) {
        p[0] = static_cast<uint8>(v >> 8);
        p[1] = static_cast<uint8>(v);
    }
    // With 24-bit colours, colour RAM keeps the two words of a colour 0x800 bytes apart (video/renderer.h)
    uint32 CramAddress(uint32 address, bool wide) {
        address &= 0xFFF;
        return wide ? ((address & 2) << 10) | ((address >> 1) & 0x7FE) | (address & 1) : address;
    }
    constexpr uint32 kSampleRate = 44100;
    constexpr uint32 kSoundCpuCyclesPerSample = 256;
} // namespace

Machine::Machine()
    : masterSH2(*this, true)
    , slaveSH2(*this, false)
    , m_ramHigh(kRamSize)
    , m_ramLow(kRamSize)
    , m_rom(kRomSize, 0xFF)
    , m_soundRam(0x80000)
    , m_vram1(0x80000)
    , m_vram2(0x80000)
    , m_cram(0x1000)
    , m_kept(kBackupSize + Eeprom::kSize) {
    eeprom.bytes = &m_kept[kBackupSize];
    ramHigh = m_ramHigh.data();
    code.changed = [this] {
        masterSH2.Attend();
        slaveSH2.Attend();
    };
    ramLow = m_ramLow.data();
    rom = m_rom.data();
    m_fb[0].resize(0x40000);
    m_fb[1].resize(0x40000);
    video::Memory memory;
    memory.vram1 = m_vram1.data();
    memory.fb[0] = m_fb[0].data();
    memory.fb[1] = m_fb[1].data();
    memory.vram2 = m_vram2.data();
    memory.cram = m_cram.data();
    m_drawing = std::make_unique<Drawing>(memory);
    m_sound = std::make_unique<sound::Chip>(m_soundRam.data());
    m_sound->onSample = [this](int16_t left, int16_t right) {
        soundOut.push_back(left);
        soundOut.push_back(right);
    };
    m_sound->onSoundCpuInterrupt = [this](uint8 level) { m_soundCpu.SetInterruptLevel(level); };
    m_sound->onMainInterrupt = [this](bool level) {
        // (the sound request line follows the chip's level)
        const bool raised = m_scu.status & (1u << 6);
        if (raised != level) {
            m_scu.status = (m_scu.status & ~(1u << 6)) | (static_cast<uint32>(level) << 6);
            ScuUpdateInterrupt();
            if (level) {
                ScuTriggerDma(5);
            }
        }
    };
}

Machine::~Machine() = default;

void Machine::LoadRom(const uint8 *data, size_t size) {
    std::copy_n(data, std::min(size, m_rom.size()), m_rom.begin());
}

void Machine::Reset(bool hard) {
    m_drawing->Wait();
    if (hard) {
        std::fill(m_ramHigh.begin(), m_ramHigh.end(), 0);
        std::fill(m_ramLow.begin(), m_ramLow.end(), 0);
        std::fill(m_soundRam.begin(), m_soundRam.end(), 0);
        std::fill(m_vram2.begin(), m_vram2.end(), 0);
        std::fill(m_cram.begin(), m_cram.end(), 0);
        std::fill(m_fb[0].begin(), m_fb[0].end(), 0);
        std::fill(m_fb[1].begin(), m_fb[1].end(), 0);
        // (VDP1 VRAM as it is at power on: a pattern that reads as a table of "end" commands)
        for (size_t i = 0; i < m_vram1.size(); i++) {
            m_vram1[i] = (i & 0x1F) == 0 ? 0x80 : (i & 0x1F) == 1 ? 0x00 : (i & 2) ? 0x55 : 0xAA;
        }
    }
    SetClock(false);
    ScuReset();
    m_smpc = {};
    VdpReset();
    m_sound->Reset();
    m_soundCpu.Reset(true);
    m_soundCpuEnabled = false;
    m_soundCpuSpillover = 0;
    masterSH2.Reset(hard);
    slaveSH2.Reset(hard);
    slaveEnabled = false;
    m_masterSpillover = m_slaveSpillover = 0;
    m_sampleFraction = 0;
    m_sampleDue = m_now + m_clock / kSampleRate;
}

void Machine::SetClock(bool dots352) {
    m_clock352 = dots352;
    m_clock = dots352 ? 28636364 : 26846591; // (39.375 MHz x 8/11, or x 120/176)
}

void Machine::RunFrame() {
    m_frameDone = false;
    m_soundCode.Renew();
    masterSH2.Forget();
    slaveSH2.Forget();
    code.Renew(); // (the games' features write to work RAM between frames)
    while (!m_frameDone) {
        Run();
    }
}

// The second CPU run on to that moment, while the first waits for the bus
void Machine::SecondUntil(uint64 time) {
    SH2 *const waiting = m_running;
    const uint64 end = std::min(time > m_now ? time - m_now : 0, m_stretch);
    auto &mark = masterSH2.Now();
    mark.over = std::max<uint32>(mark.over, static_cast<uint32>(end));
    while (m_reached[1] < end && !m_sliceCut) {
        m_reached[1] = Turn(slaveSH2, Steady() ? end : m_reached[1] + 1, m_reached[1]);
    }
    m_running = waiting;
}

// ... and the first, while the second waits
void Machine::FirstUntil(uint64 time) {
    SH2 *const waiting = m_running;
    const uint64 end = std::min(time > m_now ? time - m_now : 0, m_stretch);
    auto &mark = slaveSH2.Now();
    const uint32 began = slaveSH2.At(slaveSH2.mark);
    if (began >= mark.limit) {
        // (its turn lasts until it has passed where the first was when it began)
        uint32 i = masterSH2.AheadFrom();
        while (i < masterSH2.mark && (masterSH2.At(i) < std::max(began, mark.over) || (masterSH2.At(i) == began && !SecondFirst(i, slaveSH2.mark)))) {
            i++;
        }
        mark.limit = masterSH2.At(i) + 1;
    }
    mark.over = std::max<uint32>(mark.over, static_cast<uint32>(end));
    while (m_reached[0] < end && !m_sliceCut) {
        m_reached[0] = Turn(masterSH2, Steady() ? end : m_reached[0] + 1, m_reached[0]);
    }
    m_running = waiting;
}

// Both CPUs have come to the same clock: whether the second is the one to go on. It is the one that got there last, by the
// instruction that began later; of two that began together, by the one that did not go first there. (While one waits for the bus
// the other runs, and all that it runs then comes before the first's next, whatever the clocks say.) The first goes on when the
// last instruction ended its turn, or was the second's while the first waited, and where a stretch begins. `i`, `j`: the
// instructions each is about to run
bool Machine::SecondFirst(uint32 i, uint32 j) const {
    uint32 together = 0;
    const SH2 &first = masterSH2, &second = slaveSH2;
    const auto firstLast = [&] { return !j || (i > 1 && first.Of(i - 2).over > second.At(j - 1)); };
    const auto secondLast = [&] { return !i || (j > 1 && second.Of(j - 2).over > first.At(i - 1)); };
    while (i && j && together < 4000 && first.At(i - 1) == second.At(j - 1) && !firstLast() && !secondLast()) {
        i--, j--, together++;
    }
    const auto stays = [&] {
        const auto last = second.Of(j - 1);
        const uint32 at = second.At(j - 1);
        return !last.yielded && !(at < last.limit && second.At(j) >= last.limit) && !(i && first.Of(i - 1).over > at);
    };
    bool result = !firstLast() && (secondLast() || second.At(j - 1) > first.At(i - 1)) && stays();
    for (; together; together--) {
        i++, j++;
        result = !result && stays();
    }
    return result;
}

// (the other CPU is in the middle of an instruction: this one is where it was when that began, but for what it ran while that waited)
void Machine::PutBack(SH2 &cpu) {
    SH2 *const waiting = m_running;
    SH2 &other = Other(cpu);
    const uint32 began = other.At(other.mark);
    const bool second = &cpu == &slaveSH2;
    uint64 at = cpu.PutBack();
    const uint64 end = std::max<uint64>(began, other.Of(other.mark).over);
    m_running = &cpu;
    if (at < end) {
        at = cpu.Advance(end, at);
    }
    if (at == began && SecondFirst(masterSH2.mark, slaveSH2.mark) == second) {
        at = cpu.Advance(at + 1, at);
    }
    m_running = waiting;
    m_reached[second] = at;
    other.Shorten(at);
    putBack++;
}

// As seen on the core's bus (docs/ST-V-TIMING.md). The bus is the first CPU's until the second asks. It is given up after any
// read, and after a write unless the next access is there already: that goes first, up to three writes on end (to the SCU's
// side as many as there are). The second keeps it by the same rule. Each change of hands takes two cycles.
uint64 Machine::BusBetweenCpus(const SH2 &cpu, uint64 at, uint32 length, bool write, bool scu) {
    if (!slaveEnabled) {
        return at;
    }
    CpuBus &first = m_cpuBus[0], &second = m_cpuBus[1];
    if (&cpu == &masterSH2) {
        if (first.writes && at <= first.end + (write ? 0 : 2) && (!write || scu || first.writes < kMostWrites)) {
            return at; // (it was waiting already: right behind the write)
        }
        if (m_secondWaits) {
            if (!m_secondTurn) {
                m_secondTurn = std::max(m_secondAsked, first.end) + kGrant;
            }
            return std::max(at, m_secondTurn + m_secondWaits + kBack);
        }
        m_firstWaits = length;
        m_firstTurn = 0;
        for (uint64 before = 0; before != at;) {
            before = at;
            if (at >= m_secondAsked && at < second.end + kBack) {
                at = second.end + kBack;
                SecondUntil(at);
                if (m_firstTurn) {
                    at = m_firstTurn;
                    break;
                }
            }
        }
        m_firstWaits = 0;
        return at;
    }
    if (at <= second.end && (!write || scu || second.writes < kMostWrites)) {
        return second.end;
    }
    at = std::max(at, second.end + 1);
    m_secondAsked = at;
    if (m_firstWaits) {
        if (!m_firstTurn) {
            m_firstTurn = second.end + kBack;
        }
        return std::max(at, m_firstTurn + m_firstWaits) + kGrant;
    }
    if (at + kAsk >= first.end + kGrant) {
        return at + kAsk;
    }
    if (first.writes) {
        // (what the first does by the end of its write decides)
        m_secondWaits = length + (write ? second.end - second.firstEnd <= 64 ? static_cast<uint32>(second.end - second.firstEnd) : 0 : 0); // (as the last time)
        m_secondTurn = 0;
        for (uint64 end = 0; first.writes && !m_secondTurn && end != first.end;) {
            end = first.end;
            FirstUntil(end + 1);
        }
        m_secondWaits = 0;
        if (m_secondTurn) {
            return m_secondTurn;
        }
    }
    return first.end + kGrant;
}

// The CPUs up to the next thing due, then that
uint64 Machine::Turn(SH2 &cpu, uint64 cycles, uint64 spillover, uint64 inside) {
    m_running = &cpu;
    if (profile) {
        uint64 at = spillover;
        do {
            const uint32 pc = cpu.PC;
            const uint64 next = cpu.Advance(at + 1, at);
            profile[&cpu == &slaveSH2][pc] += next - at;
            at = next;
        } while (at < cycles && !m_sliceCut);
        m_running = nullptr;
        return at;
    }
#ifdef SH2_PART // (to compare translated code with interpreted, a turn at a time: TURNS=first clock:last clock:file)
    static uint64 traceFirst = 0, traceLast = 0;
    static FILE *const trace = [] {
        const char *const v = getenv("TURNS");
        return v && sscanf(v, "%llu:%llu:", reinterpret_cast<unsigned long long *>(&traceFirst), reinterpret_cast<unsigned long long *>(&traceLast)) == 2 ? fopen(strrchr(v, ':') + 1, "w") : nullptr;
    }();
    const uint32 from = cpu.PC;
#endif
    const uint64 executed = cpu.Advance(cycles, spillover, inside);
#ifdef SH2_PART
    if (trace && m_now >= traceFirst && m_now < traceLast) {
        fprintf(trace, "%d %08X %08X %llu %08X %d\n", &cpu == &slaveSH2, from, cpu.PC, static_cast<unsigned long long>(m_now + executed), cpu.Sum(), cpu.m_intrFlags.pending);
    }
#endif
    m_running = nullptr;
    if (Waits &w = waits[&cpu == &slaveSH2]; w.last && cpu.PC >= w.first && cpu.PC <= w.last && executed > spillover) {
        w.cycles += executed - spillover;
    }
    return executed;
}

void Machine::Run() {
    uint64 due = std::min(m_vdp.phaseDue, m_sampleDue);
    for (const uint64 other : {m_smpc.commandDue, m_scu.timer1Due, m_vdp.drawEndDue, m_busTimes.dmaDue[0], m_busTimes.dmaDue[1], m_busTimes.dmaDue[2]}) {
        if (other) {
            due = std::min(due, other);
        }
    }
    const uint64 cycles = due > m_now ? due - m_now : 0;
    uint64 executed = m_masterSpillover;
    m_masterSpillover = 0;
    m_sliceCut = false;
    if (cycles > 0) {
        if (slaveEnabled) {
            m_reached[0] = executed;
            m_reached[1] = m_slaveSpillover;
            m_stretch = cycles;
            masterSH2.StartMarks(m_reached[0]);
            slaveSH2.StartMarks(m_reached[1]);
            // (the one behind first, instruction by instruction as far as the other can tell: each waits for the other's use of the
            // bus. What stays inside a CPU it runs ahead: SH2::GoAhead)
            while ((m_reached[0] < cycles || m_reached[1] < cycles) && !m_sliceCut) {
                const bool even = m_reached[1] == m_reached[0];
                if (flat) {
                    const int next = m_reached[1] < m_reached[0];
                    m_reached[next] = Turn(next ? slaveSH2 : masterSH2, std::min(m_reached[next ^ 1] + flatTurn, cycles), m_reached[next]);
                    continue;
                }
                const int behind = even ? SecondFirst(masterSH2.mark, slaveSH2.mark) : m_reached[1] < m_reached[0];
                const bool steady = Steady() && !profile;
                m_reached[behind] = Turn(behind ? slaveSH2 : masterSH2, std::min(m_reached[behind ^ 1] + (even || !steady), cycles), m_reached[behind], steady ? cycles : 0);
            }
            masterSH2.Settle();
            slaveSH2.Settle();
            while (m_reached[1] < m_reached[0]) { // (the stretch was cut)
                m_reached[1] = Turn(slaveSH2, m_reached[0], m_reached[1]);
            }
            executed = m_reached[0];
            const uint64 slaveCycles = m_reached[1];
            m_slaveSpillover = slaveCycles - executed;
        } else {
            masterSH2.StartMarks(executed);
            do {
                executed = Turn(masterSH2, cycles, executed);
            } while (executed < cycles && !m_sliceCut);
        }
    }
    m_now += executed;

    while (m_vdp.phaseDue <= m_now) {
        VdpPhase();
    }
    while (m_sampleDue <= m_now) {
        SoundSample();
    }
    if (m_smpc.commandDue && m_smpc.commandDue <= m_now) {
        m_smpc.commandDue = 0;
        SmpcCommand();
    }
    if (m_scu.timer1Due && m_scu.timer1Due <= m_now) {
        m_scu.timer1Due = 0;
        if (!m_scu.timer1Mode || m_scu.timer0Counter == m_scu.timer0Compare) {
            ScuRaise(4);
            ScuTriggerDma(4);
        }
    }
    for (unsigned level = 0; level < 3; level++) {
        if (m_busTimes.dmaDue[level] && m_busTimes.dmaDue[level] <= m_now) {
            m_busTimes.dmaDue[level] = 0;
            ScuRaise(11 - level);
        }
    }
    if (m_vdp.drawEndDue && m_vdp.drawEndDue <= m_now) {
        m_vdp.drawEndDue = 0;
        m_vdp.frameEnded = true;
        ScuRaise(13);
        ScuTriggerDma(6);
    }
}

// ---------------------------------------------------------------------------------------------------------
// The bus

uint8 Machine::BusRead8(uint32 a) {
    switch (a >> 20) {
    case 0x00: return m_rom[a & 0x7FFFF];
    case 0x01: return a < 0x00180000 ? SmpcRead(a & 0x7F) : (a & 1) ? m_kept[(a & 0xFFFF) >> 1] : 0xFF;
    case 0x04: return (a & 1) ? IoRead(a & 0x1F) : 0xFF;
    case 0x02: return m_ramLow[a & 0xFFFFF];
    case 0x5A: return m_soundRam[a & 0x7FFFF];
    case 0x5B: return static_cast<uint8>(m_sound->Read(a & 0xFFF, false));
    case 0x5C: return a < 0x05C80000 ? m_vram1[a & 0x7FFFF] : Drawn()[a & 0x3FFFF];
    case 0x5E: return m_vram2[a & 0x7FFFF];
    case 0x5F:
        if (a < 0x05F80000) {
            return m_cram[CramAddress(a, m_drawing->SplitColours())];
        }
        break;
    default:
        if (a >= 0x06000000) {
            return m_ramHigh[a & 0xFFFFF];
        }
        break;
    }
    // (the rest are registers of a word or more: a byte of the word)
    const uint16 word = BusRead16(a & ~1u);
    return static_cast<uint8>((a & 1) ? word : word >> 8);
}

uint16 Machine::BusRead16(uint32 a) {
    switch (a >> 20) {
    case 0x00: return Get16(&m_rom[a & 0x7FFFE]);
    case 0x01: return static_cast<uint16>(0xFF00 | (a < 0x00180000 ? SmpcRead((a & 0x7F) | 1) : m_kept[(a & 0xFFFF) >> 1]));
    case 0x04: return static_cast<uint16>(0xFF00 | IoRead((a & 0x1F) | 1));
    case 0x02: return Get16(&m_ramLow[a & 0xFFFFE]);
    case 0x5A: return Get16(&m_soundRam[a & 0x7FFFE]);
    case 0x5B: return m_sound->Read(a & 0xFFE, true);
    case 0x5C: return a < 0x05C80000 ? Get16(&m_vram1[a & 0x7FFFE]) : Get16(&Drawn()[a & 0x3FFFE]);
    case 0x5D: return Vdp1ReadRegister(a & 0x1E);
    case 0x5E: return Get16(&m_vram2[a & 0x7FFFE]);
    case 0x5F:
        if (a < 0x05F80000) {
            return Get16(&m_cram[CramAddress(a & ~1u, m_drawing->SplitColours())]);
        }
        if (a < 0x05FE0000) {
            return Vdp2ReadRegister(a & 0x1FE);
        }
        return static_cast<uint16>((a & 2) ? ScuRead(a & 0xFC) : ScuRead(a & 0xFC) >> 16);
    default:
        if (a >= 0x06000000) {
            return Get16(&m_ramHigh[a & 0xFFFFE]);
        }
        if (a >= 0x02000000 && a < 0x05000000) {
            if (a >= 0x04FFFFF0 && m_cipher) {
                return CipherRead(a & 0xE);
            }
            return Get16(&(*m_cart)[a - 0x02000000]);
        }
        if (logUnknown) {
            fprintf(stderr, "read of nothing: %08X (PC %08X)\n", a, masterSH2.PC);
        }
        return 0xFFFF;
    }
}

uint32 Machine::BusRead32(uint32 a) {
    if (a >= 0x05FE0000 && a < 0x05FF0000) {
        return ScuRead(a & 0xFC);
    }
    const uint32 high = BusRead16(a);
    return (high << 16) | BusRead16(a + 2);
}

void Machine::BusWrite8(uint32 a, uint8 v) {
    switch (a >> 20) {
    case 0x01:
        if (a < 0x00180000) {
            SmpcWrite(a & 0x7F, v);
        } else if (a & 1) {
            BackupWrite(a, v);
        }
        return;
    case 0x4F:
        if (a >= 0x04FFFFF0 && m_cipher) {
            const uint16 word = m_cipherRegisters[(a & 0xE) >> 1]; // (as written, not the stream, which a read would move on)
            CipherWrite(a & 0xE, static_cast<uint16>((a & 1) ? (word & 0xFF00) | v : (word & 0x00FF) | (v << 8)));
        }
        return;
    case 0x04:
        if (a & 1) {
            IoWrite(a & 0x1F, v);
        }
        return;
    case 0x02:
        m_ramLow[a & 0xFFFFF] = v;
        code.Note(0x100000 + (a & 0xFFFFF));
        return;
    case 0x5A:
        m_soundRam[a & 0x7FFFF] = v;
        m_soundCode.Note(a & 0x7FFFF);
        return;
    case 0x5B: m_sound->Write(a & 0xFFF, v, false); return;
    case 0x5C:
        if (a < 0x05C80000) {
            m_vram1[a & 0x7FFFF] = v;
            m_drawing->Vram1(a & 0x7FFFF, v, false);
        } else {
            m_drawing->Framebuffer(a & 0x3FFFF, v, false);
        }
        return;
    case 0x5E:
        m_vram2[a & 0x7FFFF] = v;
        m_drawing->Vram2(a & 0x7FFFF, v, false);
        return;
    case 0x5F:
        if (a < 0x05F80000) {
            const uint32 at = CramAddress(a, m_drawing->SplitColours());
            m_cram[at] = v;
            m_drawing->Colour(at, v, false);
            return;
        }
        break;
    default:
        if (a >= 0x06000000) {
            m_ramHigh[a & 0xFFFFF] = v;
            code.Note(a & 0xFFFFF);
            return;
        }
        break;
    }
    if (a >= 0x01000000 && a < 0x02000000) {
        BusWrite16(a & ~1u, v);
        return;
    }
    // (a byte of a register of a word: the other byte stays)
    if ((a >> 20) == 0x5D || (a >> 20) == 0x5F) {
        const uint16 word = BusRead16(a & ~1u);
        BusWrite16(a & ~1u, static_cast<uint16>((a & 1) ? (word & 0xFF00) | v : (word & 0x00FF) | (v << 8)));
    }
}

void Machine::BusWrite16(uint32 a, uint16 v) {
    switch (a >> 20) {
    case 0x01:
        if (a < 0x00180000) {
            SmpcWrite((a & 0x7F) | 1, static_cast<uint8>(v));
        } else {
            BackupWrite(a, static_cast<uint8>(v));
        }
        return;
    case 0x04: IoWrite((a & 0x1F) | 1, static_cast<uint8>(v)); return;
    case 0x02:
        Put16(&m_ramLow[a & 0xFFFFE], v);
        code.Note(0x100000 + (a & 0xFFFFF));
        return;
    case 0x5A:
        Put16(&m_soundRam[a & 0x7FFFE], v);
        m_soundCode.Note(a & 0x7FFFE);
        return;
    case 0x5B: m_sound->Write(a & 0xFFE, v, true); return;
    case 0x5C:
        if (a < 0x05C80000) {
            Put16(&m_vram1[a & 0x7FFFE], v);
            m_drawing->Vram1(a & 0x7FFFE, v, true);
        } else {
            m_drawing->Framebuffer(a & 0x3FFFE, v, true);
        }
        return;
    case 0x5D: Vdp1WriteRegister(a & 0x1E, v); return;
    case 0x5E:
        Put16(&m_vram2[a & 0x7FFFE], v);
        m_drawing->Vram2(a & 0x7FFFE, v, true);
        return;
    case 0x5F:
        if (a < 0x05F80000) {
            const uint32 at = CramAddress(a & ~1u, m_drawing->SplitColours());
            Put16(&m_cram[at], v);
            m_drawing->Colour(at, v, true);
        } else if (a < 0x05FE0000) {
            Vdp2WriteRegister(a & 0x1FE, v);
        } else {
            const uint32 before = ScuRead(a & 0xFC);
            ScuWrite(a & 0xFC, (a & 2) ? (before & 0xFFFF0000u) | v : (before & 0xFFFFu) | (static_cast<uint32>(v) << 16));
        }
        return;
    case 0x4F:
        if (a >= 0x04FFFFF0 && m_cipher) {
            CipherWrite(a & 0xE, v);
        }
        return;
    default: break;
    }
    if (a >= 0x06000000) {
        Put16(&m_ramHigh[a & 0xFFFFE], v);
        code.Note(a & 0xFFFFF);
    } else if (a >= 0x01000000 && a < 0x01800000) {
        // A write here pulses the slave CPU's timer input: how the master tells it to start on something.
        // On the hardware the slave reacts while the master goes on; here the master's turn ends and the two
        // alternate in short slices for a while.
        slaveSH2.TriggerInputCapture();
        masterSH2.RequestYield();
    } else if (a >= 0x01800000 && a < 0x02000000) {
        masterSH2.TriggerInputCapture(); // (... and here the slave signals the master)
        slaveSH2.RequestYield();
    }
}

void Machine::BusWrite32(uint32 a, uint32 v) {
    if (a >= 0x05FE0000 && a < 0x05FF0000) {
        ScuWrite(a & 0xFC, v);
        return;
    }
    if (a >= 0x01000000 && a < 0x02000000) {
        BusWrite16(a, static_cast<uint16>(v));
        return;
    }
    BusWrite16(a, static_cast<uint16>(v >> 16));
    BusWrite16(a + 2, static_cast<uint16>(v));
}

// ---------------------------------------------------------------------------------------------------------
// System control unit: collects the hardware's interrupts for the master CPU, and has DMA and two timers

void Machine::ScuReset() {
    m_scu = {};
    m_busTimes = {};
    masterSH2.SetExternalInterrupt(0, 0);
    slaveSH2.SetExternalInterrupt(0, 0);
}

void Machine::ScuRaise(unsigned interrupt) {
    if (m_smpc.chipsHeld) {
        return; // (in reset: nothing is raised)
    }
    if (!(m_scu.status & (1u << interrupt))) {
        m_scu.status |= 1u << interrupt;
        ScuUpdateInterrupt();
    }
}

// The interrupt offered to the master CPU: the lowest numbered one that is raised and not masked. One that
// is offered and not yet taken (the CPU's own mask may be above its level) gives way to a higher one raised
// since, and is raised again. (pendingLevel: the level offered in the low four bits, its number above them)
void Machine::ScuUpdateInterrupt() {
    const uint32 bits = m_scu.status & ~m_scu.mask & 0x3FFF;
    if (!bits) {
        return;
    }
    static constexpr uint8 kLevels[14] = {15, 14, 13, 12, 11, 10, 9, 8, 8, 6, 6, 5, 3, 2};
    const unsigned index = static_cast<unsigned>(std::countr_zero(bits));
    if (m_scu.pendingLevel > 0) {
        const unsigned offered = m_scu.pendingLevel >> 4;
        if (index >= offered) {
            return;
        }
        m_scu.status |= 1u << offered;
    }
    m_scu.pendingLevel = static_cast<uint8>(kLevels[index] | (index << 4));
    m_scu.status &= ~(1u << index);
    masterSH2.SetExternalInterrupt(kLevels[index], static_cast<uint8>(0x40 + index));
}

void Machine::AcknowledgeExternalInterrupt(SH2 &cpu) {
    if (&cpu == &masterSH2) {
        // (taking an interrupt masks them all: the handler says which may come next)
        if (m_scu.pendingLevel > 0) {
            m_scu.pendingLevel = 0;
            m_scu.mask = 0xBFFF;
        }
    }
    cpu.SetExternalInterrupt(0, 0);
}

uint32 Machine::ScuRead(uint32 address) {
    switch (address) {
    case 0xA0: return m_scu.mask;
    case 0xA4: return m_scu.status;
    case 0xC8: return 4; // (version)
    case 0x7C: { // DMA status: which levels are running
        uint32 running = 0;
        for (unsigned level = 0; level < 3; level++) {
            running |= m_busTimes.dmaDue[level] > ExactNow() ? 0x10u << (level * 4) : 0;
        }
        return running;
    }
    default: return m_scu.registers[address >> 2];
    }
}

void Machine::ScuWrite(uint32 address, uint32 value) {
    m_scu.registers[address >> 2] = value;
    if (address < 0x60) {
        DmaLevel &dma = m_scu.dma[address >> 5];
        switch (address & 0x1C) {
        case 0x00: dma.source = value & 0x07FFFFFF; break;
        case 0x04: dma.target = value & 0x07FFFFFF; break;
        case 0x08: dma.count = value & (address < 0x20 ? 0xFFFFF : 0xFFF); break;
        case 0x0C:
            dma.sourceAdd = (value & 0x100) ? 4 : 0;
            dma.targetAdd = (value & 7) ? 1u << (value & 7) : 0;
            break;
        case 0x10:
            dma.enabled = value & 0x100;
            if (dma.enabled && dma.trigger == 7 && (value & 1)) {
                ScuRunDma(address >> 5);
            }
            break;
        case 0x14:
            dma.indirect = value & 0x01000000;
            dma.updateSource = value & 0x00010000;
            dma.updateTarget = value & 0x00000100;
            dma.trigger = value & 7;
            break;
        default: break;
        }
        return;
    }
    switch (address) {
    case 0x90: m_scu.timer0Compare = value & 0x3FF; break;
    case 0x94: m_scu.timer1Reload = value & 0x1FF; break;
    case 0x98:
        m_scu.timerEnable = value & 1;
        m_scu.timer1Mode = value & 0x100;
        break;
    case 0xA0:
        m_scu.mask = value & 0xBFFF;
        ScuUpdateInterrupt();
        break;
    case 0xA4:
        m_scu.status &= value; // (writing 0 to a bit takes the interrupt back)
        break;
    default: break;
    }
}

void Machine::ScuTriggerDma(uint8 trigger) {
    if (m_running) {
        Other(*m_running).ComeBack(); // (it may write what that has read)
    }
    for (unsigned level = 0; level < 3; level++) {
        if (m_scu.dma[level].enabled && m_scu.dma[level].trigger == trigger) {
            ScuRunDma(level);
        }
    }
}

// How long the SCU is busy with a transfer, by where it goes from and to: sixteenths of a cycle a long word
// (measured on the FPGA core, as the CPU's bus: cpus/sh2/sh2.cpp)
uint64 Machine::DmaCycles(uint32 source, uint32 target, uint32 bytes, uint64 at) const {
    const auto sound = [](uint32 a) { return a >= 0x05A00000 && a < 0x05C00000; };
    const auto work = [](uint32 a) { return a >= 0x06000000; };
    const uint32 each = sound(target) || sound(source) ? 600 : work(source) ? 33 : source < 0x05A00000 ? (work(target) ? 171 : 159) + 32 * CartridgeWaits(source) : 263;
    const auto vram = [](uint32 a) { return a >= 0x05E00000 && a < 0x05F00000; };
    if ((vram(source) && m_vramTaken[(source >> 18) & 1]) || (vram(target) && m_vramTaken[(target >> 18) & 1])) {
        // (eight bytes at a time, in the dots the picture leaves)
        uint64 time = at * 16;
        for (uint32 done = 0; done < bytes; done += 8) {
            const uint64 from = vram(target) ? VramFrom(time / 16, target + done) : VramFrom(time / 16, source + done);
            time = std::max(time, from * 16) + 2 * each;
        }
        return time / 16 - at;
    }
    return (static_cast<uint64>((bytes + 3) / 4) * each) / 16;
}

// A DMA transfer. The bytes move all at once; the time it takes is counted, and its end told when that is over.
// Long words from the source; to the video and sound chips they go as words
// (the address stepping by the amount set), elsewhere as long words. Indirect: a table of transfers.
void Machine::ScuRunDma(unsigned level) {
    DmaLevel &dma = m_scu.dma[level];
    uint32 table = dma.target;
    bool last = !dma.indirect;
    const uint64 began = std::max({ExactNow(), m_busTimes.scuFree, m_busTimes.dmaEnd});
    uint64 cycles = 16;
    bool onCpuBus = false;
    do {
        uint32 count, target, source;
        if (dma.indirect) {
            count = BusRead32(table);
            target = BusRead32(table + 4) & 0x07FFFFFF;
            source = BusRead32(table + 8);
            table += 12;
            last = source & 0x80000000u;
            source &= 0x07FFFFFF;
            count &= 0xFFFFF;
        } else {
            count = dma.count;
            target = dma.target;
            source = dma.source;
        }
        if (count == 0) {
            count = level == 0 ? 0x100000 : 0x1000;
        }
        // (debugging aid, STV_DMA_TRACE=1: the first transfers of each kind)
        static const bool trace = getenv("STV_DMA_TRACE") != nullptr;
        static unsigned traced = 0;
        if (trace && traced < 400 && (m_now / m_clock) >= 60) {
            traced++;
            fprintf(stderr, "dma%u %s %08X -> %08X, %X bytes (+%u/+%u) trigger %u\n", level, dma.indirect ? "indirect" : "direct", source,
                    target, count, dma.sourceAdd, dma.targetAdd, dma.trigger);
        }
        cycles += DmaCycles(source, target, count, began + cycles) + (dma.indirect ? 24 : 0);
        onCpuBus = onCpuBus || source >= 0x06000000 || target >= 0x06000000 || dma.indirect;
        const bool toChips = target >= 0x05A00000 && target < 0x05FE0000;
        const uint32 sourceAdd = dma.indirect ? 4 : dma.sourceAdd;
        uint32 buffer = 0, held = 0; // bytes read from the source and not yet written
        auto next = [&]() -> uint8 {
            if (held == 0) {
                buffer = BusRead32(source & ~3u);
                // (a source that does not start on a long word: its first bytes are skipped)
                held = 4 - (source & 3);
                buffer <<= (source & 3) * 8;
                source = (source & ~3u) + sourceAdd;
            }
            const uint8 byte = static_cast<uint8>(buffer >> 24);
            buffer <<= 8;
            held--;
            return byte;
        };
        while (count > 0) {
            if (toChips) {
                if (count >= 2) {
                    const uint16 high = next();
                    BusWrite16(target, static_cast<uint16>((high << 8) | next()));
                    count -= 2;
                } else {
                    BusWrite8(target, next());
                    count--;
                }
                target += dma.targetAdd;
            } else if (count >= 4 && !(target & 3)) {
                uint32 value = 0;
                for (int i = 0; i < 4; i++) {
                    value = (value << 8) | next();
                }
                BusWrite32(target, value);
                count -= 4;
                target += dma.targetAdd ? 4 : 0;
            } else {
                BusWrite8(target, next());
                count--;
                target += dma.targetAdd ? 1 : 0;
            }
        }
        if (!dma.indirect) {
            if (dma.updateSource) {
                dma.source = source & 0x07FFFFFF;
            }
            if (dma.updateTarget) {
                dma.target = target & 0x07FFFFFF;
            }
        }
    } while (!last);
    if (dma.indirect && dma.updateTarget) {
        dma.target = table & 0x07FFFFFF;
    }
    const uint64 now = ExactNow(), start = std::max({now, m_busTimes.scuFree, m_busTimes.dmaEnd});
    m_busTimes.dmaOnCpuBus = onCpuBus || (m_busTimes.dmaOnCpuBus && m_busTimes.dmaEnd > now);
    m_busTimes.dmaStart = now;
    m_busTimes.dmaEnd = m_busTimes.dmaDue[level] = start + cycles;
    if (m_running) {
        m_sliceCut = true;
        m_running->RequestYield();
    }
}

// ---------------------------------------------------------------------------------------------------------
// System manager (SMPC): turns the slave CPU and the sound CPU on and off, changes the clock, keeps the
// time of day, and reads the control pads

uint8 Machine::SmpcRead(uint32 address) {
    if (address >= 0x21 && address <= 0x5F) {
        return m_smpc.OREG[(address - 0x21) >> 1];
    }
    switch (address) {
    case 0x61: return m_smpc.SR;
    case 0x63: return m_smpc.SF ? 1 : 0;
    case 0x75: return static_cast<uint8>((0x7F & ~m_smpc.DDR[0]) | (m_smpc.PDR[0] & (m_smpc.DDR[0] | 0x80)));
    case 0x77: return static_cast<uint8>(((0x7E | eeprom.s.out) & ~m_smpc.DDR[1] & 0x7F) | (m_smpc.PDR[1] & (m_smpc.DDR[1] | 0x80)));
    default: return 0xFF;
    }
}

void Machine::SmpcWrite(uint32 address, uint8 value) {
    if (address >= 0x01 && address <= 0x0D) {
        m_smpc.IREG[(address - 1) >> 1] = value;
        if (address == 0x01 && m_smpc.intbackInProgress) {
            // (the game asks for the rest of the peripheral data, or says it has enough)
            if (value & 0x80) {
                m_smpc.SF = true;
                if (!m_smpc.optimize) {
                    m_smpc.commandDue = m_now + 1000;
                }
            } else if (value & 0x40) {
                m_smpc.intbackInProgress = false;
            }
        }
        return;
    }
    switch (address) {
    case 0x1F:
        if (m_smpc.commandDue) {
            return; // (one is running)
        }
        m_smpc.command = value;
        smpcCommands[value]++;
        // (a clock change or reset holds the chips in reset for 406,480 of the SMPC's own 4 MHz cycles: 101.6 ms)
        if (value == 0x0E || value == 0x0F) {
            slaveEnabled = false;
            SetClock(value == 0x0E);
            ScuReset();
            VdpReset();
            m_smpc.chipsHeld = true;
        }
        {
            // How long it takes, in cycles of the SMPC's own 4 MHz (measured on the FPGA core, which runs the chip's own program:
            // tools/reference/stv/smpc_rom.py)
            uint64 own = 126;
            if (value == 0x0D || value == 0x0E || value == 0x0F) {
                own = 406480;
            } else if (value == 0x10 && !m_smpc.intbackInProgress) {
                const bool status = m_smpc.IREG[0] & 1, controls = m_smpc.IREG[1] & 8;
                own = !controls ? 1070 : status ? 7140 : 9590;
            }
            m_smpc.commandDue = ExactNow() + m_clock * own / 4000000;
        }
        break;
    case 0x63: m_smpc.SF = true; break;
    case 0x75: m_smpc.PDR[0] = value; PortOutput(0); break;
    case 0x77: m_smpc.PDR[1] = value; PortOutput(1); break;
    case 0x79: m_smpc.DDR[0] = value; break;
    case 0x7B: m_smpc.DDR[1] = value; break;
    case 0x7D: m_smpc.IOSEL = value; break;
    case 0x7F: m_smpc.EXLE = value; break;
    default: break;
    }
}

void Machine::SmpcCommand() {
    auto &s = m_smpc;
    s.OREG[31] = s.command;
    if (logUnknown) {
        fprintf(stderr, "SMPC command %02X at %llu (PC %08X)\n", s.command, static_cast<unsigned long long>(m_now), masterSH2.PC);
    }
    switch (s.command) {
    case 0x02: // SSHON (a slave CPU that is already running goes on)
        if (!slaveEnabled) {
            slaveEnabled = true;
            slaveSH2.Reset(true);
            m_slaveSpillover = 280; // (its first instruction comes that much after the SMPC is done)
        }
        break;
    case 0x03: slaveEnabled = false; break; // SSHOFF
    case 0x06: // SNDON
        if (!m_soundCpuEnabled) {
            m_soundCpuEnabled = true;
            m_soundCpu.Reset(true);
            m_soundCpuSpillover = 0;
        }
        break;
    case 0x07: m_soundCpuEnabled = false; break; // SNDOFF
    case 0x0D: // SYSRES
        Reset(false);
        s.OREG[31] = 0x0D; // (the SMPC itself goes on: the BIOS looks here to know it was started again)
        return;
    case 0x0E: // CKCHG352, CKCHG320: the video chips and the SCU, held in reset since the command came, start over,
    case 0x0F: // and the master is told by an NMI (the sound chip goes on: its reset is on the board's own port)
        s.chipsHeld = false;
        ScuReset();
        VdpReset();
        masterSH2.SetNMI();
        break;
    case 0x10: // INTBACK: the system's status and/or the peripherals' data
        if (s.intbackInProgress) {
            SmpcPeripheralReport();
        } else {
            const bool status = s.IREG[0] & 0x01; // (Radiant Silvergun and Final Fight Revenge ask with FF)
            s.optimize = !(s.IREG[1] & 0x02);
            s.getPeripheralData = s.IREG[1] & 0x08;
            s.portMode[0] = (s.IREG[1] >> 4) & 3;
            s.portMode[1] = (s.IREG[1] >> 6) & 3;
            s.intbackInProgress = s.getPeripheralData;
            if (status) {
                SmpcStatusReport();
                if (s.getPeripheralData && s.portMode[0] == 3 && s.portMode[1] == 3) { // (neither port to be read: nothing follows)
                    s.intbackInProgress = false;
                    s.SR = 0xCF;
                }
            } else if (s.getPeripheralData) {
                SmpcPeripheralReport();
            }
        }
        s.SF = false;
        ScuRaise(7);
        return;
    case 0x17: // SETSMEM
        for (int i = 0; i < 4; i++) {
            s.SMEM[i] = s.IREG[i];
        }
        break;
    case 0x18: masterSH2.SetNMI(); break; // NMIREQ
    case 0x19: s.resetDisable = false; break;
    case 0x1A: s.resetDisable = true; break;
    default: break;
    }
    s.SF = false;
}

void Machine::SmpcStatusReport() {
    auto &s = m_smpc;
    s.SR = static_cast<uint8>(0x40 | (s.getPeripheralData ? 0x20 : 0) | (s.portMode[1] << 2) | s.portMode[0]);
    auto bcd = [](int v) { return static_cast<uint8>(((v / 10) << 4) | (v % 10)); };
    const time_t now = static_cast<time_t>(readClock ? readClock() : 820454400); // (1 January 1996)
    struct tm t {};
#ifdef _WIN32
    gmtime_s(&t, &now);
#else
    gmtime_r(&now, &t);
#endif
    s.OREG[0] = static_cast<uint8>(0x80 | (s.resetDisable << 6));
    s.OREG[1] = bcd((t.tm_year + 1900) / 100);
    s.OREG[2] = bcd((t.tm_year + 1900) % 100);
    s.OREG[3] = static_cast<uint8>((t.tm_wday << 4) | (t.tm_mon + 1));
    s.OREG[4] = bcd(t.tm_mday);
    s.OREG[5] = bcd(t.tm_hour);
    s.OREG[6] = bcd(t.tm_min);
    s.OREG[7] = bcd(t.tm_sec);
    s.OREG[8] = 0;    // no cartridge
    s.OREG[9] = 0x01; // area: Japan
    s.OREG[10] = static_cast<uint8>(0x34 | (m_clock352 << 6));
    s.OREG[11] = 0;
    for (int i = 0; i < 4; i++) {
        s.OREG[12 + i] = s.SMEM[i];
    }
}

// The peripherals' data: for each port, what is connected (one control pad) and its buttons
void Machine::SmpcPeripheralReport() {
    auto &s = m_smpc;
    const bool first = s.reportOffset == 0;
    if (first) {
        s.reportSize = 0;
        for (int player = 0; player < 2; player++) {
            const uint16 buttons = 0xFFFF; // (no control pad: the cabinet is on the board's own chip)
            s.report[s.reportSize++] = 0xF1; // one peripheral, connected directly
            s.report[s.reportSize++] = 0x02; // a digital pad: two bytes
            s.report[s.reportSize++] = static_cast<uint8>(buttons >> 8);
            s.report[s.reportSize++] = static_cast<uint8>(buttons);
        }
    }
    const size_t length = std::min<size_t>(32, s.reportSize - s.reportOffset);
    std::fill(std::begin(s.OREG), std::end(s.OREG), 0xFF);
    std::copy_n(s.report + s.reportOffset, length, s.OREG);
    s.reportOffset += static_cast<uint32>(length);
    if (s.reportOffset == s.reportSize) {
        s.intbackInProgress = false;
        s.reportOffset = 0;
        s.optimize = false;
    }
    s.SR = static_cast<uint8>(0x80 | (first ? 0x40 : 0) | (s.intbackInProgress ? 0x20 : 0) | (s.portMode[1] << 2) | s.portMode[0]);
}

// ---------------------------------------------------------------------------------------------------------
// Sound: a sample of the chip's, 44,100 times a second, and the sound CPU's share of time before it

void Machine::SoundSample() {
    if (m_soundCpuEnabled) {
        const uint32 limit = static_cast<uint32>(kSoundCpuCyclesPerSample);
        m_soundCpuSpillover = m_soundCpu.Run(static_cast<uint32>(m_soundCpuSpillover), limit) - limit;
    }
    for (uint32 i = 0; i < 32; i++) {
        m_sound->Step(i);
    }

    const uint64 total = m_clock + m_sampleFraction;
    m_sampleDue += total / kSampleRate;
    m_sampleFraction = total % kSampleRate;
}

void Machine::SoundCatchUp(uint64 sliceCycles) {
    while (m_sampleDue <= m_now + sliceCycles) {
        SoundSample();
    }
}

uint8 Machine::Read8(uint32 address) {
    if (address < 0x80000) {
        return m_soundRam[address];
    }
    if (address >= 0x600000) {
        return (address & 1) ? 0xFF : 0; // (the board's eight switches, all open; the BIOS counts two of them as coins)
    }
    return address >= 0x100000 && address < 0x200000 ? static_cast<uint8>(m_sound->Read(address & 0xFFF, false)) : 0;
}
uint16 Machine::Read16(uint32 address) {
    if (address < 0x80000) {
        return Get16(&m_soundRam[address]);
    }
    if (address >= 0x600000) {
        return 0x00FF; // (the switches, as above)
    }
    return address >= 0x100000 && address < 0x200000 ? m_sound->Read(address & 0xFFF, true) : 0;
}
void Machine::Write8(uint32 address, uint8 value) {
    if (address < 0x80000) {
        sound_driver::Taken(m_soundRam.data(), 0x80000, musicControl, address, value, musicFrame, music);
        m_soundRam[address] = value;
        m_soundCode.Note(address);
    } else if (address >= 0x100000 && address < 0x200000) {
        if ((address & 0xC1F) == 0 && (value & 0x08)) { // (a voice's KYONB, in its first register's high byte)
            KeyedOn((address & 0x3FF) >> 5);
        }
        m_sound->Write(address & 0xFFF, value, false);
    }
}
void Machine::Write16(uint32 address, uint16 value) {
    if (address < 0x80000) {
        sound_driver::Taken(m_soundRam.data(), 0x80000, musicControl, address, static_cast<uint8>(value >> 8), musicFrame, music);
        Put16(&m_soundRam[address], value);
        m_soundCode.Note(address);
    } else if (address >= 0x100000 && address < 0x200000) {
        if ((address & 0xC1E) == 0 && (value & 0x0800)) { // (a voice's KYONB)
            KeyedOn((address & 0x3FF) >> 5);
        }
        m_sound->Write(address & 0xFFF, value, true);
    }
}

// ---------------------------------------------------------------------------------------------------------
// The board's own

// Sega's 315-5649, a byte at every odd address: the ports as bytes, port D the coin counters and locks
uint8 Machine::IoRead(uint32 address) {
    if (onInputs && address <= 0x05) {
        onInputs();
    }
    switch (address) {
    case 0x01: return inputs.a;
    case 0x03: return inputs.b;
    case 0x05: return inputs.c;
    case 0x07: return m_io.output;
    case 0x09: return inputs.e;
    case 0x0B: return inputs.f;
    case 0x0D: return (m_io.mode & 0x80) ? 0 : inputs.g;
    case 0x1B: return 0; // (nothing on the serial line)
    case 0x1D: return m_io.mode;
    default: return 0xFF;
    }
}

void Machine::IoWrite(uint32 address, uint8 value) {
    switch (address) {
    case 0x07: m_io.output = value; break;
    case 0x0D: m_io.counter = value; break;
    case 0x11: m_io.direction = value; break;
    case 0x1D: m_io.mode = value; break;
    default: break;
    }
}

// The SMPC's two ports are the board's: the first has the EEPROM's lines, the second the sound CPU's reset
void Machine::PortOutput(int port) {
    const uint8 out = m_smpc.PDR[port] & m_smpc.DDR[port] & 0x7F;
    if (port == 0) {
        eeprom.Lines(out & 0x04, out & 0x08, out & 0x10);
    } else {
        const bool on = !(out & 0x10);
        if (on && !m_soundCpuEnabled) {
            m_soundCpu.Reset(true);
            m_soundCpuSpillover = 0;
        }
        m_soundCpuEnabled = on;
    }
}

// The 315-5881's registers: +0 on or off, +8 the stream's address (its low half first), +C the subkey, and there too the
// stream itself, a word at a time. Off, they read as last written, or as the ROM under them
uint16 Machine::CipherRead(uint32 address) {
    if (m_cipherRegisters[0] & 1) {
        if (address < 0xC) {
            return m_cipherRegisters[address >> 1];
        }
        const uint16 word = m_cipher->Next(*m_cart);
        if (logUnknown) {
            fprintf(stderr, "315-5881: +%X gives %04X (PC %08X)\n", address, word, masterSH2.PC);
        }
        return word;
    }
    const uint32 at = address & 0xC;
    if (m_cipherRegisters[at >> 1] | m_cipherRegisters[(at >> 1) + 1]) {
        return m_cipherRegisters[address >> 1];
    }
    return Get16(&(*m_cart)[0x02FFFFF0 + address]);
}

void Machine::CipherWrite(uint32 address, uint16 value) {
    m_cipherRegisters[address >> 1] = value;
    switch (address) {
    case 0x8: m_cipher->SetAddressLow(value); break;
    case 0xA: m_cipher->SetAddressHigh(value); break;
    case 0xC:
        m_cipher->SetSubkey(value);
        if (logUnknown) {
            const uint32 at = m_cipher->s.address * 2;
            fprintf(stderr, "315-5881: stream at %07X, subkey %04X, first word %04X (PC %08X)\n", at, value, at + 1 < m_cart->size() ? Get16(&(*m_cart)[at]) : 0, masterSH2.PC);
        }
        break;
    default: break;
    }
}

} // namespace mare::stv::machine
