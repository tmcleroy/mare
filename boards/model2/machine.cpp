// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "machine.h"

#include "../../cpus/i960/native.h"
#include "../../cpus/mb86233/native.h"
#include "../../runtime/state.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mare::model2 {

namespace {
uint32_t Merge(uint32_t old, uint32_t value, uint32_t lanes) { return (old & ~lanes) | (value & lanes); }
template <class T> void Merge16(std::vector<T> &memory, uint32_t word, uint32_t value, uint32_t lanes) { // two of 16 bits
    uint32_t v;
    memcpy(&v, &memory[word * 2], 4);
    v = Merge(v, value, lanes);
    memcpy(&memory[word * 2], &v, 4);
}
uint32_t Two(const std::vector<uint16_t> &memory, uint32_t word) { return memory[word * 2] | static_cast<uint32_t>(memory[word * 2 + 1]) << 16; }
constexpr uint32_t kListReset = 0x07800F0F; // (ends a list at once)
} // namespace

Machine::Machine(std::shared_ptr<const Roms> roms)
    : cpu(*this)
    , tgp(*this)
    , soundCpu(*this)
    , soundChip(soundRam.data())
    , m_roms(std::move(roms)) {
    const auto map = [&](uint32_t at, uint32_t size, const uint8_t *read, uint8_t *write) {
        for (uint32_t i = 0; i < size >> 16; i++) {
            cpu.readPage[(at >> 16) + i] = read ? read + (i << 16) : nullptr;
            cpu.writePage[(at >> 16) + i] = write ? write + (i << 16) : nullptr;
        }
    };
    map(0x00000000, 0x200000, m_roms->program.data(), nullptr);
    map(0x00200000, 0x40000, ram.data(), ram.data());
    map(0x00500000, 0x100000, workRam.data(), workRam.data());
    for (const uint32_t mirror : {0u, 0x100000u}) {
        uint8_t *tiles = reinterpret_cast<uint8_t *>(video.tiles.data()), *characters = reinterpret_cast<uint8_t *>(video.characters.data());
        map(0x01000000 + mirror, 0x10000, tiles, tiles);
        map(0x01010000 + mirror, 0x10000, tiles, tiles);
        map(0x01080000 + mirror, 0x80000, characters, characters);
    }
    map(0x01D00000, 0x10000, kept.data(), kept.data());
    map(0x02000000, 0x2000000, m_roms->data.data(), nullptr);
    map(0x06000000, 0x1000000, m_roms->data.data() + 0x1000000, nullptr);
    map(0x11600000, 0x80000, reinterpret_cast<uint8_t *>(video.frames[0].data()), reinterpret_cast<uint8_t *>(video.frames[0].data()));
    map(0x11680000, 0x80000, reinterpret_cast<uint8_t *>(video.frames[1].data()), reinterpret_cast<uint8_t *>(video.frames[1].data()));
    cpu.fifo = 0x00884000;
    // (Virtua Fighter 2 reads its timers only by two words at once, and uses the second: it writes F00004 and takes the second word at
    // F00004 from what it wrote. docs/MODEL2.md, The timers)
    cpu.timers = 0x00F00000;
    tgp.tables = m_roms->tables.data();
    tgp.buffer = bufferRam.data();
    video.Attach(*m_roms);
    eeprom.bytes = kept.data() + kBackupSize;
    soundCpu.ram = soundRam.data();
    soundCpu.ramBase = 0;
    soundCpu.ramSize = 0x80000;
    soundCpu.watchLow = ~0u;
    // (no waits on its RAM: with the one MAME gives it, the driver now and then sets its timer a sample too late, and the music falls 0.3 %
    // behind two boards'. Without, it keeps step: docs/MODEL2.md)
    soundChip.timersOverflow = true;
    soundChip.onSoundCpuInterrupt = [this](uint8_t level) { soundCpu.SetInterruptLevel(level); };
    soundChip.onSample = [this](int16_t left, int16_t right) {
        soundOut.push_back(left);
        soundOut.push_back(right);
    };
    soundChip.onMidiOut = [this](uint8_t value) {
        m_serial.incoming = value;
        m_serial.inAt = cpu.cycles + kByte;
        cpu.Stop();
    };
    UseTranslation(cpu);
    Reset();
}

