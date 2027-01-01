// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Sony's ZN-1 and ZN-2 (1995 on): the PlayStation made into an arcade board, with 4 MB of RAM, 2 MB of video memory, the
// game in ROM, two CAT702 security chips and a small EEPROM in place of the memory card. The ZN-2 has a CPU at 50 MHz.
// Each maker put its own game board on top: its banks of ROM and, for some, its own sound hardware (`board` in game.cfg).
//
//   0x00000000  RAM (4 MB)
//   0x1F000000  the game board: program ROM, then a window (0x1FB00000, 1 MB) on the rest
//   0x1F801000  the PlayStation's own registers: memory, serial port, interrupts, DMA, timers, GPU, sound
//   0x1FA00000  the controls; 0x1FA10200 what the board is; 0x1FA10300 selects a security chip; 0x1FA20000 coin counters
//   0x1FAF0000  the EEPROM (AT28C16, 2 KB)
//   0x1FC00000  the BIOS (512 KB)
//
// The ZN's own registers are as MAME's zn.cpp describes them (BSD-3-Clause; smf, R. Belmont); the PlayStation's are after
// psx-spx. See THIRD_PARTY_NOTICES.md.
#pragma once

#include "../../chips/cat702.h"
#include "../../cpus/r3000/r3000.h"
#include "../../runtime/state.h"
#include "gnet.h"
#include "gpu.h"
#include "mdec.h"
#include "namco11.h"
#include "sound_board.h"
#include "spu.h"
#include "znmcu.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mare::zn {

struct Roms {
    std::vector<uint8_t> bios, fixed, banked;
    std::vector<uint8_t> country;          // (Capcom's: the program's ROM, the one that differs by country)
    std::vector<uint8_t> sound, samples;   // (the maker's sound half: its processor's program and its chip's samples)
    std::vector<uint8_t> chip;             // (the QSound chip's own program, from MAME's qsound set: can do without)
    std::vector<uint8_t> inside;           // (Namco's C76's own program, System 11's)
    std::vector<uint8_t> eeprom;           // (what the EEPROM is delivered with, for a game that will not start without)
    std::vector<uint8_t> first, card;      // (the G-Net's: its start-up's flash, and the game's card as its .chd file is)
    uint8_t key[2][8] = {};
};

// The makers' game boards
enum class Cart { kVideoSystem, kCapcom, kTecmo, kRaizing, kTaito, kTaitoFx1a, kNamco12, kNamco11, kGNet };

struct Config {
    Cart cart = Cart::kVideoSystem;
    bool zn2 = false;
    int videoRam = 2; // MB
    int loudness = 100; // of the whole mix, in %: less for a game that would clip
    uint32_t newRestart = 0; // the frame a board with a blank EEPROM is started again at (0: it is not), for a game that
                             // writes its settings and then stops in its test menu until then
    int64_t clock = 865166400; // (System 12's: what its clock says as it is started, here 1 June 1997, seconds since 1970)
    bool keyed = false; // (System 12's: a ROM board with the KC044 key chip, Tekken Tag Tournament's)
    // Which of a player's buttons, from 0, is on each of the board's own, in their order (Cabinet)
    std::array<uint8_t, 6> wires{0, 1, 2, 3, 4, 5};
    bool oldVideo = false; // (System 11's: its CPU board is a COH-100, with the older video chip)
    int keycus = 0;        // (and the number of the key chip on its ROM board: 406, 409, or none)
    std::array<uint8_t, 2> converter{0, 0}; // (and which input of the C76's converter player 1's buttons 3 and 4 are on; 0: neither)
    bool zoom = true;    // (the G-Net's: the game uses the sound board, not the PlayStation's sound alone)
    uint32_t credits = 0; // where in RAM the game counts its credits (a byte), and how many a start costs: Cabinet's free play
    int startCosts = 1;
    uint32_t stacks = 0, stacksSize = 0; // where in RAM the program's tasks have their stacks, for a game that puts drawing commands there
                                         // and lets them be written over before they are drawn (Board::keepsLists)
    double watchdog = 0; // (System 12's: seconds without a write to 1F018000 until the board is reset; 0: not made)
    int portButtons = 4; // how many of a player's buttons are on the player's own port (the rest are elsewhere: Cabinet)
};

