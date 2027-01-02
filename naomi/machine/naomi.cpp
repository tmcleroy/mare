// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "maple_keyboard.h"
#include "naomi.h"
#include "sound_beside.h"

#include <set>
#include <string>
#include <tuple>
#include <map>

#include "../runtime/state.h"

#include <algorithm>
#include <atomic>
#ifdef __linux__
#include <sched.h>
#endif
#ifdef __APPLE__
#include <pthread/qos.h>
#endif
#include <chrono>
#include <thread>
#include <cfenv>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

static void CountVideo(const char *kind, uint32_t pc, uint32_t pr, uint32_t detail);
static const bool s_videoCensus = getenv("NAOMICOMP_VIDEO_CENSUS") != nullptr; // (looked at here: a call for every write cost some 3% of a game)
static inline void VideoCensus(const char *kind, uint32_t pc, uint32_t pr, uint32_t detail = 0) {
    if (s_videoCensus) [[unlikely]] {
        CountVideo(kind, pc, pr, detail);
    }
}

namespace {
    // Holly's system block
    enum : uint32_t {
        SB_C2DSTAT = 0x005F6800,
        SB_C2DLEN = 0x005F6804,
        SB_C2DST = 0x005F6808,
        SB_SDSTAW = 0x005F6810,
        SB_LMMODE0 = 0x005F6884,
        SB_LMMODE1 = 0x005F6888,
        SB_FFST = 0x005F688C,
        SB_SFRES = 0x005F6890,
        SB_SBREV = 0x005F689C,
        SB_ISTNRM = 0x005F6900,
        SB_ISTEXT = 0x005F6904,
        SB_ISTERR = 0x005F6908,
        SB_IML2NRM = 0x005F6910,
        SB_IML2EXT = 0x005F6914,
        SB_IML2ERR = 0x005F6918,
        SB_IML4NRM = 0x005F6920,
        SB_IML4EXT = 0x005F6924,
        SB_IML4ERR = 0x005F6928,
        SB_IML6NRM = 0x005F6930,
        SB_IML6EXT = 0x005F6934,
        SB_IML6ERR = 0x005F6938,
        SB_MDSTAR = 0x005F6C04,
        SB_MDTSEL = 0x005F6C10,
        SB_MDEN = 0x005F6C14,
        SB_MDST = 0x005F6C18,
        SB_GDSTAR = 0x005F7404,
        SB_GDLEN = 0x005F7408,
        SB_GDDIR = 0x005F740C,
        SB_GDEN = 0x005F7414,
        SB_GDST = 0x005F7418,
        SB_ADSTAG = 0x005F7800,
        SB_PDSTAP = 0x005F7C00,
        SB_PDSTAR = 0x005F7C04,
        SB_PDLEN = 0x005F7C08,
        SB_PDDIR = 0x005F7C0C,
        SB_PDEN = 0x005F7C14,
        SB_PDST = 0x005F7C18,
    };
    // ISTNRM bits
    enum : unsigned {
        kVblankIn = 3,
        kVblankOut = 4,
        kHblank = 5,
        kPvrDma = 11,
        kMapleDma = 12,
        kG1Dma = 14,
        kG2Dma = 15,
        kCh2Dma = 19,
        kRenderVideo = 0,
        kYuvDone = 6,
        kRenderIsp = 1,
        kRenderTsp = 2,
    };
    // PVR registers
    enum : uint32_t {
        kSpgHblankInt = 0x0C8,
        kSpgVblankInt = 0x0CC,
        kSpgControl = 0x0D0,
        kSpgLoad = 0x0D8,
        kFbRCtrl = 0x044,
    };
    constexpr uint64_t kCpuClock = 200000000;
} // namespace

// (1, 2, 4 or 8 bytes: each a copy of known size, not a call to memcpy)
inline void CopySmall(void *to, const void *from, unsigned size) {
    switch (size) {
    case 1: std::memcpy(to, from, 1); break;
    case 2: std::memcpy(to, from, 2); break;
    case 4: std::memcpy(to, from, 4); break;
    case 8: std::memcpy(to, from, 8); break;
    default: std::memcpy(to, from, size); break;
    }
}

// The CPUs this process may run on (fewer than the machine's under taskset or a container's limits)
static unsigned CpusFree() {
#ifdef __linux__
    cpu_set_t set;
    if (sched_getaffinity(0, sizeof set, &set) == 0) {
        return static_cast<unsigned>(CPU_COUNT(&set));
    }
#endif
    return std::thread::hardware_concurrency();
}

struct Naomi::SoundBeside : SoundBesideOf<Aica> {
    using SoundBesideOf::SoundBesideOf;
};

Naomi::Naomi()
    : ram(SH4::kRamSize)
    , soundRam(0x800000)
    , sram(0x8000) {
    // (the library's STARTRENDER routine gives the native video its scene before the register write comes)
    nativeVideo.beforeScene = [this] { ReleaseScene(); };
    cpu.ram = ram.data();
    cpu.bus = this;
    mie.onReply = MapleReply;
    mie.replyContext = this;
    picture.assign(640 * 480, 0xFF000000u);
}

Naomi::~Naomi() {
    SyncAica();
    m_sound.reset();
    RenderKnown(); // (a renderer still reading the scene is the frontend's to wait for: it may be gone already)
    if (files.shadow || getenv("NAOMICOMP_FILES_STATS")) {
        FilesSummary();
    }
    if (m_boardShadow || getenv("NAOMICOMP_VIDEO_STATS")) {
        BoardSummary();
    }
    TaCatchUp(kCatchUpEnd);
    if (naomi2 && getenv("NAOMICOMP_ELAN_STATS")) {
        elan.PrintStats();
        fprintf(stderr, "elan: the TA caught up %llu times (%llu packets, %llu lists after; %llu not as kept):",
                static_cast<unsigned long long>(m_taLaterStats.catchUps), static_cast<unsigned long long>(m_taLaterStats.packets),
                static_cast<unsigned long long>(m_taLaterStats.lists), static_cast<unsigned long long>(m_taLaterStats.differ));
        for (const auto &[why, n] : m_taLaterStats.why) {
            fprintf(stderr, " %X x%llu", why, static_cast<unsigned long long>(n));
        }
        fprintf(stderr, "\n");
        fprintf(stderr, "elan: %llu interrupts taken; ISTNRM %08X ISTEXT %08X ISTERR %08X IML6 %08X/%08X/%08X IML4 %08X/%08X/%08X IML2 %08X/%08X/%08X\n",
                static_cast<unsigned long long>(hleBios.interrupts), m_istnrm, const_cast<Naomi *>(this)->HollyRead(SB_ISTEXT),
                m_isterr, m_sb[(SB_IML6NRM - 0x005F6800u) >> 2], m_sb[(SB_IML6EXT - 0x005F6800u) >> 2], m_sb[(SB_IML6ERR - 0x005F6800u) >> 2],
                m_sb[(SB_IML4NRM - 0x005F6800u) >> 2], m_sb[(SB_IML4EXT - 0x005F6800u) >> 2], m_sb[(SB_IML4ERR - 0x005F6800u) >> 2],
                m_sb[(SB_IML2NRM - 0x005F6800u) >> 2], m_sb[(SB_IML2EXT - 0x005F6800u) >> 2], m_sb[(SB_IML2ERR - 0x005F6800u) >> 2]);
    }
}

void Naomi::BoardReport(const char *fmt, ...) {
    if (m_boardStats.reported >= 20) {
        return;
    }
    m_boardStats.reported++;
    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "video board shadow (frame %llu, cycle %llu): ", static_cast<unsigned long long>(frame), static_cast<unsigned long long>(cpu.cycles));
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    va_end(args);
}

void Naomi::BoardSummary() const {
    const BoardShadow &s = m_boardStats;
    auto u = [](uint64_t v) { return static_cast<unsigned long long>(v); };
    fprintf(stderr,
            "video board: %s; interrupt state changes compared %llu, differ %llu; list ends %llu, differ %llu; PVR register reads %llu, "
            "differ %llu; ISTNRM reads %llu, differ %llu; register writes setting off something else %llu; video memory reads by the CPU %llu, "
            "differ %llu; to the model %llu times, to the native board %llu; renders the records missed with the native board %llu; "
            "render-end wait in C++ %llu times for %llu iterations\n",
            m_boardNative ? "native" : "model", u(s.interruptChanges), u(s.interruptsDiffer), u(s.listEnds), u(s.listEndsDiffer), u(s.registerReads),
            u(s.registersDiffer), u(s.hollyReads), u(s.hollyDiffer), u(s.actionsDiffer), u(s.vramReads), u(s.vramDiffer), u(s.toModel), u(s.toBoard),
            u(s.lostRenders), u(videoBoard.waitCalls), u(videoBoard.waitIterations));
}

bool Naomi::Start(std::string &error) {
    // (the board boots in C++ unless the BIOS is to: NAOMICOMP_BIOS_BOOT=1, for checks)
    const bool biosBoots = getenv("NAOMICOMP_BIOS_BOOT") != nullptr;
    if (biosBoots && bios.size() != 0x200000) {
        error = "the BIOS is missing";
        return false;
    }
    cpu.SetSR(0x700000F0);
    cpu.SetFPSCR(0x00040001);
    // (the BIOS's interrupt entry in C++ once the game runs; its own code for checks: NAOMICOMP_BIOS_KERNEL=1)
    if (!getenv("NAOMICOMP_BIOS_KERNEL") && !atomiswave) {
        hleBios.Install(cpu);
    }
    cpu.VBR = 0;
    cpu.PC = 0xA0000000;
    if (naomi2) {
        elan.Power();
    }
    cpu.serial = hasCardReader ? &cardReader : nullptr;
    mie.Reset();
    SyncAica();
    aica.Reset();
    cart.aw.Reset();
    awIo = AwIo{};
    m_line = 0;
    m_lineStart = 0;
    // (the native board in place of the PowerVR model unless the model is asked for, or is checked against)
    m_boardShadow = getenv("NAOMICOMP_VIDEO_SHADOW") != nullptr;
    // (the Elan's lists made on a thread of its own, unless asked not to, or traced, or the shadow checks the board)
    m_taLater.clear();
    m_taLaterOn = naomi2 && !getenv("NAOMICOMP_ELAN_NOW") && !getenv("NAOMICOMP_TRACE_LISTS") && !m_boardShadow;
    elan.SetLater(m_taLaterOn);
    // (the AICA on a thread beside the game's when there are cores enough, unless asked not to)
    if (!m_sound && !getenv("NAOMICOMP_SOUND_NOW") && CpusFree() >= 8) {
        m_sound = std::make_unique<SoundBeside>(aica);
    } else if (m_sound) {
        m_sound->Restart();
    }
    // (the render's time worked out on a few threads when there are cores enough: the same time on any number)
    if (const char *n = getenv("NAOMICOMP_RENDER_TIME_THREADS")) {
        m_renderTime.threads = static_cast<unsigned>(std::max(0, atoi(n)));
    } else {
        const unsigned cores = std::thread::hardware_concurrency();
        m_renderTime.threads = cores >= 8 ? 3 : cores >= 4 ? 1 : 0;
    }
    m_boardAllowed = !getenv("NAOMICOMP_VIDEO_MODEL") && !m_boardShadow;
    if (!biosBoots && atomiswave) {
        // (the Atomiswave in C++ from the BIOS's jump to the game: machine/boot.cpp)
        if (!BootAtomiswave(error)) {
            return false;
        }
        nativeVideo.Install(cpu, pvr);
    } else if (!biosBoots) {
        if (!BootNative(error)) {
            return false;
        }
        nativeVideo.Install(cpu, pvr);
        InstallFiles();
    }
    videoBoard.regs = pvr.regs;
    videoBoard.ta = pvr.GetTaState();
    m_istnrmBoard = m_istnrm;
    if (nativeVideo.installed && m_boardAllowed) {
        videoBoard.InstallWait(cpu, nativeVideo.config);
        UseBoard(true);
    }
    return true;
}

