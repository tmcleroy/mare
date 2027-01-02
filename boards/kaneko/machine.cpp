// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "machine.h"

#include "../../runtime/state.h"
#include "native.h"

#include <algorithm>
#include <cstring>

namespace mare::kaneko {

Machine::Machine(std::shared_ptr<const Roms> roms)
    : picture(kWidth * kHeight)
    , m_roms(std::move(roms)) {
    mermaid.rom = m_roms->mcu.data();
    mermaid.romSize = static_cast<uint32_t>(m_roms->mcu.size());
    mainCpu.program = kMainProgram;
    subCpu.program = kSubProgram;
    soundCpu.program = kSoundProgram;
    mainCpu.Reset();
    subCpu.Reset();
    soundCpu.Reset();
    mermaid.Reset();
}

void Machine::SetBanks() {
    mainCpu.bank = w.bank[0];
    subCpu.bank = w.bank[1];
    soundCpu.bank = w.bank[2];
}

// --- The game's Z80 ---

// The sprite chip has the lines of its RAM's address in another order than the Z80: eight pieces of 512 bytes hold a byte of each
// sprite, and the chip sees a sprite's eight bytes together. Here it is kept as the Z80 sees it (Sprite below puts them together)
uint8_t Machine::MainBus::Read(uint16_t address) {
    if (address < 0x8000) {
        return m.m_roms->main[address];
    }
    if (address < 0xC000) {
        return m.m_roms->main[m.w.bank[0] * 0x4000u + (address & 0x3FFF)];
    }
    return address < 0xD000 ? m.spriteRam[address & 0xFFF] : address < 0xE000 ? m.mainRam[address & 0xFFF] : m.shared[address & 0x1FFF];
}

void Machine::MainBus::Write(uint16_t address, uint8_t value) {
    if (address >= 0xE000) {
        m.shared[address & 0x1FFF] = value;
    } else if (address >= 0xD000) {
        m.mainRam[address & 0xFFF] = value;
    } else if (address >= 0xC000) {
        m.spriteRam[address & 0xFFF] = value;
    }
}

void Machine::MainBus::Out(uint16_t port, uint8_t value) {
    switch (port & 0xFF) {
    case 0x00:
    case 0x01: m.w.bank[0] = m.mainCpu.bank = value & 7; break;
    case 0x02:
        if (!m.w.subHeld) {
            m.subCpu.RaiseNmi();
        }
        break;
    default: break;
    }
}

// --- The second Z80 ---

uint8_t Machine::SubBus::Read(uint16_t address) {
    if (address < 0x8000) {
        return m.m_roms->sub[address];
    }
    if (address < 0xC000) {
        return m.m_roms->sub[m.w.bank[1] * 0x4000u + (address & 0x3FFF)];
    }
    return address < 0xE000 ? m.subRam[address & 0x1FFF] : m.shared[address & 0x1FFF];
}

void Machine::SubBus::Write(uint16_t address, uint8_t value) {
    if (address >= 0xE000) {
        m.shared[address & 0x1FFF] = value;
    } else if (address >= 0xC000) {
        m.subRam[address & 0x1FFF] = value;
    }
}

uint8_t Machine::SubBus::In(uint16_t port) {
    switch (port & 0xFF) {
    case 0x04: {
        const uint8_t value = m.w.fromMermaid.value;
        m.Waiting(m.w.fromMermaid, false);
        return value;
    }
    case 0x0C: return static_cast<uint8_t>((m.w.fromMermaid.waiting ? 0 : 4) | (m.w.toMermaid.waiting ? 8 : 0));
    default: return 0;
    }
}

void Machine::SubBus::Out(uint16_t port, uint8_t value) {
    switch (port & 0xFF) {
    case 0x00:
        m.w.scroll.port = value;
        m.w.bank[1] = m.subCpu.bank = value & 3;
        break;
    case 0x02:
        m.w.toSound.value = value;
        m.Waiting(m.w.toSound, true);
        break;
    case 0x04:
        m.w.toMermaid.value = value;
        m.Waiting(m.w.toMermaid, true);
        break;
    case 0x06:
    case 0x08:
        (port & 0x08 ? m.w.scroll.x : m.w.scroll.y) = value;
        m.scrolled += m.subCpu.cycles % kFrame >= Line(kBlankLines);
        break;
    case 0x0E:
        m.w.subInterrupt = 0;
        m.subCpu.SetInterruptLine(false);
        break;
    default: break;
    }
}

// --- The sound's Z80 ---

uint8_t Machine::SoundBus::Read(uint16_t address) {
    if (address < 0x8000) {
        return m.m_roms->sound[address];
    }
    if (address < 0xC000) {
        return m.m_roms->sound[m.w.bank[2] * 0x4000u + (address & 0x3FFF)];
    }
    return address < 0xC800 ? m.soundRam[address & 0x7FF] : 0xFF;
}

void Machine::SoundBus::Write(uint16_t address, uint8_t value) {
    if (address >= 0xC000 && address < 0xC800) {
        m.soundRam[address & 0x7FF] = value;
        if (value == 1 && std::find(std::begin(kTunes), std::end(kTunes), address & 0x7FF) != std::end(kTunes)) {
            m.Started(static_cast<uint16_t>(m.soundCpu.BC()));
        }
    }
}

uint8_t Machine::SoundBus::In(uint16_t port) {
    switch (port & 0xFF) {
    case 0x02:
    case 0x03: {
        m.chip.Run(m.soundCpu.cycles / 2);
        const uint8_t value = m.chip.Read(port & 1);
        m.soundCpu.SetInterruptLine(m.chip.Interrupt());
        return value;
    }
    case 0x04: {
        const uint8_t value = m.w.toSound.value;
        m.Waiting(m.w.toSound, false);
        return value;
    }
    default: return 0;
    }
}

void Machine::SoundBus::Out(uint16_t port, uint8_t value) {
    switch (port & 0xFF) {
    case 0x00: m.w.bank[2] = m.soundCpu.bank = value & 3; break;
    case 0x02:
    case 0x03:
        m.chip.Run(m.soundCpu.cycles / 2);
        m.LeaveOut();
        m.chip.Write(port & 1, value);
        m.soundCpu.SetInterruptLine(m.chip.Interrupt());
        break;
    default: break;
    }
}

// --- The music, for a custom soundtrack: only read, the board runs the same with one ---

// A track of the music's is started, with the data at this address. What the game asks for is a number, whose place in the table at 2400
// says where a list is: how many tracks it has, and each one's data (or, below 100, another number to be asked for)
void Machine::Started(uint16_t data) {
    const auto word = [&](uint32_t at) { return static_cast<uint16_t>(m_roms->sound[at & 0x7FFF] | m_roms->sound[(at + 1) & 0x7FFF] << 8); };
    constexpr uint32_t kTable = 0x2400, kNumbers = 0xE0;
    for (uint32_t number = 0; number < kNumbers; number++) {
        const uint16_t list = word(kTable + 2 * number);
        const uint32_t count = list >= kTable && list < 0x8000 ? m_roms->sound[list] : 0;
        bool here = false, effects = false;
        for (uint32_t i = 0; count <= 8 && i < count; i++) {
            const uint16_t track = word(list + 1 + 2 * i);
            here |= track == data;
            effects |= track >= kTable && track < 0x8000 && !(m_roms->sound[track] & 2); // (its first byte: 84, 8C, 90 or 94)
        }
        if (here) {
            // (a list for the effects' tracks too is silence, at a ship's end. The same tune again is its next time round: the game asks for
            // each anew when it ends)
            int32_t song = effects ? -1 : static_cast<int32_t>(number);
            if (std::find(musicParts.begin(), musicParts.end(), song) != musicParts.end()) {
                song = musicParts.front();
            }
            if (song != music.song) {
                music.song = song;
                music.serial++;
                music.startFrame = frame;
            }
            return;
        }
    }
}

void Machine::LeaveOut() {
    uint32_t voices = 0;
    for (int i = 0; m_silence && i < 4; i++) {
        voices |= (soundRam[kEffects[i]] & 2 ? 0u : 1u) << i;
    }
    chip.LeaveOut(voices);
}

// --- The latches, and the Mermaid ---

// A latch is written, or read: what hangs on a byte waiting in it
void Machine::Waiting(Latch &latch, bool on) {
    const bool was = latch.waiting;
    latch.waiting = on;
    if (&latch == &w.toMermaid) {
        mermaid.SetInterrupt(0, on);
    } else if (&latch == &w.toSound && on && !was) {
        soundCpu.RaiseNmi();
    }
}

uint8_t Machine::MermaidBus::PortRead(int port) {
    const uint8_t select = m.w.ports[0];
    switch (port) {
    case 1: return select & 1 ? 0xFF : m.w.toMermaid.value;
    case 2:
        if (m.onInputs) {
            m.onInputs();
        }
        switch (select >> 2 & 3) {
        case 0: return m.inputs.player[0];
        case 1: return m.inputs.player[1];
        case 2: return m.inputs.system;
        default: return 0xFF;
        }
    case 3: { // (four of the switches at a time: one from each half of each block)
        const int n = select >> 5 & 3;
        const uint8_t *s = m.inputs.switches;
        const int four = (s[0] >> n & 1) | (s[0] >> (n + 4) & 1) << 1 | (s[1] >> n & 1) << 2 | (s[1] >> (n + 4) & 1) << 3;
        return static_cast<uint8_t>(four << 4 | (m.w.fromMermaid.waiting ? 8 : 0) | (m.w.toMermaid.waiting ? 0 : 4) | 3);
    }
    default: return 0xFF;
    }
}

void Machine::MermaidBus::PortWrite(int port, uint8_t data) {
    const uint8_t was = m.w.ports[port];
    m.w.ports[port] = data;
    if (port == 0) {
        if (!(was & 2) && data & 2) {
            m.w.fromMermaid.value = m.w.ports[1];
            m.Waiting(m.w.fromMermaid, true);
        }
        // (the byte is taken when the strobe that puts it on port 1 ends: were it when that begins, the second Z80 could write
        // the next one before this one is read, and the test it makes of the Mermaid's RAM fails)
        if (!(was & 1) && data & 1) {
            m.Waiting(m.w.toMermaid, false);
        }
    } else if (port == 3) {
        const bool held = !(data & 2);
        if (held && !m.w.subHeld) {
            const uint64_t cycles = m.subCpu.cycles;
            m.subCpu.Reset();
            m.subCpu.DropNmi();
            m.subCpu.cycles = cycles;
            m.subCpu.SetInterruptLine(m.w.subInterrupt);
        }
        m.w.subHeld = held;
    }
}

// --- Time ---

void Machine::RunTo(uint64_t until) {
    while (now < until) {
        now = std::min(until, now + kSlice);
        if (mainCpu.cycles < now) {
            mainCpu.Run(now);
        }
        if (w.subHeld) {
            subCpu.cycles = std::max(subCpu.cycles, now);
        } else if (subCpu.cycles < now) {
            subCpu.Run(now);
        }
        mermaid.RunTo(now / 12);
        while (soundCpu.cycles < now) {
            const uint64_t timer = chip.NextTimer();
            soundCpu.Run(timer < now / 2 ? std::max(timer * 2, soundCpu.cycles + 1) : now);
            chip.Run(soundCpu.cycles / 2);
            soundCpu.SetInterruptLine(chip.Interrupt());
        }
    }
}

void Machine::RunFrame() {
    const uint64_t start = now;
    memmove(m_sprites[0], m_sprites[1], sizeof m_sprites - sizeof m_sprites[0]);
    memcpy(m_sprites[kSpritesLate], spriteRam, sizeof spriteRam);
    scrolled = 0;
    mainCpu.vector = 0xFD;
    mainCpu.RaiseInterrupt();
    w.subInterrupt = 1;
    subCpu.SetInterruptLine(true);
    RunTo(start + Line(kSecondInterrupt));
    mainCpu.vector = 0xFF;
    mainCpu.RaiseInterrupt();
    RunTo(start + kFrame);
    if (std::any_of(std::begin(kTunes), std::end(kTunes), [this](uint16_t track) { return soundRam[track] & 3; })) {
        m_quiet = 0;
    } else if (music.song >= 0 && ++m_quiet > 8) { // (played to its end, and not asked for again)
        music.song = -1;
    }
    frame++;
}

// --- The picture ---

void Machine::DrawPicture() {
    // 512 colours of 4 bits each, red highest: their low byte at D800, their high one at D000
    uint32_t colours[512];
    for (int i = 0; i < 512; i++) {
        const unsigned red = subRam[0x1000 + i] & 15u, rest = subRam[0x1800 + i];
        colours[i] = 0xFF000000 | red * 17 | (rest >> 4) * 17 << 8 | (rest & 15) * 17 << 16;
    }
    // A 16 x 16 tile's pixel: four of 8 x 8 (left to right, then down), two pixels a byte, the left one in its high half
    const auto pixel = [](const std::vector<uint8_t> &rom, uint32_t tile, int x, int y) {
        const uint8_t two = rom[(tile * 128u + static_cast<uint32_t>((y >> 3) * 64 + (x >> 3) * 32 + (y & 7) * 4 + (x >> 1 & 3))) & (rom.size() - 1)];
        return x & 1 ? two & 15 : two >> 4;
    };
    // The background: 32 x 32 tiles, their numbers' low bytes at C000, and the high bits and colours at C400
    const int left = w.scroll.x + (w.scroll.port & 0x40 ? 256 : 0) + 96, top = w.scroll.y + (w.scroll.port & 0x80 ? 256 : 0);
    for (int y = 0; y < kHeight; y++) {
        uint32_t *row = &picture[static_cast<size_t>(y) * kWidth];
        const int down = (y + kTopLine + top) & 511;
        for (int x = 0; x < kWidth; x++) {
            const int across = (x + left) & 511, at = (down >> 4) * 32 + (across >> 4);
            const uint8_t high = subRam[0x400 + at];
            row[x] = colours[(high & 0xF0) | pixel(m_roms->tiles, static_cast<uint32_t>(subRam[at] | (high & 15) << 8), across & 15, down & 15)];
        }
    }
    // The sprites, 512 of them, each over those before it
    int x = 0, y = 0;
    for (int n = 0; n < 512; n++) {
        // (a sprite's eight bytes are 256 apart, and the second 256 sprites' after the first's)
        const auto byte = [&](int i) -> unsigned { return m_sprites[0][(n & 0x100) << 3 | i << 8 | (n & 0xFF)]; };
        const unsigned attributes = byte(3), high = byte(7);
        const int dx = static_cast<int>(byte(4) | (attributes & 1) << 8), dy = static_cast<int>(byte(5) | (attributes & 2) << 7);
        x = attributes & 4 ? x + dx : dx; // (from where the one before it is)
        y = attributes & 4 ? y + dy : dy;
        const int sx = ((x & 511) ^ 256) - 256, sy = ((y & 511) ^ 256) - 256 - kTopLine;
        if (sx <= -16 || sx >= kWidth || sy <= -16 || sy >= kHeight) {
            continue;
        }
        const uint32_t tile = (high & 0x3F) << 8 | byte(6);
        const uint32_t *colour = &colours[256 + (attributes & 0xF0)];
        for (int i = std::max(0, -sy); i < 16 && sy + i < kHeight; i++) {
            uint32_t *row = &picture[static_cast<size_t>(sy + i) * kWidth];
            for (int j = std::max(0, -sx); j < 16 && sx + j < kWidth; j++) {
                if (const int dot = pixel(m_roms->sprites, tile, high & 0x80 ? 15 - j : j, high & 0x40 ? 15 - i : i)) {
                    row[sx + j] = colour[dot];
                }
            }
        }
    }
}

void Machine::Serialize(Archive &ar) {
    ar.Mark(0x4B414E31);
    ar.Pod(frame);
    ar.Pod(now);
    ar.Pod(spriteRam);
    ar.Pod(mainRam);
    ar.Pod(shared);
    ar.Pod(subRam);
    ar.Pod(soundRam);
    ar.Pod(w);
    ar.Pod(m_sprites);
    ar.Pod(music);
    ar.Pod(m_quiet);
    mainCpu.Serialize(ar);
    subCpu.Serialize(ar);
    soundCpu.Serialize(ar);
    mermaid.Serialize(ar);
    chip.Serialize(ar);
    if (!ar.Saving()) {
        LeaveOut();
        // (what the processors keep of the wires and do not save)
        SetBanks();
        mainCpu.vector = now % kFrame < Line(kSecondInterrupt) && now % kFrame ? 0xFD : 0xFF;
        subCpu.SetInterruptLine(w.subInterrupt);
        soundCpu.SetInterruptLine(chip.Interrupt());
    }
}

} // namespace mare::kaneko
