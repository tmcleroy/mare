// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from satrecomp: https://github.com/tmcleroy/satrecomp
// The video chips' registers and timing. What they show is the renderer's business (video/renderer.h); here
// is when: the parts of a line and of a frame, the interrupts at the blanking periods, the VDP1 going through
// its command table and swapping its framebuffers.
#include "machine.h"

#include <cstdlib>

namespace mare::stv::machine {

namespace {
    // The parts of a line: the picture, the right border, the sync pulse, the left border. Of a frame: the
    // picture, the bottom border, blanking and sync, the lines the counter skips, the top border, the last line.
    enum : uint8 { kHActive, kHRightBorder, kHSync, kHLeftBorder };
    enum : uint8 { kVActive, kVBottomBorder, kVBlanking, kVCounterSkip, kVTopBorder, kVLastLine };

    uint16 Get16(const uint8 *p) {
        return static_cast<uint16>((p[0] << 8) | p[1]);
    }
} // namespace

void Machine::VdpReset() {
    m_vdp = {};
    m_drawing->Reset(true);
    for (uint32 address = 0; address < 0x200; address += 2) {
        m_drawing->Vdp2Register(address, 0);
    }
    m_drawing->SetField(m_vdp.odd);
    VdpUpdateResolution();
    // (out of reset the VDP2 counts from 26 lines before the picture)
    m_vdp.vPhase = kVCounterSkip;
    m_vdp.VCNT = static_cast<uint16>(m_vdp.vTimings[m_vdp.field][kVLastLine] - 26);
    m_vdp.vblank = true;
    m_vdp.phaseDue = m_now + m_vdp.hTimings[kHActive];
}

// Which dots of a line the picture keeps the CPUs' side out of each half of the VDP2's RAM, as the FPGA core has it: by the
// cycle patterns the game set (a fetch counts if its layer is on), the rotating layers' banks, and the tables read
// between two lines. Dots count from the first of the picture; a line of the wide picture has 28 more
void Machine::VdpUpdateVramTimes() {
    const auto &r = m_vdp.regs2;
    const uint16 layers = r[0x20 / 2], control = r[0x0E / 2];
    m_vramTaken[0] = m_vramTaken[1] = 0;
    m_vramLine[0] = m_vramLine[1] = {};
    if (!(r[0] & 0x8000) || !(layers & 0x3F)) {
        return;
    }
    const bool wide = r[0] & 1, fine = r[0] & 2, r0 = layers & 0x10, r1 = layers & 0x20;
    const uint32 dots = wide ? 455 : 427, before = wide ? 28 : 0, after = wide ? 32 : 0, late = fine ? 8 : 0;
    // (a part of the line from before its picture into it, or between two)
    const auto within = [](uint32 x, uint32 first, uint32 last) { return first <= last ? x >= first && x <= last : x >= first || x <= last; };
    const uint32 start = 0x195 + before + late, end = 0x131 + after + late; // (the plain layers)
    const uint32 turnStart = 0x1A5 + before, turnEnd = 0x141 + after;       // (the rotating ones)
    const uint16 lineScroll = r[0x9A / 2], parameters = r[0xB0 / 2] & 3;
    for (unsigned half = 0; half < 2; half++) {
        const bool divided = control & (0x100 << half);
        bool freeBefore = true, blockedBefore = false;
        // (twice round: what the first dots may do depends on the last ones)
        for (uint32 i = 0; i < dots * 2; i++) {
            const uint32 x = i % dots;
            const bool pictures = within(x, start - 8, end), characters = within(x, start + 4 - (start + 4 >= dots ? dots : 0), end + 4), names = within(x, start, end);
            const bool turning = within(x, turnStart - 4, turnEnd);
            const uint32 g = x - before; // (the gap between two lines)
            const bool tables = (within(g, 0x181, 0x183) && lineScroll & 0x0E && layers & 1) || (within(g, 0x184, 0x186) && lineScroll & 0x0E00 && layers & 2) ||
                                (within(g, 0x187, 0x188) && (r[0xD8 / 2] | r[0xDC / 2]) & 0x8000) || g == 0x189 || g == 0x18A ||
                                (within(g, 0x169, 0x180) && ((r0 && parameters != 1) || r1)) || (within(g, 0x151, 0x168) && ((r0 && parameters != 0) || r1)) ||
                                (within(g, 0x18B, 0x18C) && (r0 || r1));
            const bool refresh = within(g, 0x190, 0x194) || within(x, 0x142 + after, 0x145 + after);
            bool taken = false, blocked = within(g, 0x18D, 0x18F) || within(x, 0x142 + after, 0x145 + after);
            for (unsigned quarter = 0; quarter < 2; quarter++) {
                const unsigned part = divided ? quarter : 0, pattern = (0x10 + half * 8 + part * 4) / 2;
                const uint32 codes = (static_cast<uint32>(r[pattern]) << 16) | r[pattern + 1];
                const uint32 code = (codes >> (28 - ((x + dots - 0x18D - before) & (fine ? 3 : 7)) * 4)) & 15;
                const uint32 bank = r0 ? (control >> (half * 4 + part * 2)) & 3 : 0;
                blocked |= divided && code == 15;
                if (code < 4) {
                    taken |= names && layers >> code & 1 && !bank && !(r1 && half);
                } else if (code < 8) {
                    taken |= characters && layers >> (code & 3) & 1 && !bank && !(r1 && half);
                } else if (code == 12 || code == 13) {
                    taken |= pictures && layers >> (code & 1) & 1 && lineScroll >> (code == 13 ? 8 : 0) & 1;
                }
                taken |= (bank == 1 && within(x, turnStart - 4, turnEnd - 4)) || (bank == 2 && within(x, turnStart, turnEnd)) || (bank == 3 && within(x, turnStart + 4, turnEnd)) ||
                         (r1 && half && within(x, turnStart + (quarter ? 0 : 4), turnEnd));
            }
            bool closed = tables || refresh;
            if (!closed && (pictures || characters || turning)) {
                const bool open = !taken && !blocked;
                closed = !open || (divided && !freeBefore && !blockedBefore); // (in a divided half the dot before has to be free too)
                freeBefore = open;
            }
            blockedBefore = divided && blocked;
            m_vramLine[half][x / 64] = (m_vramLine[half][x / 64] & ~(uint64(1) << (x % 64))) | (uint64(closed) << (x % 64));
            m_vramTaken[half] |= taken || blocked;
        }
    }
}

uint64 Machine::VramWait(uint64 at, unsigned half) const {
    const auto &v = m_vdp;
    // The line, in units of four cycles from the first dot of its picture
    uint64 start = v.phaseDue, length = 0;
    for (unsigned i = 0; i < 4; i++) {
        start -= i <= v.hPhase ? v.hTimings[i] : 0;
        length += v.hTimings[i];
    }
    const uint32 dots = static_cast<uint32>(length / 4), lines = v.vTimings[v.field][kVLastLine], end = v.regs2[0] & 1 ? 0x162 : 0x142;
    uint64 dot = at > start ? (at - start + 3) / 4 : 0;
    for (;; dot++) {
        const uint32 x = static_cast<uint32>(dot % dots);
        // (past its picture a line reads for the next one)
        const uint32 line = static_cast<uint32>(v.VCNT + dot / dots + (x >= end)) % lines;
        if (line >= v.vTimings[v.field][kVActive] || !(m_vramLine[half][x / 64] >> (x % 64) & 1)) {
            break; // (no picture there, or a dot it leaves)
        }
    }
    return std::max(at, start + dot * 4);
}

// The picture's size and the lengths of the parts of a line and a frame, from the display mode register
void Machine::VdpUpdateResolution() {
    if (!m_vdp.resolutionDirty) {
        return;
    }
    m_vdp.resolutionDirty = false;
    const uint16 mode = m_vdp.regs2[0];
    const uint32 hreso = mode & 7, vreso = (mode >> 4) & 3, interlace = (mode >> 6) & 3;
    const bool exclusive = hreso & 4, interlaced = interlace >= 2;
    static constexpr uint32 kWidths[4] = {320, 352, 640, 704};
    m_vdp.width = kWidths[hreso & 3];
    m_vdp.height = exclusive ? 480 : (vreso & 1) ? 240 : 224;
    if (!exclusive && interlaced) {
        m_vdp.height *= 2;
    }
    // (in dots; a dot is four clock cycles, two in the high resolution modes)
    static constexpr uint32 kLine[8][4] = {{320, 54, 26, 27}, {352, 51, 29, 23}, {640, 108, 52, 54}, {704, 102, 58, 46},
                                           {160, 27, 13, 13}, {176, 11, 13, 12}, {320, 54, 26, 26},  {352, 22, 26, 24}};
    const uint32 cyclesPerDot = (hreso & 2) ? 2 : 4;
    for (int i = 0; i < 4; i++) {
        m_vdp.hTimings[i] = kLine[hreso][i] * cyclesPerDot;
    }
    static constexpr uint32 kFrame[2][2][6] = {{{224, 232, 237, 255, 262, 263}, {224, 232, 237, 255, 261, 262}},
                                               {{240, 240, 245, 255, 262, 263}, {240, 240, 245, 255, 261, 262}}};
    static constexpr uint32 kFrameExclusive[2][6] = {{480, 496, 506, 509, 524, 525}, {480, 496, 506, 509, 526, 527}};
    for (int field = 0; field < 2; field++) {
        for (int i = 0; i < 6; i++) {
            m_vdp.vTimings[field][i] = exclusive ? kFrameExclusive[field][i] : kFrame[vreso & 1][field][i];
        }
    }
    m_vdp.field = interlaced && m_vdp.odd ? 1 : 0;
    m_drawing->SetResolution(m_vdp.width, m_vdp.height, exclusive);
}

void Machine::GiveMoreTime() {
    auto &v = m_vdp;
    const uint64 line = v.hTimings[0] + v.hTimings[1] + v.hTimings[2] + v.hTimings[3], more = line * v.vTimings[0][5] * moreTime / 100;
    v.phaseDue += more;
    m_sampleDue += more;
    if (v.drawEndDue) {
        v.drawEndDue += more;
    }
    if (m_scu.timer1Due) {
        m_scu.timer1Due += more;
    }
}

double Machine::LineRate() const {
    const uint32 cycles = m_vdp.hTimings[0] + m_vdp.hTimings[1] + m_vdp.hTimings[2] + m_vdp.hTimings[3];
    return static_cast<double>(m_clock) / cycles;
}

double Machine::FrameLines() const {
    const uint32 interlace = (m_vdp.regs2[0] >> 6) & 3;
    const uint32 lines = m_vdp.vTimings[0][kVLastLine];
    return interlace >= 2 ? (lines + m_vdp.vTimings[1][kVLastLine]) / 2.0 : lines;
}

bool Machine::Interlaced() const {
    return ((m_vdp.regs2[0] >> 6) & 3) >= 2;
}

// The next part of the line begins
void Machine::VdpPhase() {
    auto &v = m_vdp;
    v.hPhase = (v.hPhase + 1) & 3;
    switch (v.hPhase) {
    case kHActive:
        if (v.vPhase == kVActive) {
            if (v.VCNT == v.vTimings[v.field][kVActive] - 16) {
                // (about a millisecond before the picture ends: the pads are read, if the game asked for that)
                if (m_smpc.optimize) {
                    m_smpc.optimize = false;
                    if (m_smpc.SF && m_smpc.intbackInProgress && m_smpc.getPeripheralData) {
                        m_smpc.commandDue = m_now ? m_now : 1;
                    }
                }
            }
            m_drawing->Line(v.VCNT);
            if (moreTime && v.VCNT == v.vTimings[v.field][kVActive] - 1) {
                GiveMoreTime();
            }
        }
        break;
    case kHRightBorder:
        v.hblank = true;
        ScuRaise(2); // HBlank in
        if (m_scu.timerEnable) {
            m_scu.timer0Counter = (m_scu.timer0Counter + 1) & 0x1FF;
            if (m_scu.timer0Counter == m_scu.timer0Compare) {
                ScuRaise(3);
                ScuTriggerDma(3);
            }
            if (!m_scu.timer1Due) {
                m_scu.timer1Due = m_now + (m_scu.timer1Reload + 1u) * 4;
            }
        }
        ScuTriggerDma(2);
        if (!v.vblank) {
            slaveSH2.SetExternalInterrupt(2, 0x41);
        }
        if (v.VCNT == v.vTimings[v.field][kVActive]) {
            // (the picture's lines are over: the field changes)
            v.doVBlankErase = v.vblankErase;
            const uint32 interlace = (v.regs2[0] >> 6) & 3;
            if (interlace != 0) {
                v.odd = !v.odd;
                v.field = v.odd;
                m_drawing->SetField(v.odd);
            } else if (!v.odd) {
                v.odd = true;
                v.field = 0;
                m_drawing->SetField(v.odd);
            }
        }
        break;
    case kHSync: break;
    case kHLeftBorder:
        if (v.vPhase == kVLastLine) {
            // The frame is about to start: the VDP1 erases and swaps its framebuffers, as its registers say
            bool erase = false, swap = false;
            if (!v.swapMode) {
                erase = swap = true;
            } else if (v.paramsChanged) {
                if (v.swapTrigger) {
                    swap = true;
                } else {
                    erase = true;
                }
            }
            v.paramsChanged = false;
            if (v.doVBlankErase) {
                const uint64 lineCycles = v.hTimings[0] + v.hTimings[1] + v.hTimings[2] + v.hTimings[3];
                m_drawing->Erase((lineCycles - 113) * (v.vTimings[v.field][kVLastLine] - v.vTimings[v.field][kVActive]));
            }
            if (erase) {
                v.doDisplayErase = true;
            }
            if (swap) {
                Vdp1Swap();
            }
        }
        v.hblank = false;
        if (v.vPhase == kVActive && !v.vblank) {
            slaveSH2.SetExternalInterrupt(0, 0);
        }
        VdpLineEnd();
        break;
    }
    v.phaseDue += v.hTimings[v.hPhase];
}

// The line counter moves on, and with it the parts of the frame
void Machine::VdpLineEnd() {
    auto &v = m_vdp;
    ++v.VCNT;
    while (v.VCNT >= v.vTimings[v.field][v.vPhase]) {
        uint8 next = v.vPhase + 1;
        if (next == 6) {
            v.VCNT = 0;
            next = 0;
        }
        v.vPhase = next;
        switch (v.vPhase) {
        case kVBottomBorder: // VBlank in
            v.vblank = true;
            ScuRaise(0);
            ScuTriggerDma(0);
            slaveSH2.SetExternalInterrupt(6, 0x43);
            m_smpc.intbackInProgress = false; // (a pad read not finished by now is given up)
            break;
        case kVBlanking:
            m_drawing->EndFrame();
            m_frameDone = true;
            if (v.doDisplayErase) {
                v.doDisplayErase = false;
                m_drawing->Erase(0);
            }
            break;
        case kVTopBorder:
            VdpUpdateResolution();
            m_drawing->LatchDisplayMode();
            break;
        case kVLastLine: // VBlank out
            // (a frame's end can come late, behind a long stop of both CPUs, with the next picture begun already: that one
            // is the next frame's, which may be shown)
            m_drawing->BeginFrame(unseen && !m_frameDone);
            v.vblank = false;
            ScuRaise(1);
            m_scu.timer0Counter = 0;
            if (m_scu.timerEnable && m_scu.timer0Compare == 0) {
                ScuRaise(3);
            }
            ScuTriggerDma(1);
            slaveSH2.SetExternalInterrupt(4, 0x42);
            break;
        default: break;
        }
    }
}

bool Machine::PictureWhole() const {
    return (m_vdp.vPhase == kVBlanking || m_vdp.vPhase == kVCounterSkip) && m_drawing->Renderer().PictureMade();
}

// ---------------------------------------------------------------------------------------------------------
// VDP2 registers

uint16 Machine::Vdp2ReadRegister(uint32 address) {
    switch (address) {
    case 0x000: return m_vdp.regs2[0];
    case 0x002: return m_vdp.regs2[1];
    case 0x004: // TVSTAT: the blanking periods and the field
        return static_cast<uint16>(0x0200 | (m_vdp.vblank << 3) | (m_vdp.hblank << 2) | (m_vdp.odd << 1));
    case 0x006: return m_vdp.regs2[3];
    case 0x008: return 0; // HCNT
    case 0x00A: { // VCNT (in a double density picture it counts the frame's lines)
        const uint32 interlace = (m_vdp.regs2[0] >> 6) & 3;
        return static_cast<uint16>(interlace == 3 ? (m_vdp.VCNT << 1) | !m_vdp.odd : m_vdp.VCNT);
    }
    case 0x00E: return m_vdp.regs2[7];
    default: return 0; // (the rest is write only)
    }
}

void Machine::Vdp2WriteRegister(uint32 address, uint16 value) {
    if (address == 0 && m_vdp.regs2[0] != value) {
        m_vdp.resolutionDirty = true; // (the display mode changes with the next frame)
    }
    const bool changed = m_vdp.regs2[address >> 1] != value;
    m_vdp.regs2[address >> 1] = value;
    if (changed && (address == 0 || address == 0x0E || (address >= 0x10 && address <= 0x20) || address == 0x9A || address == 0xB0 || address == 0xD8 || address == 0xDC)) {
        VdpUpdateVramTimes();
    }
    m_drawing->Vdp2Register(address, value);
}

// ---------------------------------------------------------------------------------------------------------
// VDP1

uint16 Machine::Vdp1ReadRegister(uint32 address) {
    switch (address) {
    case 0x10: return static_cast<uint16>((m_vdp.frameEnded << 1) | m_vdp.previousFrameEnded); // EDSR
    case 0x12: return static_cast<uint16>(m_vdp.previousCommandAddress >> 3);                 // LOPR
    case 0x14: return static_cast<uint16>(m_vdp.commandAddress >> 3);                         // COPR
    case 0x16: return static_cast<uint16>(0x1000 | ((m_vdp.FBCR & 0x1E) << 3) | (m_vdp.TVMR & 0xF)); // MODR
    default: return 0;
    }
}

void Machine::Vdp1WriteRegister(uint32 address, uint16 value) {
    auto &v = m_vdp;
    switch (address) {
    case 0x00:
        v.TVMR = value;
        v.vblankErase = value & 8;
        break;
    case 0x02:
        v.FBCR = value;
        v.swapTrigger = value & 1;
        v.swapMode = value & 2;
        v.paramsChanged = true;
        break;
    case 0x04:
        v.PTMR = value & 3;
        if (v.PTMR == 1) {
            Vdp1Draw(); // (draw now)
        }
        break;
    case 0x06: v.EWDR = value; break;
    case 0x08: v.EWLR = value; break;
    case 0x0A: v.EWRR = value; break;
    default: break;
    }
    m_drawing->Vdp1Register(address, value);
}

void Machine::Vdp1Swap() {
    auto &v = m_vdp;
    v.previousCommandAddress = v.commandAddress;
    v.previousFrameEnded = v.frameEnded;
    v.frameEnded = false;
    v.drawEndDue = 0; // (a drawing that is not done by now never is)
    m_drawing->Swap();
    swaps++;
    if (v.PTMR & 2) {
        // (Drawing starts with every swap. A CPU that is copying the next list into the VDP1's RAM just then has it
        // to itself, and the chip waits: our order of events, the swap behind the whole of that copy, comes to the same.)
        Vdp1Draw();
    }
}

namespace {
    // How long the VDP1 draws, in sixteenths of a cycle, as measured on the FPGA core (tools/reference/stv/
    // timing_rom.py; docs/ST-V-TIMING.md): so much a command, a line and a dot. A shape is drawn as lines from its
    // left edge to its right one; a slanting line has extra dots, one at each step to the side.
    struct Vdp1Clock {
        uint64 sixteenths = 0;
        int originX = 0, originY = 0, clipX = 511, clipY = 255;