// The native board and the model take turns at the start of a scene (a TA list init), each handing the other the
// registers, where the TA is in its stream, and video memory
void Naomi::UseBoard(bool native) {
    if (native == m_boardNative) {
        return;
    }
    Pvr &frame = nativeVideo.state;
    if (native) {
        videoBoard.regs = pvr.regs;
        videoBoard.ta = pvr.GetTaState();
        frame.vram = pvr.vram;
        nativeVideo.SetBoard(videoBoard.regs, frame.vram);
        m_boardStats.toBoard++;
    } else {
        pvr.regs = videoBoard.regs;
        pvr.SetTaState(videoBoard.ta);
        pvr.vram = frame.vram;
        for (uint32_t &g : pvr.pageGen) {
            g++;
        }
        pvr.paletteGen++;
        nativeVideo.SetBoard(pvr.regs, pvr.vram);
        m_boardStats.toModel++;
    }
    for (uint32_t &g : frame.pageGen) {
        g++;
    }
    frame.paletteGen++;
    nativeVideo.boardMemory = native;
    m_boardNative = native;
}

// A TA list init reached the board: the native board goes on while the library's records announce each scene (and
// gave the last render), and the model takes over at a scene they did not announce (the BIOS's own screens, after the
// operator's test switch) or after a render they did not give, until they give one again
void Naomi::ListInit() {
    const bool announced = nativeVideo.TakeListInit();
    if (!m_boardAllowed || !nativeVideo.installed) {
        return;
    }
    if (m_boardNative && (!announced || m_boardLost)) {
        UseBoard(false);
        pvr.TaReset(); // (the model's list for this scene, from here)
    } else if (!m_boardNative && announced && !m_boardLost) {
        UseBoard(true);
    }
}

void Naomi::DrawSoft(Pvr &source) {
    // (with the model running, the native frame's video memory and the model's are both kept: a picture the game
    // renders into a texture goes into both)
    Pvr *mirror = nullptr;
    if (nativeVideo.installed && !m_boardNative) {
        mirror = &source == &pvr ? &nativeVideo.state : &pvr;
    }
    // (a check, tools/check_kept_tiles.sh: a picture for a texture drawn whole first, then only what is kept of it)
    static const bool twice = getenv("NAOMICOMP_TEXTURE_BOTH") != nullptr;
    if (twice && (source.regs[0x060 >> 2] & 0x01000000u)) {
        static struct Counted {
            unsigned long long pictures = 0, others = 0;
            ~Counted() {
                fprintf(stderr, "pictures for textures: %llu, %llu with other bytes than the whole ones\n", pictures, others);
            }
        } counted;
        const std::vector<uint8_t> before = source.vram;
        renderer.allTiles = true;
        renderer.Render(source);
        renderer.allTiles = false;
        const std::vector<uint8_t> whole = source.vram;
        source.vram = before;
        source.Touch(0, Pvr::kVramSize);
        renderer.Render(source, mirror);
        counted.pictures++;
        if (source.vram != whole && counted.others++ < 5) {
            fprintf(stderr, "OTHER BYTES: the picture for a texture at frame %llu\n", static_cast<unsigned long long>(frame));
        }
        return;
    }
    renderer.Render(source, mirror);
}

void Naomi::ReadFrameBuffer(std::vector<uint32_t> &out, int &width, int &height) const {
    if (m_boardNative) {
        Pvr::ReadFrameBufferRows(videoBoard.regs, nativeVideo.state.vram, out, width, height, 0, 1 << 30);
    } else {
        pvr.ReadFrameBuffer(out, width, height);
    }
}

// ---------------------------------------------------------------------------------------------------------
// Running

uint64_t Naomi::LineCycles() const {
    const uint32_t load = PvrRegs()[kSpgLoad >> 2];
    const uint64_t pixels = (load & 0x3FF) + 1;
    const bool fullClock = PvrRegs()[kFbRCtrl >> 2] & (1u << 23);
    const uint64_t pixelClock = fullClock ? 27000000 : 13500000;
    return std::max<uint64_t>(pixels * kCpuClock / pixelClock, 1000);
}

unsigned Naomi::LinesPerFrame() const {
    const unsigned lines = ((PvrRegs()[kSpgLoad >> 2] >> 16) & 0x3FF) + 1;
    return std::max(lines, 100u);
}

void Naomi::StartLine() {
    const uint32_t vblankInt = PvrRegs()[kSpgVblankInt >> 2];
    const unsigned vblankIn = vblankInt & 0x3FF, vblankOut = (vblankInt >> 16) & 0x3FF;
    if (m_line == vblankIn) {
        RaiseNormal(kVblankIn);
        // (the maple bus can start its DMA on the vertical blank)
        if ((SB(SB_MDTSEL) & 1) && (SB(SB_MDEN) & 1) && !m_mapleBusy) {
            MapleStart();
        }
    }
    if (m_line == vblankOut) {
        RaiseNormal(kVblankOut);
    }
    const uint32_t hblankInt = PvrRegs()[kSpgHblankInt >> 2];
    const unsigned mode = (hblankInt >> 12) & 3, compare = hblankInt & 0x3FF;
    if ((mode == 0 && m_line == compare) || (mode == 1 && compare && m_line % compare == 0) || mode == 2) {
        RaiseNormal(kHblank);
    }
}

void Naomi::RunLine(unsigned lines) {
    const uint64_t end = m_lineStart + LineCycles();
    while (cpu.cycles < end) {
        uint64_t stop = std::min(end, NextEvent());
        if (m_renderPending) {
            stop = RenderBy(stop);
        }
        cpu.Run(stop);
        RunMie();
        RunAica();
        RunEvents();
    }
    m_lineStart = end;
    m_line = (m_line + 1) % lines;
    StartLine();
}

bool Naomi::RunToRender(uint64_t most) {
    m_pictureStarted = false;
    const unsigned lines = LinesPerFrame();
    for (const uint64_t until = cpu.cycles + most; !m_pictureStarted && cpu.cycles < until;) {
        RunLine(lines);
    }
    return m_pictureStarted;
}

void Naomi::RefreshControls() {
    if (m_mapleBusy || !m_pollReply) {
        return; // (a poll is not answered yet: it will have them)
    }
    // (where the game had the last poll of the I/O board answered, still in RAM. Not always in the last list of requests it
    // sent: Capcom vs. SNK 2 and Cannon Spike look at the controller ports after the poll)
    uint32_t reply[64];
    if ((m_pollReply & (SH4::kRamSize - 1)) + sizeof reply > SH4::kRamSize) {
        return;
    }
    std::memcpy(reply, RamAt(m_pollReply), sizeof reply);
    if (const uint32_t words = mie.Refresh(reply, static_cast<uint32_t>(std::size(reply)))) {
        std::memcpy(RamAt(m_pollReply), reply, words * 4);
        cpu.NoteRamWrite(m_pollReply, words * 4);
    }
}

void Naomi::RunFrame() {
    if (freshControls) {
        RefreshControls();
    }
    if (cart.dimmFirmware) {
        DimmFrame();
    }
    if (atomiswave) {
        awIo.Frame(mie.inputs);
    }
    // (with the BIOS booting, the game's file routines are looked for once a frame until its program is in RAM)
    if (!files.installed && !files.registers && !files.config.empty() && (frame & 15) == 0) {
        InstallFiles();
    }
    const unsigned lines = LinesPerFrame();
    const unsigned vblankIn = PvrRegs()[kSpgVblankInt >> 2] & 0x3FF;
    // A frame here runs from one vertical blank to the next
    do {
        RunLine(lines);
        if (readPicture) {
            // (the display scans the frame buffer out a line at a time between the vertical blanks: the picture's
            // rows are read as their lines come round, so a buffer cleared and redrawn within the frame shows as
            // the screen would show it, not as it happened to be at the blank)
            const unsigned vblankOut = (PvrRegs()[kSpgVblankInt >> 2] >> 16) & 0x3FF;
            const unsigned active = (vblankIn + lines - vblankOut) % lines;
            const unsigned into = (m_line + lines - vblankOut) % lines;
            if (active && into < active && pictureHeight > 0) {
                const int from = static_cast<int>(into * static_cast<unsigned>(pictureHeight) / active);
                const int to = static_cast<int>((into + 1) * static_cast<unsigned>(pictureHeight) / active);
                if (to > from) {
                    Pvr::ReadFrameBufferRows(PvrRegs(), VideoMemory().vram, picture, pictureWidth, pictureHeight, from, to);
                }
            }
        }
    } while (m_line != vblankIn);
    if (readPicture && pictureHeight <= 0) {
        ReadFrameBuffer(picture, pictureWidth, pictureHeight);
    }
    SyncAica(); // (outside a frame the AICA is the caller's)
    frame++;
}

void Naomi::RunMie() {
    const uint64_t target = cpu.cycles * Mie::kClock / kCpuClock;
    mie.Run(target);
}

uint64_t Naomi::NextEvent() const {
    uint64_t next = UINT64_MAX;
    for (const Event &e : m_events) {
        next = std::min(next, e.at);
    }
    // (the MIE is kept within a short time of the CPU while maple traffic is going)
    if (m_mapleBusy) {
        next = std::min(next, cpu.cycles + 2000);
    }
    return next;
}

uint64_t Naomi::RenderBy(uint64_t stop) {
    // (the scene's interrupts come at 2 CPU cycles a chip clock from STARTRENDER: none before the stop if the soonest
    // is at least this far)
    const uint64_t clocks = stop > m_renderStart ? (stop - m_renderStart + 1) / 2 : 0;
    if (!m_renderTime.Known(clocks)) {
        return stop;
    }
    RenderKnown();
    return std::min(stop, NextEvent());
}

void Naomi::ReleaseScene() {
    RenderKnown();
    if (onReleaseScene) {
        onReleaseScene();
    }
    if (m_sceneOf) {
        m_sceneOf->renderData.swap(m_sceneKept);
        m_sceneOf = nullptr;
    }
}

void Naomi::RenderKnown() {
    if (!m_renderPending) {
        return;
    }
    m_renderPending = false;
    const RenderTime::Result time = m_renderTime.Collect();
    for (Event &e : m_events) {
        if (e.at != kUnknown) {
            continue;
        }
        e.at = m_renderStart + 2 * (e.kind == kRenderIspDone ? time.isp : e.kind == kRenderVideoDone ? time.video : time.tsp);
    }
    if (static const bool trace = getenv("NAOMICOMP_TRACE_RENDER") != nullptr; trace) {
        fprintf(stderr, "render: f%llu line %u, %llu us (ISP %llu, TSP %llu, write-out %llu of work), %zu triangles\n",
                static_cast<unsigned long long>(m_renderFrame), m_renderLine, static_cast<unsigned long long>(time.tsp / 100),
                static_cast<unsigned long long>(m_renderTime.sumIsp / 100), static_cast<unsigned long long>(m_renderTime.sumTsp / 100),
                static_cast<unsigned long long>(m_renderTime.sumWrite / 100), m_renderTime.prims.size());
    }
}

void Naomi::RunEvents() {
    for (size_t i = 0; i < m_events.size();) {
        if (m_events[i].at > cpu.cycles) {
            i++;
            continue;
        }
        const int kind = m_events[i].kind;
        m_events.erase(m_events.begin() + static_cast<long>(i));
        switch (kind) {
        case kMapleDone:
            SB(SB_MDST) = 0;
            m_mapleBusy = false;
            RaiseNormal(kMapleDma);
            break;
        case kMapleTimeout:
            if (m_mapleWaiting) {
                m_mapleWaiting = false;
                const uint32_t none = 0xFFFFFFFFu;
                std::memcpy(RamAt(m_mapleDest), &none, 4);
                cpu.NoteRamWrite(m_mapleDest, 4);
                MapleStep();
            }
            break;
        case kG1Done:
            SB(SB_GDST) = 0;
            RaiseNormal(kG1Dma);
            break;
        case kCh2Done:
            SB(SB_C2DST) = 0;
            RaiseNormal(kCh2Dma);
            break;
        case kPvrDmaDone:
            SB(SB_PDST) = 0;
            RaiseNormal(kPvrDma);
            break;
        case kG2Done: RaiseNormal(kG2Dma); break;
        case kRenderDone:
            m_istnrmBoard |= 1u << kRenderTsp;
            RaiseNormal(kRenderTsp);
            break;
        case kRenderIspDone:
            m_istnrmBoard |= 1u << kRenderIsp;
            RaiseNormal(kRenderIsp);
            break;
        case kRenderVideoDone:
            m_istnrmBoard |= 1u << kRenderVideo;
            RaiseNormal(kRenderVideo);
            break;
        default: break;
        }
        i = 0;
    }
}