void Machine::Reset() {
    std::fill(workRam.begin(), workRam.end(), uint8_t{0});
    std::fill(ram.begin(), ram.end(), uint8_t{0});
    std::fill(bufferRam.begin(), bufferRam.end(), kListReset);
    std::fill(soundRam.begin(), soundRam.end(), uint8_t{0});
    memcpy(soundRam.data(), m_roms->sound.data(), 16); // (the vectors it starts by)
    cpu.cycles = 0;
    tgp.time = 0;
    tgp.running = false;
    tgp.Reset();
    tgp.translated = nullptr;
    soundCpu.cycles = 0;
    m_in = m_out = {};
    m_tgpUntil = Until::Time;
    m_tgpControl = m_tgpLoaded = 0;
    m_request = m_enable = m_enableNext = 0;
    m_enableAt = kNever;
    for (Timer &t : m_timers) {
        t = {};
    }
    m_serial = {};
    m_samples = 0;
    memset(m_ports, 0, sizeof m_ports);
    m_settings = false;
    m_listControl = m_listWrite = m_listRead = m_videoControl = m_renderMode = 0;
    memset(m_waits, 0, sizeof m_waits);
    SetWaits();
    frame = 0;
    m_frameEnd = 0;
    video.Reset();
    soundChip.Reset();
    soundCpu.Reset(true);
    cpu.Reset();
    Lines();
}

// ---- Time ----

uint64_t Machine::NextEvent() const {
    uint64_t next = std::min({m_frameEnd, m_enableAt, m_serial.sentAt, m_serial.inAt});
    for (const Timer &t : m_timers) {
        if (t.running) {
            next = std::min(next, t.start + t.from);
        }
    }
    return next;
}

void Machine::Events() {
    const uint64_t now = cpu.cycles;
    if (now >= m_enableAt) {
        m_enableAt = kNever;
        m_enable = m_enableNext;
        if (m_serial.received || (m_serial.transmits && !m_serial.full)) {
            Raise(10);
        }
    }
    for (unsigned i = 0; i < 4; i++) {
        Timer &t = m_timers[i];
        if (t.running && now >= t.start + t.from) {
            t.running = false;
            t.value = 0xFFFFF;
            Raise(i + 2);
        }
    }
    if (now >= m_serial.sentAt) {
        SoundTo(m_serial.sentAt);
        if (!m_ahead) {
            soundChip.MidiIn(m_serial.shift);
            sound_driver::HostByte(m_serial.shift, musicFrame, midiIn, music);
        }
        if (m_serial.full) {
            m_serial.shift = m_serial.next;
            m_serial.full = false;
            m_serial.sentAt += kByte;
            SerialReady();
        } else {
            m_serial.sentAt = kNever;
        }
    }
    if (now >= m_serial.inAt) {
        m_serial.inAt = kNever;
        if (m_serial.receives) {
            m_serial.in = m_serial.incoming;
            m_serial.received = true;
            Raise(10);
        }
    }
}

void Machine::RunTo(uint64_t end) {
    while (cpu.cycles < end) {
        const uint64_t next = std::min(NextEvent(), end);
        cpu.Run(next);
        if (cpu.stalled) { // (it waits for the TGP, which waits for it: until something happens)
            cpu.stalled = false;
            cpu.cycles = std::max(cpu.cycles, std::min(next, cpu.cycles + 1000));
        }
        Events();
    }
}

void Machine::RunFrame() {
    m_frameEnd += kFrame;
    Raise(0); // the vertical blank
    RunTo(m_frameEnd);
    TgpTo(cpu.cycles);
    SoundTo(m_frameEnd);
    frame++;
    video.testMode = m_renderMode & 1;
    video.shownFrame = static_cast<int>(frame & 1);
    const bool another = !(m_videoControl & 1) || !(frame & 1);
    video.Hold(another);
    if (another) {
        video.Parse(bufferRam.data(), m_listRead);
    }
    if (draw) {
        DrawPicture();
    }
}