        static constexpr uint32 kStart = 10 * 16, kCommand = 90 * 16, kSetting = 18 * 16, kOffScreen = 2 * 16;
        static constexpr uint32 kShape = 64 * 16, kColorTable = 17 * 16, kShaded = 7 * 16, kShapeLine = 218, kSprite = 78 * 16, kSpriteLine = 10 * 16, kSpriteDot = 19, kBlendDot = 24;

        // texels: how many the chip has to go through on the way (several to a dot when the shape is smaller)
        void Line(int ax, int ay, int bx, int by, uint32 lineCost, uint32 dotCost, uint32 texels, bool sideOut = false) {
            if ((ax < 0 && bx < 0) || (ay < 0 && by < 0) || (ax > clipX && bx > clipX) || (ay > clipY && by > clipY)) {
                sixteenths += kOffScreen;
                return;
            }
            const auto across = [this](int x) { return x >= 0 && x <= clipX; };
            if (sideOut && !across(ax) && across(bx)) { // (a shape with a whole side off the screen is drawn from the other one)
                std::swap(ax, bx);
                std::swap(ay, by);
            }
            const int dx = std::abs(bx - ax), dy = std::abs(by - ay), length = std::max(dx, dy);
            int drawn = length;
            // A shape's line is over one dot behind the screen's edge, but the chip does not look when it draws a corner's
            // extra dot: an exactly diagonal line goes on to its end
            const int slant = std::min(dx, dy), late = slant < length ? slant / (length - slant) / 2 : length;
            const auto leave = [&](int from, int to, int edge, int size) {
                const int inside = to > edge ? edge - from : to < 0 ? from : size;
                if (size && inside < size) {
                    drawn = std::min(drawn, (std::max(inside, 0) + 1) * length / size + late);
                }
            };
            if (lineCost != kSpriteLine) {
                leave(ax, bx, clipX, dx);
                leave(ay, by, clipY, dy);
            } else if (sideOut && !across(ax) && !across(bx)) {
                leave(ax, bx, clipX, dx);
            }
            const uint32 dots = static_cast<uint32>(drawn) + 1, all = static_cast<uint32>(length) + 1;
            const uint32 corners = length ? static_cast<uint32>(std::min(dx, dy) * drawn / length) : 0;
            const uint32 skipped = texels > all ? (texels - all) * dots / all : 0;
            sixteenths += lineCost + (dots + corners) * dotCost + skipped * 16;
        }