// ---------------------------------------------------------------------------------------------------------
// Interrupts: the system block's three status registers against the masks for levels 2, 4 and 6, which come to the
// SH-4 as IRL levels 13, 11 and 9

void Naomi::UpdateInterrupts() {
    if (naomi2) {
        // (the NAOMI 2's second board draws the same lists: its causes are the first's, latched until its own
        // acknowledge)
        m_istnrmSecond |= m_istnrm & ~m_istnrmSeen;
        m_istnrmSeen = m_istnrm;
    }
    if (m_boardShadow) {
        // (the shadow: the causes pending as the native board's list ends would have them, at every change)
        m_boardStats.interruptChanges++;
        if ((m_istnrm ^ m_istnrmBoard) & 0x3FFFFFu) {
            m_boardStats.interruptsDiffer++;
            BoardReport("ISTNRM: model %08X, native board %08X", m_istnrm, m_istnrmBoard);
            m_istnrmBoard = m_istnrm;
        }
    }
    uint32_t nrm = m_istnrm & 0x3FFFFFu;
    const uint32_t ext = m_istextSources, err = m_isterr;
    if (ext) {
        nrm |= 1u << 30;
    }
    if (err) {
        nrm |= 1u << 31;
    }
    auto pending = [&](uint32_t mNrm, uint32_t mExt, uint32_t mErr) {
        return (nrm & SB(mNrm)) || (ext & SB(mExt)) || (err & SB(mErr));
    };
    if (pending(SB_IML6NRM, SB_IML6EXT, SB_IML6ERR)) {
        cpu.SetIrl(0x320, 6);
    } else if (pending(SB_IML4NRM, SB_IML4EXT, SB_IML4ERR)) {
        cpu.SetIrl(0x360, 4);
    } else if (pending(SB_IML2NRM, SB_IML2EXT, SB_IML2ERR)) {
        cpu.SetIrl(0x3A0, 2);
    } else {
        cpu.SetIrl(0, 0);
    }
}

// ---------------------------------------------------------------------------------------------------------
// Memory map (physical addresses, the low 29 bits)

uint8_t *Naomi::RamAt(uint32_t address) {
    return &ram[address & (SH4::kRamSize - 1)];
}

std::vector<PageTrack> Naomi::PageTracks() {
    std::vector<PageTrack> tracks;
    tracks.push_back({ram.data(), ram.size(), cpu.ramPages.gen.data(), &cpu.ramPages, trackId | 1});
    tracks.push_back({soundRam.data(), soundRam.size(), aica.ramPages.gen.data(), &aica.ramPages, trackId | 2});
    if (naomi2 && !elan.ram.empty()) {
        tracks.push_back({elan.ram.data(), elan.ram.size(), elan.ramPages.gen.data(), &elan.ramPages, trackId | 6});
    }
    // (video memory's counts are its own, moved on by every write for the renderers' texture caches)
    for (auto [memory, id] : {std::pair{&pvr, 3}, std::pair{&nativeVideo.state, 4}}) {
        if (!memory->vram.empty() && memory->vram.size() == memory->pageGen.size() << 12) {
            tracks.push_back({memory->vram.data(), memory->vram.size(), memory->pageGen.data(), nullptr, trackId | static_cast<uint64_t>(id)});
        }
    }
    return tracks;
}

void Naomi::Unknown(const char *what, uint32_t address, uint64_t value) {
    if (logUnknown && m_unknownReported < 400) {
        m_unknownReported++;
        fprintf(stderr, "naomi: %s %08X = %llX (pc %08X)\n", what, address, static_cast<unsigned long long>(value), cpu.PC);
    }
}

uint16_t Naomi::Fetch(uint32_t a) {
    if (a < 0x00200000u && bios.empty()) {
        Unknown("fetch from the BIOS (none loaded)", a, 0);
        return 0x0009; // (nop)
    }
    if (a < 0x00200000u) {
        uint16_t v;
        std::memcpy(&v, &bios[a], 2);
        return v;
    }
    return static_cast<uint16_t>(Read(a, 2));
}

uint64_t Naomi::Read(uint32_t a, unsigned size) {
    a &= 0x1FFFFFFFu;
    const unsigned area = a >> 26;
    if (area == 0) {
        if (naomi2 && a >= 0x025F6800u && a < 0x025FA000u) {
            // (the NAOMI 2's second board: it draws what the first does, so its PowerVR2's registers read as the
            // first's, and its interrupt causes are the first's since its own acknowledge; the rest are its own)
            const uint32_t at = a & ~3u;
            uint32_t v = 0;
            if (at >= 0x025F8000u) {
                v = static_cast<uint32_t>(Read(at - 0x02000000u, 4));
            } else if (at == 0x025F6900u) {
                v = (m_istnrmSecond & 0x3FFFFFu) | (HollyRead(SB_ISTNRM) & 0xC0000000u);
            } else if (at == 0x025F6904u || at == 0x025F6908u) {
                v = HollyRead(at - 0x02000000u);
            } else {
                std::memcpy(&v, &m_secondBoard[at - 0x025F6800u], 4);
            }
            return v >> ((a & 3) * 8);
        }
        if (a >= 0x02000000u) {
            a &= 0x01FFFFFFu;
            if (a < 0x00200000u) {
                return 0;
            }
        }
        if (a < 0x00200000u) {
            uint64_t v = 0;
            if (bios.empty()) {
                // (no BIOS file: the Atomiswave's flash reads as erased. The games read the upper half, the operator's
                // settings, where the dumps are erased too; its code is never read)
                // The words of Sammy's BIOS the games are seen to read (Fist of the North Star reads fields through
                // pointers still null in its first frames, and so the BIOS's code at 0-0x10F): as the BIOS has them
                // (all of them over the attract loop and long random games, listed with NAOMICOMP_BIOS_READS=1)
                static constexpr uint16_t kBiosWords[][2] = {{0x000, 0xD20D}, {0x002, 0xD00E}, {0x00C, 0xD10D}, {0x010, 0x0009},
                                                             {0x0E0, 0x5019}, {0x0E2, 0xD219}, {0x10C, 0x2202}, {0x10E, 0xD20D}};
                if (atomiswave && (a & 0x1FFFF) < 0x10000) {
                    uint64_t v = 0;
                    bool known = true;
                    for (unsigned i = 0; i < size; i += 2) {
                        const uint32_t at = (a + i) & 0x1FFFE;
                        uint16_t w = 0xFFFF;
                        known = false;
                        for (const auto &[where, word] : kBiosWords) {
                            if (where == at) {
                                w = word;
                                known = true;
                            }
                        }
                        v |= static_cast<uint64_t>(w) << (8 * i);
                    }
                    if (size == 1) {
                        v = (v >> (8 * (a & 1))) & 0xFF;
                    }
                    if (!known) {
                        Unknown("read from the BIOS (none loaded)", a, 0);
                    }
                    return v;
                }
                // The BIOS's name for itself, at 0x1FFD00 in every release of it. NL's nlaCheckReleaseBootROM compares
                // these 112 bytes with its own copy, and Capcom vs. SNK 2 stops at "THIS BOOT ROM IS NOT A REGULAR ROM"
                // when they differ
                static constexpr char kBootRomName[] = "COPYRIGHT (C)SEGA ENTERPRISES,LTD.\0"
                                                       "1998 All rights reserved by SEGA ENTERPRISES,LTD.\0"
                                                       "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF"
                                                       "NAOMI BOOT ROM\0";
                static_assert(sizeof(kBootRomName) == 112);
                if (!atomiswave && a >= 0x001FFD00u && a + size <= 0x001FFD00u + sizeof(kBootRomName)) {
                    std::memcpy(&v, &kBootRomName[a - 0x001FFD00u], size);
                    return v;
                }
                if (!atomiswave) {
                    Unknown("read from the BIOS (none loaded)", a, 0);
                    if (biosStartZeros && a < 0x1000u) {
                        return 0;
                    }
                }
                return size == 8 ? ~0ull : (1ull << (8 * size)) - 1;
            }
            std::memcpy(&v, &bios[a], size);
            static const bool census = getenv("NAOMICOMP_BIOS_READS") != nullptr;
            if (census && atomiswave && (a & 0x1FFFF) < 0x10000 && (cpu.PC & 0x1FFFFFFFu) >= 0x0C000000u) {
                // (checks: the BIOS's code the game reads as data, by address, size and value, once each)
                static std::set<uint64_t> seen;
                if (seen.insert((static_cast<uint64_t>(a) << 8) | size).second) {
                    fprintf(stderr, "bios read %05X size %u = %llX (pc %08X)\n", a, size, static_cast<unsigned long long>(v), cpu.PC);
                }
            }
            return v;
        }
        if (a < 0x00400000u) {
            uint64_t v = 0;
            std::memcpy(&v, &sram[a & (sram.size() - 1)], size);
            return v;
        }
        if (a >= 0x005F7000u && a < 0x005F7100u) {
            return atomiswave ? cart.aw.Read(a & 0xFF) : RomBoardRead(a & 0xFF);
        }
        if (a >= 0x005F6800u && a < 0x005F8000u) {
            return HollyRead(a & ~3u) >> ((a & 3) * 8);
        }
        if (a >= 0x005F8000u && a < 0x005FA000u) {
            const uint32_t vblankIn = PvrRegs()[kSpgVblankInt >> 2] & 0x3FF, vblankOut = (PvrRegs()[kSpgVblankInt >> 2] >> 16) & 0x3FF;
            const bool inVblank = vblankIn > vblankOut ? (m_line >= vblankIn || m_line < vblankOut) : (m_line >= vblankIn && m_line < vblankOut);
            if (m_boardNative) {
                return videoBoard.Read(a & 0x1FFF, m_line, inVblank);
            }
            const uint32_t v = pvr.ReadRegister(a & 0x1FFF, m_line, inVblank);
            if (m_boardShadow) {
                m_boardStats.registerReads++;
                if (const uint32_t b = videoBoard.Read(a & 0x1FFF, m_line, inVblank); b != v) {
                    m_boardStats.registersDiffer++;
                    BoardReport("PVR register %03X read: model %08X, native board %08X", a & 0x1FFC, v, b);
                }
            }
            return v;
        }
        if (a >= 0x00600000u && a < 0x00600800u) {
            return atomiswave ? awIo.Read(a & 0x7FC) : 0;
        }
        if (a >= 0x00700000u && a < 0x00708000u) {
            SyncAica();
            return aica.ReadRegister(a & 0x7FFF, size);
        }
        if (a >= 0x00710000u && a < 0x00710010u) {
            // The AICA's clock: seconds since 1950 in two halves; a fixed time (2000-01-01) for now
            const uint32_t seconds = 0x5BFA7880u;
            return (a & 4) ? (seconds & 0xFFFF) : (seconds >> 16);
        }
        if (a >= 0x00800000u && a < 0x01000000u) {
            uint64_t v = 0;
            SyncAica();
            CopySmall(&v, &soundRam[a & 0x7FFFFF], size);
            aica.CpuRead(a & 0x7FFFFF, size); // (the AICA keeps the last half it read, which its DSP can see)
            return v;
        }
        if (a >= 0x01000000u) {
            // The G2 bus's external devices (a multi-board link, a comm board): none. A 16-bit bus left floating
            // reads as the top of the address.
            const uint64_t floating = a >> 16;
            return size == 4 ? floating | (floating << 16) : floating;
        }
        Unknown("read", a, 0);
        return 0;
    }
    if (area == 1) {
        auto read = [&](const std::vector<uint8_t> &vram) {
            uint64_t v = 0;
            if (a & 0x01000000u) {
                for (unsigned i = 0; i < size; i++) {
                    const uint32_t o = (a + i) & 0xFFFFFF;
                    v |= static_cast<uint64_t>(vram[Pvr::Map32(o) + (o & 3)]) << (8 * i);
                }
            } else {
                CopySmall(&v, &vram[a & 0xFFFFFF], size);
            }
            return v;
        };
        const uint64_t v = read(VideoMemory().vram);
        if (m_boardShadow && nativeVideo.installed) {
            // (the shadow: the native frame's video memory, as the library's records keep it)
            m_boardStats.vramReads++;
            if (const uint64_t n = read(nativeVideo.state.vram); n != v) {
                m_boardStats.vramDiffer++;
                BoardReport("video memory read at %08X: model %llX, native frame %llX", a, static_cast<unsigned long long>(v), static_cast<unsigned long long>(n));
            }
        }
        return v;
    }
    if (area == 3) {
        uint64_t v = 0;
        std::memcpy(&v, RamAt(a), size);
        return v;
    }
    if (area == 2 && naomi2) {
        return Area2Read(a, size);
    }
    Unknown("read", a, 0);
    return 0;
}

