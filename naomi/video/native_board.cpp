// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "native_board.h"

#include "../machine/sh4.h"
#include "../runtime/state.h"

#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace naomicomp::video {

namespace {
    enum : uint32_t {
        kId = 0x000,
        kRevision = 0x004,
        kStartRender = 0x014,
        kSpgStatus = 0x10C,
        kTaListInit = 0x144,
        kTaListCont = 0x160,
    };
    // The ISTNRM bit each list's end raises (opaque, opaque modifier volume, translucent, translucent modifier volume,
    // punch-through)
    constexpr int kEndBits[5] = {7, 8, 9, 10, 21};

    bool ParseRoutine(const std::map<std::string, std::string> &config, const char *key, uint32_t &address, uint32_t &bytes, uint32_t &crc) {
        const auto it = config.find(key);
        unsigned long a = 0, n = 0, c = 0;
        if (it == config.end() || sscanf(it->second.c_str(), "%lx:%lx:%lx", &a, &n, &c) != 3 || !n || n > 0x1000) {
            return false;
        }
        address = static_cast<uint32_t>(a);
        bytes = static_cast<uint32_t>(n);
        crc = static_cast<uint32_t>(c);
        return SH4::IsRam(address) && (address & (SH4::kRamSize - 1)) + bytes <= SH4::kRamSize;
    }
} // namespace

uint32_t NativeBoard::Read(uint32_t offset, unsigned line, bool inVblank) const {
    offset &= 0x1FFC;
    if (offset == kSpgStatus) {
        // (the scan line, and the blank and sync bits during the vertical blank)
        return (line & 0x3FF) | (inVblank ? (1u << 13) | (1u << 11) : 0);
    }
    return regs[offset >> 2];
}

Pvr::Action NativeBoard::Write(uint32_t offset, uint32_t value) {
    offset &= 0x1FFC;
    switch (offset) {
    case kId: case kRevision: case kSpgStatus: return Pvr::Action::None;
    case kStartRender: return Pvr::Action::StartRender;
    case kTaListInit:
        if (value & 0x80000000u) {
            ta.listType = -1;
            ta.wordsLeft = 0;
            return Pvr::Action::ListInit;
        }
        return Pvr::Action::None;
    case kTaListCont:
        if (value & 0x80000000u) {
            ta.listType = -1;
            ta.wordsLeft = 0;
            return Pvr::Action::ListCont;
        }
        return Pvr::Action::None;
    default: regs[offset >> 2] = value; return Pvr::Action::None;
    }
}

int NativeBoard::Packet(const uint32_t *p) {
    if (ta.wordsLeft) {
        ta.wordsLeft = 0; // (the second half of a 64-byte vertex or header)
        return -1;
    }
    const uint32_t pcw = p[0];
    switch (pcw >> 29) {
    case 0: { // end of list
        // (with no list open, an empty one: the list its own control word names)
        const int named = static_cast<int>((pcw >> 24) & 7);
        const int bit = kEndBits[ta.listType >= 0 ? ta.listType : named > 4 ? 0 : named];
        ta.listType = -1;
        return bit;
    }
    case 4:   // polygon or modifier volume header
    case 5: { // sprite header
        if (ta.listType < 0) {
            const int type = static_cast<int>((pcw >> 24) & 7);
            ta.listType = type > 4 ? 0 : type;
        }
        ta.polyControl = pcw;
        ta.sprite = (pcw >> 29) == 5;
        ta.modVolume = !ta.sprite && (ta.listType == 1 || ta.listType == 3);
        if (!ta.sprite && !ta.modVolume) {
            // (a header with two volumes, or an offset colour, in intensity mode is 64 bytes)
            const bool volume = pcw & (1u << 6), texture = pcw & (1u << 3), offset = texture && (pcw & (1u << 2));
            if (((pcw >> 4) & 3) == 2 && (offset || volume)) {
                ta.wordsLeft = 8;
            }
        }
        return -1;
    }
    case 7: { // vertex: 64 bytes for sprites, modifier volumes, and textured vertices with floating-point colour or two volumes
        const uint32_t c = ta.polyControl;
        const bool texture = c & (1u << 3), volume = c & (1u << 6);
        if (ta.sprite || ta.modVolume || (texture && (volume || ((c >> 4) & 3) == 1))) {
            ta.wordsLeft = 8;
        }
        return -1;
    }
    default: return -1; // (user tile clip, object list set)
    }
}

// ---------------------------------------------------------------------------------------------------------
// Kamui's render-end wait (MvC2 0x0C2184C0, CvS2 0x0C15D3A0, the same code): it reads its event counter (RAM the
// interrupt handler moves on at the render end), then loops
//
//   head: jsr @r13 (the event poll: calls entry 7 of Kamui's handler table, an rts) ; mov #7,r4
//         decrement the time-out count (@(8,r15)); if the counter (@@(4,r15)) has moved: out
//         if the count is not zero: back to head
//
// until the counter moves or the count (0x100000) runs out. Nothing in the loop changes anything but the count and
// the same few words below the stack, and nothing outside it can change the counter until the CPU stops running (the
// interrupt that moves it is taken between runs). So at the head the whole iterations that fit before the run stops
// (SH4::blockStop) are done at once: the count moved on by n, the registers and stack words as an iteration leaves
// them, and n times an iteration's cycles. The block where the run would have stopped, and everything after, then
// run as before. One iteration's cycles are measured from the guest's first iterations (two in a row the same).
// The code is checked at each call; the interpreter (--cpu interp) is left alone (it stops between instructions).

