// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The NAOMI board: the SH-4 and everything on its buses. Holly (the system bus, its DMA and interrupts, the
// PowerVR2 and its tile accelerator), the AICA's registers and sound RAM, the maple bus with the MIE behind it,
// the main board's EEPROM, and the cartridge's ROM board on the G1 bus.
//
// Register addresses and behaviour from the SH-4 and Holly documentation as MAME's dc.cpp, naomi.cpp,
// maple-dc.cpp, naomig1.cpp and naomibd.cpp describe them (BSD-3-Clause / LGPL-2.1+; facts only).
#pragma once

#include "aica.h"
#include "aw_cart.h"
#include "m2_cart.h"
#include "m4_cart.h"
#include "yuv.h"
#include "aw_maple.h"
#include "card_reader.h"
#include "elan.h"
#include "eeprom93c46.h"
#include "files.h"
#include "m1.h"
#include "mie.h"
#include "pvr.h"
#include "beside.h"
#include "render_time.h"
#include "sh4.h"
#include "x76f100.h"
#include "../runtime/hle_bios.h"
#include "../video/native_board.h"
#include "../video/native_video.h"
#include "../video/soft_render.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace naomicomp {

// The cartridge (a ROM board): its ROMs as one address space, as the board's PIO and DMA read it
struct Cartridge {
    std::vector<uint8_t> rom;
    X76F100 id; // (the board's serial flash)
    enum class Kind { Plain, M1, M2, M4, Dimm, Atomiswave } kind = Kind::Plain; // (Dimm: the GD-ROM's game, deciphered, as the DIMM board serves it)
    uint32_t m1Key = 0; // (worked out at load: never stored)
    int region = -1; // (the board's region the game.cfg asks for, 0 Japan to 4 Australia; -1: the boot's own choice)
    // A cart with no header (The House of the Dead 2: its own BIOS knows where its program is): the cart offset, the RAM
    // address it is copied to and started at, and its length (game.cfg's boot_program); length 0: the header says
    uint32_t bootProgram[3] = {};
    // The DIMM board's firmware version as its registers and its words in RAM give it to the game (game.cfg's
    // dimm_firmware: 0x0317 for 3.17); 0: the board's registers read as no DIMM board, as every DIMM game before Virtua
    // Fighter 4 Final Tuned takes it (machine/dimm.cpp)
    uint16_t dimmFirmware = 0;
    AwCart aw; // (an Atomiswave cart: its board, the key worked out at load)
    M2Cart m2; // (an M2 board's 315-5881 and RAM, the key worked out at load)
    M4Cart m4; // (an M4 board's cipher, the key read from the player's PIC dump at load)
    // `length` bytes from `offset` as the board hands them over, for what the BIOS's loader reads: the header, and the
    // programs its lists name by offset (an M4 cart's with bit 30 set: deciphered). False: not all in the ROMs
    bool Load(uint32_t offset, uint8_t *out, uint32_t length) const {
        const uint32_t from = kind == Kind::M4 ? offset & 0x1FFFFFFEu : offset;
        if (static_cast<uint64_t>(from) + length > rom.size()) {
            return false;
        }
        if (kind == Kind::M4 && (offset & 0x40000000u)) {
            m4.Read(rom, from, 0, out, length);
        } else {
            std::memcpy(out, &rom[from], length);
        }
        return true;
    }
    // The header's 0x500 bytes (an M4 cart's are ciphered); empty: no ROMs
    std::vector<uint8_t> Header() const {
        std::vector<uint8_t> header(0x500);
        if (!Load(kind == Kind::M4 ? 0x40000000u : 0, header.data(), 0x500)) {
            header.clear();
        }
        return header;
    }
};

class Naomi : public Bus, private Elan::Host {
public:
    // Everything the Elan's thread still makes, to the TA (machine/elan.h, SetLater); `why`: what needs it (checks:
    // NAOMICOMP_ELAN_STATS counts them), a PVR register's offset or one of these
    enum : uint32_t { kCatchUpDma = 0x10000, kCatchUpState, kCatchUpEnd };
    void TaCatchUp(uint32_t why) {
        if (!m_taLater.empty()) {
            TaCatchUpNow(why);
        }
    }
    Naomi();
    ~Naomi() override;