void Naomi::Write(uint32_t a, uint64_t v, unsigned size) {
    a &= 0x1FFFFFFFu;
    const unsigned area = a >> 26;
    if (area == 0) {
        if (naomi2 && a >= 0x025F6800u && a < 0x025FA000u) {
            // (the second board's registers: kept, not acted on, the first board drawing the whole picture; its
            // interrupt causes acknowledged)
            const uint32_t w = static_cast<uint32_t>(v);
            if ((a & ~3u) == 0x025F6900u) {
                m_istnrmSecond &= ~w;
            }
            std::memcpy(&m_secondBoard[(a - 0x025F6800u) & ~3u], &w, 4);
            return;
        }
        if (a >= 0x02000000u) {
            a &= 0x01FFFFFFu;
        }
        if (a < 0x00200000u) {
            return; // (the BIOS ROM)
        }
        if (a < 0x00400000u) {
            std::memcpy(&sram[a & (sram.size() - 1)], &v, size);
            return;
        }
        if (a >= 0x005F7000u && a < 0x005F7100u) {
            if (atomiswave) {
                if (getenv("NAOMICOMP_TRACE_CART")) {
                    fprintf(stderr, "cart: f%llu write %02X = %04X (pc %08X pr %08X)\n", (unsigned long long)frame, a & 0xFF, static_cast<unsigned>(v & 0xFFFF), cpu.PC, cpu.PR);
                }
                cart.aw.Write(a & 0xFF, static_cast<uint16_t>(v));
                return;
            }
            RomBoardWrite(a & 0xFF, static_cast<uint16_t>(v));
            return;
        }
        if (a >= 0x005F6800u && a < 0x005F8000u) {
            HollyWrite(a & ~3u, static_cast<uint32_t>(v));
            return;
        }
        if (a >= 0x005F8000u && a < 0x005FA000u) {
            // (the TA's lists are read or changed only by these: the render's start, a list init, a list continued; the
            // registers are never read from the lists, nor the lists from the registers but here)
            if (const uint32_t r = a & 0x1FFC; r == 0x014 || r == 0x144 || r == 0x160) {
                TaCatchUp(r);
            }
            VideoCensus("PVR register writes", cpu.PC, cpu.PR, a & 0x1FFF);
            if (nativeVideo.fromBoard && nativeVideo.installed) {
                // (the frame's records taken here, before the board acts on the write: as a library's register write
                // routine is recorded before its own store)
                nativeVideo.BoardRegister(a & 0x1FFF, static_cast<uint32_t>(v));
            }
            static const bool tracePvr = getenv("NAOMICOMP_TRACE_ELAN") != nullptr;
            if (naomi2 && tracePvr) {
                const uint32_t r = a & 0x1FFC;
                if (r < 0x1000) {
                    fprintf(stderr, "pvr: f%llu %03X = %08X (pc %08X; lists at 0: %zu words, at 400000: %zu, board %d)\n", (unsigned long long)frame, r,
                            static_cast<uint32_t>(v), cpu.PC, pvr.taLists[0].size(), pvr.taLists[0x400000].size(), m_boardNative);
                }
            }
            // (NAOMICOMP_TA_DUMP=FRAME: that frame's render's TA words to ta_dump.bin, on the model)
            if (static const char *dumpTa = getenv("NAOMICOMP_TA_DUMP"); dumpTa && (a & 0x1FFC) == 0x014 && !m_boardNative &&
                                                                        frame == strtoull(dumpTa, nullptr, 0)) {
                const std::vector<uint32_t> &w = pvr.taLists[pvr.Reg(0x020) & 0x00F00000u];
                if (FILE *f = fopen("ta_dump.bin", "wb")) {
                    fwrite(w.data(), 4, w.size(), f);
                    fclose(f);
                }
            }
            if ((a & 0x1FFC) == 0x014) {
                ReleaseScene(); // (the scene before's parameters are replaced)
            }
            Pvr::Action action;
            if (m_boardNative) {
                action = videoBoard.Write(a & 0x1FFF, static_cast<uint32_t>(v));
            } else {
                action = pvr.WriteRegister(a & 0x1FFF, static_cast<uint32_t>(v));
                if (m_boardShadow && videoBoard.Write(a & 0x1FFF, static_cast<uint32_t>(v)) != action) {
                    m_boardStats.actionsDiffer++;
                    BoardReport("PVR register %03X = %08X sets off something else", a & 0x1FFC, static_cast<uint32_t>(v));
                }
            }
            if ((a & 0x1FFC) == YuvConverter::kBase) {
                m_yuv.Restart();
                pvr.regs[YuvConverter::kCount >> 2] = videoBoard.regs[YuvConverter::kCount >> 2] = 0;
            }
            switch (action) {
            case Pvr::Action::ListInit: ListInit(); break;
            case Pvr::Action::StartRender: {
                // (the native frame where the library's records gave one; the BIOS's boot, with no game code yet, and
                // anything they missed draw from the model)
                if (!nativeVideo.installed && nativeVideo.Install(cpu, pvr) && m_boardAllowed) {
                    videoBoard.InstallWait(cpu, nativeVideo.config);
                }
                const bool native = nativeVideo.TakeFrame();
                m_pictureStarted = m_pictureStarted || !((native ? nativeVideo.state : pvr).regs[0x060 >> 2] & 0x01000000u);
                RenderTime::Result time{400000, 400000, 400000}; // (a render not seen: 4 ms)
                if (native && nativeVideo.shadow) {
                    nativeVideo.Compare(pvr, frame);
                }
                if (m_boardNative && !native) {
                    // (the native board has no model to draw from: this render is not drawn, and the model takes over at
                    // the next scene; not seen in either game)
                    m_boardLost = true;
                    m_boardStats.lostRenders++;
                    BoardReport("a render the library's records did not give (not drawn; the model from the next scene)");
                } else {
                    if (native) {
                        m_boardLost = false;
                    }
                    Pvr &source = native && nativeVideo.drawNative ? nativeVideo.state : pvr;
                    std::array<uint32_t, 1024> savedPalette;
                    const uint32_t savedPaletteGen = source.paletteGen;
                    bool paletteSwapped = false;
                    if (onPalette && !(source.regs[0x060 >> 2] & 0x01000000u)) {
                        std::copy_n(&source.regs[0x400], 1024, savedPalette.begin());
                        m_sceneKept.clear();
                        if (onPalette(*this, source, savedPalette.data(), m_sceneKept)) {
                            paletteSwapped = true;
                            if (!std::equal(&source.regs[0x400], &source.regs[0x400] + 1024, m_recolourLast.begin())) {
                                std::copy_n(&source.regs[0x400], 1024, m_recolourLast.begin());
                                m_recolourGen++;
                            }
                            source.paletteGen = savedPaletteGen ^ (m_recolourGen * 2654435761u | 1u);
                        }
                    }
                    if (onScene && !(source.regs[0x060 >> 2] & 0x01000000u)) {
                        m_sceneKept.clear();
                        if (onScene(source, m_sceneKept)) {
                            source.renderData.swap(m_sceneKept);
                            m_sceneOf = &source;
                        }
                    }
                    // When a portrait needs a different texture header, time the original lists. Both vectors
                    // stay in place until ReleaseScene joins the timing worker and the renderer.
                    const bool portraits = paletteSwapped && !onScene && !m_sceneKept.empty();
                    if (portraits) {
                        source.renderData.swap(m_sceneKept);
                        m_sceneOf = &source;
                    }
                    // The time is worked out beside the game, from the registers and the region array as they are now
                    // and the parameters (left alone until it is known: RenderKnown before the next STARTRENDER and a
                    // state). Unless it is fixed (NAOMICOMP_RENDER_FIXED: 4 ms whatever the scene, as it was before: to
                    // compare)
                    static const bool fixedHere = getenv("NAOMICOMP_RENDER_FIXED") != nullptr;
                    const bool fixed = fixedHere || renderTimeFixed || slowdownOff;
                    if (!fixed) {
                        m_renderTime.Begin(source.regs, source.vram);
                        m_renderTime.Launch(portraits ? m_sceneKept : source.renderData, std::fegetround());
                        m_renderPending = true;
                        m_renderStart = cpu.cycles, m_renderFrame = frame, m_renderLine = m_line;
                    }
                    if (source.regs[0x060 >> 2] & 0x01000000u) {
                        // (a render into a texture: where it goes, the line stride (8-byte units) by the clip's last line)
                        const uint32_t at = source.regs[0x060 >> 2] & 0x00FFFFF8u;
                        const uint32_t stride = (source.regs[0x04C >> 2] & 0x1FFu) * 8, lines = ((source.regs[0x06C >> 2] >> 16) & 0x3FFu) + 1;
                        source.textureRenderAt = at;
                        source.textureRenderEnd = at + std::max(stride, 8u) * lines;
                    }
                    if (onRender && !(texturesByBoard && (source.regs[0x060 >> 2] & 0x01000000u))) {
                        onRender(source);
                    } else {
                        DrawSoft(source);
                    }
                    if (paletteSwapped) {
                        std::copy_n(savedPalette.begin(), 1024, &source.regs[0x400]);
                        source.paletteGen = savedPaletteGen;
                    }
                }
                // When the chip's three stages are done with the scene (its clock is half the CPU's). Games set up what waits
                // for the end after starting the render, and miss an end that comes too soon: MvC2 then times out and
                // draws only every tenth frame
                if (m_renderPending) {
                    m_events.push_back({kUnknown, kRenderIspDone});
                    m_events.push_back({kUnknown, kRenderVideoDone});
                    m_events.push_back({kUnknown, kRenderDone});
                } else {
                    Schedule(time.isp * 2, kRenderIspDone);
                    Schedule(time.video * 2, kRenderVideoDone);
                    Schedule(time.tsp * 2, kRenderDone);
                }
                break;
            }
            default: break;
            }
            return;
        }
        if (a >= 0x00600000u && a < 0x00600800u) {
            if (atomiswave) {
                awIo.Write(a & 0x7FC, static_cast<uint32_t>(v));
            }
            return;
        }
        if (a >= 0x00700000u && a < 0x00708000u) {
            SyncAica();
            aica.WriteRegister(a & 0x7FFF, static_cast<uint32_t>(v), size);
            RunAica();
            return;
        }
        if (a >= 0x00710000u && a < 0x00710010u) {
            return;
        }
        if (a >= 0x00800000u && a < 0x01000000u) {
            static const bool hist = getenv("NAOMICOMP_SOUND_HIST");
            if (hist) {
                static uint64_t counts[128] = {};
                static bool registered = false;
                if (!registered) {
                    registered = true;
                    atexit([] {
                        for (int i = 0; i < 128; i++) {
                            if (counts[i]) {
                                fprintf(stderr, "sh4 sound writes %06X-: %llu\n", i << 16, static_cast<unsigned long long>(counts[i]));
                            }
                        }
                    });
                }
                counts[(a & 0x7FFFFF) >> 16]++;
            }
            static const char *watch = getenv("NAOMICOMP_WATCH_SOUND");
            if (watch) {
                static uint32_t lo = 0, hi = 0;
                static unsigned n = 0;
                if (!hi) {
                    sscanf(watch, "%x-%x", &lo, &hi);
                }
                if ((a & 0x7FFFFF) >= lo && (a & 0x7FFFFF) < hi && n++ < 40) {
                    fprintf(stderr, "sh4 write %06X = %08llX (pc %08X)\n", a & 0x7FFFFF, static_cast<unsigned long long>(v), cpu.PC);
                }
            }
            // (NAOMICOMP_TRACE_RING: the sound driver's commands and bank handshake as the SH-4 writes them, by sample)
            static const bool traceRing = getenv("NAOMICOMP_TRACE_RING") != nullptr;
            if (traceRing && ((((a & 0x7FFFFF) >= 0x400 && (a & 0x7FFFFF) < 0x500) && v) || (a & 0x7FFFFF) == 0xB0)) {
                fprintf(stderr, "ring %llu frame %llu %03X = %08llX\n", static_cast<unsigned long long>(aica.samples),
                        static_cast<unsigned long long>(frame), a & 0x7FFFFF, static_cast<unsigned long long>(v));
            }
            SyncAica();
            CopySmall(&soundRam[a & 0x7FFFFF], &v, size);
            aica.ramPages.MarkRange(a & 0x7FFFFF, size);
            return;
        }
        if (a >= 0x01000000u) {
            return; // (nothing on the G2 bus's external side)
        }
        Unknown("write", a, v);
        return;
    }
    if (area == 1) {
        if (!m_inCh2Dma) {
            VideoCensus("video memory writes (CPU)", cpu.PC, cpu.PR, (a & 0x01000000u) ? 32 : 64);
        }
        Pvr *const also = BoardFrameBeside();
        if (a & 0x01000000u) {
            for (unsigned i = 0; i < size; i++) {
                const uint32_t o = (a + i) & 0xFFFFFF;
                VideoMemory().vram[Pvr::Map32(o) + (o & 3)] = static_cast<uint8_t>(v >> (8 * i));
                if (also) {
                    also->vram[Pvr::Map32(o) + (o & 3)] = static_cast<uint8_t>(v >> (8 * i));
                }
            }
            VideoMemory().Touch32(a & 0xFFFFFF);
            if (also) {
                also->Touch32(a & 0xFFFFFF);
            }
            return;
        }
        std::memcpy(&VideoMemory().vram[a & 0xFFFFFF], &v, size);
        VideoMemory().Touch(a & 0xFFFFFF, size);
        if (also) {
            std::memcpy(&also->vram[a & 0xFFFFFF], &v, size);
            also->Touch(a & 0xFFFFFF, size);
        }
        return;
    }
    if (area == 3) {
        CopySmall(RamAt(a), &v, size);
        cpu.NoteRamWrite(a, size);
        return;
    }
    if (area == 2 && naomi2) {
        Area2Write(a, v, size);
        return;
    }
    if (area == 4) {
        // The tile accelerator: the polygon path, the YUV converter, and the direct path to texture memory
        const uint32_t path = a & 0x03FFFFFFu;
        if (path < 0x00800000u || (path >= 0x02000000u && path < 0x02800000u)) {
            if (!m_inCh2Dma) {
                VideoCensus("ta polygon words (CPU)", cpu.PC, cpu.PR);
            }
            m_taPacket[m_taHave++] = static_cast<uint32_t>(v);
            if (size == 8) {
                m_taPacket[m_taHave++] = static_cast<uint32_t>(v >> 32);
            }
            if (m_taHave >= 8) {
                m_taHave = 0;
                TaInput(m_taPacket);
            }
            return;
        }
        if ((path & 0x01FFFFFFu) >= 0x01000000u) {
            if (!m_inCh2Dma) {
                VideoCensus("texture path writes (CPU)", cpu.PC, cpu.PR);
            }
            const uint32_t o = a & 0xFFFFFF;
            const bool mode32 = (path < 0x02000000u ? SB(SB_LMMODE0) : SB(SB_LMMODE1)) & 1;
            Pvr *const also = BoardFrameBeside();
            for (unsigned i = 0; i < size; i++) {
                const uint32_t b = o + i;
                const uint32_t at = mode32 ? Pvr::Map32(b) + (b & 3) : b & (Pvr::kVramSize - 1);
                VideoMemory().vram[at] = static_cast<uint8_t>(v >> (8 * i));
                if (also) {
                    also->vram[at] = static_cast<uint8_t>(v >> (8 * i));
                }
            }
            if (mode32) {
                VideoMemory().Touch32(o);
            } else {
                VideoMemory().Touch(o, size);
            }
            if (also) {
                mode32 ? also->Touch32(o) : also->Touch(o, size);
            }
            return;
        }
        YuvWrite(static_cast<uint32_t>(v));
        if (size == 8) {
            YuvWrite(static_cast<uint32_t>(v >> 32));
        }
        return;
    }
    Unknown("write", a, v);
}