// The controls, a 0 bit pressed, as the board's ports have them
struct Inputs {
    uint8_t p1 = 0xFF, p2 = 0xFF, service = 0xFF, system = 0xFF, p3 = 0xFF, p4 = 0xFF;
    uint8_t kick1 = 0xFF, kick2 = 0xFF; // (buttons 4 to 6 in bits 0-2: Capcom's board's own connector, and System 12's)
};

// Raised whenever anything takes another time than it did: two copies that differ in it can't play each other online, though they
// have the same ROMs and version. (2: the ZN-2's ROMs and drawing; 3: System 12 came, and what a kept state holds; 4: the movie decoder;
// 5: the later chip's drawing, and System 12's H8 held until it is let go; 6: a load behind a store to another page;
// 7: that at 50 MHz; 8: the older chip's drawing, System 11's)
constexpr int kBoardTiming = 8;

class Board final : public R3000Bus {
public:
    Board(Roms roms, const Config &config);

    const Config &Made() const {
        return m_config;
    }
    void Reset();
    // Runs to the next vertical blank. The controls are read by the game when it looks at them.
    void RunFrame();
    // Slowdown: Off (docs/SLOWDOWN.md), before a frame: the CPU at half as fast again, and a frame's drawing over in 4 ms at most.
    // Every time the board keeps is moved to the rate it then runs at; the rate is all there is of it, and a state keeps it
    void SetSlowdownOff(bool on);

    Inputs inputs;
    // Called as the game reads any of the controls, before it gets them
    void (*onInputs)(void *context) = nullptr;
    void *onInputsContext = nullptr;
    bool eepromChanged = false; // since the front end last wrote it to disk
    ZnMcu mcu;
    R3000 cpu;
    Gpu gpu;
    Spu spu;
    std::vector<uint8_t> ram, eeprom;
    std::vector<int16_t> sound; // stereo at 44100 Hz, filled by RunFrame
    uint64_t frame = 0;
    // A custom soundtrack: the maker's sound half's (sound_board.h; none: nothing asked, nothing to leave out)
    naomicomp::MusicAsk Music() const {
        return m_maker ? m_maker->Music() : naomicomp::MusicAsk{};
    }
    void SilenceMusic(bool on) {
        if (m_maker) {
            m_maker->SilenceMusic(on);
        }
    }
    void SerializeMusic(Archive &ar) {
        if (m_maker) {
            if (ar.Saving() || !ar.AtEnd()) {
                m_maker->SerializeMusic(ar);
            } else {
                m_maker->ClearMusic(); // (a state from before the custom soundtrack)
            }
        }
    }
    uint32_t cutShort = 0; // (times the program stopped the graphics chip while it was drawing: for the checks)
    // A drawing list's commands on the tasks' stacks (Config::stacks) are drawn as they were when the program started the list, though they
    // are written over before the graphics chip comes to them. Not the board's way: a game's own switch. No clock is another with it
    bool keepsLists = false;
    uint32_t keptDrawn = 0, listsAstray = 0; // (for the checks: how many had been written over; lists that led to address 0)
    int cpuHz;
    static constexpr int kGpuHz = 53693175, kSystemHz = 33868800, kLineClocks = 3413, kLines = 263;
    static constexpr double kFrameRate = 53693175.0 / (3413 * 263);

    // The whole board, but for the ROMs and the EEPROM's owner: what a save state, rewind and rollback keep
    void Serialize(Archive &ar);
    // A hash of what the game can see: the same on every machine at the same frame of the same play
    uint64_t StateHash() const;

    // On from the end of a frame until the program puts another picture on show, `lines` lines at most: true when it did. For
    // One frame less: the board is put back after it (Cabinet::PictureAhead)
    bool RunToFlip(int lines);
    // On to the next vertical blank, where a frame ends
    void RunToBlank();
    // On to the picture's first line, in the vertical blank
    void RunToPicture();
    // On for so many lines, with drawing taking no time (Draw at once)
    void RunDrawing(int lines);

    // Newest controls, on the boards whose sound half reads the controls and passes them on (Namco's): so many frames before the program
    // has them they were read. As each frame begins the half's last frames are run again, told all it was told in them, with the
    // controls as they are now: it then says what it would have, had they been so all along. 0: off
    int controlsLate = 0;
    void SerializeControls(Archive &ar);