    // The Atomiswave (Sammy's board after the NAOMI: the same chips, a 128 KB flash BIOS, 128 KB of battery RAM, its own
    // ROM board, Dreamcast controllers on the maple bus and the coin chutes at 0x00600280): set by the loader
    bool atomiswave = false;
    AwIo awIo;
    // The NAOMI 2 (game.cfg's naomi2 = yes): the NAOMI's board with the Elan geometry chip and its 32 MB in area 2, and a
    // second PowerVR2 drawing beside the first (machine/elan.h)
    bool naomi2 = false;
    // The scene's drawing time taken as 4 ms whatever it holds (game.cfg's render_time = fixed), not worked out from the
    // scene (machine/render_time.h): for Virtua Fighter 4 Final Tuned, whose busiest scenes the model makes 54 ms (76,000
    // triangles), where the game, shown its frames that late, draws nothing at all (games/vf4/PROGRESS.md)
    bool renderTimeFixed = false;
    Elan elan;
    // A card reader on the CPU's serial port (game.cfg's card_reader = sanwa: Initial D)
    bool hasCardReader = false;
    CardReader cardReader;
    // Keyboards on the NAOMI's maple bus, one a player from port B (The Typing of the Dead: game.cfg's maple_keyboards)
    uint8_t mapleKeyboards = 0;
    // The light guns a game is played with (game.cfg's light_guns: The House of the Dead 2's two), aimed by the port's
    // mouse, touch and sights (port/light_gun.h; JvsInputs::aim)
    uint8_t lightGuns = 0;
    // The BIOS (2 MB; the Atomiswave's 128 KB repeated through it), the MIE's firmware, the cartridge
    std::vector<uint8_t> bios;
    // With no BIOS file, its first 4 KB read as zeros, not FFs (game.cfg's bios_start = zeros: a game that goes through
    // a pointer still null, and takes FFs there for something. Not for all: Dead or Alive 2 waits for a word there to be set)
    bool biosStartZeros = false;
    Cartridge cart;
    bool Start(std::string &error);
    // Whether the work begun at load is done (the M2 cartridge's key: its search hurried meanwhile), so that no frame
    // waits for it: online play's first frame waits for this, the connection kept meanwhile (Netplay::Hold)
    bool StartupReady() {
        return cart.kind != Cartridge::Kind::M2 || cart.m2.KeyReady();
    }
    // The board started in C++ with the game's program loaded, without the BIOS (machine/boot.cpp); Start calls it
    // unless the BIOS is to boot (NAOMICOMP_BIOS_BOOT=1)
    bool BootNative(std::string &error);
    // The Atomiswave's (machine/boot.cpp: the program copied as the BIOS's loader does, the registers as it leaves them)
    bool BootAtomiswave(std::string &error);

    SH4 cpu;
    // The game's file reads in C++ (machine/files.h, docs/FILES.md)
    FileReads files;
    Mie mie;
    HleBios hleBios; // (the BIOS's part in the running game, in C++)
    Pvr pvr;
    Eeprom93C46 mainEeprom{true};
    std::vector<uint8_t> ram, soundRam, sram;
    Aica aica{soundRam};
    SoftRenderer renderer;
    // The frame as the games' graphics library hands it over (video/native_video.h), the renderers' input when its
    // routines are known; the PowerVR model's lists otherwise
    video::NativeVideo nativeVideo;
    // The video chip as the game sees it, in C++ (video/native_board.h: its registers, the TA's list ends, Kamui's
    // render-end wait). In the default path it stands in for the PowerVR model, whose TA, list storage and video memory
    // then do not run, and video memory is the native frame's. The model runs instead with NAOMICOMP_VIDEO_MODEL=1, and
    // with NAOMICOMP_VIDEO_SHADOW=1 (this part then runs beside it and is compared), and wherever the library's records
    // cannot give the frame (the BIOS's own screens): the two hand over at the start of a scene (UseBoard).
    video::NativeBoard videoBoard;
    bool BoardNative() const {
        return m_boardNative;
    }
    // Video memory and the frame's registers as the renderers and the display read them: the native frame's with the
    // native board, else the model's
    Pvr &Video() {
        return m_boardNative ? nativeVideo.state : pvr;
    }
    const Pvr &Video() const {
        return m_boardNative ? nativeVideo.state : pvr;
    }
    // The PVR's registers as the CPU sees them (the native board's, or the model's)
    const std::array<uint32_t, 0x2000 / 4> &PvrRegisters() const {
        return m_boardNative ? videoBoard.regs : pvr.regs;
    }
    // The picture the display shows now (the frame buffer FB_R_SOF1 points at)
    void ReadFrameBuffer(std::vector<uint32_t> &out, int &width, int &height) const;