// The TA's YUV converter (machine/yuv.h): a movie's macroblocks to a texture
void Naomi::YuvWrite(uint32_t word) {
    if (!m_yuv.Put(word)) {
        return;
    }
    const uint32_t base = PvrRegisters()[YuvConverter::kBase >> 2] & 0xFFFFF8u, control = PvrRegisters()[YuvConverter::kControl >> 2];
    if (control & 0x01000000u) {
        Unknown("YUV converter: 4:2:2 in", 0x005F814Cu, control);
    }
    Pvr *const also = BoardFrameBeside();
    for (unsigned y = 0; y < 16; y++) {
        uint8_t row[32];
        m_yuv.Row(y, row);
        const uint32_t at = (base + m_yuv.RowOffset(control, y)) & (Pvr::kVramSize - 8);
        for (Pvr *memory : {&VideoMemory(), also}) {
            if (memory) {
                for (uint32_t i = 0; i < 32; i++) {
                    memory->vram[(at + i) & (Pvr::kVramSize - 1)] = row[i];
                }
                memory->Touch(at, 32);
            }
        }
    }
    const bool last = ++m_yuv.count >= YuvConverter::Blocks(control);
    pvr.regs[YuvConverter::kCount >> 2] = videoBoard.regs[YuvConverter::kCount >> 2] = m_yuv.count;
    if (last) {
        m_yuv.Restart();
        RaiseNormal(kYuvDone);
    }
}

// The TA's polygon path: a 32-byte packet in (from the CPU's store queues or channel-2 DMA). With the native board only
// the list it ends is worked out; the model keeps it for its lists
namespace {
int TaShapeAfter(Pvr::TaState &t, const uint32_t *packet) {
    return Pvr::TaStep(t, packet);
}

bool SameTaState(const Pvr::TaState &a, const Pvr::TaState &b) {
    return Pvr::SameTaState(a, b);
}
} // namespace

void Naomi::RaiseListEnd(unsigned bit) {
    if (m_boardNative) {
        RaiseNormal(bit);
    } else {
        m_istnrm |= 1u << bit;
        UpdateInterrupts();
    }
}

void Naomi::TaInput(const uint32_t *packet) {
    if (m_taLater.empty()) {
        TaPacket(packet, m_inCh2Dma, false);
        return;
    }
    TaLater later;
    std::memcpy(later.packet, packet, 32);
    later.list = false;
    later.fromDma = m_inCh2Dma;
    later.bit = TaShapeAfter(m_taShape, packet);
    if (later.bit >= 0) {
        RaiseListEnd(static_cast<unsigned>(later.bit));
    }
    m_taLater.push_back(later);
}

bool Naomi::ElanListLater(const uint32_t *header, Pvr::TaState &start) {
    if (!m_taLaterOn) {
        return false;
    }
    // (only while the TA's place after the list is known now: its header, then 32-byte vertices that leave it there)
    start = m_taLater.empty() ? TaStateNow() : m_taShape;
    Pvr::TaState after = start;
    TaShapeAfter(after, header);
    if (after.wordsLeft) {
        return false;
    }
    Pvr::TaState vertex = after;
    const uint32_t vertexWord[8] = {7u << 29};
    TaShapeAfter(vertex, vertexWord);
    if (vertex.wordsLeft) {
        return false;
    }
    m_taShape = after;
    TaLater later;
    std::memcpy(later.packet, header, 32);
    later.list = true;
    later.fromDma = m_inCh2Dma;
    later.bit = -1;
    m_taLater.push_back(later);
    return true;
}

void Naomi::TaCatchUpNow(uint32_t why) {
    m_taLaterStats.catchUps++;
    m_taLaterStats.why[why]++;
    uint64_t differ = 0;
    for (const TaLater &later : m_taLater) {
        if (!later.list) {
            m_taLaterStats.packets++;
            differ += TaPacket(later.packet, later.fromDma, true) != later.bit;
            continue;
        }
        m_taLaterStats.lists++;
        const Elan::Made made = elan.TakeLater();
        const std::vector<uint32_t> &packets = *made.packets;
        differ += packets.size() < 8 || packets[0] != later.packet[0];
        const size_t count = packets.size() / 8;
        if (m_boardNative) {
            // (as TaPacket on each, the scene's copy made once for the list; the board's place through them as the
            // Elan's thread stepped it, when it started from where the board is)
            if (Pvr::SameTaState(made.start, videoBoard.ta)) {
                videoBoard.ta = made.end;
                differ += made.ends;
            } else {
                for (size_t at = 0; at < count; at++) {
                    differ += videoBoard.Packet(&packets[8 * at]) >= 0;
                }
            }
            if ((!later.fromDma || nativeVideo.fromBoard) && nativeVideo.installed) {
                nativeVideo.TaFromCpu(packets.data(), count);
            }
            continue;
        }
        for (size_t at = 0; at < count; at++) {
            differ += TaPacket(&packets[8 * at], later.fromDma, true) >= 0;
        }
    }
    m_taLater.clear();
    differ += !SameTaState(TaStateNow(), m_taShape);
    if (differ) {
        // (never seen: the TA's place kept here is the TA's own)
        static int told = 0;
        if (told++ < 4) {
            fprintf(stderr, "elan: the TA's stream after the Elan's thread is not as kept (frame %llu)\n", static_cast<unsigned long long>(frame));
        }
        m_taLaterStats.differ += differ;
    }
}

int Naomi::TaPacket(const uint32_t *packet, bool fromDma, bool quiet) {
    int raised = -1;
    if (m_boardNative) {
        if (const int bit = videoBoard.Packet(packet); bit >= 0) {
            raised = bit;
            if (!quiet) {
                RaiseNormal(static_cast<unsigned>(bit));
            }
        }
    } else {
        std::vector<unsigned> ends;
        pvr.TaWrite(packet, ends);
        if (m_boardShadow) {
            const int bit = videoBoard.Packet(packet);
            if (bit >= 0 || !ends.empty()) {
                m_boardStats.listEnds++;
                if (ends.size() != (bit >= 0 ? 1u : 0u) || (bit >= 0 && ends[0] != static_cast<unsigned>(bit))) {
                    m_boardStats.listEndsDiffer++;
                    BoardReport("list end: model bit %d, native board bit %d", ends.empty() ? -1 : static_cast<int>(ends[0]), bit);
                }
            }
            if (bit >= 0) {
                m_istnrmBoard |= 1u << bit;
            }
        }
        for (unsigned bit : ends) {
            raised = static_cast<int>(bit);
            if (!quiet) {
                m_istnrm |= 1u << bit;
                UpdateInterrupts();
            }
        }
    }
    if ((!fromDma || nativeVideo.fromBoard) && nativeVideo.installed) {
        // (the store queues' stream: the opaque list; with the frame taken at the board, the lists a DMA brings too)
        nativeVideo.TaFromCpu(packet);
    }
    return raised;
}

// ---------------------------------------------------------------------------------------------------------
// Holly's system block

uint32_t Naomi::HollyRead(uint32_t a) {
    if (a == SB_ISTNRM || a == SB_ISTEXT) {
        SyncAica();
    }
    switch (a) {
    case SB_ISTNRM: {
        uint32_t v = m_istnrm;
        if (m_boardShadow) {
            m_boardStats.hollyReads++;
            if (m_istnrmBoard != m_istnrm) {
                m_boardStats.hollyDiffer++;
                BoardReport("ISTNRM read: model %08X, native board %08X", m_istnrm, m_istnrmBoard);
            }
        }
        if (m_istextSources) {
            v |= 1u << 30;
        }
        if (m_isterr) {
            v |= 1u << 31;
        }
        return v;
    }
    case SB_ISTEXT: return m_istextSources;
    case SB_ISTERR: return m_isterr;
    case SB_FFST: return 0;      // (FIFOs empty)
    case SB_SBREV: return 0x0B; // (system bus revision)
    case SB_MDST: return m_mapleBusy ? 1 : 0;
    case 0x005F6C80: return SB(a); // MSYS
    default: break;
    }
    if (a >= 0x005F6800u && a < 0x005F8000u) {
        return SB(a);
    }
    return 0;
}