    // What the program asked for that nothing answers, for bringing a game up
    bool logUnknown = false;
    // What a G-Net's game has written to its card (GNet::Written; another board: nothing), and at the end of a state
    std::vector<uint8_t> Card() const;
    bool PutCard(const std::vector<uint8_t> &kept);
    void SerializeCard(Archive &ar); // (and the commands kept of the list being drawn, where there are stacks for them)
    // A new G-Net's first start: its card copied into its flash chips, as fast as it goes (`shown` after each frame, false to give
    // up). Then the board is to be made again with what Flashes gives
    bool Fill(const std::function<bool(Board &)> &shown);
    // (what they hold, of Roms: the start-up's, the sound processor's, the samples')
    const Roms &Flashes() const {
        return m_roms;
    }
    std::string problem; // (what is wrong with its card, if it is)

    uint32_t Read(uint32_t address, int size) override;
    bool Steady(uint32_t address, uint32_t &value, int64_t &end) const override;
    bool Outside(uint32_t address, int size, bool write, External &time) const override;
    void Write(uint32_t address, uint32_t value, int size) override;
    uint32_t Fetch(uint32_t address) override;

    // The maker's sound processor's (SoundBoard::Shares; none: both 0)
    void SoundShares(uint64_t &translated, uint64_t &interpreted) const {
        if (m_maker) {
            m_maker->Shares(translated, interpreted);
        }
    }
    void EffectShares(uint64_t &translated, uint64_t &interpreted) const {
        if (m_maker) {
            m_maker->EffectShares(translated, interpreted);
        }
    }

private:
    enum Event { kLine, kTimer0, kTimer1, kTimer2, kDma0, kDmaLast = kDma0 + 6, kSerial, kMcu, kMcuAck, kWatchdog, kSound, kEvents };
    enum Irq { kIrqVBlank = 0, kIrqGpu = 1, kIrqDma = 3, kIrqTimer0 = 4, kIrqSerial = 7, kIrqSpu = 9 };
    static constexpr int64_t kNever = INT64_MAX;

    struct Timer {
        uint16_t target = 0, base = 0;
        uint32_t mode = 0;
        int64_t from = 0; // the source's tick when `base` was right
        bool fired = false;
        bool waiting = false; // (the second one's: it counts from the next vertical blank on)
    };
    struct Dma {
        uint32_t address = 0, block = 0, control = 0;
    };

    void Schedule(int event, int64_t at) {
        m_at[event] = at;
        if (at < cpu.until) {
            cpu.until = at;
        }
    }
    int64_t System(int64_t clocks) const { // clocks of the 33.8688 MHz parts in the CPU's
        return cpuHz == kSystemHz ? clocks : clocks * cpuHz / kSystemHz;
    }
    int64_t LineClock(int64_t line) const;
    void Service(int event);
    void NextLine();
    void Raise(int irq);
    void UpdateIrq() {
        cpu.SetInterrupt((m_irqStatus & m_irqMask) != 0);
    }

    int64_t Tick(int timer) const;
    uint32_t TimerValue(int n);
    void SetTimer(int n);
    void TimerEvent(int n);

    void StartDma(int channel);
    void FinishDma(int channel);
    void WalkList(bool first = false);
    void MovieOut();
    void UpdateDmaIrq();
    void RunEvents(); // (up to the next of them, and what is due done)
    void DrawCost();

    void SerialTick();
    void LogBus(char kind, uint32_t address, uint32_t value, int size) const;
    void SerialWrite(uint32_t offset, uint32_t value, int size);
    uint32_t SerialRead(uint32_t offset);
    void SerialIrq();

    uint32_t ReadRegister(uint32_t address, int size);
    void WriteRegister(uint32_t address, uint32_t value, int size);
    uint32_t ReadZn(uint32_t address);
    void WriteZn(uint32_t address, uint32_t value);
    const uint8_t *NamcoControls();
    void WriteNamco(uint32_t address, uint32_t value, int size);
    uint32_t Read11(uint32_t address, int size);
    void Write11(uint32_t address, uint32_t value, int size);
    uint32_t Keycus(uint32_t at) const;
    const Namco11Controls &Controls11();
    bool KeyRead(uint32_t address, uint32_t &value, int size);
    bool KeyWrite(uint32_t address, uint32_t value, int size);
    const uint8_t *RomAt(uint32_t address, uint32_t &room) const;