    // Save states: everything that changes (the ROMs and translations are not part of it)
    void Serialize(class Archive &ar);
    // The board's registers and memories' hashes as text (checks: two boots compared by name)
    void Describe(FILE *out) const;

    // Runs one frame (to the start of the next vertical blank)
    void RunFrame();
    // Runs on from a frame's end until the game has started drawing its next picture (not one into a texture), or for
    // `most` CPU cycles (false: none started). The board is then in the middle of a frame: for a caller that puts it back
    bool RunToRender(uint64_t most);
    // Newest controls (Input latency; FreshControls, runtime/game.h): as each frame begins, the answer to the last poll of
    // the controls, which the game is about to read, is given the controls as they are now
    bool freshControls = false;
    // Slowdown: Off (the feature slowdown_off, ../docs/SLOWDOWN.md), set before each frame: a scene begun while it is on takes the
    // 4 ms of renderTimeFixed. The CPU's time stays the board's. Offered only in the games it was measured to help
    // (slowdown_off = yes in their game.cfg)
    static constexpr bool kHasSlowdownOff = true;
    bool slowdownOff = false;
    uint64_t frame = 0;
    // Main RAM for C++ that only reads it
    const uint8_t *RamRead(uint32_t address) const {
        return &ram[address & (SH4::kRamSize - 1)];
    }
    // Main RAM for C++ that writes it (the games' features, pokes): as RamAt, and its page marked written for rollback's
    // states (runtime/page_track.h). Whatever writes RAM other than through the CPU's writes or a DMA's NoteRamWrite
    // must come here, or a rollback can leave the write behind (NAOMICOMP_ROLLBACK_VERIFY finds such a page)
    uint8_t *RamWrite(uint32_t address, uint32_t length = 4) {
        cpu.ramPages.MarkRange(address & (SH4::kRamSize - 1), length);
        return &ram[address & (SH4::kRamSize - 1)];
    }
    // The large memories rollback's states copy a page at a time: main RAM, sound RAM and video memory (the board's,
    // and the native video's when it is on)
    std::vector<PageTrack> PageTracks();
    const uint64_t trackId = NewTrackId();
    // The picture of the frame just run (from the frame buffer the display reads), 0xAABBGGRR
    std::vector<uint32_t> picture;
    int pictureWidth = 640, pictureHeight = 480;

    // Bus
    uint64_t Read(uint32_t address, unsigned size) override;
    void Write(uint32_t address, uint64_t value, unsigned size) override;
    uint16_t Fetch(uint32_t address) override;
    uint32_t PortARead(uint32_t written) override;
    void PortAWrite(uint32_t value) override;