void Naomi::HollyWrite(uint32_t a, uint32_t v) {
    static const bool traceG2 = getenv("NAOMICOMP_TRACE_DMA");
    if (traceG2 && a >= 0x005F7800u && a < 0x005F7900u) {
        fprintf(stderr, "g2 reg %08X = %08X (frame %llu)\n", a, v, static_cast<unsigned long long>(frame));
    }
    switch (a) {
    case SB_ISTNRM:
        m_istnrm &= ~(v & 0x3FFFFFu);
        m_istnrmBoard &= ~(v & 0x3FFFFFu);
        UpdateInterrupts();
        return;
    case SB_ISTERR:
        m_isterr &= ~v;
        UpdateInterrupts();
        return;
    case SB_ISTEXT: return;
    case SB_SFRES:
        if ((v & 0xFFFF) == 0x7611) {
            fprintf(stderr, "naomi: software reset\n");
        }
        return;
    case SB_C2DST:
        SB(a) = v;
        if (v & 1) {
            VideoCensus((SB(SB_C2DSTAT) & 0x01000000u) ? "ch2 DMA to textures" : "ch2 DMA to the TA", cpu.PC, cpu.PR);
            m_inCh2Dma = true;
            Ch2Dma();
            m_inCh2Dma = false;
        }
        return;
    case SB_MDSTAR: SB(a) = v & ~31u; return;
    case SB_MDST:
        SB(a) = v & 1;
        if ((v & 1) && (SB(SB_MDEN) & 1) && !m_mapleBusy) {
            MapleStart();
        }
        return;
    case SB_GDST:
        SB(a) = v & 1;
        if ((v & 1) && (SB(SB_GDEN) & 1)) {
            G1Dma();
        }
        return;
    case SB_PDST:
        SB(a) = v & 1;
        if ((v & 1) && (SB(SB_PDEN) & 1)) {
            VideoCensus("PVR DMA", cpu.PC, cpu.PR, SB(SB_PDDIR) & 1);
            PvrDma();
        }
        return;
    default: break;
    }
    // (the G2 bus's four DMA channels: start bit at +0x18 of each 0x20 block)
    if (a >= 0x005F7800u && a < 0x005F7880u && (a & 0x1F) == 0x18) {
        SB(a) = v & 1;
        if (v & 1) {
            G2Dma((a - 0x005F7800u) >> 5);
        }
        return;
    }
    if (a >= 0x005F6800u && a < 0x005F8000u) {
        if (a >= SB_IML2NRM && a <= SB_IML6ERR) {
            SyncAica(); // (the line as it stands before it may reach the CPU)
        }
        SB(a) = v;
        if (a >= SB_IML2NRM && a <= SB_IML6ERR) {
            UpdateInterrupts();
        }
    }
}

// ---------------------------------------------------------------------------------------------------------
// The NAOMI 2's area 2 (machine/elan.h)

uint64_t Naomi::Area2Read(uint32_t a, unsigned size) {
    if (a >= 0x0A000000u) {
        uint64_t v = 0;
        CopySmall(&v, &elan.ram[a & (Elan::kRamSize - 1)], size);
        return v;
    }
    const uint32_t o = a & 0x00FFFFFFu;
    if (a < 0x09000000u && o >= 0x005F6800u && o < 0x005FA000u) {
        return Read(o, size); // (both boards' registers: the first's read)
    }
    if (a < 0x09000000u && (o & 0xFFFF00u) == 0x800000u) {
        static const bool trace = getenv("NAOMICOMP_TRACE_ELAN") != nullptr;
        if (trace) {
            fprintf(stderr, "elan: f%llu read %02X = %08X (pc %08X pr %08X)\n", static_cast<unsigned long long>(frame), o & 0xFF, elan.ReadRegister(o), cpu.PC, cpu.PR);
        }
        return elan.ReadRegister(o);
    }
    Unknown("read (area 2)", a, 0);
    return 0;
}

void Naomi::Area2Write(uint32_t a, uint64_t v, unsigned size) {
    if (a >= 0x0A000000u) {
        elan.BeforeRamWrite(a);
        elan.BeforeRamWrite(a + size - 1);
        CopySmall(&elan.ram[a & (Elan::kRamSize - 1)], &v, size);
        elan.ramPages.MarkRange(a & (Elan::kRamSize - 1), size);
        return;
    }
    if (a >= 0x09000000u) {
        elan.WindowWrite(*this, a, static_cast<uint32_t>(v));
        if (size == 8) {
            elan.WindowWrite(*this, a + 4, static_cast<uint32_t>(v >> 32));
        }
        return;
    }
    const uint32_t o = a & 0x00FFFFFFu;
    if (o >= 0x005F6800u && o < 0x005FA000u) {
        static const bool trace = getenv("NAOMICOMP_TRACE_ELAN") != nullptr;
        if (trace) {
            fprintf(stderr, "elan: f%llu both %06X = %08X (pc %08X pr %08X)\n", static_cast<unsigned long long>(frame), o, static_cast<uint32_t>(v), cpu.PC, cpu.PR);
        }
        Write(o, v, size); // (both boards' registers: one board here)
        return;
    }
    if ((o & 0xFFFF00u) == 0x800000u) {
        static const bool trace = getenv("NAOMICOMP_TRACE_ELAN") != nullptr;
        if (trace) {
            fprintf(stderr, "elan: f%llu write %02X = %08X (pc %08X pr %08X)\n", static_cast<unsigned long long>(frame), o & 0xFF, static_cast<uint32_t>(v), cpu.PC, cpu.PR);
        }
        elan.WriteRegister(o, static_cast<uint32_t>(v));
        return;
    }
    Unknown("write (area 2)", a, v);
}

void Naomi::ElanTaPacket(const uint32_t *packet) {
    std::memcpy(m_taPacket, packet, 32);
    m_taHave = 0;
    TaInput(m_taPacket);
}

bool Naomi::ElanTaSecondHalf() const {
    return (m_taLater.empty() ? TaStateNow() : m_taShape).wordsLeft != 0;
}

int Naomi::ElanTaListType() const {
    return (m_taLater.empty() ? TaStateNow() : m_taShape).listType;
}

void Naomi::ElanListEnd(unsigned bit) {
    RaiseNormal(bit);
}

void Naomi::ElanToVideo(uint32_t address, const uint8_t *data, uint32_t length) {
    Pvr *const also = BoardFrameBeside();
    for (Pvr *memory : {&VideoMemory(), also}) {
        if (!memory) {
            continue;
        }
        for (uint32_t i = 0; i < length; i++) {
            memory->vram[(address + i) & (Pvr::kVramSize - 1)] = data[i];
        }
        memory->Touch(address & (Pvr::kVramSize - 1), length);
    }
}

const uint8_t *Naomi::ElanMainRam(uint32_t address, uint32_t length) {
    address &= 0x1FFFFFFFu;
    if (address < 0x0C000000u || address >= 0x10000000u || (address & (SH4::kRamSize - 1)) + static_cast<uint64_t>(length) > SH4::kRamSize) {
        return nullptr;
    }
    return RamAt(address);
}

uint32_t Naomi::ElanDmaSource() const {
    return cpu.SAR[2];
}

// ---------------------------------------------------------------------------------------------------------
// DMA on the system bus

void Naomi::Ch2Dma() {
    // From main RAM (the SH-4's DMA channel 2 source) to the tile accelerator or texture memory
    uint32_t source = cpu.SAR[2] & 0x1FFFFFE0u;
    uint32_t target = SB(SB_C2DSTAT);
    uint32_t length = SB(SB_C2DLEN);
    if (length == 0) {
        length = 0x01000000u;
    }
    // (the TA's polygon and YUV paths are FIFOs at one address; the texture path moves on)
    const bool fifo = !(target & 0x01000000u);
    static const bool traceCh2 = getenv("NAOMICOMP_TRACE_DMA");
    if (traceCh2 && !fifo) {
        fprintf(stderr, "ch2 dma: ram %08X to %08X len %08X lmmode %u %u (frame %llu)\n", source, target, length, SB(SB_LMMODE0), SB(SB_LMMODE1),
                static_cast<unsigned long long>(frame));
    }
    const uint32_t path = target & 0x03FFFFFFu;
    if (((target & 0x1FFFFFFFu) >> 26) == 4 && (path < 0x00800000u || (path >= 0x02000000u && path < 0x02800000u))) {
        // (to the TA's polygon path: 32-byte packets as they are in RAM)
        if (nativeVideo.fromBoard && nativeVideo.installed) {
            TaCatchUp(kCatchUpDma);
            nativeVideo.BoardListDma(source, length);
        }
        for (uint32_t done = 0; done < length; done += 32) {
            for (int i = 0; i < 8; i++) {
                std::memcpy(&m_taPacket[m_taHave++], RamAt(source + done + 4 * i), 4);
                if (m_taHave >= 8) {
                    m_taHave = 0;
                    TaInput(m_taPacket);
                }
            }
        }
    } else {
        for (uint32_t done = 0; done < length; done += 32) {
            uint32_t words[8];
            std::memcpy(words, RamAt(source + done), 32);
            for (int i = 0; i < 8; i++) {
                Write((fifo ? target : target + done) + 4 * i, words[i], 4);
            }
        }
    }
    if (!fifo) {
        SB(SB_C2DSTAT) = target + length;
    }
    SB(SB_C2DLEN) = 0;
    cpu.SAR[2] = source + length;
    cpu.DMATCR[2] = 0;
    cpu.CHCR[2] |= 2; // (TE: transfer end)
    // (what a console takes for each 32 bytes: docs/TIMING.md. The fixed count is as it was before)
    Schedule(cpu.boardTime ? length * 1153ull / 3200 + 100 : length / 8 + 100, kCh2Done);
}

void Naomi::PvrDma() {
    const uint32_t vramAddress = SB(SB_PDSTAP), ramAddress = SB(SB_PDSTAR), length = SB(SB_PDLEN);
    const bool toRam = SB(SB_PDDIR) & 1;
    for (uint32_t i = 0; i < length; i += 4) {
        if (toRam) {
            const uint32_t v = static_cast<uint32_t>(Read(vramAddress + i, 4));
            std::memcpy(RamAt(ramAddress + i), &v, 4);
            cpu.NoteRamWrite(ramAddress + i, 4);
        } else {
            uint32_t v;
            std::memcpy(&v, RamAt(ramAddress + i), 4);
            Write(vramAddress + i, v, 4);
        }
    }
    Schedule(cpu.boardTime ? length / 32 * 251ull + 100 : length / 8 + 100, kPvrDmaDone);
}

void Naomi::G2Dma(unsigned channel) {
    const uint32_t base = 0x005F7800u + channel * 0x20;
    const uint32_t aica = SB(base + 0x00) & 0x1FFFFFE0u, mem = SB(base + 0x04) & 0x1FFFFFE0u;
    const uint32_t length = SB(base + 0x08) & 0x7FFFFFE0u;
    const bool toRam = SB(base + 0x0C) & 1;
    if (getenv("NAOMICOMP_TRACE_DMA")) {
        fprintf(stderr, "g2 dma %u: aica %08X mem %08X len %08X dir %d en %08X (frame %llu)\n", channel, aica, mem, SB(base + 0x08), toRam,
                SB(base + 0x14), static_cast<unsigned long long>(frame));
    }
    for (uint32_t i = 0; i < length; i += 4) {
        if (toRam) {
            Write(mem + i, Read(aica + i, 4), 4);
        } else {
            Write(aica + i, Read(mem + i, 4), 4);
        }
    }
    SB(base + 0x18) = 0;
    if (!(SB(base + 0x08) & 0x80000000u)) {
        SB(base + 0x14) = 0; // (enable cleared at the end unless told to stay)
    }
    Schedule(cpu.boardTime ? length / 32 * (toRam ? 1331ull : 1212ull) + 100 : length / 4 + 100, kG2Done);
}