        // High speed shrink: every other texel, for a line shorter than its texture
        static uint32 Texels(uint32 width, int ax, int ay, int bx, int by, bool fast) {
            const uint32 dots = static_cast<uint32>(std::max(std::abs(bx - ax), std::abs(by - ay))) + 1;
            return fast && dots < width ? width / 2 : width;
        }

        void Command(const uint8 *p) {
            const auto word = [p](unsigned n) { return Get16(p + n * 2); };
            const auto x = [&](unsigned point) { return static_cast<sint16>(word(6 + point * 2)) + originX; };
            const auto y = [&](unsigned point) { return static_cast<sint16>(word(7 + point * 2)) + originY; };
            const uint32 control = word(0), kind = control & 15, blend = (word(2) & 3) == 3 ? kBlendDot : 0;
            const bool fast = word(2) & 0x1000;
            const int width = static_cast<int>((word(5) >> 8) & 63) * 8, height = static_cast<int>(word(5) & 255);
            switch (kind) {
            case 0: case 1: { // sprites that stand straight
                int left = x(0), top = y(0), w = width, h = height;
                if (kind == 1) {
                    const uint32 zoom = (control >> 8) & 15;
                    if (zoom) { // (a point of it and its size; which point it is only matters at the screen's edge)
                        w = static_cast<sint16>(word(8)) + 1;
                        h = static_cast<sint16>(word(9)) + 1;
                        left -= (zoom & 3) == 2 ? w / 2 : (zoom & 3) == 3 ? w : 0;
                        top -= (zoom >> 2) == 2 ? h / 2 : (zoom >> 2) == 3 ? h : 0;
                    } else {
                        w = std::abs(x(2) - x(0)) + 1;
                        h = std::abs(y(2) - y(0)) + 1;
                        left = std::min(x(0), x(2));
                        top = std::min(y(0), y(2));
                    }
                }
                sixteenths += kSprite;
                sixteenths += static_cast<uint32>(std::max(height - h, 0)) * 16; // (a row of the texture passed over)
                for (int i = 0; i < h && i < 1024; i++) {
                    const int right = left + w - 1;
                    Line(left, top + i, right, top + i, kSpriteLine, kSpriteDot + blend, kind == 1 ? Texels(static_cast<uint32>(width), left, 0, right, 0, fast) : 0, kind == 1);
                }
                break;
            }
            case 2: case 3: case 4: { // any four corners
                sixteenths += kShape;
                if (kind != 4 && ((word(2) >> 3) & 7) == 1) {
                    sixteenths += kColorTable;
                }
                if (kind != 4 && (word(2) & 4)) {
                    sixteenths -= kShaded; // (its colours are read while the chip would have waited)
                }
                const int ax = x(0), ay = y(0), bx = x(1), by = y(1), cx = x(2), cy = y(2), dx = x(3), dy = y(3);
                const int steps = std::max({std::abs(dx - ax), std::abs(dy - ay), std::abs(cx - bx), std::abs(cy - by)});
                const auto out = [this](int p, int q) { return (p < 0 && q < 0) || (p > clipX && q > clipX); };
                const bool sideOut = out(ax, dx) || out(bx, cx);
                if (kind != 4) {
                    sixteenths += static_cast<uint32>(std::max(height - steps - 1, 0)) * 16;
                }
                for (int i = 0; i <= steps && i < 2048; i++) {
                    const auto at = [&](int from, int to) { return steps ? from + (to - from) * i / steps : from; };
                    const int x0 = at(ax, dx), y0 = at(ay, dy), x1 = at(bx, cx), y1 = at(by, cy);
                    Line(x0, y0, x1, y1, kShapeLine, 16 + blend, kind == 4 ? 0 : Texels(static_cast<uint32>(width), x0, y0, x1, y1, fast), sideOut);
                }
                break;
            }
            case 5: case 6: case 7: // lines
                sixteenths += kCommand;
                for (unsigned i = 0; i < (kind == 6 ? 1u : 4u); i++) {
                    Line(x(i), y(i), x((i + 1) & 3), y((i + 1) & 3), 0, 16 + blend, 0);
                }
                break;
            case 9:
                clipX = word(10) & 0x3FF;
                clipY = word(11) & 0x1FF;
                sixteenths += kSetting;
                break;
            case 10:
                originX = static_cast<sint16>(word(6));
                originY = static_cast<sint16>(word(7));
                sixteenths += kSetting;
                break;
            default: sixteenths += kSetting; break;
            }
        }
    };
} // namespace

// The VDP1 goes through its command table, here all at once: each entry is a command (drawn by the renderer,
// unless marked to be skipped) and says where the next one is; the table's end is marked in a command word.
// The game is told that the drawing is done when the chip would have come to its end.
void Machine::Vdp1Draw() {
    auto &v = m_vdp;
    v.frameEnded = false;
    m_drawing->BeginDrawing();
    constexpr uint32 kNoReturn = 0xFFFFFFFF;
    uint32 address = 0, returnAddress = kNoReturn;
    uint32 commands = 0;
    Vdp1Clock clock;
    clock.sixteenths = Vdp1Clock::kStart;
    bool ended = false;
    for (; commands < 0x4000; commands++) {
        const uint16 control = Get16(&m_vram1[address]);
        v.commandAddress = address;
        if (control & 0x8000) {
            ended = true;
            break;
        }
        if (!(control & 0x4000) && (control & 0x000F) <= 0x000B) {
            m_drawing->Command(address);
            clock.Command(&m_vram1[address]);
        } else {
            clock.sixteenths += Vdp1Clock::kSetting;
        }
        const uint32 link = (static_cast<uint32>(Get16(&m_vram1[address + 2])) << 3) & ~0x1Fu;
        uint32 target = address;
        switch ((control >> 12) & 3) {
        case 0: target += 0x20; break;
        case 1: target = link; break;
        case 2:
            if (returnAddress == kNoReturn) {
                returnAddress = address + 0x20;
            }
            target = link;
            break;
        default:
            if (returnAddress != kNoReturn) {
                target = returnAddress;
                returnAddress = kNoReturn;
            } else {
                target += 0x20;
            }
            break;
        }
        if (target == address) {
            break; // (a command that leads to itself: the table never ends)
        }
        address = target & 0x7FFE0;
    }
    m_drawing->EndDrawing();
    if (ended) {
        v.drawEndDue = ExactNow() + (flat ? clock.sixteenths / 16 * flatSprites / 100 : clock.sixteenths / 16);
        if (m_running) {
            m_sliceCut = true;
            m_running->RequestYield();
        }
    }
}

} // namespace mare::stv::machine