void Machine::DrawPicture() {
    if (atOnce || video.testMode) { // (the frame buffers are on show as they are)
        video.Draw(picture.data(), 0);
        return;
    }
    video.DrawSolid(Video::kHeld);
    LookAhead([this] { video.Draw(picture.data(), Video::kHeld); });
}

// ---- A look ahead ----

// Pages the i960 writes to directly are put aside at the first write, textures word by word; the rest, small, is written out before and
// read back after. The sound board is not run, and nothing is asked of the player's controls
void Machine::SerializeAhead(Archive &ar) {
    cpu.Serialize(ar);
    tgp.Serialize(ar);
    ar.Bytes(bufferRam.data(), bufferRam.size() * 4);
    ar.Bytes(video.palette.data(), video.palette.size() * 2), ar.Bytes(video.translation.data(), video.translation.size() * 2), ar.Bytes(video.luma.data(), video.luma.size());
    ar.Pod(video.xOffset), ar.Pod(video.yOffset), ar.Pod(video.zClip), ar.Pod(video.texturesWritten);
    ar.Bytes(eeprom.bytes, Eeprom93c46::kSize), ar.Pod(eeprom.s), ar.Pod(eeprom.changed);
    ar.Pod(m_in), ar.Pod(m_out), ar.Pod(m_tgpControl), ar.Pod(m_tgpLoaded), ar.Pod(m_tgpUntil);
    ar.Pod(m_request), ar.Pod(m_enable), ar.Pod(m_enableNext), ar.Pod(m_enableAt), ar.Pod(m_timers), ar.Pod(m_serial);
    ar.Pod(m_ports), ar.Pod(m_settings), ar.Pod(m_listControl), ar.Pod(m_listWrite), ar.Pod(m_listRead), ar.Pod(m_videoControl), ar.Pod(m_renderMode), ar.Pod(m_waits);
    ar.Pod(m_frameEnd), ar.Pod(lists);
    ar.Pod(cpu.interpreted), ar.Pod(cpu.native), ar.Pod(tgp.interpreted), ar.Pod(tgp.native), ar.Pod(cpu.unknown), ar.Pod(cpu.unknownAt), ar.Pod(tgp.unknown), ar.Pod(tgp.unknownAt);
    ar.Pod(cpu.waits);
}

void Machine::LookAhead(const std::function<void()> &see) {
    m_before.clear();
    {
        Archive ar(m_before, true);
        SerializeAhead(ar);
    }
    uint8_t *pages[I960::kPages];
    memcpy(pages, cpu.writePage, sizeof pages);
    memset(cpu.writePage, 0, sizeof pages);
    const auto translated = tgp.translated;
    m_pagesUsed = 0;
    m_texturesBefore.clear();
    m_ahead = true;
    m_pagesNow = pages;

    const uint64_t blank = m_frameEnd;
    m_frameEnd += kFrame;
    Raise(0);
    RunTo(blank + kBlank);
    see();

    m_ahead = false;
    m_pagesNow = nullptr;
    memcpy(cpu.writePage, pages, sizeof pages);
    while (m_pagesUsed) { // (the last first: some memory is at more than one address)
        const PageBefore &p = m_pagesBefore[--m_pagesUsed];
        memcpy(p.at, p.bytes.data(), p.bytes.size());
    }
    while (!m_texturesBefore.empty()) {
        *m_texturesBefore.back().first = m_texturesBefore.back().second;
        m_texturesBefore.pop_back();
    }
    Archive ar(m_before, false);
    SerializeAhead(ar);
    tgp.translated = translated;
}

// A write while looking ahead. True: done here
bool Machine::WriteAhead(uint32_t address, uint32_t value, uint32_t lanes) {
    const uint32_t page = address >> 16;
    if (page < I960::kPages && m_pagesNow[page]) {
        if (m_pagesUsed == m_pagesBefore.size()) {
            m_pagesBefore.push_back({});
        }
        PageBefore &p = m_pagesBefore[m_pagesUsed++];
        p.at = m_pagesNow[page];
        p.bytes.assign(p.at, p.at + 0x10000);
        cpu.writePage[page] = p.at;
        uint32_t word;
        memcpy(&word, p.at + (address & 0xFFFC), 4);
        word = Merge(word, value, lanes);
        memcpy(p.at + (address & 0xFFFC), &word, 4);
        return true;
    }
    if (address >> 23 == 0x12000000 >> 23) {
        uint32_t &word = video.textures[address >> 22 & 1][(address >> 2 & 0x7FFFF) >> 1];
        m_texturesBefore.push_back({&word, word});
    }
    return false;
}