// ---------------------------------------------------------------------------------------------------------
// The maple bus: a list of frames in main RAM, each sent to a port, with the reply written where it says


// (checks: NAOMICOMP_VIDEO_CENSUS=1 counts which code does each kind of video traffic, by its block's address and its
// caller (PR), and prints the busiest at exit: where the game's graphics library talks to the PowerVR)
static void CountVideo(const char *kind, uint32_t pc, uint32_t pr, uint32_t detail) {
    struct Key {
        std::string kind;
        uint32_t pc, pr, detail;
        bool operator<(const Key &o) const {
            return std::tie(kind, pc, pr, detail) < std::tie(o.kind, o.pc, o.pr, o.detail);
        }
    };
    static std::map<Key, uint64_t> *counts = [] {
        auto *c = new std::map<Key, uint64_t>;
        atexit([] {
            std::map<std::string, std::vector<std::pair<uint64_t, Key>>> byKind;
            for (const auto &[k, n] : *counts) {
                byKind[k.kind].push_back({n, k});
            }
            for (auto &[kind, list] : byKind) {
                std::sort(list.rbegin(), list.rend(), [](const auto &a, const auto &b) { return a.first < b.first; });
                fprintf(stderr, "video census: %s (%zu places)\n", kind.c_str(), list.size());
                for (size_t i = 0; i < list.size() && i < 12; i++) {
                    fprintf(stderr, "  %10llu  block %08X  caller %08X  %08X\n", static_cast<unsigned long long>(list[i].first), list[i].second.pc,
                            list[i].second.pr, list[i].second.detail);
                }
            }
        });
        return c;
    }();
    (*counts)[{kind, pc & 0x1FFFFFFFu, pr & 0x1FFFFFFFu, detail}]++;
}

void Naomi::MapleStart() {
    m_mapleAddress = SB(SB_MDSTAR);
    m_mapleBusy = true;
    m_mapleLast = false;
    MapleStep();
}

void Naomi::MapleStep() {
    while (!m_mapleLast) {
        uint32_t header[2];
        std::memcpy(header, RamAt(m_mapleAddress), 8);
        m_mapleAddress += 8;
        m_mapleLast = header[0] & 0x80000000u;
        const unsigned port = (header[0] >> 16) & 3, pattern = (header[0] >> 8) & 7;
        const unsigned words = (header[0] & 0xFF) + 1;
        m_mapleDest = header[1];
        uint32_t data[256];
        std::memcpy(data, RamAt(m_mapleAddress), words * 4);
        m_mapleAddress += words * 4;
        static const bool trace = getenv("NAOMICOMP_TRACE_MAPLE");
        if (trace) {
            fprintf(stderr, "maple: port %u pattern %u words %u cmd %08X %08X (frame %llu)\n", port, pattern, words, data[0], words > 1 ? data[1] : 0, static_cast<unsigned long long>(frame));
        }
        if (FILE *log = MapleLog()) {
            fprintf(log, "C %llu %u %u", static_cast<unsigned long long>(frame), port, pattern);
            for (unsigned i = 0; i < words; i++) {
                fprintf(log, " %08X", data[i]);
            }
            fprintf(log, "\n");
        }
        if (pattern == 0 && atomiswave) {
            // (the Atomiswave: a Dreamcast controller on ports A and B, answering at once)
            std::vector<uint32_t> reply;
            if (port < 2) {
                const JvsInputs &in = mie.inputs;
                aw::ControllerFrame(data, words, aw::PadBits(in.player[port], in.testSwitch, in.serviceSwitch, port == 0), reply);
            }
            if (reply.empty()) {
                reply.push_back(0xFFFFFFFFu);
            }
            if (FILE *log = MapleLog()) {
                fprintf(log, "R %llu 0 1", static_cast<unsigned long long>(frame));
                for (uint32_t w : reply) {
                    fprintf(log, " %08X", w);
                }
                fprintf(log, "\n");
            }
            std::memcpy(RamAt(m_mapleDest), reply.data(), reply.size() * 4);
            cpu.NoteRamWrite(m_mapleDest, static_cast<uint32_t>(reply.size() * 4));
        } else if (pattern == 0) {
            if (port == 0) {
                // (the MIE is on port A; it answers later, through MapleReply)
                if (words > 1 && (data[0] & 0xFF) == 0x86 && ((data[1] & 0xFF) == 0x15 || (data[1] & 0xFF) == 0x33)) {
                    m_pollReply = m_mapleDest; // (RefreshControls)
                    if (freshControls) {
                        mie.FreshReply(); // (for the games that take their controls from it as soon as it is there)
                    }
                }
                mie.MapleWrite(data, words);
                m_mapleWaiting = true;
                Schedule(kCpuClock / 200, kMapleTimeout);
                return;
            }
            std::vector<uint32_t> reply;
            if (port >= 1 && port <= mapleKeyboards) {
                // (a keyboard, player 1's on port B: it answers at once)
                const JvsInputs &in = mie.inputs;
                maple::KeyboardFrame(data, words, in.keyModifiers[port - 1], in.keys[port - 1], reply);
            }
            if (reply.empty()) {
                reply.push_back(0xFFFFFFFFu);
            }
            if (FILE *log = MapleLog(); log && port >= 1 && port <= mapleKeyboards) {
                fprintf(log, "R %llu 0 1", static_cast<unsigned long long>(frame));
                for (uint32_t w : reply) {
                    fprintf(log, " %08X", w);
                }
                fprintf(log, "\n");
            }
            std::memcpy(RamAt(m_mapleDest), reply.data(), reply.size() * 4);
            cpu.NoteRamWrite(m_mapleDest, static_cast<uint32_t>(reply.size() * 4));
        } else if (pattern == 3) {
            if (port == 0) {
                mie.MapleReset();
            }
        }
    }
    Schedule(kCpuClock / 5000, kMapleDone);
}

void Naomi::MapleReply(void *self, const uint32_t *data, uint32_t words, bool partial) {
    Naomi &n = *static_cast<Naomi *>(self);
    static const bool trace = getenv("NAOMICOMP_TRACE_MAPLE");
    if (trace) {
        fprintf(stderr, "maple: reply %u words %08X %08X partial %d waiting %d\n", words, words ? data[0] : 0, words > 1 ? data[1] : 0, partial, n.m_mapleWaiting);
    }
    if (FILE *log = MapleLog()) {
        fprintf(log, "R %llu %d %d", static_cast<unsigned long long>(n.frame), partial ? 1 : 0, n.m_mapleWaiting ? 1 : 0);
        for (unsigned i = 0; i < words; i++) {
            fprintf(log, " %08X", data[i]);
        }
        fprintf(log, "\n");
    }
    if (!n.m_mapleWaiting) {
        return;
    }
    std::memcpy(n.RamAt(n.m_mapleDest), data, words * 4);
    n.cpu.NoteRamWrite(n.m_mapleDest, words * 4);
    n.m_mapleDest += words * 4;
    if (partial) {
        return;
    }
    n.m_mapleWaiting = false;
    // (the timeout no longer applies)
    n.m_events.erase(std::remove_if(n.m_events.begin(), n.m_events.end(), [](const Event &e) { return e.kind == kMapleTimeout; }), n.m_events.end());
    n.MapleStep();
}

// ---------------------------------------------------------------------------------------------------------
// The cartridge's ROM board

uint16_t Naomi::RomBoardRead(uint32_t reg) {
    static const bool trace = getenv("NAOMICOMP_TRACE_CART");
    if (trace && reg != 0x08) {
        fprintf(stderr, "cart: f%llu read %02X (pc %08X pr %08X)\n", (unsigned long long)frame, reg, cpu.PC, cpu.PR);
    }
    if (cart.dimmFirmware && reg >= 0x3C && reg <= 0x4C) {
        return DimmRead(reg);
    }
    switch (reg) {
    case 0x08: { // ROM_DATA
        files.stats.pioReads++;
        uint32_t at = m_pioAddress & 0x1FFFFFFFu;
        if (cart.kind == Cartridge::Kind::Dimm && !cart.rom.empty()) {
            at &= static_cast<uint32_t>(cart.rom.size() - 1); // (the DIMM's memory wraps round)
        }
        uint16_t v = 0xFFFF;
        if (cart.kind == Cartridge::Kind::M2 && m_romOffset == kM2Stream) {
            return cart.m2.Next(cart.rom); // (the 315-5881's stream: the address does not move)
        }
        if (Ciphered(m_romOffset)) {
            const uint32_t start = m_romOffset & 0x1FFFFFFEu;
            uint8_t bytes[2];
            cart.m4.Read(cart.rom, start, (at & ~1u) - start, bytes, 2);
            v = static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
        } else if (at + 1 < cart.rom.size()) {
            v = static_cast<uint16_t>(cart.rom[at] | (cart.rom[at + 1] << 8));
        }
        if (m_romOffset & 0x80000000u) {
            m_pioAddress += 2;
        }
        return v;
    }
    case 0x14: return 0; // (the M1 board's Actel ID)
    case 0x34: return cart.kind == Cartridge::Kind::M4 ? cart.m4.id & 0xFF80 : 0xFFFF; // (the M4 board's ID)
    case 0x7C: return static_cast<uint16_t>(cart.id.ReadSda() << 15); // BOARDID_READ
    default: return 0xFFFF;
    }
}

void Naomi::RomBoardWrite(uint32_t reg, uint16_t v) {
    static const bool trace = getenv("NAOMICOMP_TRACE_CART");
    if (trace) {
        fprintf(stderr, "cart: f%llu write %02X = %04X (pc %08X pr %08X)\n", (unsigned long long)frame, reg, v, cpu.PC, cpu.PR);
    }
    if (cart.dimmFirmware && reg >= 0x3C && reg <= 0x4C) {
        DimmWrite(reg, v);
        return;
    }
    switch (reg) {
    case 0x00: m_romOffset = (m_romOffset & 0x0000FFFFu) | (static_cast<uint32_t>(v) << 16); m_pioAddress = m_romOffset; return;
    case 0x04: m_romOffset = (m_romOffset & 0xFFFF0000u) | v; m_pioAddress = m_romOffset; return;
    case 0x0C: m_dmaOffset = (m_dmaOffset & 0x0000FFFFu) | (static_cast<uint32_t>(v) << 16); m_dmaReady = false; return;
    case 0x10: m_dmaOffset = (m_dmaOffset & 0xFFFF0000u) | v; m_dmaReady = false; return;
    case 0x14: m_dmaCount = v; return;
    case 0x08: // ROM_DATA: on an M2 board, its RAM and the 315-5881's address and subkey
        if (cart.kind == Cartridge::Kind::M2 && (m_pioAddress & 0x40000000u)) {
            if (m_pioAddress & 0x00020000u) {
                cart.m2.WriteRam(m_pioAddress, v);
            } else {
                switch (m_pioAddress & 0x1FFFF) {
                case 0x1FFF8: cart.m2.SetAddressLow(v); break;
                case 0x1FFFA: cart.m2.SetAddressHigh(v); break;
                case 0x1FFFC: cart.m2.SetSubkey(v); break;
                default: break;
                }
            }
            if (m_romOffset & 0x80000000u) {
                m_pioAddress += 2;
            }
        }
        return;
    case 0x78: // BOARDID_WRITE: the serial flash's lines
        cart.id.SetCs((v >> 2) & 1);
        cart.id.SetRst((v >> 3) & 1);
        cart.id.SetScl((v >> 1) & 1);
        cart.id.SetSda(v & 1);
        return;
    default: return;
    }
}

// Where the G1 bus's DMA puts what it read: main RAM, or anything else on the system bus (MvC2 streams its music
// from the cartridge straight into sound RAM)
void Naomi::G1Store(uint32_t address, const uint8_t *data, uint32_t length) {
    if (((address & 0x1FFFFFFFu) >> 26) == 3) {
        for (uint32_t i = 0; i < length; i++) {
            *RamAt(address + i) = data[i];
        }
        cpu.NoteRamWrite(address, length);
        return;
    }
    for (uint32_t i = 0; i + 4 <= length; i += 4) {
        uint32_t v;
        std::memcpy(&v, data + i, 4);
        Write(address + i, v, 4);
    }
}