    // Drawing: a renderer of the frontend's (the GPU) instead of the software one; whether RunFrame reads the frame
    // buffer the display shows into `picture` (the frontend may show its own render instead)
    std::function<void(Pvr &)> onRender;
    // Before the scene onRender was given (Pvr::renderData) is replaced: a renderer that reads it after onRender returns
    // (the GPU's lists, made beside the game) is done with it when this returns
    std::function<void()> onReleaseScene;
    // The model viewer's (runtime/model.h): a picture's lists as they are about to be drawn, for it to give others in their
    // place (false: drawn as they are). The game's own are put back when the scene is let go (ReleaseScene)
    std::function<bool(const Pvr &, std::vector<uint32_t> &)> onScene;
    // Custom colors (runtime/colours.h): overlays the player's colors onto PVR palette RAM (regs[0x400..0x7FF]) only
    // while a frame is drawn, restored right after so nothing of the board's state changes (false: nothing changed)
    // The last two arguments are the original palette and an optional replacement list for drawing only.
    std::function<bool(Naomi &, Pvr &, const uint32_t *, std::vector<uint32_t> &)> onPalette;
    bool readPicture = true;
    // Whether a render into a texture (FB_W_SOF1's bit 24) is drawn by DrawSoft even with onRender set: a frontend whose
    // renderer keeps its pictures to itself (the GPU's) needs it in video memory, where the game's next scene reads it
    // as a texture (Virtua Tennis 2's replays)
    bool texturesByBoard = false;
    // The software renderer drawing `source` (the board's model or the native frame) into the frame buffers the display
    // reads, and into the native frame's video memory (what the game renders into a texture is there for both)
    void DrawSoft(Pvr &source);

    // Debugging: what was read or written that is not known
    bool logUnknown = true;

private:
    // --- Holly's system block registers (0x005F6800 - 0x005F7FFF), kept as words ---
    std::array<uint32_t, 0x800 / 4 * 4> m_sb{};
    uint32_t &SB(uint32_t address) {
        return m_sb[(address - 0x005F6800u) >> 2];
    }
    uint32_t m_istnrm = 0, m_isterr = 0, m_istextSources = 0;
    bool m_inCh2Dma = false; // (checks: the video census tells DMA from the CPU)
    void RaiseNormal(unsigned bit) {
        m_istnrm |= 1u << bit;
        m_istnrmBoard |= 1u << bit;
        UpdateInterrupts();
    }

    // --- the native board or the PowerVR model (video/native_board.h) ---
    bool m_boardNative = false;  // the native board in place of the model
    bool m_boardAllowed = false; // (not with NAOMICOMP_VIDEO_MODEL or NAOMICOMP_VIDEO_SHADOW)
    bool m_boardShadow = false;  // NAOMICOMP_VIDEO_SHADOW: the native board beside the model, compared
    bool m_boardLost = false;    // a render the library's records did not give: the model until they give one again
    void UseBoard(bool native);
    void ListInit();
    std::array<uint32_t, 0x2000 / 4> &PvrRegs() {
        return m_boardNative ? videoBoard.regs : pvr.regs;
    }
    Pvr &VideoMemory() {
        return m_boardNative ? nativeVideo.state : pvr;
    }
    // With the frame taken at the board (NativeVideo::fromBoard) while the model runs (the shadow, or the model's turn):
    // the native frame's own video memory, which the bus then writes beside the model's
    Pvr *BoardFrameBeside() {
        return nativeVideo.fromBoard && nativeVideo.installed && !m_boardNative ? &nativeVideo.state : nullptr;
    }
    // A 32-byte packet into the TA's polygon path: at once, or after the lists still being made on the Elan's thread (in
    // its place in the stream: TaLater), with its list end raised now as the TA would
    void TaInput(const uint32_t *packet);
    // A packet to the TA itself; its list end's bit (-1: none), raised unless `quiet` (TaInput raised it already)
    int TaPacket(const uint32_t *packet, bool fromDma, bool quiet);
    // The NAOMI 2's TA stream while the Elan's thread makes lists (machine/elan.h, SetLater): what is still to reach the
    // TA, in order (packets, and each list's place, with the polygon header it starts with), and the TA's place in the
    // stream once all of it has (which list is open, a 64-byte parameter's second half to come, the last header), kept
    // as the TA keeps it. TaCatchUp gives it all to the TA: before anything reads the TA's lists, or acts on them
    struct TaLater {
        uint32_t packet[8];
        bool list, fromDma;
        int bit; // (the list end raised for it)
    };
    std::vector<TaLater> m_taLater;
    Pvr::TaState m_taShape;
    bool m_taLaterOn = false;
    struct {
        uint64_t catchUps = 0, packets = 0, lists = 0, differ = 0;
        std::map<uint32_t, uint64_t> why;
    } m_taLaterStats;
    void TaCatchUpNow(uint32_t why);
    Pvr::TaState TaStateNow() const {
        return m_boardNative ? videoBoard.ta : pvr.GetTaState();
    }
    void RaiseListEnd(unsigned bit);
    // The shadow's comparisons: ISTNRM as the native board would have it (its own list ends, everything else as the
    // model's), checked at every change and every read; the PVR registers read; video memory read by the CPU
    uint32_t m_istnrmBoard = 0;
    struct BoardShadow {
        uint64_t interruptChanges = 0, interruptsDiffer = 0, listEnds = 0, listEndsDiffer = 0, registerReads = 0, registersDiffer = 0,
                 hollyReads = 0, hollyDiffer = 0, vramReads = 0, vramDiffer = 0, actionsDiffer = 0, toModel = 0, toBoard = 0, lostRenders = 0;
        unsigned reported = 0;
    } m_boardStats;
    void BoardReport(const char *fmt, ...);
    void BoardSummary() const;
    void UpdateInterrupts();
    uint32_t HollyRead(uint32_t address);
    void HollyWrite(uint32_t address, uint32_t value);