// ---- The waits of the i960's bus ----

// Fourteen words the game copies from its ROM as it starts, and never looks at again. What they say is not documented. Taken here as
// the number of waits, plainly (04 is four; bit 6 of 42 is something else), and the words as being for the areas in the order below,
// which is the MiSTer core's guess. Beside a capture of a real board that reading keeps step and the other (a single bit's place) does
// not: docs/MODEL2.md. The data ROM is the exception: the 32 its word would mean is far too slow, and its 5 is FITTED to the capture
void Machine::SetWaits() {
    struct Area { uint32_t first, last; unsigned word; };
    static constexpr Area kAreas[] = {
        {0x0000, 0x001F, 0}, {0x0020, 0x003F, 1}, {0x0040, 0x007F, 2}, {0x0080, 0x0087, 4}, {0x0088, 0x008F, 5}, {0x0090, 0x0097, 3}, {0x0098, 0x00BF, 5},
        {0x00C0, 0x00FF, 6}, {0x0100, 0x017F, 7}, {0x0180, 0x019F, 9}, {0x01A0, 0x01BF, 10}, {0x01C0, 0x01FF, 11}, {0x0200, 0x03FF, 8}, {0x0600, 0x07FF, 8},
        {0x1000, 0x11FF, 12}, {0x1200, 0x13FF, 13}};
    for (const Area &a : kAreas) {
        memset(cpu.waits + a.first, a.word == 8 ? 5 : static_cast<int>(m_waits[a.word] & 0x3F), a.last - a.first + 1);
    }
}

// ---- Interrupts ----

void Machine::Lines() {
    cpu.SetLine(0, m_request & 0x001);
    cpu.SetLine(1, m_request & 0x002);
    cpu.SetLine(2, m_request & 0x3FC);
    cpu.SetLine(3, m_request & 0xC00);
}

void Machine::Raise(uint32_t bit) {
    if (m_enable >> bit & 1) {
        m_request |= 1u << bit;
        Lines();
    }
}

// ---- The TGP: run on only when the main processor could tell ----

bool Machine::Take(uint32_t &value) {
    if (!m_in.count) {
        return false;
    }
    value = m_in.Pop();
    if (m_tgpUntil == Until::Room) {
        tgp.Stop();
    }
    return true;
}

void Machine::Give(uint32_t value) {
    m_out.Push(value);
    if (m_tgpUntil == Until::Word || m_out.count > kDepth) { // (a ninth waits in its hands, and it with it)
        tgp.Stop();
    }
}

void Machine::TgpTo(uint64_t cycle) {
    const uint64_t until = cycle * 2;
    if (tgp.running && !tgp.waiting && m_out.count <= kDepth && tgp.time < until) {
        tgp.Run(until);
    }
}

void Machine::ToTgp(uint32_t value) {
    TgpTo(cpu.cycles);
    if (m_in.count >= kDepth) {
        if (!tgp.running || tgp.waiting || m_out.count > kDepth) {
            cpu.Stall();
            return;
        }
        m_tgpUntil = Until::Room;
        tgp.Run(tgp.time + 2 * kFrame);
        m_tgpUntil = Until::Time;
        if (m_in.count >= kDepth) {
            cpu.Stall();
            return;
        }
        cpu.cycles = std::max(cpu.cycles, (tgp.time + 1) / 2);
    }
    m_in.Push(value);
    if (tgp.waiting) {
        tgp.waiting = false;
        tgp.time = std::max(tgp.time, cpu.cycles * 2);
    }
}