void Naomi::ReadCart(uint32_t at, uint8_t *out, uint32_t length) const {
    const bool wraps = cart.kind == Cartridge::Kind::Dimm && !cart.rom.empty();
    if (static_cast<uint64_t>(at) + length <= cart.rom.size()) {
        std::memcpy(out, &cart.rom[at], length);
        return;
    }
    for (uint32_t i = 0; i < length; i++) {
        uint32_t a = at + i;
        if (wraps) {
            a &= static_cast<uint32_t>(cart.rom.size() - 1);
        }
        out[i] = a < cart.rom.size() ? cart.rom[a] : 0xFF;
    }
}

void Naomi::G1Dma() {
    // From the cartridge (where DMA_OFFSET points) to main RAM
    const uint32_t ramAddress = SB(SB_GDSTAR);
    const uint32_t length = (SB(SB_GDLEN) + 31) & ~31u;
    const uint32_t from = m_dmaOffset & 0x1FFFFFFFu;
    static const bool trace = getenv("NAOMICOMP_TRACE_CART");
    if (trace) {
        fprintf(stderr, "cart: f%llu DMA %08X -> %08X, %X bytes (pc %08X pr %08X)\n", (unsigned long long)frame, m_dmaOffset, ramAddress, length, cpu.PC, cpu.PR);
    }
    if (cart.kind == Cartridge::Kind::Atomiswave) {
        // (the Atomiswave's board: unscrambled as read, from where its registers last put the DMA)
        std::vector<uint8_t> out(length);
        cart.aw.Dma(out.data(), length);
        G1Store(ramAddress, out.data(), length);
    } else if (cart.kind == Cartridge::Kind::M2 && m_dmaOffset == kM2Stream) {
        // (the M2 board's 315-5881: its stream, a word at a time)
        std::vector<uint8_t> out(length);
        for (uint32_t i = 0; i + 1 < length; i += 2) {
            const uint16_t w = cart.m2.Next(cart.rom);
            out[i] = static_cast<uint8_t>(w);
            out[i + 1] = static_cast<uint8_t>(w >> 8);
        }
        G1Store(ramAddress, out.data(), length);
    } else if (cart.kind == Cartridge::Kind::M1 && !(m_dmaOffset & 0x20000000u)) {
        // (the M1 board's compressed data: decoded as it is read, continuing until DMA_OFFSET is written again)
        if (!m_dmaReady) {
            m_m1.Start(cart.rom, from, cart.m1Key);
            m_dmaReady = true;
        }
        std::vector<uint8_t> out(length);
        m_m1.Read(out.data(), length);
        G1Store(ramAddress, out.data(), length);
    } else {
        if (!m_dmaReady) {
            m_dmaReady = true;
            // (an M4 board: whether the read is deciphered is settled as it starts, and kept in the cursor's bit 30)
            m_dmaCursor = from | (Ciphered(m_romOffset) ? kM4Ciphered : 0);
        }
        std::vector<uint8_t> out(length);
        if (Ciphered(m_dmaCursor)) {
            const uint32_t start = from & ~1u;
            cart.m4.Read(cart.rom, start, (m_dmaCursor & 0x1FFFFFFEu) - start, out.data(), length);
        } else {
            ReadCart(m_dmaCursor, out.data(), length);
        }
        G1Store(ramAddress, out.data(), length);
        if (m_dmaOffset & 0x80000000u) {
            m_dmaCursor += length;
        }
    }
    Schedule(length / 4 + 1000, kG1Done);
}

// ---------------------------------------------------------------------------------------------------------
// The main board's EEPROM on the SH-4's port A: bit 2 clock, bit 3 data in, bit 5 chip select, bit 4 data out

uint32_t Naomi::PortARead(uint32_t written) {
    return (written & ~0x11u) | (mainEeprom.DataOut() ? 0x10u : 0);
}

void Naomi::PortAWrite(uint32_t v) {
    mainEeprom.SetLines(v & 0x20, v & 0x04, v & 0x08);
}

// ---------------------------------------------------------------------------------------------------------
// The AICA runs alongside, at its sample rate; its interrupt line comes to Holly as ISTEXT bit 1

bool Naomi::AicaLineQuiet() {
    // (ISTEXT bit 1 at no level, nor ISTNRM bit 30, which says an ISTEXT cause is pending)
    return !((SB(SB_IML2EXT) | SB(SB_IML4EXT) | SB(SB_IML6EXT)) & 2u) && !((SB(SB_IML2NRM) | SB(SB_IML4NRM) | SB(SB_IML6NRM)) & (1u << 30));
}

void Naomi::SyncAica() {
    if (!m_sound) {
        return;
    }
    m_sound->Sync();
    // (the line as the last RunAica would have left it; nothing it reaches can have changed with it: AicaLineQuiet)
    const uint32_t before = m_istextSources;
    m_istextSources = (m_istextSources & ~2u) | (aica.MainInterrupt() ? 2u : 0);
    if (before != m_istextSources) {
        UpdateInterrupts();
    }
}

void Naomi::RunAica() {
    const uint64_t to = cpu.cycles * Aica::kSampleRate / kCpuClock;
    if (m_sound) {
        if (AicaLineQuiet()) {
            m_sound->Post(to);
            return;
        }
        SyncAica();
    }
    aica.Run(to);
    if (m_sound) {
        m_sound->Restart();
    }
    const uint32_t before = m_istextSources;
    m_istextSources = (m_istextSources & ~2u) | (aica.MainInterrupt() ? 2u : 0);
    if (before != m_istextSources) {
        UpdateInterrupts();
    }
}

} // namespace naomicomp

namespace naomicomp {

void Naomi::Serialize(Archive &ar) {
    // (a state holds the TA's lists whole; one loaded leaves what the Elan's thread was making behind. A scene's time
    // being worked out is waited for, and a renderer done with it)
    ReleaseScene();
    SyncAica();
    if (ar.Saving()) {
        TaCatchUp(kCatchUpState);
    } else {
        m_taLater.clear();
        elan.DropLater();
    }
    ar.Mark(0x4E414F4D);
    ar.Vec(ram);
    ar.Vec(soundRam);
    ar.Vec(sram);
    if (!ar.Saving() && !ar.Paging()) {
        // (both memories read whole: every page differs from what any rollback state has of them)
        cpu.ramPages.MarkAll();
        aica.ramPages.MarkAll();
    }
    ar.Pod(frame);
    ar.Pod(m_sb);
    ar.Pod(m_istnrm);
    ar.Pod(m_isterr);
    ar.Pod(m_istextSources);
    ar.Vec(m_events);
    ar.Pod(m_line);
    ar.Pod(m_lineStart);
    ar.Pod(m_mapleAddress);
    ar.Pod(m_mapleDest);
    ar.Pod(m_mapleLast);
    ar.Pod(m_mapleWaiting);
    ar.Pod(m_mapleBusy);
    ar.Pod(m_romOffset);
    ar.Pod(m_dmaOffset);
    ar.Pod(m_dmaCount);
    ar.Pod(m_pioAddress);
    ar.Pod(m_dmaCursor);
    ar.Pod(m_dmaReady);
    ar.Pod(m_taPacket);
    ar.Pod(m_taHave);
    if (cart.dimmFirmware) {
        ar.Pod(m_dimmCommand);
        ar.Pod(m_dimmOffset);
        ar.Pod(m_dimmParameterLow);
        ar.Pod(m_dimmParameterHigh);
    }
    if (naomi2) {
        elan.Serialize(ar); // (the NAOMI's states stay as they were)
        ar.Pod(m_secondBoard);
        ar.Pod(m_istnrmSecond);
        ar.Pod(m_istnrmSeen);
    }
    if (hasCardReader) {
        cardReader.Serialize(ar);
    }
    m_m1.Serialize(ar);
    mainEeprom.Serialize(ar);
    cart.id.Serialize(ar);
    if (cart.kind == Cartridge::Kind::M2) {
        ar.Pod(cart.m2.ram); // (the M2 board's RAM and its 315-5881's stream; the other games' states stay as they were)
        ar.Pod(cart.m2.s);
    }
    if (cart.kind == Cartridge::Kind::M4) {
        ar.Pod(m_yuv); // (used by this board's game only so far: the other games' states stay as they were)
    }
    if (atomiswave) {
        // (the Atomiswave's ROM board and I/O; NAOMI states stay as they were)
        AwCart &c = cart.aw;
        for (uint32_t *v : {&c.eprOffset, &c.mprRecordIndex, &c.mprFirstFileIndex, &c.mprFileOffset, &c.mprBank, &c.dmaOffset}) {
            ar.Pod(*v);
        }
        ar.Pod(awIo);
    }
    cpu.Serialize(ar);
    mie.Serialize(ar);
    pvr.Serialize(ar);
    aica.Serialize(ar);
    nativeVideo.Serialize(ar);
    bool native = m_boardNative;
    ar.Pod(native);
    ar.Pod(m_boardLost);
    ar.Pod(m_istnrmBoard);
    videoBoard.Serialize(ar);
    if (ar.version == 0 || ar.version >= 4) {
        // (state version 4: the I/O board's controls, whose coin counters the game reads and counts down; the C++
        // BIOS's interrupt entry, whose interrupted context a frame can end inside; the C++ sound driver's time while
        // none runs. Online play's rollback kept them beside the board; a save state's file did not, and loading one
        // put back none of them)
        ar.Mark(0x494F4249); // IOBI
        ar.Pod(mie.inputs);
        hleBios.Serialize(ar);
        aica.SerializeDriverTime(ar);
    }
    if (ar.version == 0 || ar.version >= 5) {
        ar.Pod(m_pollReply); // (state version 5: Newest controls' place in RAM, the same on both sides online)
    } else if (!ar.Saving()) {
        m_pollReply = 0; // (known again at the next poll)
    }
    if (!ar.Saving()) {
        if (m_sound) {
            m_sound->Restart();
        }
        // (as the state was saved; then as this run wants it: the model where it is asked for)
        m_boardNative = native;
        nativeVideo.boardMemory = native;
        if (native) {
            nativeVideo.SetBoard(videoBoard.regs, nativeVideo.state.vram);
        } else {
            nativeVideo.SetBoard(pvr.regs, pvr.vram);
        }
        if (native && !m_boardAllowed) {
            UseBoard(false);
        }
    }
}

} // namespace naomicomp

namespace naomicomp {

void Naomi::Describe(FILE *out) const {
    cpu.Describe(out);
    for (size_t i = 0; i < m_sb.size(); i++) {
        if (m_sb[i]) {
            fprintf(out, "sb.%08X %08X\n", static_cast<unsigned>(0x005F6800u + i * 4), m_sb[i]);
        }
    }
    fprintf(out, "sb.ISTNRM %08X\nsb.ISTERR %08X\n", m_istnrm, m_isterr);
    for (size_t i = 0; i < PvrRegs().size(); i++) {
        if (PvrRegs()[i]) {
            fprintf(out, "pvr.%04X %08X\n", static_cast<unsigned>(i * 4), PvrRegs()[i]);
        }
    }
    auto hash = [](const uint8_t *p, size_t n) {
        uint64_t h = 1469598103934665603ull;
        for (size_t i = 0; i < n; i++) {
            h = (h ^ p[i]) * 1099511628211ull;
        }
        return h;
    };
    // RAM in 64 KB pieces (the ones that differ say where to look)
    for (size_t at = 0; at < ram.size(); at += 0x10000) {
        fprintf(out, "ram.%08X %016llX\n", static_cast<unsigned>(0x0C000000u + at), static_cast<unsigned long long>(hash(&ram[at], 0x10000)));
    }
    fprintf(out, "soundram %016llX\nvram %016llX\nsram %016llX\n", static_cast<unsigned long long>(hash(soundRam.data(), soundRam.size())),
            static_cast<unsigned long long>(hash(Video().vram.data(), Video().vram.size())), static_cast<unsigned long long>(hash(sram.data(), sram.size())));
}

} // namespace naomicomp
