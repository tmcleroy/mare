// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Kaneko's board of three Z80s (Heavy Unit, 1988): one for the game, one for the background, the colours and the controls, one for
// the sound (a YM2203), all at 6 MHz with their programs in 16 KiB banks; the Pandora sprite chip; and the "Mermaid", an 8751
// that stands between the second Z80 and the player's controls and switches. How its parts are wired is after MAME's hvyunit.cpp
// and kan_pand.cpp, which were read for it; what is not known for certain is in docs/KANEKO.md.
#pragma once

#include "../../cpus/mcs51/mcs51.h"
#include "../../cpus/z80/z80.h"
#include "romset.h"
#include "sound.h"

#include "../../naomi/runtime/soundtrack.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace mare {
class Archive;
}

namespace mare::kaneko {

class Machine {
public:
    static constexpr int kWidth = 256, kHeight = 224;
    // The picture's times, as the board's were measured (docs/KANEKO.md): 342 dots of 16/3 MHz a line (15.594 kHz) and 273 lines a frame
    // (57.12 Hz), here in the processors' clocks of 6 MHz. A line is 384 3/4 of them, so a frame is counted, and a line's place in it
    static constexpr uint64_t kClock = 6000000, kLines = 273, kFrame = kLines * 342 * 9 / 8;
    static constexpr uint64_t Line(uint64_t lines) { return lines * 342 * 9 / 8; }
    // A frame here begins with the blank after the last line shown, and ends with that line
    static constexpr int kTopLine = 16;
    static constexpr uint64_t kBlankLines = kLines - kHeight;
    // The game Z80's second interrupt of a frame, in lines after the blank began
    static constexpr uint64_t kSecondInterrupt = 85;
    // The sprites' RAM as it was at a blank is shown this many frames after the frame that follows (docs/KANEKO.md)
    static constexpr int kSpritesLate = 2;
    // The two rows of switches as the board is delivered (on is 0)
    static constexpr uint8_t kSwitches[2] = {0xFE, 0xF7};
    static constexpr uint64_t kSlice = 32; // clocks each processor runs before the next has its turn

    explicit Machine(std::shared_ptr<const Roms> roms);
    void RunFrame();
    void DrawPicture(); // `picture`, of the frame that was run last
    void Serialize(Archive &ar);

    // As the board's connector and switches have them: a low bit is pressed
    struct Inputs {
        uint8_t system = 0xFF;            // start 1, start 2, coin 1, coin 2, -, -, service, -
        uint8_t player[2] = {0xFF, 0xFF}; // up, down, left, right, button 1, button 2
        uint8_t switches[2] = {kSwitches[0], kSwitches[1]};
    } inputs;
    std::function<void()> onInputs; // called when the game reads the players' controls, before it is given them

    uint64_t frame = 0;
    uint64_t now = 0; // the board's time, in clocks of 6 MHz
    std::vector<uint32_t> picture; // red in the low byte
    SoundChip chip;

    // The memories
    // A byte of RAM, for checks and features: the game's Z80's at the addresses it has for it, C000 to FFFF; the second one's own, C000 to
    // DFFF, with 10000 added; what is inside the Mermaid from 1E000. None anywhere else
    uint8_t *Ram(uint32_t at) {
        switch (at >> 12) {
        case 0xC: return &spriteRam[at & 0xFFF];
        case 0xD: return &mainRam[at & 0xFFF];
        case 0xE:
        case 0xF: return &shared[at & 0x1FFF];
        case 0x1C:
        case 0x1D: return &subRam[at & 0x1FFF];
        default: return at - 0x1E000 < 0x80 ? &mermaid.Ram()[at - 0x1E000] : nullptr;
        }
    }
    static bool IsRam(uint32_t at) { return (at >= 0xC000 && at < 0x10000) || (at >= 0x1C000 && at < 0x1E080); }
    uint8_t spriteRam[0x1000] = {}, mainRam[0x1000] = {}, shared[0x2000] = {}, subRam[0x2000] = {}, soundRam[0x800] = {};
    struct Scroll {
        uint8_t x = 0, y = 0, port = 0;
    };
    // What the board was last asked for by each of its latches
    struct Latch {
        uint8_t value = 0, waiting = 0;
    };
    struct Wires {
        Latch toMermaid, fromMermaid, toSound;
        Scroll scroll;
        uint8_t ports[4] = {0xFF, 0xFF, 0xFF, 0xFF}; // the Mermaid's, as it puts them out
        uint8_t subHeld = 0;                         // the second Z80 is held in its reset
        uint8_t subInterrupt = 0;
        uint8_t bank[3] = {0, 0, 0};
    } w;

private:
    struct MainBus final : Z80Bus {
        explicit MainBus(Machine &m) : m(m) {}
        uint8_t Read(uint16_t address) override;
        void Write(uint16_t address, uint8_t value) override;
        void Out(uint16_t port, uint8_t value) override;
        Machine &m;
    } m_mainBus{*this};
    struct SubBus final : Z80Bus {
        explicit SubBus(Machine &m) : m(m) {}
        uint8_t Read(uint16_t address) override;
        void Write(uint16_t address, uint8_t value) override;
        uint8_t In(uint16_t port) override;
        void Out(uint16_t port, uint8_t value) override;
        Machine &m;
    } m_subBus{*this};
    struct SoundBus final : Z80Bus {
        explicit SoundBus(Machine &m) : m(m) {}
        uint8_t Read(uint16_t address) override;
        void Write(uint16_t address, uint8_t value) override;
        uint8_t In(uint16_t port) override;
        void Out(uint16_t port, uint8_t value) override;
        Machine &m;
    } m_soundBus{*this};
    struct MermaidBus final : Mcs51Bus {
        explicit MermaidBus(Machine &m) : m(m) {}
        uint8_t PortRead(int port) override;
        void PortWrite(int port, uint8_t data) override;
        Machine &m;
    } m_mermaidBus{*this};

public:
    Z80 mainCpu{m_mainBus}, subCpu{m_subBus}, soundCpu{m_soundBus};
    Mcs51 mermaid{m_mermaidBus};
    std::vector<int32_t> musicParts; // (game.cfg's `music_parts`: tunes that are the parts of one, which goes by the first's number)
    naomicomp::MusicAsk music; // what the game last asked its sound program for (Started)
    void SilenceMusic(bool on) {
        m_silence = on;
        LeaveOut();
    }
    uint64_t scrolled = 0; // (of the frame: how often the scroll was written while lines were shown)

private:
    void RunTo(uint64_t until);
    // The sound program's tracks, in its RAM: of each FM voice and of the squares two, an effect's, which is heard while it plays, and the
    // music's under it. Byte 0 is 1 when a track is to start, and has bit 1 while it plays; its data's address follows
    static constexpr uint16_t kEffects[4] = {0x140, 0x260, 0x380, 0x000}, kTunes[4] = {0x1D0, 0x2F0, 0x410, 0x0A0};
    void Started(uint16_t data);
    void LeaveOut();
    bool m_silence = false;
    uint32_t m_quiet = 0; // frames since the last of the music's tracks ended
    void SetBanks();
    void Waiting(Latch &latch, bool on);

    std::shared_ptr<const Roms> m_roms;
    // (shown from the first; each blank moves them up one)
    uint8_t m_sprites[kSpritesLate + 1][0x1000] = {};
};

} // namespace mare::kaneko