uint32_t Machine::FromTgp() {
    TgpTo(cpu.cycles);
    if (!m_out.count) {
        if (tgp.running && !tgp.waiting) {
            m_tgpUntil = Until::Word;
            tgp.Run(tgp.time + 2 * kFrame);
            m_tgpUntil = Until::Time;
            cpu.cycles = std::max(cpu.cycles, (tgp.time + 1) / 2);
        }
        if (!m_out.count) {
            cpu.Stall();
            return 0;
        }
    }
    const bool parked = m_out.count > kDepth;
    const uint32_t v = m_out.Pop();
    if (parked) {
        tgp.time = std::max(tgp.time, cpu.cycles * 2);
    }
    return v;
}

// ---- The i960's side ----

void Machine::Unmapped(const char *what, uint32_t address, uint32_t value) {
    if (logUnknown) {
        fprintf(stderr, "frame %llu, %08X: %s %08X (%08X)\n", static_cast<unsigned long long>(frame), cpu.ip, what, address, value);
    }
}

uint32_t Machine::ReadIo(uint32_t address, uint32_t lanes) { return Read(address, lanes); }

uint32_t Machine::Read(uint32_t address, uint32_t lanes) {
    switch (address >> 20) {
    case 0x008:
        if (address < 0x00804000) {
            return (address & 0x3FFF) == 0x2008 ? m_listWrite : (address & 0x3FFF) == 0x3008 ? m_listRead : 0;
        }
        if (address < 0x00808000) {
            return 0xFFFFFFFF;
        }
        if (address >= 0x00884000 && address < 0x00888000) {
            return FromTgp();
        }
        break;
    case 0x009:
        if (address < 0x00980000) {
            TgpTo(cpu.cycles);
            return bufferRam[address >> 2 & 0x7FFF];
        }
        switch (address) {
        case 0x00980000: return m_tgpControl;
        case 0x00980004: TgpTo(cpu.cycles); return !m_out.count;
        case 0x0098000C: return static_cast<uint32_t>(m_renderMode & 4 ? (frame & 1) << 2 : (frame & 2) << 1) | (m_videoControl & 3);
        case 0x00980030: return 0x48415400;
        case 0x00980034: return 0x4F4B4100;
        case 0x00980038: return 0x4B415A00;
        case 0x0098003C: return 0x4B544D00;
        default: break;
        }
        break;
    case 0x00E:
        if (address < 0x00E00038) {
            return m_waits[address >> 2 & 15];
        }
        if (address == 0x00E80000) {
            return m_request;
        }
        if (address == 0x00E80004) {
            return m_enableAt != kNever ? m_enableNext : m_enable;
        }
        break;
    case 0x00F:
        if (address < 0x00F00010) {
            Timer &t = m_timers[address >> 2 & 3];
            if (t.running) {
                t.value = t.from - static_cast<uint32_t>(cpu.cycles - t.start);
            }
            return t.value;
        }
        break;
    case 0x018:
        if (address < 0x01804000) {
            return Two(video.palette, (address & 0x3FFF) >> 2);
        }
        if (address >= 0x01810000 && address < 0x0181C000) {
            return Two(video.translation, (address & 0xFFFF) >> 2);
        }
        break;
    case 0x01A: return 0; // (the link to other cabinets: none)
    case 0x01C:
        if (address < 0x01C00020) {
            const uint32_t n = address >> 1 & 14;
            return (lanes & 0xFF ? ReadPort(n) : 0) | (lanes & 0xFF0000 ? ReadPort(n + 1) << 16 : 0);
        }
        if (address == 0x01C80000) {
            uint32_t v = 0;
            if (lanes & 0xFF) {
                v = m_serial.in;
                m_serial.received = false;
            }
            if (lanes & 0xFF0000) { // ready to send, received, nothing left to send; the other end is there
                v |= ((m_serial.full ? 0u : 1u) | (m_serial.received ? 2u : 0u) | (m_serial.full || m_serial.sentAt != kNever ? 0u : 4u) | 0x80u) << 16;
            }
            return v;
        }
        break;
    case 0x100: case 0x101: return m_renderMode;
    case 0x104: case 0x105: return video.PolygonCount();
    case 0x108: return 0;
    case 0x120: case 0x121: case 0x122: case 0x123: case 0x124: case 0x125: case 0x126: case 0x127: {
        const uint32_t word = address >> 2 & 0x7FFFF;
        return word < 0x40000 ? video.textures[address >> 22 & 1][word] : 0;
    }
    case 0x128:
        if (address < 0x12820000) {
            return video.luma[address >> 2 & 0x7FFF];
        }
        break;
    default: break;
    }
    Unmapped("read of", address, lanes);
    return 0;
}