    uint64_t RunSound() { // (brings the maker's sound half up to now: its clocks by now)
        const uint64_t at = static_cast<uint64_t>(static_cast<unsigned __int128>(cpu.clock) * m_maker->Hz() / static_cast<uint64_t>(cpuHz));
        m_maker->RunTo(at);
        if (controlsLate) {
            m_said.push_back({at, 0, 0, 0});
        }
        return at;
    }
    // What the sound half was told, and when: run to there; and written (size 1 to 4), or the vertical blank's end or start (kBlankSaid)
    struct Said {
        uint64_t at;
        uint32_t address, value;
        int32_t size;
    };
    static constexpr int32_t kBlankSaid = 16;
    std::vector<Said> m_said;
    std::vector<uint64_t> m_saidAt; // (where in m_said each of the last frames begins, `controlsLate` of them at most)
    std::vector<uint8_t> m_halfThen; // (the half as the first of them began)
    void FreshControls();

    Roms m_roms;
    std::unique_ptr<SoundBoard> m_maker;
    GNet *m_gnet = nullptr; // (m_maker, on a G-Net)
    Config m_config;
    Cat702 m_security[2];
    int64_t m_at[kEvents] = {};
    int64_t m_line = 0; // since the start
    int m_beam = 0;
    bool m_frameDone = false;
    uint32_t m_irqStatus = 0, m_irqMask = 0;
    Timer m_timer[3];
    Dma m_dma[7];
    uint32_t m_dpcr = 0x07654321, m_dicr = 0;
    static constexpr int kListSlice = 512; // clocks of drawing taken from the list at a time
    uint32_t m_listAt = 0;
    std::vector<uint32_t> m_kept; // (keepsLists: each command's address, header and words)
    void KeepList();
    const uint32_t *Kept(uint32_t at) const;
    bool m_listDone = true;
    bool m_drawFree = false; // (RunDrawing's)
    // Slowdown: Off's. The board's own rate, and Off's; what this frame has drawn (0 at every frame's start: not kept)
    int m_baseHz = 0, m_offHz = 0;
    int64_t m_drawn = 0;
    static constexpr int kOffDrawMs = 4;
    void Retime(int to);
    int64_t AtRate(int64_t clocks) const { // the board's own clocks, at the rate the CPU runs at
        return cpuHz == m_baseHz ? clocks : static_cast<int64_t>(static_cast<__int128>(clocks) * cpuHz / m_baseHz);
    }
    int64_t m_gpuBusy = 0; // when it has drawn all it was given
    uint32_t m_memory[9] = {};
    uint32_t m_ramSize = 0;

    uint16_t m_sioMode = 0, m_sioControl = 0, m_sioBaud = 0;
    uint32_t m_sioStatus = 0;
    uint8_t m_sioTx = 0, m_sioRx = 0xFF, m_sioTxShift = 0, m_sioRxShift = 0;
    int m_sioTxBits = 0, m_sioRxBits = 0;

    uint8_t m_select = 0, m_coin = 0;
    uint32_t m_bank = 0;
    uint32_t m_romDma = 0;      // (System 12's: where the ROM's DMA reads from)
    struct { // (the key chip's: what it was asked, and where the DMA reads from when it was told to by it)
        uint32_t asked[2] = {}, dma = 0;
        uint8_t count = 0, takes = 0;
    } m_key;
    uint8_t m_namco[4] = {};
    struct { // (System 11's: its eight windows of 1 MB, and what its key chip was told)
        uint8_t window[8] = {};
        uint16_t key[16] = {};
    } m_eleven;
    Namco11Controls m_controls11;
    uint8_t m_lastWrite = 0;
    int64_t m_eepromBusy = 0;
    Mdec m_mdec;
    bool m_blank = false;       // (the EEPROM, at the first frame)
    uint8_t m_watchdogLine = 0; // (Taito's)
    bool TaitoFx1() const {
        return m_config.cart == Cart::kTaito || m_config.cart == Cart::kTaitoFx1a;
    }
    int64_t m_mdecFree = 0, m_mdecIn = 0; // when it is done with what was asked of it, and with what it was given
    uint16_t m_zn2Toggle = 0;
    int64_t m_soundCount = 0;
};

} // namespace mare::zn