void NativeBoard::InstallWait(SH4 &cpu, const std::map<std::string, std::string> &config) {
    uint32_t wait = 0, waitBytes = 0, waitCrc = 0, poll = 0, pollBytes = 0, pollCrc = 0;
    if (!ParseRoutine(config, "video_render_wait", wait, waitBytes, waitCrc) || !ParseRoutine(config, "video_event_poll", poll, pollBytes, pollCrc) ||
        waitBytes < 0x58 || pollBytes < 0x1A) {
        return;
    }
    const uint8_t *w = cpu.ram + (wait & (SH4::kRamSize - 1)), *p = cpu.ram + (poll & (SH4::kRamSize - 1));
    if (static_cast<uint32_t>(crc32(0, w, waitBytes)) != waitCrc || static_cast<uint32_t>(crc32(0, p, pollBytes)) != pollCrc) {
        return;
    }
    m_wait = wait;
    m_poll = poll;
    m_waitCode.assign(w, w + waitBytes);
    m_pollCode.assign(p, p + pollBytes);
    cpu.SetNativeCall(m_wait + 0x3A, Wait, this);
}

bool NativeBoard::Wait(SH4 &cpu, void *self) {
    NativeBoard &b = *static_cast<NativeBoard *>(self);
    if (cpu.mode == SH4::Mode::Interpreter) {
        return false;
    }
    if (std::memcmp(cpu.ram + (b.m_wait & (SH4::kRamSize - 1)), b.m_waitCode.data(), b.m_waitCode.size()) != 0 ||
        std::memcmp(cpu.ram + (b.m_poll & (SH4::kRamSize - 1)), b.m_pollCode.data(), b.m_pollCode.size()) != 0) {
        return false; // (not the library's code there now)
    }
    const uint32_t stack = cpu.R[15];
    if (cpu.R[13] != b.m_poll || !SH4::IsRam(stack - 12) || !SH4::IsRam(stack + 12)) {
        return false;
    }
    const uint32_t countAt = cpu.Read32(stack), eventAt = cpu.Read32(stack + 4);
    if (countAt != stack + 8 || !SH4::IsRam(eventAt)) {
        return false;
    }
    const uint32_t count = cpu.Read32(countAt), event = cpu.Read32(eventAt);
    // (the poll's handler: entry 7 of the table its literal points at, which must be an rts)
    const uint32_t entry = cpu.Read32(b.m_poll + 0x40) + 7 * 8;
    if (!SH4::IsRam(entry) || !SH4::IsRam(entry + 4)) {
        return false;
    }
    const uint32_t handler = cpu.Read32(entry), argument = cpu.Read32(entry + 4);
    if (!SH4::IsRam(handler) || cpu.Read16(handler) != 0x000B || cpu.Read16(handler + 2) != 0x0009 || event != cpu.R[14] || count < 2) {
        return false;
    }
    // (one iteration's cost, from the guest's own: the same stack, the count one less, the last two the same. Each wait
    // is measured again: what is in the caches as it starts differs)
    const bool follows = stack == b.m_lastStack && count + 1 == b.m_lastCount && cpu.cycles > b.m_lastCycles;
    const uint64_t took = follows ? cpu.cycles - b.m_lastCycles : 0;
    b.m_iterationCycles = took && took < 400 && took == b.m_candidate ? took : 0;
    b.m_candidate = took;
    b.m_lastStack = stack;
    b.m_lastCount = count;
    b.m_lastCycles = cpu.cycles;
    if (!b.m_iterationCycles) {
        return false;
    }
    const uint64_t each = b.m_iterationCycles;
    if (cpu.cycles >= cpu.blockStop) {
        return false;
    }
    const uint64_t n = std::min<uint64_t>((cpu.blockStop - cpu.cycles) / each, count - 1);
    if (n == 0) {
        return false;
    }
    const uint32_t back = b.m_wait + 0x3E; // (the return address the jsr at the head leaves)
    cpu.Write32(stack - 4, back);
    cpu.Write32(stack - 8, entry);
    cpu.Write32(stack - 12, 7);
    cpu.Write32(countAt, count - static_cast<uint32_t>(n));
    cpu.R[0] = 0;
    cpu.R[1] = countAt;
    cpu.R[2] = event;
    cpu.R[3] = count - static_cast<uint32_t>(n);
    cpu.R[4] = argument;
    cpu.PR = back;
    cpu.T = 0;
    cpu.cycles += n * each - 4; // (SH4::RunNativeCall adds 4 for the call)
    b.waitCalls++;
    b.waitIterations += n;
    return true;
}

void NativeBoard::Serialize(Archive &ar) {
    ar.Mark(0x4E425244); // "NBRD"
    ar.Pod(regs);
    ar.Pod(ta);
    ar.Pod(m_iterationCycles);
    ar.Pod(m_candidate);
    ar.Pod(m_lastStack);
    ar.Pod(m_lastCount);
    ar.Pod(m_lastCycles);
}

} // namespace naomicomp::video