void Machine::WriteIo(uint32_t address, uint32_t value, uint32_t lanes) {
    if (m_ahead && WriteAhead(address, value, lanes)) {
        return;
    }
    switch (address >> 20) {
    case 0x000: case 0x001: return;
    case 0x008:
        if (address < 0x00804000) {
            WriteList(address & 0x3FFF, value);
            return;
        }
        if (address < 0x00808000) {
            if (!(m_listControl >> 31)) { // (the geometry processor's own program goes nowhere here: video.cpp does its work)
                PushList(value);
            }
            return;
        }
        if (address >= 0x00880000 && address < 0x00884000) {
            ToTgp((value & 0x800FFFFF) | (address >> 4 & 0xFF) << 23);
            return;
        }
        if (address >= 0x00884000 && address < 0x00888000) {
            if (m_tgpControl >> 31) {
                tgp.program[m_tgpLoaded++ & 0xFFF] = value;
            } else {
                ToTgp(value);
            }
            return;
        }
        break;
    case 0x009:
        if (address < 0x00980000) {
            TgpTo(cpu.cycles);
            uint32_t &word = bufferRam[address >> 2 & 0x7FFF];
            word = Merge(word, value, lanes);
            return;
        }
        switch (address) {
        case 0x00980000:
            TgpTo(cpu.cycles);
            if ((value ^ m_tgpControl) == 0x80000000) {
                if (value >> 31) {
                    tgp.running = false;
                    m_tgpLoaded = 0;
                } else {
                    tgp.Reset();
                    UseTranslation(tgp);
                    tgp.running = true;
                    tgp.time = cpu.cycles * 2;
                }
            }
            m_tgpControl = value;
            return;
        case 0x00980008: m_listControl = value; return;
        case 0x0098000C: m_videoControl = Merge(m_videoControl, value, lanes); return;
        default: break;
        }
        break;
    case 0x00E:
        if (address < 0x00E00038) {
            uint32_t &word = m_waits[address >> 2 & 15];
            word = Merge(word, value, lanes);
            SetWaits();
            return;
        }
        if (address == 0x00E80000) {
            m_request &= value;
            Lines();
            return;
        }
        if (address == 0x00E80004) {
            m_enableNext = Merge(m_enableAt != kNever ? m_enableNext : m_enable, value, lanes);
            m_enableAt = cpu.cycles + 2;
            cpu.Stop();
            return;
        }
        break;
    case 0x00F:
        if (address < 0x00F00010) {
            Timer &t = m_timers[address >> 2 & 3];
            t.from = t.value = Merge(t.value, value, lanes);
            t.start = cpu.cycles;
            t.running = true;
            cpu.Stop();
            return;
        }
        break;
    case 0x010: case 0x011: // (the picture's place, and switches nothing is known to need)
        if ((address & 0xFFFFF) == 0x40000) {
            video.xOffset = 84 + static_cast<int16_t>(value);
        } else if ((address & 0xFFFFF) == 0x60000) {
            video.yOffset = 130 + static_cast<int16_t>(value);
        }
        return;
    case 0x018:
        if (address < 0x01804000) {
            Merge16(video.palette, (address & 0x3FFF) >> 2, value, lanes);
            return;
        }
        if (address >= 0x01810000 && address < 0x0181C000) {
            Merge16(video.translation, (address & 0xFFFF) >> 2, value, lanes);
            return;
        }
        if (address == 0x0181C000) {
            video.zClip = value;
            return;
        }
        break;
    case 0x01A: return;
    case 0x01C:
        if (address < 0x01C00020) {
            const uint32_t n = address >> 1 & 14;
            if (lanes & 0xFF) {
                WritePort(n, static_cast<uint8_t>(value));
            }
            if (lanes & 0xFF0000) {
                WritePort(n + 1, static_cast<uint8_t>(value >> 16));
            }
            return;
        }
        if (address < 0x01C00080) { // (the watchdog at 40, and beside it a chip other boards have here)
            return;
        }
        if (address == 0x01C80000) {
            if (lanes & 0xFF0000) {
                SerialControl(static_cast<uint8_t>(value >> 16));
            }
            if (lanes & 0xFF) {
                if (m_serial.sentAt == kNever) {
                    m_serial.shift = static_cast<uint8_t>(value);
                    m_serial.sentAt = cpu.cycles + kByte;
                } else {
                    m_serial.next = static_cast<uint8_t>(value);
                    m_serial.full = true;
                }
                SerialReady();
                cpu.Stop();
            }
            return;
        }
        break;
    case 0x100: case 0x101: m_renderMode = value & 0x4005; return;
    case 0x120: case 0x121: case 0x122: case 0x123: case 0x124: case 0x125: case 0x126: case 0x127: {
        const uint32_t n = address >> 2 & 0x7FFFF; // (each address has 16 bits)
        uint32_t &word = video.textures[address >> 22 & 1][n >> 1];
        video.texturesWritten = true;
        word = n & 1 ? (word & 0xFFFF) | value << 16 : (word & 0xFFFF0000) | (value & 0xFFFF);
        return;
    }
    case 0x128:
        if (address < 0x12820000) {
            if (lanes & 0xFF) {
                video.luma[address >> 2 & 0x7FFF] = static_cast<uint8_t>(value);
            }
            return;
        }
        break;
    default: break;
    }
    Unmapped("write to", address, value);
}