    // --- events: things that finish a little after they start ---
    struct Event {
        uint64_t at;
        int kind;
    };
    std::vector<Event> m_events;
    // How long each scene takes the PowerVR2 (render_time.h): nothing kept from one to the next
    RenderTime m_renderTime;
    enum EventKind { kMapleDone, kG1Done, kCh2Done, kPvrDmaDone, kG2Done, kRenderDone, kMapleTimeout, kRenderIspDone, kRenderVideoDone };
    void Schedule(uint64_t delay, int kind) {
        m_events.push_back({cpu.cycles + delay, kind});
    }
    // A scene's time worked out beside the game (RenderTime::Launch): its three events wait in their places with no time
    // (kUnknown) until it is known. The CPU runs to a stop only when none of them can come before it, so the game sees
    // what it would have with the time known at STARTRENDER
    static constexpr uint64_t kUnknown = UINT64_MAX;
    bool m_renderPending = false;
    bool m_pictureStarted = false; // (RunToRender's)
    uint64_t m_renderStart = 0, m_renderFrame = 0;
    unsigned m_renderLine = 0;
    uint64_t RenderBy(uint64_t stop);
    void RenderKnown();
    // (the scene's time known and the renderer done with it: before the parameters it reads are replaced)
    void ReleaseScene();
    std::vector<uint32_t> m_sceneKept; // (the game's lists while onScene's are drawn in their place, and whose)
    Pvr *m_sceneOf = nullptr;
    std::array<uint32_t, 1024> m_recolourLast{};
    uint32_t m_recolourGen = 0;
    void RunEvents();
    uint64_t NextEvent() const;

    // --- video timing ---
    unsigned m_line = 0;
    uint64_t m_lineStart = 0;
    uint64_t LineCycles() const;
    const std::array<uint32_t, 0x2000 / 4> &PvrRegs() const {
        return PvrRegisters();
    }
    unsigned LinesPerFrame() const;
    void StartLine();

    // --- maple ---
    void MapleStart();
    void MapleStep();
    uint32_t m_mapleAddress = 0, m_mapleDest = 0;
    uint32_t m_pollReply = 0; // where the last poll of the I/O board's controls is answered, 0 before one (RefreshControls)
    bool m_mapleLast = false, m_mapleWaiting = false, m_mapleBusy = false;
    static void MapleReply(void *self, const uint32_t *data, uint32_t words, bool partial);
    uint64_t m_mieTime = 0; // (the MIE's clock where the SH-4's cycle count was last turned into it)
    void RunMie();
    void RunLine(unsigned lines);
    void RefreshControls();