// ---- The display list ----

void Machine::PushList(uint32_t value) {
    TgpTo(cpu.cycles);
    bufferRam[m_listWrite >> 2 & 0x7FFF] = value;
    m_listWrite += 4;
}

void Machine::WriteList(uint32_t address, uint32_t value) {
    const uint32_t function = address >> 4 & 0x3F;
    if (address < 0x1000) {
        if (value >> 31) { // a jump
            PushList((value & 0x800FFFFF) | function << 23);
        } else if (!(address & 0xF)) {
            PushList((value & 0xFFFFF) | function << 23 | (function == 1 ? (address >> 10 & 3) << 29 : 0));
        }
    } else if (address == 0x1008) {
        m_listWrite = value & 0xFFFFF;
    } else if (address == 0x3008) {
        m_listRead = value & 0xFFFFF;
        lists++;
    } else {
        Unmapped("geometry write to", address, value);
    }
}

// ---- The I/O chip, a 315-5649: the panel, and the EEPROM's wires ----

uint32_t Machine::ReadPort(uint32_t n) {
    if (onInputs && !m_ahead && (n == 2 || n == 3 || (n == 1 && !m_settings))) {
        onInputs();
    }
    switch (n) {
    case 1: return m_settings ? 0xD0u | static_cast<uint32_t>(eeprom.s.out) << 5 | (inputs.system & 15) : inputs.system;
    case 2: return inputs.player[0];
    case 3: return inputs.player[1];
    case 6: return 0xFF; // (switches on the board, all off)
    case 0xD: return 0x0C;
    case 0: case 4: case 5: return m_ports[n];
    default: return 0;
    }
}

void Machine::WritePort(uint32_t n, uint8_t value) {
    m_ports[n] = value;
    if (n == 0) {
        m_settings = value & 1;
        eeprom.Lines(value & 0x40, value & 0x80, value & 0x20);
    }
}

// ---- The serial line ----

void Machine::SerialControl(uint8_t value) {
    if (m_serial.mode) { // (how it runs: 8 bits, 1 stop, a 16th of the clock in every game)
        m_serial.mode = false;
        return;
    }
    if (value & 0x40) {
        const uint64_t sentAt = m_serial.sentAt;
        m_serial = {};
        m_serial.sentAt = sentAt;
        return;
    }
    m_serial.transmits = value & 1;
    m_serial.receives = value & 4;
    SerialReady();
}

void Machine::SerialReady() {
    if (m_serial.transmits && !m_serial.full) {
        Raise(10);
    }
}

// ---- The sound board: 256 of the 68000's cycles a sample ----

void Machine::SoundTo(uint64_t cycle) {
    if (m_ahead) {
        return;
    }
    while (m_samples * kClock < cycle * 44100) {
        const uint64_t end = (m_samples + 1) * 256;
        for (uint32_t i = 0; i < 32; i++) {
            soundCpu.RunTo(end - 256 + (i + 1) * 8);
            soundChip.Step(i);
        }
        m_samples++;
    }
}

const uint8_t *Machine::SoundMemory(uint32_t address) const {
    if (address < 0x80000) {
        return &soundRam[address];
    }
    if (address >= 0x600000 && address < 0x680000) {
        return &m_roms->sound[address - 0x600000];
    }
    if (address >= 0x800000) {
        const uint32_t at = address - 0x800000; // (with 8 MiB of samples the banks are never moved)
        return &m_roms->samples[at];
    }
    return nullptr;
}

uint8_t Machine::Read8(uint32_t address) {
    if (const uint8_t *p = SoundMemory(address)) {
        return *p;
    }
    if (address >> 12 == 0x100) { // (a byte comes back on its half of the bus)
        const uint16_t v = soundChip.Read(address & 0xFFF, false);
        return static_cast<uint8_t>(v);
    }
    return 0xFF;
}
uint16_t Machine::Read16(uint32_t address) {
    if (const uint8_t *p = SoundMemory(address)) {
        return static_cast<uint16_t>(p[0] << 8 | p[1]);
    }
    return address >> 12 == 0x100 ? soundChip.Read(address & 0xFFF, true) : 0xFFFF;
}
uint16_t Machine::Fetch16(uint32_t address) { return Read16(address); }
void Machine::Write8(uint32_t address, uint8_t value) {
    if (address < 0x80000) {
        soundRam[address] = value;
    } else if (address >> 12 == 0x100) {
        if ((address & 0xC1F) == 0 && (value & 0x08)) { // (KYONB, a voice keyed on: a custom soundtrack's music voices)
            KeyedOn((address & 0x3FF) >> 5);
        }
        soundChip.Write(address & 0xFFF, value, false);
    }
}
void Machine::Write16(uint32_t address, uint16_t value) {
    if (address < 0x80000) {
        soundRam[address] = static_cast<uint8_t>(value >> 8);
        soundRam[address + 1] = static_cast<uint8_t>(value);
    } else if (address >> 12 == 0x100) {
        if ((address & 0xC1E) == 0 && (value & 0x0800)) {
            KeyedOn((address & 0x3FF) >> 5);
        }
        soundChip.Write(address & 0xFFF, value, true);
    }
}

// ---- Save states ----

void Machine::SerializeMusic(Archive &ar) {
    ar.Pod(music);
    ar.Pod(musicVoices);
    ar.Pod(midiIn);
}

void Machine::Serialize(Archive &ar) {
    ar.Mark(0x4D324131);
    cpu.Serialize(ar);
    tgp.Serialize(ar);
    soundCpu.Serialize(ar);
    soundChip.Serialize(ar);
    ar.Pod(soundChip.midi);
    video.Serialize(ar);
    ar.Bytes(eeprom.bytes, Eeprom93c46::kSize);
    ar.Pod(eeprom.s);
    ar.Bytes(workRam.data(), workRam.size()), ar.Bytes(ram.data(), ram.size()), ar.Bytes(kept.data(), kBackupUsed);
    ar.Bytes(bufferRam.data(), bufferRam.size() * 4), ar.Bytes(soundRam.data(), soundRam.size());
    ar.Pod(m_in), ar.Pod(m_out), ar.Pod(m_tgpControl), ar.Pod(m_tgpLoaded);
    ar.Pod(m_request), ar.Pod(m_enable), ar.Pod(m_enableNext), ar.Pod(m_enableAt), ar.Pod(m_timers), ar.Pod(m_serial), ar.Pod(m_samples);
    ar.Pod(m_ports), ar.Pod(m_settings), ar.Pod(m_listControl), ar.Pod(m_listWrite), ar.Pod(m_listRead), ar.Pod(m_videoControl), ar.Pod(m_renderMode), ar.Pod(m_waits);
    ar.Pod(m_frameEnd), ar.Pod(frame);
    if (!ar.Saving()) {
        UseTranslation(tgp);
        SetWaits();
    }
}

} // namespace mare::model2