    // --- the cartridge's ROM board ---
    uint32_t m_romOffset = 0, m_dmaOffset = 0, m_dmaCount = 0;
    uint32_t m_pioAddress = 0;
    // --- the DIMM board's side of its link with the NAOMI (machine/dimm.cpp; only with cart.dimmFirmware) ---
    uint16_t m_dimmCommand = 0, m_dimmOffset = 0, m_dimmParameterLow = 0, m_dimmParameterHigh = 0;
    uint16_t DimmRead(uint32_t reg);
    void DimmWrite(uint32_t reg, uint16_t v);
    void DimmFrame(); // (each frame: the board's answers to the test requests the game leaves in RAM)
    void DimmBoot();  // (the words the board's startup leaves in RAM, as the BIOS hands over)
    M1Decoder m_m1;
    uint32_t m_dmaCursor = 0;
    uint32_t m_taPacket[8] = {};
    YuvConverter m_yuv; // (the TA's movie path)
    void YuvWrite(uint32_t word);
    unsigned m_taHave = 0;
    bool m_dmaReady = false; // (the board has set itself up for DMA_OFFSET; a write to it starts over)
    uint16_t RomBoardRead(uint32_t reg);
    void RomBoardWrite(uint32_t reg, uint16_t value);
    void G1Dma();
    void G1Store(uint32_t address, const uint8_t *data, uint32_t length);
    // The cart's bytes as the board's DMA reads them uncompressed (the DIMM's memory wraps round; 0xFF past the end)
    void ReadCart(uint32_t at, uint8_t *out, uint32_t length) const;
    // An M4 board deciphers what is read while ROM_OFFSET has this bit (the DMA's reads too)
    static constexpr uint32_t kM4Ciphered = 0x40000000u;
    static constexpr uint32_t kM2Stream = 0x4001FFFEu; // (an M2 board's ROM_OFFSET or DMA_OFFSET for the 315-5881's stream)
    bool Ciphered(uint32_t romOffset) const {
        return cart.kind == Cartridge::Kind::M4 && (romOffset & kM4Ciphered);
    }

    // --- the game's file reads in C++ (machine/files.cpp) ---
    bool InstallFiles();
    bool PlanFileRead(const FileReads::Routine &routine, FileReads::Expected &e);
    void ApplyFileRead(const FileReads::Expected &e);
    void CheckFileRead();
    void FileReport(const char *fmt, ...);
    void FilesSummary() const;
    static bool FileRead(SH4 &cpu, void *self);
    static bool FileReadEnd(SH4 &cpu, void *self);

    // --- the NAOMI 2's area 2: the Elan, and the registers of both boards at once (machine/elan.h) ---
    std::array<uint8_t, 0x3800> m_secondBoard{}; // (the second board's registers, 0x025F6800-0x025F9FFF)
    uint32_t m_istnrmSecond = 0, m_istnrmSeen = 0; // (its interrupt causes; the first board's as last seen)
    uint64_t Area2Read(uint32_t address, unsigned size);
    void Area2Write(uint32_t address, uint64_t value, unsigned size);
    void ElanTaPacket(const uint32_t *packet) override;
    bool ElanTaSecondHalf() const override;
    int ElanTaListType() const override;
    void ElanListEnd(unsigned bit) override;
    void ElanToVideo(uint32_t address, const uint8_t *data, uint32_t length) override;
    const uint8_t *ElanMainRam(uint32_t address, uint32_t length) override;
    uint32_t ElanDmaSource() const override;
    bool ElanListLater(const uint32_t *header, Pvr::TaState &start) override;

    // --- system bus DMA ---
    void Ch2Dma();
    void PvrDma();
    void G2Dma(unsigned channel);

    void RunAica();
    // The AICA run on a thread beside the game's (SoundBeside, naomi.cpp): the game's thread says how far it should
    // have run at each point RunAica would have run it, and whatever looks at the AICA or its RAM (the CPU's reads and
    // writes of either, Holly's interrupt registers, a state, the frame's end) first waits for it to get there
    // (SyncAica). Only while its interrupt line can reach the CPU at no level (AicaLineQuiet); then RunAica runs it
    // here, as before. The same sound, the same game.
    struct SoundBeside;
    std::unique_ptr<SoundBeside> m_sound;
    void SyncAica();
    bool AicaLineQuiet();

    // --- main board EEPROM on the SH-4's port A ---
    uint8_t *RamAt(uint32_t address);
    uint32_t m_unknownReported = 0;
    void Unknown(const char *what, uint32_t address, uint64_t value);
};

} // namespace naomicomp
